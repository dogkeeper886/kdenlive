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
    /** @brief Shows a range of the finished video as one picture: some frames, and the loudness of the sound. */
    void watch(const QJsonObject &params, const Reply &reply);
    /** @brief Writes down the words spoken in a range of the finished video, with the speech recognition set up in Kdenlive. */
    void writeDown(const QJsonObject &params, const Reply &reply);
    /** @brief Tells kdenlive_mcp which parts of which recordings a track or a clip plays, so it can listen to them. */
    void sound(const QJsonObject &params, const Reply &reply);
    void cutRange(const QJsonObject &params, const Reply &reply);
    void undo(const QJsonObject &params, const Reply &reply);
    /** @brief True when the project is still as the agent last saw it, and no dialog is open. If not, this replies with the reason. */
    bool canEdit(const QJsonObject &params, const Reply &reply);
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
    /** @brief Grows with every edit, undo and redo. An agent that names an older one works with old positions. */
    int m_revision{1};
    /** @brief What Kdenlive told the user since the last call started. */
    QStringList m_messages;
};
