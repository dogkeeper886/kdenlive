/*
    SPDX-FileCopyrightText: 2026 dogkeeper886
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

// The MCP server an AI agent starts. It reads MCP messages from stdin, one per line, passes each tool
// call to the running Kdenlive, and writes the answer to stdout. It speaks the MCP version 2026-07-28
// and the older ones that start with "initialize". See mcp/ACTIONS.md.

#include "agent/agentsocket.h"
#include "config-kdenlive.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalSocket>
#include <QProcess>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <numeric>
#include <string>

namespace {
const QString modernVersion = QStringLiteral("2026-07-28");
const QStringList olderVersions = {QStringLiteral("2025-11-25"), QStringLiteral("2025-06-18"), QStringLiteral("2025-03-26"), QStringLiteral("2024-11-05")};
const int answerTimeout = 900000; // Without a graphics card, listen can need longer than the video lasts

const QString instructions =
    QStringLiteral("Controls the Kdenlive video editor that is open on this computer. Call snapshot first: it lists the visible parts of the window, "
                   "each with a number such as e34. Act on a part by its number, then read in the answer what changed.");

QJsonObject serverInfo()
{
    return {{QStringLiteral("name"), QStringLiteral("kdenlive")}, {QStringLiteral("version"), QStringLiteral(KDENLIVE_VERSION)}};
}

QJsonObject result(QJsonObject content)
{
    content.insert(QStringLiteral("resultType"), QStringLiteral("complete"));
    return {{QStringLiteral("result"), content}};
}

QJsonObject cacheable(QJsonObject content)
{
    content.insert(QStringLiteral("ttlMs"), 3600000);
    content.insert(QStringLiteral("cacheScope"), QStringLiteral("public"));
    return result(content);
}

QJsonObject error(int code, const QString &message, const QJsonObject &data = {})
{
    QJsonObject content{{QStringLiteral("code"), code}, {QStringLiteral("message"), message}};
    if (!data.isEmpty()) {
        content.insert(QStringLiteral("data"), data);
    }
    return {{QStringLiteral("error"), content}};
}

QJsonObject toolResult(const QString &text, bool isError)
{
    const QJsonObject block{{QStringLiteral("type"), QStringLiteral("text")}, {QStringLiteral("text"), text}};
    return result({{QStringLiteral("content"), QJsonArray{block}}, {QStringLiteral("isError"), isError}});
}

struct Input
{
    const char *name;
    const char *type;
    const char *description;
    bool required{true};
};

QJsonObject tool(const char *name, const char *description, const QList<Input> &inputs, bool readOnly = false)
{
    QJsonObject properties;
    QJsonArray required;
    for (const Input &input : inputs) {
        QJsonObject property{{QStringLiteral("type"), QLatin1String(input.type)}, {QStringLiteral("description"), QLatin1String(input.description)}};
        if (input.type == QLatin1String("array")) {
            property.insert(QStringLiteral("items"), QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}});
        }
        properties.insert(QLatin1String(input.name), property);
        if (input.required) {
            required.append(QLatin1String(input.name));
        }
    }
    return {{QStringLiteral("name"), QLatin1String(name)},
            {QStringLiteral("description"), QLatin1String(description)},
            {QStringLiteral("inputSchema"),
             QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}, {QStringLiteral("properties"), properties}, {QStringLiteral("required"), required}}},
            {QStringLiteral("annotations"), QJsonObject{{QStringLiteral("readOnlyHint"), readOnly}}}};
}

const bool optional = false;
const bool readOnly = true;

const QJsonArray tools{
    tool("snapshot",
         "List the open project, the visible parts of the Kdenlive window, and the tracks, clips and gaps of the timeline, as text. Each part has a number, "
         "its name and its state. Positions and lengths in the timeline are in frames.",
         {{"target", "string", "Number of one part, such as e34, to list only that part and what it holds", optional}}, readOnly),
    tool("take_screenshot",
         "Take a picture of the Kdenlive window, or of one frame of the video. To act, use snapshot: it lists the numbers of the parts.",
         {{"frame", "integer", "Frame of the timeline to show instead of the window. The playhead stays where it is", optional}}, readOnly),
    tool("watch",
         "Watch a range of the finished video as one picture: up to 12 frames with their numbers, and below them the loudness of the sound from -60 to 0 dB. "
         "A red line and a red number mark each place where a clip starts or ends. Watch the second before and after a cut to see whether the picture jumps, "
         "a scrap of a clip is left, or a word is cut off.",
         {{"from", "integer", "First frame of the range"}, {"to", "integer", "Frame after the last one"}}, readOnly),
    tool("click", "Click a part of the window with the mouse: press a button, open a menu or a tab, select an item. The answer says what changed.",
         {{"ref", "string", "Number of the part, such as e34, from the last snapshot or answer"}}),
    tool("type", "Replace the text of a field. A field such as a time may need Enter before Kdenlive uses the new text.",
         {{"ref", "string", "Number of the field, such as e34, from the last snapshot or answer"},
          {"text", "string", "The new text"},
          {"submit", "boolean", "Press Enter after it", optional}}),
    tool("handle_dialog", "Press a button of the open dialog. Until the dialog is closed, the window behind it takes no clicks.",
         {{"button", "string", "Text of the button, such as OK, or its number"}}),
    tool("listen",
         "Write down the words spoken in a range of the finished video. Each line is a sentence or a part of one, with its first frame, the frame after "
         "it, its loudness, and before each word the frame it starts at. Use it to find a sentence that is said twice, a wrong word, or a word that a cut "
         "broke. It can mishear a word or leave one out, and a frame can be half a second off. So find the sentence here, then the exact place to cut with "
         "find_pauses or watch.",
         {{"from", "integer", "First frame of the range"}, {"to", "integer", "Frame after the last one"}}, readOnly),
    tool("find_pauses",
         "Listen to a track or a clip and list the pauses in it: where nobody speaks for a while. Short noises such as a click don't end a pause. It changes "
         "nothing. To cut a pause and keep the speech natural, leave about 0.6 seconds of it after the last word and 0.35 seconds before the next one. When a "
         "pause runs from one clip into the next, don't leave a few frames of either: start or end the cut at the edge of the clip.",
         {{"ref", "string", "Number of an audio track, or of a clip on one, such as e60"},
          {"min_length", "integer", "Shortest pause to list, in frames. Without it, one second", optional},
          {"threshold", "number", "Sound below this loudness counts as silence, in dB. Without it, -38. The answer tells how loud the sound is", optional}},
         readOnly),
    tool("cut_range",
         "Remove a range from the timeline and close the gap, as one undo step. Everything after it moves to the left, so cut several ranges from the last "
         "to the first.",
         {{"from", "integer", "First frame to remove"},
          {"to", "integer", "First frame to keep again"},
          {"revision", "integer", "Revision of the project, from the last snapshot or answer"},
          {"tracks", "array",
           "Numbers of the tracks to cut, such as e43. Without it, all tracks are cut and stay in sync. Cutting only the picture or only the sound of a "
           "recording moves them apart from there on: the screen then shows things before or after the voice names them",
           optional}}),
    tool("undo", "Undo the last edit. The answer names it.", {{"revision", "integer", "Revision of the project, from the last snapshot or answer"}}),
};

/** @brief Writes Kdenlive's answer as text, one section after the other. See mcp/ACTIONS.md. */
QString text(const QJsonObject &answer)
{
    if (answer.contains(QLatin1String("snapshot"))) {
        return answer.value(QLatin1String("snapshot")).toString();
    }
    QString text = QStringLiteral("status: ") + answer.value(QLatin1String("status")).toString();
    if (answer.contains(QLatin1String("error"))) {
        text += QStringLiteral("\nerror: ") + answer.value(QLatin1String("error")).toString();
    }
    for (const QString &section : {QStringLiteral("dialog"), QStringLiteral("messages"), QStringLiteral("changed"), QStringLiteral("pauses"),
                                   QStringLiteral("frames"), QStringLiteral("words")}) {
        const QJsonArray lines = answer.value(section).toArray();
        if (!answer.contains(section) || (lines.isEmpty() && section == QLatin1String("dialog"))) {
            continue;
        }
        text += QStringLiteral("\n%1:%2").arg(section, lines.isEmpty() ? QStringLiteral(" nothing") : QString());
        for (const QJsonValue &line : lines) {
            text += QStringLiteral("\n  ") + line.toString();
        }
    }
    if (answer.contains(QLatin1String("revision"))) {
        text += QStringLiteral("\nrevision: %1").arg(answer.value(QLatin1String("revision")).toInt());
    }
    return text;
}

QJsonObject failed(const QString &error)
{
    return {{QStringLiteral("status"), QStringLiteral("failed")}, {QStringLiteral("error"), error}};
}

/** @brief Passes one call to Kdenlive and returns its answer. */
QJsonObject callKdenlive(const QString &method, const QJsonObject &params)
{
    QLocalSocket socket;
    socket.connectToServer(agentSocketPath());
    if (!socket.waitForConnected(2000)) {
        return failed(QStringLiteral("Kdenlive is not running, or it does not let agents in. Start Kdenlive and turn on \"Let AI agents on this "
                                     "computer control Kdenlive\" in Settings > Configure Kdenlive > Misc."));
    }
    const QJsonObject call{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                           {QStringLiteral("id"), 1},
                           {QStringLiteral("method"), method},
                           {QStringLiteral("params"), params}};
    socket.write(QJsonDocument(call).toJson(QJsonDocument::Compact) + '\n');
    while (!socket.canReadLine()) {
        if (!socket.waitForReadyRead(answerTimeout)) {
            return failed(QStringLiteral("Kdenlive did not answer. It may be busy, or it may have closed."));
        }
    }
    const QJsonObject reply = QJsonDocument::fromJson(socket.readLine()).object();
    if (reply.contains(QLatin1String("error"))) {
        return failed(reply.value(QLatin1String("error")).toObject().value(QLatin1String("message")).toString());
    }
    return reply.value(QLatin1String("result")).toObject();
}

/** @brief Adds the energy of the sound of one clip to the frames it plays in. Returns what went wrong, or nothing. */
QString listen(const QJsonObject &clip, const QString &ffmpeg, double fps, int firstFrame, QList<double> &energy)
{
    const int rate = 16000;
    const auto seconds = [&](const char *key) { return QString::number(clip.value(QLatin1String(key)).toInt() / fps, 'f', 6); };
    QProcess reader;
    reader.start(ffmpeg, {QStringLiteral("-nostdin"), QStringLiteral("-v"), QStringLiteral("error"), QStringLiteral("-ss"), seconds("in"), QStringLiteral("-t"),
                          seconds("length"), QStringLiteral("-i"), clip.value(QLatin1String("file")).toString(), QStringLiteral("-map"),
                          QStringLiteral("0:%1").arg(clip.value(QLatin1String("stream")).toInt()), QStringLiteral("-ac"), QStringLiteral("1"),
                          QStringLiteral("-ar"), QString::number(rate), QStringLiteral("-f"), QStringLiteral("s16le"), QStringLiteral("-")});
    if (!reader.waitForFinished(-1) || reader.exitCode() != 0) {
        return QStringLiteral("ffmpeg can't read the sound of %1. %2")
            .arg(clip.value(QLatin1String("file")).toString(), QString::fromUtf8(reader.readAllStandardError()).trimmed());
    }
    const QByteArray sound = reader.readAllStandardOutput();
    const auto *samples = reinterpret_cast<const qint16 *>(sound.constData());
    const qsizetype start = clip.value(QLatin1String("start")).toInt() - firstFrame;
    for (qsizetype i = 0; i < sound.size() / 2; i++) {
        const qsizetype frame = start + qsizetype(i * fps / rate);
        if (frame < energy.size()) {
            energy[frame] += std::pow(samples[i] / 32768., 2) * fps / rate;
        }
    }
    return {};
}

/** @brief The ranges where @p matches is true, as pairs of the first frame and the frame after the last. */
QList<std::pair<int, int>> ranges(const QList<bool> &matches)
{
    QList<std::pair<int, int>> found;
    for (int i = 0; i < matches.size(); i++) {
        if (matches[i] && (i == 0 || !matches[i - 1])) {
            found.append({i, i});
        }
        if (matches[i]) {
            found.last().second = i + 1;
        }
    }
    return found;
}

/** @brief Finds the pauses in the sound Kdenlive names. The numbers were tried on 18 minutes of recordings in a room with a loud fan. */
QJsonObject findPauses(const QJsonObject &params)
{
    const QJsonObject sound = callKdenlive(QStringLiteral("sound"), {{QStringLiteral("ref"), params.value(QLatin1String("ref"))}});
    if (sound.value(QLatin1String("status")) != QLatin1String("completed")) {
        return sound;
    }
    const QJsonArray clips = sound.value(QLatin1String("clips")).toArray();
    const double fps = sound.value(QLatin1String("fps")).toDouble();
    int first = INT_MAX;
    int end = 0;
    for (const QJsonValue &clip : clips) {
        const int start = clip.toObject().value(QLatin1String("start")).toInt();
        first = std::min(first, start);
        end = std::max(end, start + clip.toObject().value(QLatin1String("length")).toInt());
    }
    QList<double> energy(end - first, 0.);
    for (const QJsonValue &clip : clips) {
        const QString error = listen(clip.toObject(), sound.value(QLatin1String("ffmpeg")).toString(), fps, first, energy);
        if (!error.isEmpty()) {
            return failed(error);
        }
    }
    // The loudness of a frame is that of the 0.1 seconds around it
    const double threshold = params.value(QLatin1String("threshold")).toDouble(-38);
    const int around = std::max(0, qRound(0.05 * fps) - 1);
    const auto decibels = [](double mean) { return 10 * std::log10(mean + 1e-10); };
    const auto loudness = [&](int from, int to) {
        return decibels(std::accumulate(energy.begin() + from, energy.begin() + to, 0.) / (to - from));
    };
    QList<double> levels;
    QList<bool> loud;
    for (int i = 0; i < energy.size(); i++) {
        levels << loudness(std::max(0, i - around), std::min(int(energy.size()), i + around + 1));
        loud << (levels.last() > threshold);
    }
    const auto noises = ranges(loud);
    for (const auto &[from, to] : noises) {
        if (to - from < 0.15 * fps) { // Shorter than a word
            std::fill(loud.begin() + from, loud.begin() + to, false);
        }
    }
    QList<bool> quiet;
    std::transform(loud.cbegin(), loud.cend(), std::back_inserter(quiet), std::logical_not<>());
    QJsonArray pauses;
    const auto silences = ranges(quiet);
    for (const auto &[from, to] : silences) {
        if (to - from >= params.value(QLatin1String("min_length")).toInt(qRound(fps))) {
            pauses.append(QStringLiteral("from=%1 to=%2 length=%3 loudness=%4 dB").arg(first + from).arg(first + to).arg(to - from).arg(qRound(loudness(from, to))));
        }
    }
    std::sort(levels.begin(), levels.end());
    const QString message = QStringLiteral("Below %1 dB counts as silence. A tenth of the sound is below %2 dB, and a tenth above %3 dB.")
                                .arg(threshold)
                                .arg(qRound(levels[levels.size() / 10]))
                                .arg(qRound(levels[levels.size() * 9 / 10]));
    return {{QStringLiteral("status"), QStringLiteral("completed")},
            {QStringLiteral("messages"), QJsonArray{message}},
            {QStringLiteral("pauses"), pauses},
            {QStringLiteral("revision"), sound.value(QLatin1String("revision"))}};
}

/** @brief Runs a tool and turns its answer into an MCP tool result. */
QJsonObject callTool(const QString &name, const QJsonObject &params)
{
    const QJsonObject answer = name == QLatin1String("find_pauses") ? findPauses(params) : callKdenlive(name, params);
    if (answer.contains(QLatin1String("picture"))) {
        const QJsonObject picture{{QStringLiteral("type"), QStringLiteral("image")},
                                  {QStringLiteral("data"), answer.value(QLatin1String("picture"))},
                                  {QStringLiteral("mimeType"), QStringLiteral("image/png")}};
        QJsonArray content{picture};
        if (answer.contains(QLatin1String("frames"))) {
            content.prepend(QJsonObject{{QStringLiteral("type"), QStringLiteral("text")}, {QStringLiteral("text"), text(answer)}});
        }
        return result({{QStringLiteral("content"), content}, {QStringLiteral("isError"), false}});
    }
    return toolResult(text(answer), answer.value(QLatin1String("status")) != QLatin1String("completed"));
}

QJsonObject answer(const QString &method, const QJsonObject &params)
{
    const QJsonValue version = params.value(QLatin1String("_meta")).toObject().value(QLatin1String("io.modelcontextprotocol/protocolVersion"));
    if (!version.isUndefined() && version != modernVersion) {
        return error(-32022, QStringLiteral("Unsupported protocol version"),
                     {{QStringLiteral("supported"), QJsonArray{modernVersion}}, {QStringLiteral("requested"), version}});
    }
    const QJsonObject capabilities{{QStringLiteral("tools"), QJsonObject()}};
    if (method == QLatin1String("server/discover")) {
        return cacheable({{QStringLiteral("supportedVersions"), QJsonArray{modernVersion}},
                          {QStringLiteral("capabilities"), capabilities},
                          {QStringLiteral("instructions"), instructions},
                          {QStringLiteral("_meta"), QJsonObject{{QStringLiteral("io.modelcontextprotocol/serverInfo"), serverInfo()}}}});
    }
    if (method == QLatin1String("initialize")) {
        const QString asked = params.value(QLatin1String("protocolVersion")).toString();
        return result({{QStringLiteral("protocolVersion"), olderVersions.contains(asked) ? asked : olderVersions.first()},
                       {QStringLiteral("capabilities"), capabilities},
                       {QStringLiteral("serverInfo"), serverInfo()},
                       {QStringLiteral("instructions"), instructions}});
    }
    if (method == QLatin1String("ping")) {
        return result({});
    }
    if (method == QLatin1String("tools/list")) {
        return cacheable({{QStringLiteral("tools"), tools}});
    }
    if (method == QLatin1String("tools/call")) {
        const QString name = params.value(QLatin1String("name")).toString();
        for (const QJsonValue &known : tools) {
            if (known.toObject().value(QLatin1String("name")) == name) {
                return callTool(name, params.value(QLatin1String("arguments")).toObject());
            }
        }
        return error(-32602, QStringLiteral("Unknown tool: %1").arg(name));
    }
    return error(-32601, QStringLiteral("Method not found"));
}
} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    std::string line;
    while (std::getline(std::cin, line)) {
        QJsonParseError parseError;
        const QJsonObject message = QJsonDocument::fromJson(QByteArray::fromStdString(line), &parseError).object();
        QJsonObject reply;
        if (parseError.error != QJsonParseError::NoError) {
            reply = error(-32700, parseError.errorString());
        } else if (message.contains(QLatin1String("id"))) {
            reply = answer(message.value(QLatin1String("method")).toString(), message.value(QLatin1String("params")).toObject());
        } else {
            continue; // A notification gets no answer
        }
        reply.insert(QStringLiteral("jsonrpc"), QStringLiteral("2.0"));
        reply.insert(QStringLiteral("id"), message.contains(QLatin1String("id")) ? message.value(QLatin1String("id")) : QJsonValue());
        std::cout << QJsonDocument(reply).toJson(QJsonDocument::Compact).constData() << std::endl;
    }
    return 0;
}
