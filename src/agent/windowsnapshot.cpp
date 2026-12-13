/*
    SPDX-FileCopyrightText: 2026 dogkeeper886
    SPDX-License-Identifier: GPL-3.0-only OR LicenseRef-KDE-Accepted-GPL
*/

#include "windowsnapshot.h"

#include <QAction>
#include <QApplication>
#include <QMenu>
#include <QMenuBar>
#include <QMetaEnum>
#include <QTextDocumentFragment>
#include <QWidget>

namespace {
QString plain(const QString &text)
{
    return (Qt::mightBeRichText(text) ? QTextDocumentFragment::fromHtml(text).toPlainText() : text).simplified();
}

QString nameOf(QAccessibleInterface *part)
{
    const QString name = plain(part->text(QAccessible::Name));
    return name == QLatin1String("...") ? QString() : name; // The text Qt Designer gives a new tool button
}

/** @brief Like QAccessible's state, but right for menus. Qt keeps one item per action and ties it to the first menu
    that held it, so an action that is in two menus looks hidden in the second. */
bool isVisible(QAccessibleInterface *part)
{
    const auto *action = qobject_cast<QAction *>(part->object());
    return action ? action->isVisible() && WindowSnapshot::widget(part) : !part->state().invisible;
}

/** @brief A name for a part that has none: its tooltip, or else its internal name. */
QString spareName(QAccessibleInterface *part)
{
    const QString tooltip = plain(part->text(QAccessible::Description));
    if (!tooltip.isEmpty()) {
        return tooltip;
    }
    const QString internal = part->object() ? part->object()->objectName() : QString();
    return internal.startsWith(QLatin1String("qt_")) ? QString() : internal;
}

/** @brief True when a user can do something with the part, other than give it the focus. */
bool canBeUsed(QAccessibleInterface *part)
{
    if (part->editableTextInterface() || part->valueInterface()) {
        return true;
    }
    QStringList actions = part->actionInterface() ? part->actionInterface()->actionNames() : QStringList();
    actions.removeAll(QAccessibleActionInterface::setFocusAction());
    return !actions.isEmpty();
}

QString roleOf(QAccessibleInterface *part)
{
    // Qt calls a widget without a role of its own "Client". Those with a name are Kdenlive's panels.
    return part->role() == QAccessible::Client ? QStringLiteral("panel") : QString::fromLatin1(QMetaEnum::fromType<QAccessible::Role>().valueToKey(part->role())).toLower();
}

QString valueOf(QAccessibleInterface *part)
{
    const QString value = plain(part->text(QAccessible::Value));
    return value.isEmpty() && part->valueInterface() ? part->valueInterface()->currentValue().toString() : value;
}
} // namespace

QStringList WindowSnapshot::lines()
{
    for (auto it = m_numbers.begin(); it != m_numbers.end();) {
        it = QAccessible::accessibleInterface(it.key()) ? std::next(it) : m_numbers.erase(it);
    }
    QStringList lines;
    m_listed.clear();
    const QWidgetList windows = QApplication::topLevelWidgets();
    for (QWidget *window : windows) {
        if (window->isVisible() && window->windowType() != Qt::ToolTip) {
            addLines(QAccessible::queryAccessibleInterface(window), 0, lines);
        }
    }
    return lines;
}

QStringList WindowSnapshot::lines(QAccessibleInterface *root)
{
    QStringList lines;
    m_listed.clear();
    addLines(root, 0, lines);
    return lines;
}

QWidget *WindowSnapshot::widget(QAccessibleInterface *part)
{
    if (const auto *action = part ? qobject_cast<QAction *>(part->object()) : nullptr) {
        const QObjectList holders = action->associatedObjects();
        for (QObject *holder : holders) {
            auto *menu = qobject_cast<QWidget *>(holder);
            if (menu && menu->isVisible() && (qobject_cast<QMenu *>(menu) || qobject_cast<QMenuBar *>(menu))) {
                return menu;
            }
        }
        return nullptr;
    }
    while (part && !(part->object() && part->object()->isWidgetType())) {
        part = part->parent();
    }
    return part ? static_cast<QWidget *>(part->object()) : nullptr;
}

QRect WindowSnapshot::rect(QAccessibleInterface *part)
{
    auto *action = qobject_cast<QAction *>(part->object());
    QWidget *holder = action ? widget(part) : nullptr;
    if (auto *menu = qobject_cast<QMenu *>(holder)) {
        return menu->actionGeometry(action).translated(menu->mapToGlobal(QPoint()));
    }
    if (auto *bar = qobject_cast<QMenuBar *>(holder)) {
        return bar->actionGeometry(action).translated(bar->mapToGlobal(QPoint()));
    }
    return part->rect();
}

QString WindowSnapshot::title(QAccessibleInterface *part)
{
    QString name = nameOf(part);
    if (name.isEmpty()) {
        name = spareName(part);
    }
    return name.isEmpty() ? roleOf(part) : QStringLiteral("%1 \"%2\"").arg(roleOf(part), name.replace(QLatin1Char('"'), QLatin1String("\\\"")));
}

void WindowSnapshot::addLines(QAccessibleInterface *part, int depth, QStringList &lines)
{
    if (!part || !part->isValid() || !isVisible(part) || m_listed.contains(QAccessible::uniqueId(part))) {
        return;
    }
    m_listed.insert(QAccessible::uniqueId(part));
    if (!nameOf(part).isEmpty() || canBeUsed(part)) {
        QString line = QString(depth * 2, QLatin1Char(' ')) + QStringLiteral("- ") + title(part);
        const QAccessible::State state = part->state();
        if (state.disabled) {
            line += QStringLiteral(" [disabled]");
        }
        if (state.checked) {
            line += QStringLiteral(" [checked]");
        }
        if (state.selected) {
            line += QStringLiteral(" [selected]");
        }
        line += QStringLiteral(" [ref=%1]").arg(ref(part));
        const QString value = valueOf(part);
        if (!value.isEmpty() && value != nameOf(part)) {
            line += QStringLiteral(": ") + value;
        }
        lines << line;
        depth++;
    }
    for (int i = 0; i < part->childCount(); i++) {
        addLines(part->child(i), depth, lines);
    }
}

QString WindowSnapshot::ref(QAccessibleInterface *part)
{
    const QAccessible::Id id = QAccessible::uniqueId(part);
    const QString name = nameOf(part);
    auto it = m_numbers.constFind(id);
    if (it == m_numbers.constEnd() || it->role != part->role() || it->name != name) {
        it = m_numbers.insert(id, {++m_last, part->role(), name});
    }
    return QStringLiteral("e%1").arg(it->value);
}

QAccessibleInterface *WindowSnapshot::part(const QString &ref) const
{
    for (auto it = m_numbers.constBegin(); it != m_numbers.constEnd(); ++it) {
        if (ref == QStringLiteral("e%1").arg(it->value)) {
            QAccessibleInterface *part = QAccessible::accessibleInterface(it.key());
            const bool same = part && part->isValid() && isVisible(part) && part->role() == it->role && nameOf(part) == it->name;
            return same ? part : nullptr;
        }
    }
    return nullptr;
}
