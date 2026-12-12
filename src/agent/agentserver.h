/*
    SPDX-FileCopyrightText: 2026 dogkeeper886
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#pragma once

#include "windowsnapshot.h"

#include <QJsonObject>
#include <QLocalServer>

/** @class AgentServer
    @brief Answers an AI agent's calls, which kdenlive_mcp passes on as JSON-RPC 2.0, one message per line.
    Only the same user can connect, and only while the setting "agentControl" is on. See mcp/ACTIONS.md.
 */
class AgentServer : public QObject
{
    Q_OBJECT
public:
    explicit AgentServer(QObject *parent = nullptr);
    /** @brief Starts answering at @p path, unless another running Kdenlive already does. */
    bool listen(const QString &path);

private:
    void applySetting();
    void connectAgent();
    QJsonObject answer(const QByteArray &line);
    QJsonObject snapshot(const QJsonObject &params);
    QLocalServer m_server;
    WindowSnapshot m_snapshot;
};
