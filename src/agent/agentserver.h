/*
    SPDX-FileCopyrightText: 2026 dogkeeper886
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#pragma once

#include "windowsnapshot.h"

#include <QJsonObject>
#include <QLocalServer>

#include <functional>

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
    using Reply = std::function<void(const QJsonObject &)>;
    void applySetting();
    void connectAgent();
    void answer(const QByteArray &line, const Reply &reply);
    void snapshot(const QJsonObject &params, const Reply &reply);
    void click(const QJsonObject &params, const Reply &reply);
    void type(const QJsonObject &params, const Reply &reply);
    void handleDialog(const QJsonObject &params, const Reply &reply);
    void takeScreenshot(const QJsonObject &params, const Reply &reply);
    /** @brief The part with the number "ref". Replies with the reason and returns nullptr when a user couldn't use it now. */
    QAccessibleInterface *usablePart(const QJsonObject &params, const Reply &reply);
    /** @brief True when a dialog keeps the user out of @p window. Then this replies with the reason. */
    bool blockedByDialog(const QWidget *window, const Reply &reply);
    void press(QAccessibleInterface *part, const Reply &reply);
    /** @brief The open dialog: its name, its text and its buttons, one per line. Empty when none is open. */
    QStringList dialog();
    /** @brief Runs @p action, waits until the window is still, and replies with what changed. */
    void act(const std::function<void()> &action, const Reply &reply);
    void replyWhenStill(const QStringList &before, const QStringList &last, int tries, const Reply &reply);
    QStringList state();
    QLocalServer m_server;
    WindowSnapshot m_snapshot;
    /** @brief What Kdenlive told the user since the last call started. */
    QStringList m_messages;
};
