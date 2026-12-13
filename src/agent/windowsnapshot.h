/*
    SPDX-FileCopyrightText: 2026 dogkeeper886
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#pragma once

#include <QAccessible>
#include <QHash>
#include <QSet>
#include <QStringList>

/** @class WindowSnapshot
    @brief Lists the visible parts of Kdenlive's windows as text, each with a number an agent can use.
    A part keeps its number as long as it exists with the same role and name. See mcp/ACTIONS.md.
 */
class WindowSnapshot
{
public:
    /** @brief The parts of all visible windows and the items of the timeline, one per line, indented by depth. */
    QStringList lines();
    /** @brief The part @p root and the parts inside it. */
    QStringList lines(QAccessibleInterface *root);
    /** @brief The visible part with the number @p ref, such as "e34", or nullptr when no part has it any more. */
    QAccessibleInterface *part(const QString &ref) const;
    /** @brief The id of the clip or track with the number @p ref, or -1 when none has it any more. */
    int timelineItem(const QString &ref) const;
    /** @brief The number of a part, such as "e34". */
    QString ref(QAccessibleInterface *part);
    /** @brief The role and the name of a part, such as: button "Save" */
    static QString title(QAccessibleInterface *part);
    /** @brief The widget that shows the part. Items of a menu, a list or a QML scene are no widgets themselves. */
    static QWidget *widget(QAccessibleInterface *part);
    /** @brief Where the part is on the screen. */
    static QRect rect(QAccessibleInterface *part);

private:
    struct Number
    {
        int value;
        QAccessible::Role role;
        QString name;
    };
    void addLines(QAccessibleInterface *part, int depth, QStringList &lines);
    /** @brief The tracks with their clips and gaps. They come from the timeline model, because on the screen they are a drawing. */
    void addTimeline(QStringList &lines);
    /** @brief The parts in the list so far. An open menu is a window and also a part of its menu item. */
    QSet<QAccessible::Id> m_listed;
    QHash<QAccessible::Id, Number> m_numbers;
    QHash<int, int> m_itemNumbers;
    int m_last{0};
};
