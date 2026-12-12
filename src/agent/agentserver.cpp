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

#include <QJsonDocument>
#include <QLocalSocket>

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
} // namespace

AgentServer::AgentServer(QObject *parent)
    : QObject(parent)
{
    m_server.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&m_server, &QLocalServer::newConnection, this, &AgentServer::connectAgent);
    connect(KdenliveSettings::self(), &KdenliveSettings::configChanged, this, &AgentServer::applySetting);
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
    connect(socket, &QLocalSocket::readyRead, this, [this, socket]() {
        while (socket->canReadLine()) {
            socket->write(QJsonDocument(answer(socket->readLine())).toJson(QJsonDocument::Compact) + '\n');
        }
    });
}

QJsonObject AgentServer::answer(const QByteArray &line)
{
    QJsonParseError parseError;
    const QJsonObject call = QJsonDocument::fromJson(line, &parseError).object();
    const QString method = call.value(QLatin1String("method")).toString();
    QJsonObject reply;
    if (parseError.error != QJsonParseError::NoError) {
        reply = rpcError(-32700, parseError.errorString());
    } else if (method == QLatin1String("snapshot")) {
        reply.insert(QStringLiteral("result"), snapshot(call.value(QLatin1String("params")).toObject()));
    } else {
        reply = rpcError(-32601, QStringLiteral("Unknown method: %1").arg(method));
    }
    reply.insert(QStringLiteral("jsonrpc"), QStringLiteral("2.0"));
    reply.insert(QStringLiteral("id"), call.contains(QLatin1String("id")) ? call.value(QLatin1String("id")) : QJsonValue());
    return reply;
}

QJsonObject AgentServer::snapshot(const QJsonObject &params)
{
    const QString target = params.value(QLatin1String("target")).toString();
    QString parts;
    if (target.isEmpty()) {
        parts = m_snapshot.text();
    } else if (QAccessibleInterface *part = m_snapshot.part(target)) {
        parts = m_snapshot.text(part);
    } else {
        return failed(QStringLiteral("No visible part has the number %1. Take a new snapshot.").arg(target));
    }
    return {{QStringLiteral("status"), QStringLiteral("completed")}, {QStringLiteral("snapshot"), QString(projectLine() + QLatin1Char('\n') + parts)}};
}
