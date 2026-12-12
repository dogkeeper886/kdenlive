/*
    SPDX-FileCopyrightText: 2026 dogkeeper886
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#pragma once

#include <QAccessible>
#include <QHash>
#include <QStringList>

/** @class WindowSnapshot
    @brief Lists the visible parts of Kdenlive's windows as text, each with a number an agent can use.
    A part keeps its number as long as it exists with the same role and name. See mcp/ACTIONS.md.
 */
class WindowSnapshot
{
public:
    /** @brief The parts of all visible windows, one per line, indented by depth. */
    QString text();
    /** @brief The part @p root and the parts inside it. */
    QString text(QAccessibleInterface *root);
    /** @brief The visible part with the number @p ref, such as "e34", or nullptr when no part has it any more. */
    QAccessibleInterface *part(const QString &ref) const;

private:
    struct Number
    {
        int value;
        QAccessible::Role role;
        QString name;
    };
    void addLines(QAccessibleInterface *part, int depth, QStringList &lines);
    int number(QAccessibleInterface *part);
    QHash<QAccessible::Id, Number> m_numbers;
    int m_last{0};
};
