/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
 *
 * Natron is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Natron is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

#ifndef NATRON_GUI_MENUWITHTOOLTIPS_H
#define NATRON_GUI_MENUWITHTOOLTIPS_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QMenu>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Gui/GuiFwd.h"


NATRON_NAMESPACE_ENTER

class Menu
    : public QMenu
{
public:

    explicit Menu(const QString &title,
                  QWidget *parent = 0);
    explicit Menu(QWidget* parent);

    virtual ~Menu() {}

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)

protected:
    // Qt 5's QMenu acts on every mouse move with the button that opened the menu held, even by one pixel, and then
    // triggers the item under the pointer on the release, so that a short right-click often triggers the first item
    // (QTBUG-57849). These apply Qt 6's rule (qtbase 4292ad0292e7, Qt 6.0) to the menus opened while a mouse button
    // is down: the moves are ignored until the pointer has moved past QApplication::startDragDistance() or more than
    // 6 moves have come, and Qt then ignores the release. Unlike Qt 6, submenus keep Qt 5's behaviour, so that a
    // release just inside a submenu that opened during the drag triggers its item. Qt 5 also ignores the first move
    // that it gets after the pointer entered the menu, so a drag past the distance counts from its second move.
    virtual void showEvent(QShowEvent* e) OVERRIDE;
    virtual void mousePressEvent(QMouseEvent* e) OVERRIDE;
    virtual void mouseMoveEvent(QMouseEvent* e) OVERRIDE;

private:
    bool _ignoreMoves = false; // the moves since the menu was shown don't count yet
    int _motions = 0; // the moves since the menu was shown
    QPoint _openingCursorPos; // where the pointer was when the menu was shown
#endif
};

class MenuWithToolTips
    : public Menu

{
public:
    MenuWithToolTips(QWidget* parent);

    bool event(QEvent* e);
};

NATRON_NAMESPACE_EXIT

#endif // NATRON_GUI_MENUWITHTOOLTIPS_H
