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

#include <iostream>
#include <string>

namespace {
const QString modernVersion = QStringLiteral("2026-07-28");
const QStringList olderVersions = {QStringLiteral("2025-11-25"), QStringLiteral("2025-06-18"), QStringLiteral("2025-03-26"), QStringLiteral("2024-11-05")};
const int answerTimeout = 30000;

const QString instructions =
    QStringLiteral("Controls the Kdenlive video editor that is open on this computer. Call snapshot first: it lists the visible parts of the window, "
                   "each with a number such as e34.");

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

QJsonArray tools()
{
    const QJsonObject target{{QStringLiteral("type"), QStringLiteral("string")},
                             {QStringLiteral("description"), QStringLiteral("Number of one part, such as e34, to list only that part and what it holds")}};
    return {QJsonObject{
        {QStringLiteral("name"), QStringLiteral("snapshot")},
        {QStringLiteral("description"),
         QStringLiteral("List the open project and the visible parts of the Kdenlive window as text. Each part has a number, its name and its state.")},
        {QStringLiteral("inputSchema"),
         QJsonObject{{QStringLiteral("type"), QStringLiteral("object")}, {QStringLiteral("properties"), QJsonObject{{QStringLiteral("target"), target}}}}},
        {QStringLiteral("annotations"), QJsonObject{{QStringLiteral("readOnlyHint"), true}}},
    }};
}

/** @brief Passes one call to Kdenlive and turns its answer into an MCP tool result. */
QJsonObject callKdenlive(const QString &method, const QJsonObject &params)
{
    QLocalSocket socket;
    socket.connectToServer(agentSocketPath());
    if (!socket.waitForConnected(2000)) {
        return toolResult(QStringLiteral("Kdenlive is not running, or it does not let agents in. Start Kdenlive and turn on \"Let AI agents on this "
                                         "computer control Kdenlive\" in Settings > Configure Kdenlive > Misc."),
                          true);
    }
    const QJsonObject call{{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                           {QStringLiteral("id"), 1},
                           {QStringLiteral("method"), method},
                           {QStringLiteral("params"), params}};
    socket.write(QJsonDocument(call).toJson(QJsonDocument::Compact) + '\n');
    while (!socket.canReadLine()) {
        if (!socket.waitForReadyRead(answerTimeout)) {
            return toolResult(QStringLiteral("Kdenlive did not answer. It may be busy, or it may have closed."), true);
        }
    }
    const QJsonObject reply = QJsonDocument::fromJson(socket.readLine()).object();
    const QJsonObject answer = reply.value(QLatin1String("result")).toObject();
    if (answer.value(QLatin1String("status")) == QLatin1String("completed")) {
        return toolResult(answer.value(QLatin1String("snapshot")).toString(), false);
    }
    const QString message = reply.contains(QLatin1String("error")) ? reply.value(QLatin1String("error")).toObject().value(QLatin1String("message")).toString()
                                                                   : answer.value(QLatin1String("error")).toString();
    return toolResult(message, true);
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
        return cacheable({{QStringLiteral("tools"), tools()}});
    }
    if (method == QLatin1String("tools/call")) {
        const QString tool = params.value(QLatin1String("name")).toString();
        if (tool != QLatin1String("snapshot")) {
            return error(-32602, QStringLiteral("Unknown tool: %1").arg(tool));
        }
        return callKdenlive(tool, params.value(QLatin1String("arguments")).toObject());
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
