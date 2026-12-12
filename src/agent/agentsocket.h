/*
    SPDX-FileCopyrightText: 2026 dogkeeper886
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#pragma once

#include <QStandardPaths>

/** @brief The local socket where Kdenlive answers kdenlive_mcp. Both programs include this file. */
inline QString agentSocketPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation) + QStringLiteral("/kdenlive-agent.sock");
}
