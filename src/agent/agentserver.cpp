/*
    SPDX-FileCopyrightText: 2026 dogkeeper886
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "agentserver.h"
#include "agentsocket.h"
#include "bin/projectclip.h"
#include "bin/projectitemmodel.h"
#include "core.h"
#include "doc/kdenlivedoc.h"
#include "doc/kthumb.h"
#include "kdenlive_debug.h"
#include "kdenlivesettings.h"
#include "mainwindow.h"
#include "pythoninterfaces/speechtotextvosk.h"
#include "pythoninterfaces/speechtotextwhisper.h"
#include "rendering.h"
#include "timeline2/model/timelineitemmodel.hpp"
#include "timeline2/view/timelinecontroller.h"
#include "timeline2/view/timelinewidget.h"

#include <QApplication>
#include <QBuffer>
#include <QComboBox>
#include <QInputMethodEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLineEdit>
#include <QLocalSocket>
#include <QPainter>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QQuickItem>
#include <QRegularExpression>
#include <QTemporaryFile>
#include <QTimer>
#include <QUndoGroup>
#include <QtConcurrentRun>
#include <QWindow>

#include <cmath>
#include <numeric>

// Qt's test library sends its clicks with this function of QtGui, so they arrive like those of a real mouse
Q_GUI_EXPORT void qt_handleMouseEvent(QWindow *window, const QPointF &local, const QPointF &global, Qt::MouseButtons state, Qt::MouseButton button,
                                      QEvent::Type type, Qt::KeyboardModifiers mods, int timestamp);

namespace {
QString projectLine(int revision)
{
    KdenliveDoc *doc = pCore->currentDoc();
    if (!doc) {
        return QStringLiteral("project: none open");
    }
    const QString name = doc->url().isEmpty() ? QStringLiteral("not saved yet") : doc->url().fileName();
    return QStringLiteral("project: %1, %2, %3 fps, revision %4, playhead %5")
        .arg(name, doc->isModified() ? QStringLiteral("unsaved changes") : QStringLiteral("no unsaved changes"))
        .arg(pCore->getCurrentFps())
        .arg(revision)
        .arg(pCore->getMonitorPosition());
}

QJsonObject rpcError(int code, const QString &message)
{
    return {{QStringLiteral("error"), QJsonObject{{QStringLiteral("code"), code}, {QStringLiteral("message"), message}}}};
}

QJsonObject failed(const QString &error)
{
    return {{QStringLiteral("status"), QStringLiteral("failed")}, {QStringLiteral("error"), error}};
}

QJsonObject noSuchRange(int duration)
{
    if (duration == 0) {
        return failed(QStringLiteral("The timeline is empty, or no project is open. Take a snapshot."));
    }
    return failed(QStringLiteral("The project goes from 0 to %1, and a range must end after it starts.").arg(duration));
}

/** @brief The answer that holds this picture */
QJsonObject withPicture(const QImage &image)
{
    if (image.isNull()) {
        return failed(QStringLiteral("Kdenlive could not render the picture."));
    }
    const int longest = 1568; // Playwright's limit too: a model gets a larger picture scaled down
    const bool isLarge = std::max(image.width(), image.height()) > longest;
    QBuffer png;
    (isLarge ? image.scaled(longest, longest, Qt::KeepAspectRatio, Qt::SmoothTransformation) : image).save(&png, "PNG");
    return {{QStringLiteral("status"), QStringLiteral("completed")}, {QStringLiteral("picture"), QString::fromLatin1(png.data().toBase64())}};
}

/** @brief A copy of the project to render, so the playhead stays where it is. The rendered previews are left out of it. */
QByteArray projectCopy(TimelineWidget *timeline)
{
    timeline->model()->updatePreviewConnection(false);
    const QByteArray project = timeline->model()->sceneList(QString()).toUtf8();
    timeline->model()->updatePreviewConnection(true);
    return project;
}

/** @brief The command that writes down the words in the sound file @p path, with the engine and the model set up in Kdenlive.
    Empty when none is set up. */
QStringList speechCommand(const QString &path)
{
    const bool isWhisper = KdenliveSettings::speechEngine() == QLatin1String("whisper");
    std::unique_ptr<SpeechToText> engine;
    if (isWhisper) {
        engine = std::make_unique<SpeechToTextWhisper>();
    } else {
        engine = std::make_unique<SpeechToTextVosk>();
    }
    const QString python = engine->venvPythonExecs().python;
    const QString model = isWhisper ? KdenliveSettings::whisperModel() : KdenliveSettings::vosk_text_model();
    if (python.isEmpty() || model.isEmpty()) {
        return {};
    }
    QStringList command{python, engine->speechScript(), QStringLiteral("--src=%1").arg(path), QStringLiteral("--model=%1").arg(model),
                        QStringLiteral("--ffmpeg_path=%1").arg(KdenliveSettings::ffmpegpath())};
    if (isWhisper) {
        command << QStringLiteral("--device=%1").arg(KdenliveSettings::whisperDevice())
                << QStringLiteral("--language=%1").arg(KdenliveSettings::whisperLanguage());
    } else {
        command << QStringLiteral("--model_directory=%1").arg(engine->modelFolder());
    }
    return command;
}

/** @brief One line for each group of words that belong together: they end with a full stop, or a pause follows.
    @param output What Kdenlive's script for Whisper or VOSK wrote: each word with its start and end in seconds
    @param sound The sound the words were heard in, with 16000 samples per second
    @param from The frame the sound starts at */
QJsonArray wordLines(const QString &output, const QList<qint16> &sound, int from, double fps)
{
    // Whisper: [1.2>1.5] word, with one line like [1.2>3.4] before each sentence. VOSK: JSON, with "end" before "start"
    static const QRegularExpression word(
        QStringLiteral(R"re(^\[([\d.]+)>([\d.]+)\] ?(.+)$|"end" : ([\d.]+),\s*"start" : ([\d.]+),\s*"word" : "([^"]*)")re"),
        QRegularExpression::MultilineOption);
    QJsonArray lines;
    QString words;
    double first = 0;
    double last = 0;
    const auto finish = [&]() {
        if (words.isEmpty()) {
            return;
        }
        const auto begin = sound.cbegin() + std::min(sound.size(), qsizetype(first * 16000));
        const auto end = sound.cbegin() + std::min(sound.size(), qsizetype(last * 16000));
        const double energy = std::accumulate(begin, end, 0., [](double sum, qint16 sample) { return sum + std::pow(sample / 32768., 2); });
        const int loudness = qRound(10 * std::log10(energy / std::max<qsizetype>(1, end - begin) + 1e-10));
        // Whisper makes up words where nobody speaks, and gives them almost no time. Real ones took 0.2 seconds or more on average
        const bool isInvented = last - first < 0.1 * words.count(QLatin1Char('['));
        lines << QStringLiteral("from=%1 to=%2 loudness=%3 dB%4:%5")
                     .arg(from + int(first * fps))
                     .arg(from + int(std::ceil(last * fps)))
                     .arg(loudness)
                     .arg(isInvented ? QStringLiteral(", too fast for a voice, probably not said") : QString(), words);
        words.clear();
    };
    for (auto match = word.globalMatch(output); match.hasNext();) {
        const QRegularExpressionMatch found = match.next();
        const bool isWhisper = found.hasCaptured(1);
        const double start = found.captured(isWhisper ? 1 : 5).toDouble();
        if (start - last > 0.5) {
            finish();
        }
        if (words.isEmpty()) {
            first = start;
        }
        last = found.captured(isWhisper ? 2 : 4).toDouble();
        words += QStringLiteral(" [%1]%2").arg(from + int(start * fps)).arg(found.captured(isWhisper ? 3 : 6).trimmed());
        if (words.endsWith(QLatin1Char('.')) || words.endsWith(QLatin1Char('?')) || words.endsWith(QLatin1Char('!'))) {
            finish();
        }
    }
    finish();
    return lines;
}

QJsonObject noSuchPart(const QString &ref)
{
    return failed(QStringLiteral("No visible part has the number %1. Take a new snapshot.").arg(ref));
}

QString nameOfDialog(QWidget *dialog)
{
    return QStringLiteral("\"%1\"").arg(QAccessible::queryAccessibleInterface(dialog)->text(QAccessible::Name));
}

/** @brief True when a mouse at @p position hits the part: nothing covers it, and it is not scrolled out of view. */
bool mouseCanHit(QAccessibleInterface *part, const QPoint &position)
{
    const QWidget *widget = WindowSnapshot::widget(part);
    const QWidget *hit = widget->window()->childAt(widget->window()->mapFromGlobal(position));
    const bool isItem = part->object() != widget;
    if (!widget->rect().contains(widget->mapFromGlobal(position)) ||
        (hit && hit != widget && (!widget->isAncestorOf(hit) || (isItem && hit->objectName() != QLatin1String("qt_scrollarea_viewport"))))) {
        return false;
    }
    for (auto *item = qobject_cast<QQuickItem *>(part->object()); item; item = item->parentItem()) {
        if (item->clip() && !item->contains(item->mapFromGlobal(position))) {
            return false;
        }
    }
    return true;
}

/** @brief The action a screen reader would use to press the part, or nothing when it has none. */
QString pressActionOf(QAccessibleInterface *part)
{
    const QStringList names = part->actionInterface() ? part->actionInterface()->actionNames() : QStringList();
    for (const QString &action : {QAccessibleActionInterface::pressAction(), QAccessibleActionInterface::toggleAction()}) {
        if (names.contains(action)) {
            return action;
        }
    }
    return {};
}

void clickAt(QWindow *window, const QPoint &position)
{
    static int time = 0;
    time += 1000; // Two clicks of an agent are never a double click
    const QPointer<QWindow> target(window);
    const auto send = [&](QEvent::Type type, Qt::MouseButtons pressed, Qt::MouseButton button) {
        if (target) { // A click can close its window
            qt_handleMouseEvent(target, target->mapFromGlobal(position), position, pressed, button, type, Qt::NoModifier, time);
        }
    };
    send(QEvent::MouseMove, Qt::NoButton, Qt::NoButton);
    send(QEvent::MouseButtonPress, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, Qt::NoButton, Qt::LeftButton);
}

/** @brief The main window with the open dialogs and menus. It shows nothing but Kdenlive, whatever else is on the screen. */
QImage pictureOfWindow()
{
    QList<QWidget *> windows{pCore->window()};
    QRect area = pCore->window()->geometry();
    const QWidgetList others = QApplication::topLevelWidgets() << QApplication::activeModalWidget() << QApplication::activePopupWidget(); // Topmost last
    for (QWidget *other : others) {
        if (other && other->isVisible() && other != pCore->window()) {
            windows << other;
            area |= other->geometry();
        }
    }
    QImage picture(area.size(), QImage::Format_RGB32);
    picture.fill(Qt::black);
    QPainter painter(&picture);
    for (QWidget *window : std::as_const(windows)) {
        painter.drawPixmap(window->geometry().translated(-area.topLeft()), window->grab());
    }
    return picture;
}

/** @brief The lines of @p lines that @p others lacks, without their indent. */
QStringList missingIn(const QStringList &others, const QStringList &lines, const QString &mark)
{
    QSet<QString> known;
    for (const QString &line : others) {
        known.insert(line.trimmed());
    }
    QStringList missing;
    for (const QString &line : lines) {
        if (!known.contains(line.trimmed())) {
            missing << mark + line.trimmed().mid(line.trimmed().startsWith(QLatin1String("- ")) ? 2 : 0);
        }
    }
    return missing;
}
/** @brief Takes the clips that only moved out of both lists, and returns one line for all that moved by the same distance. */
QStringList movedClips(QStringList &removed, QStringList &added)
{
    static const QRegularExpression clip(QStringLiteral("^. (clip \".*\") start=(\\d+) (length=.*)$"));
    QHash<QString, std::pair<int, QString>> old; // The position and the line of each clip, by the rest of its line
    for (const QString &line : std::as_const(removed)) {
        const auto match = clip.match(line);
        if (match.hasMatch()) {
            old.insert(match.captured(1) + match.captured(3), {match.captured(2).toInt(), line});
        }
    }
    QMap<int, std::pair<int, int>> moves; // How many clips moved by this distance, and the new position of the first
    added.removeIf([&](const QString &line) {
        const auto match = clip.match(line);
        const auto was = old.constFind(match.captured(1) + match.captured(3));
        if (!match.hasMatch() || was == old.cend()) {
            return false;
        }
        const int position = match.captured(2).toInt();
        auto &[count, first] = moves[position - was->first];
        first = count == 0 ? position : std::min(first, position);
        count++;
        removed.removeOne(was->second);
        return true;
    });
    QStringList lines;
    for (auto it = moves.cbegin(); it != moves.cend(); ++it) {
        lines << QStringLiteral("~ %1 clips moved by %2 frames, the first one to %3").arg(it->first).arg(it.key()).arg(it->second);
    }
    return lines;
}
} // namespace

AgentServer::AgentServer(QObject *parent)
    : QObject(parent)
{
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&m_server, &QLocalServer::newConnection, this, &AgentServer::connectAgent);
    connect(KdenliveSettings::self(), &KdenliveSettings::configChanged, this, &AgentServer::applySetting);
    connect(pCore->window(), &MainWindow::displayMessage, this, [this](const QString &message, MessageType type) {
        if (!message.isEmpty() && type != TooltipMessage) {
            m_messages << message;
        }
    });
    connect(pCore.get(), &Core::displayBinMessage, this, [this](const QString &message) { m_messages << message; });
    connect(pCore->window()->m_commandStack, &QUndoGroup::indexChanged, this, [this]() { m_revision++; });
    connect(pCore->window()->m_commandStack, &QUndoGroup::activeStackChanged, this, [this]() { m_revision++; });
    applySetting();
}

void AgentServer::applySetting()
{
    if (!KdenliveSettings::agentControl()) {
        m_server.close();
    } else if (!m_server.isListening()) {
        listen(agentSocketPath());
    }
}

bool AgentServer::listen(const QString &path)
{
    QLocalSocket other;
    other.connectToServer(path);
    if (other.waitForConnected(200)) {
        qCWarning(KDENLIVE_LOG) << "Another Kdenlive already answers agents at" << path;
        return false;
    }
    // A Kdenlive that crashed leaves its socket file behind
    QLocalServer::removeServer(path);
    if (!m_server.listen(path)) {
        qCWarning(KDENLIVE_LOG) << "Cannot answer agents at" << path << m_server.errorString();
        return false;
    }
    return true;
}

void AgentServer::connectAgent()
{
    QLocalSocket *socket = m_server.nextPendingConnection();
    connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
    connect(socket, &QLocalSocket::readyRead, this, [this, socket = QPointer<QLocalSocket>(socket)]() {
        while (socket && socket->canReadLine()) {
            answer(socket->readLine(), [socket](const QJsonObject &reply) {
                if (socket) {
                    socket->write(QJsonDocument(reply).toJson(QJsonDocument::Compact) + '\n');
                }
            });
        }
    });
}

void AgentServer::answer(const QByteArray &line, const Reply &reply)
{
    QJsonParseError parseError;
    const QJsonObject call = QJsonDocument::fromJson(line, &parseError).object();
    const QString method = call.value(QLatin1String("method")).toString();
    const QJsonObject params = call.value(QLatin1String("params")).toObject();
    const auto send = [reply, id = call.value(QLatin1String("id"))](QJsonObject message) {
        message.insert(QStringLiteral("jsonrpc"), QStringLiteral("2.0"));
        message.insert(QStringLiteral("id"), id.isUndefined() ? QJsonValue() : id);
        reply(message);
    };
    const auto sendResult = [send](const QJsonObject &result) { send({{QStringLiteral("result"), result}}); };
    m_messages.clear();
    if (parseError.error != QJsonParseError::NoError) {
        send(rpcError(-32700, parseError.errorString()));
    } else if (method == QLatin1String("snapshot")) {
        snapshot(params, sendResult);
    } else if (method == QLatin1String("take_screenshot")) {
        takeScreenshot(params, sendResult);
    } else if (method == QLatin1String("watch")) {
        watch(params, sendResult);
    } else if (method == QLatin1String("click")) {
        click(params, sendResult);
    } else if (method == QLatin1String("type")) {
        type(params, sendResult);
    } else if (method == QLatin1String("handle_dialog")) {
        handleDialog(params, sendResult);
    } else if (method == QLatin1String("listen")) {
        writeDown(params, sendResult);
    } else if (method == QLatin1String("sound")) {
        sound(params, sendResult);
    } else if (method == QLatin1String("cut_range")) {
        cutRange(params, sendResult);
    } else if (method == QLatin1String("undo")) {
        undo(params, sendResult);
    } else {
        send(rpcError(-32601, QStringLiteral("Unknown method: %1").arg(method)));
    }
}

void AgentServer::snapshot(const QJsonObject &params, const Reply &reply)
{
    const QString target = params.value(QLatin1String("target")).toString();
    QStringList lines = state();
    if (!target.isEmpty()) {
        // Keep the line of the part and the lines that are indented deeper, which follow it
        const auto indent = [](const QString &line) { return line.indexOf(QLatin1Char('-')); };
        auto first = std::find_if(lines.cbegin(), lines.cend(), [&](const QString &line) { return line.contains(QStringLiteral("[ref=%1]").arg(target)); });
        if (first == lines.cend()) {
            reply(noSuchPart(target));
            return;
        }
        lines = QStringList(first, std::find_if(first + 1, lines.cend(), [&](const QString &line) { return indent(line) <= indent(*first); }));
    }
    reply({{QStringLiteral("status"), QStringLiteral("completed")}, {QStringLiteral("snapshot"), lines.join(QLatin1Char('\n'))}});
}

void AgentServer::takeScreenshot(const QJsonObject &params, const Reply &reply)
{
    if (!params.contains(QLatin1String("frame"))) {
        reply(withPicture(pictureOfWindow()));
        return;
    }
    const int frame = params.value(QLatin1String("frame")).toInt(-1);
    TimelineWidget *timeline = pCore->window()->getCurrentTimeline();
    const int last = timeline ? timeline->model()->duration() - 1 : -1;
    if (frame < 0 || frame > last) {
        reply(failed(QStringLiteral("The project has no frame %1. Its last one is %2.").arg(frame).arg(last)));
        return;
    }
    QtConcurrent::run([project = projectCopy(timeline), frame]() {
        Mlt::Producer producer(pCore->getProjectProfile(), "xml-string", project.constData());
        const QSize size = pCore->getCurrentFrameSize();
        return producer.is_valid() ? KThumb::getFrame(producer, frame, size.width(), size.height(), pCore->getCurrentFrameDisplaySize().width()) : QImage();
    }).then(this, [reply](const QImage &image) { reply(withPicture(image)); });
}

void AgentServer::watch(const QJsonObject &params, const Reply &reply)
{
    TimelineWidget *timeline = pCore->window()->getCurrentTimeline();
    const int duration = timeline ? timeline->model()->duration() : 0;
    const int from = params.value(QLatin1String("from")).toInt(-1);
    const int to = params.value(QLatin1String("to")).toInt(-1);
    if (from < 0 || to <= from || to > duration) {
        reply(noSuchRange(duration));
        return;
    }
    const auto model = timeline->model();
    QMap<int, QString> cuts; // What starts or ends at each of them
    for (const bool isStart : {true, false}) {
        for (int i = 0; i < model->getTracksCount(); i++) {
            const auto clips = model->getItemsInRange(model->getTrackIndexFromPosition(i), from, to, false);
            for (int clip : clips) {
                const int cut = isStart ? model->getClipPosition(clip) : model->getItemEnd(clip);
                if (cut > from && cut < to && !cuts.contains(cut)) {
                    cuts.insert(cut, QStringLiteral(" %1 \"%2\"").arg(isStart ? QStringLiteral("starts") : QStringLiteral("ends"), model->getClipName(clip)));
                }
            }
        }
    }
    // Both ends of the range, both sides of each cut, and the rest where the widest gaps are
    const int most = 12;
    QMap<int, QString> frames{{from, QString()}, {to - 1, cuts.value(to - 1)}};
    QJsonArray messages;
    if (2 * cuts.size() + 2 > most) {
        messages << QStringLiteral("This range has %1 cuts. Watch a shorter one to see both sides of each.").arg(cuts.size());
    } else {
        for (auto cut = cuts.cbegin(); cut != cuts.cend(); ++cut) {
            frames.insert(cut.key(), cut.value());
            if (!frames.contains(cut.key() - 1)) {
                frames.insert(cut.key() - 1, QString());
            }
        }
    }
    while (frames.size() < most) {
        int before = from;
        int widest = 0;
        for (auto frame = frames.cbegin(); std::next(frame) != frames.cend(); ++frame) {
            const int gap = std::next(frame).key() - frame.key();
            if (gap > widest) {
                widest = gap;
                before = frame.key();
            }
        }
        if (widest < 2) {
            break; // Every frame of the range is shown
        }
        frames.insert(before + widest / 2, cuts.value(before + widest / 2));
    }
    QJsonArray lines;
    for (auto frame = frames.cbegin(); frame != frames.cend(); ++frame) {
        lines.append(QString(QString::number(frame.key()) + frame.value()));
    }
    QtConcurrent::run(pictureOfRange, projectCopy(timeline), from, to, frames.keys(), cuts.keys())
        .then(this, [reply, messages, lines, revision = m_revision](const QImage &image) {
            QJsonObject answer = withPicture(image);
            if (!messages.isEmpty()) {
                answer.insert(QStringLiteral("messages"), messages);
            }
            answer.insert(QStringLiteral("frames"), lines);
            answer.insert(QStringLiteral("revision"), revision);
            reply(answer);
        });
}

bool AgentServer::blockedByDialog(const QWidget *window, const Reply &reply)
{
    QWidget *open = QApplication::activeModalWidget();
    if (!open || open == window || open->isAncestorOf(window)) {
        return false;
    }
    QJsonObject blocked = failed(QStringLiteral("The dialog %1 is open. Answer it first, with handle_dialog.").arg(nameOfDialog(open)));
    blocked.insert(QStringLiteral("dialog"), QJsonArray::fromStringList(dialog()));
    reply(blocked);
    return true;
}

QAccessibleInterface *AgentServer::usablePart(const QJsonObject &params, const Reply &reply)
{
    const QString ref = params.value(QLatin1String("ref")).toString();
    QAccessibleInterface *part = m_snapshot.part(ref);
    const QWidget *widget = WindowSnapshot::widget(part);
    if (!widget) {
        reply(noSuchPart(ref));
    } else if (part->state().disabled) {
        reply(failed(QStringLiteral("%1 is disabled.").arg(WindowSnapshot::title(part))));
    } else if (!blockedByDialog(widget->window(), reply)) {
        return part;
    }
    return nullptr;
}

void AgentServer::click(const QJsonObject &params, const Reply &reply)
{
    const int item = m_snapshot.timelineItem(params.value(QLatin1String("ref")).toString());
    if (item != -1 && !blockedByDialog(pCore->window(), reply)) {
        act([item, timeline = QPointer<TimelineWidget>(pCore->window()->getCurrentTimeline())]() {
            if (timeline && timeline->model()->isTrack(item)) {
                timeline->controller()->setActiveTrack(item);
            } else if (timeline) {
                // With the mouse, a click beside the clip would move the playhead instead
                timeline->model()->requestAddToSelection(item, true);
            }
        }, reply);
    }
    if (item != -1) {
        return;
    }
    if (QAccessibleInterface *part = usablePart(params, reply)) {
        press(part, reply);
    }
}

void AgentServer::type(const QJsonObject &params, const Reply &reply)
{
    QAccessibleInterface *part = usablePart(params, reply);
    if (!part) {
        return;
    }
    const auto *list = qobject_cast<QComboBox *>(part->object());
    const QPointer<QObject> field = list ? list->lineEdit() : part->object();
    QAccessibleInterface *editor = field ? QAccessible::queryAccessibleInterface(field) : nullptr;
    if (!editor || !editor->editableTextInterface() || editor->state().readOnly) {
        reply(failed(QStringLiteral("%1 takes no text.").arg(WindowSnapshot::title(part))));
        return;
    }
    const QString text = params.value(QLatin1String("text")).toString();
    const bool submit = params.value(QLatin1String("submit")).toBool();
    act([field, text, submit]() {
        if (auto *widget = qobject_cast<QWidget *>(field)) {
            widget->setFocus(Qt::MouseFocusReason);
        } else if (auto *item = qobject_cast<QQuickItem *>(field)) {
            item->forceActiveFocus(Qt::MouseFocusReason);
        }
        const auto press = [&field](Qt::Key key, const QString &keyText) {
            for (const auto type : {QEvent::KeyPress, QEvent::KeyRelease}) {
                if (field) { // Enter can close the dialog that holds the field
                    QKeyEvent event(type, key, Qt::NoModifier, keyText);
                    QCoreApplication::sendEvent(field, &event);
                }
            }
        };
        QMetaObject::invokeMethod(field, "selectAll");
        if (text.isEmpty()) {
            press(Qt::Key_Delete, QString());
        } else {
            // The text arrives in one piece, as from an input method, so it can be in any language
            QInputMethodEvent typed;
            typed.setCommitString(text);
            QCoreApplication::sendEvent(field, &typed);
        }
        if (submit) {
            press(Qt::Key_Return, QStringLiteral("\r"));
        }
    }, reply);
}

void AgentServer::handleDialog(const QJsonObject &params, const Reply &reply)
{
    const QString wanted = params.value(QLatin1String("button")).toString();
    QWidget *open = QApplication::activeModalWidget();
    if (!open) {
        reply(failed(QStringLiteral("No dialog is open.")));
        return;
    }
    QStringList names;
    const auto buttons = open->findChildren<QPushButton *>();
    for (QPushButton *button : buttons) {
        QAccessibleInterface *part = QAccessible::queryAccessibleInterface(button);
        const QString name = part->text(QAccessible::Name);
        if (button->isVisible() && (name == wanted || part == m_snapshot.part(wanted))) {
            click({{QStringLiteral("ref"), m_snapshot.ref(part)}}, reply);
            return;
        }
        if (button->isVisible()) {
            names << QStringLiteral("\"%1\"").arg(name);
        }
    }
    reply(failed(QStringLiteral("The dialog %1 has no button \"%2\". It has %3.").arg(nameOfDialog(open), wanted, names.join(QLatin1String(", ")))));
}

void AgentServer::writeDown(const QJsonObject &params, const Reply &reply)
{
    TimelineWidget *timeline = pCore->window()->getCurrentTimeline();
    const int duration = timeline ? timeline->model()->duration() : 0;
    const int from = params.value(QLatin1String("from")).toInt(-1);
    const int to = params.value(QLatin1String("to")).toInt(-1);
    if (from < 0 || to <= from || to > duration) {
        reply(noSuchRange(duration));
        return;
    }
    auto file = std::make_shared<QTemporaryFile>(QDir::temp().absoluteFilePath(QStringLiteral("kdenlive-XXXXXX.wav")));
    QStringList command = file->open() ? speechCommand(file->fileName()) : QStringList();
    if (command.isEmpty()) {
        reply(failed(QStringLiteral("Speech recognition is not set up in Kdenlive. A user can install Whisper or VOSK and choose a model in "
                                    "Settings > Configure Kdenlive > Plugins. Until then, watch draws the loudness and find_pauses lists the pauses.")));
        return;
    }
    QtConcurrent::run(soundOfRange, projectCopy(timeline), from, to, file->fileName())
        .then(this, [this, reply, file, command, from, revision = m_revision](const QList<qint16> &sound) {
            if (sound.isEmpty()) {
                reply(failed(QStringLiteral("Kdenlive could not render the sound.")));
                return;
            }
            auto *engine = new QProcess(this);
            connect(engine, &QProcess::finished, this, [reply, file, engine, sound, from, revision](int code) {
                engine->deleteLater();
                if (code != 0) {
                    const QString error = QString::fromUtf8(engine->readAllStandardError()).trimmed();
                    reply(failed(QStringLiteral("The speech recognition failed: %1").arg(error.section(QLatin1Char('\n'), -1))));
                    return;
                }
                reply({{QStringLiteral("status"), QStringLiteral("completed")},
                       {QStringLiteral("words"), wordLines(QString::fromUtf8(engine->readAllStandardOutput()), sound, from, pCore->getCurrentFps())},
                       {QStringLiteral("revision"), revision}});
            });
            engine->start(command.first(), command.mid(1));
            if (!engine->waitForStarted()) {
                reply(failed(QStringLiteral("The speech recognition does not start: %1").arg(engine->errorString())));
            }
        });
}

void AgentServer::sound(const QJsonObject &params, const Reply &reply)
{
    const QString ref = params.value(QLatin1String("ref")).toString();
    const int item = m_snapshot.timelineItem(ref);
    if (item == -1) {
        reply(failed(QStringLiteral("No clip or track of the timeline has the number %1. Take a new snapshot.").arg(ref)));
        return;
    }
    const auto model = pCore->window()->getCurrentTimeline()->model();
    const QString name = model->isTrack(item) ? model->getTrackFullName(item) : model->getClipName(item);
    QJsonArray clips;
    const auto items = model->isTrack(item) ? model->getItemsInRange(item, 0, -1, false) : std::unordered_set<int>{item};
    for (int id : items) {
        const QModelIndex clip = model->makeClipIndexFromID(id);
        const QString file = pCore->projectItemModel()->getClipByBinID(model->getClipBinId(id))->url();
        if (model->getClipState(id).first != PlaylistState::AudioOnly || file.isEmpty()) {
            continue;
        }
        if (model->getClipSpeed(id) != 1 || clip.data(TimelineModel::TimeRemapRole).toBool()) {
            reply(failed(QStringLiteral("The clip at %1 does not play at normal speed, so its pauses can't be found.").arg(model->getClipPosition(id))));
            return;
        }
        clips.append(QJsonObject{{QStringLiteral("file"), file},
                                 {QStringLiteral("stream"), clip.data(TimelineModel::AudioStreamRole).toInt()},
                                 {QStringLiteral("in"), model->getClipIn(id)},
                                 {QStringLiteral("start"), model->getClipPosition(id)},
                                 {QStringLiteral("length"), model->getClipPlaytime(id)}});
    }
    if (clips.isEmpty()) {
        reply(failed(QStringLiteral("\"%1\" has no sound. Name an audio track, or a clip on one.").arg(name)));
        return;
    }
    reply({{QStringLiteral("status"), QStringLiteral("completed")},
           {QStringLiteral("clips"), clips},
           {QStringLiteral("fps"), pCore->getCurrentFps()},
           {QStringLiteral("ffmpeg"), KdenliveSettings::ffmpegpath()},
           {QStringLiteral("revision"), m_revision}});
}

bool AgentServer::canEdit(const QJsonObject &params, const Reply &reply)
{
    const int revision = params.value(QLatin1String("revision")).toInt();
    if (blockedByDialog(pCore->window(), reply)) {
        return false;
    }
    if (revision != m_revision) {
        reply(failed(QStringLiteral("The project changed after revision %1. Take a new snapshot, since positions may have moved.").arg(revision)));
        return false;
    }
    return true;
}

void AgentServer::cutRange(const QJsonObject &params, const Reply &reply)
{
    TimelineWidget *timeline = pCore->window()->getCurrentTimeline();
    if (!timeline || !canEdit(params, reply)) {
        return;
    }
    const auto model = timeline->model();
    const int from = params.value(QLatin1String("from")).toInt(-1);
    const int to = params.value(QLatin1String("to")).toInt(-1);
    if (from < 0 || to <= from || to > model->duration()) {
        reply(noSuchRange(model->duration()));
        return;
    }
    QVector<int> tracks;
    const QJsonArray chosen = params.value(QLatin1String("tracks")).toArray();
    for (const QJsonValue &ref : chosen) {
        const int track = m_snapshot.timelineItem(ref.toString());
        if (!model->isTrack(track)) {
            reply(failed(QStringLiteral("No track has the number %1.").arg(ref.toString())));
            return;
        }
        tracks << track;
    }
    for (int i = 0; chosen.isEmpty() && i < model->getTracksCount(); i++) {
        tracks << model->getTrackIndexFromPosition(i);
    }
    for (int track : std::as_const(tracks)) {
        if (model->trackIsLocked(track)) { // Kdenlive would skip it without a word, and it would no longer fit the others
            reply(failed(QStringLiteral("Track %1 is locked. Unlock it, or leave it out of tracks.").arg(model->getTrackFullName(track))));
            return;
        }
    }
    const QStringList before = state();
    const bool isEnd = to == model->duration(); // Nothing follows that could close the gap
    if (timeline->controller()->extractZone(tracks, QPoint(from, to), isEnd)) {
        replyWhenStill(before, {}, 12, reply);
    } else {
        reply(failed(QStringLiteral("Kdenlive could not cut this range, and left the project as it was.")));
    }
}

void AgentServer::undo(const QJsonObject &params, const Reply &reply)
{
    QUndoGroup *history = pCore->window()->m_commandStack;
    if (!canEdit(params, reply)) {
        return;
    }
    if (!history->canUndo()) {
        reply(failed(QStringLiteral("There is nothing to undo.")));
        return;
    }
    m_messages << QStringLiteral("Undone: %1").arg(history->undoText());
    act([history]() { history->undo(); }, reply);
}

QStringList AgentServer::dialog()
{
    QStringList lines;
    if (QWidget *open = QApplication::activeModalWidget()) {
        lines = m_snapshot.lines(QAccessible::queryAccessibleInterface(open));
        const QString title = lines.value(0);
        lines.removeIf([&](const QString &line) {
            return line != title && !line.contains(QLatin1String("- button \"")) && !line.contains(QLatin1String("- statictext \""));
        });
    }
    for (QString &line : lines) {
        line = line.trimmed().mid(2);
    }
    return lines;
}

void AgentServer::press(QAccessibleInterface *part, const Reply &reply)
{
    const QWidget *widget = WindowSnapshot::widget(part);
    const QPoint position = WindowSnapshot::rect(part).center();
    const QString action = pressActionOf(part);
    if (mouseCanHit(part, position)) {
        act([target = QPointer<QWindow>(widget->window()->windowHandle()), position]() { clickAt(target, position); }, reply);
    } else if (!action.isEmpty()) {
        // Playwright scrolls a part into view before it clicks. Pressing it without the mouse does the same here
        act([id = QAccessible::uniqueId(part), action]() {
            if (QAccessibleInterface *target = QAccessible::accessibleInterface(id)) {
                target->actionInterface()->doAction(action);
            }
        }, reply);
    } else {
        reply(failed(QStringLiteral("%1 is scrolled out of view, or another part covers it.").arg(WindowSnapshot::title(part))));
    }
}

QStringList AgentServer::state()
{
    return QStringList(projectLine(m_revision)) + m_snapshot.lines();
}

void AgentServer::act(const std::function<void()> &action, const Reply &reply)
{
    const QStringList before = state();
    // An action that opens a dialog returns only after the dialog closes, so the reply can't wait for its end
    QTimer::singleShot(0, this, action);
    replyWhenStill(before, {}, 12, reply);
}

void AgentServer::replyWhenStill(const QStringList &before, const QStringList &last, int tries, const Reply &reply)
{
    QTimer::singleShot(250, this, [this, before, last, tries, reply]() {
        const QStringList now = state();
        if (now != last && tries > 0) {
            replyWhenStill(before, now, tries - 1, reply);
            return;
        }
        QStringList removed = missingIn(now, before, QStringLiteral("- "));
        QStringList added = missingIn(before, now, QStringLiteral("+ "));
        const QStringList moved = movedClips(removed, added);
        reply({{QStringLiteral("status"), QStringLiteral("completed")},
               {QStringLiteral("dialog"), QJsonArray::fromStringList(dialog())},
               {QStringLiteral("messages"), QJsonArray::fromStringList(m_messages)},
               {QStringLiteral("changed"), QJsonArray::fromStringList(removed + added + moved)},
               {QStringLiteral("revision"), m_revision}});
    });
}
