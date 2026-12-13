/*
    SPDX-FileCopyrightText: 2026 dogkeeper886
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "agentserver.h"
#include "agentsocket.h"
#include "core.h"
#include "doc/kdenlivedoc.h"
#include "kdenlive_debug.h"
#include "kdenlivesettings.h"
#include "mainwindow.h"

#include <QApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalSocket>
#include <QPointer>
#include <QQuickItem>
#include <QTimer>
#include <QWindow>

// Qt's test library sends its clicks with this function of QtGui, so they arrive like those of a real mouse
Q_GUI_EXPORT void qt_handleMouseEvent(QWindow *window, const QPointF &local, const QPointF &global, Qt::MouseButtons state, Qt::MouseButton button,
                                      QEvent::Type type, Qt::KeyboardModifiers mods, int timestamp);

namespace {
QString projectLine()
{
    KdenliveDoc *doc = pCore->currentDoc();
    if (!doc) {
        return QStringLiteral("project: none open");
    }
    const QString name = doc->url().isEmpty() ? QStringLiteral("not saved yet") : doc->url().fileName();
    return QStringLiteral("project: %1, %2, %3 fps, playhead %4")
        .arg(name, doc->isModified() ? QStringLiteral("unsaved changes") : QStringLiteral("no unsaved changes"))
        .arg(pCore->getCurrentFps())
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

QJsonObject noSuchPart(const QString &ref)
{
    return failed(QStringLiteral("No visible part has the number %1. Take a new snapshot.").arg(ref));
}

/** @brief The widget that holds the part. Items of a list or a QML scene are no widgets themselves. */
QWidget *widgetOf(QAccessibleInterface *part)
{
    while (part && !(part->object() && part->object()->isWidgetType())) {
        part = part->parent();
    }
    return part ? static_cast<QWidget *>(part->object()) : nullptr;
}

/** @brief True when a mouse at @p position hits the part: nothing covers it, and it is not scrolled out of view. */
bool mouseCanHit(QAccessibleInterface *part, const QPoint &position)
{
    const QWidget *widget = widgetOf(part);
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
    } else if (method == QLatin1String("click")) {
        click(params, sendResult);
    } else {
        send(rpcError(-32601, QStringLiteral("Unknown method: %1").arg(method)));
    }
}

void AgentServer::snapshot(const QJsonObject &params, const Reply &reply)
{
    const QString target = params.value(QLatin1String("target")).toString();
    QStringList lines;
    if (target.isEmpty()) {
        lines = state();
    } else if (QAccessibleInterface *part = m_snapshot.part(target)) {
        lines = m_snapshot.lines(part);
    } else {
        reply(noSuchPart(target));
        return;
    }
    reply({{QStringLiteral("status"), QStringLiteral("completed")}, {QStringLiteral("snapshot"), lines.join(QLatin1Char('\n'))}});
}

void AgentServer::click(const QJsonObject &params, const Reply &reply)
{
    const QString ref = params.value(QLatin1String("ref")).toString();
    QAccessibleInterface *part = m_snapshot.part(ref);
    QWidget *widget = widgetOf(part);
    if (!widget) {
        reply(noSuchPart(ref));
        return;
    }
    if (part->state().disabled) {
        reply(failed(QStringLiteral("%1 is disabled.").arg(WindowSnapshot::title(part))));
        return;
    }
    const QPoint position = part->rect().center();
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
    return QStringList(projectLine()) + m_snapshot.lines();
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
        const QStringList changed = missingIn(now, before, QStringLiteral("- ")) + missingIn(before, now, QStringLiteral("+ "));
        reply({{QStringLiteral("status"), QStringLiteral("completed")},
               {QStringLiteral("messages"), QJsonArray::fromStringList(m_messages)},
               {QStringLiteral("changed"), QJsonArray::fromStringList(changed)}});
    });
}
