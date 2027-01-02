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

#ifndef KNOBWIDGETDND_H
#define KNOBWIDGETDND_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <QCoreApplication>

#include "Gui/GuiFwd.h"

#define KNOB_DND_MIME_DATA_KEY "KnobLink"


NATRON_NAMESPACE_ENTER

struct KnobWidgetDnDPrivate;
class KnobWidgetDnD : public std::enable_shared_from_this<KnobWidgetDnD>
{
    Q_DECLARE_TR_FUNCTIONS(KnobWidgetDnD)

    struct MakeSharedEnabler;

    // used by std::make_shared
    KnobWidgetDnD(const KnobGuiPtr& knob,
                  int dimension,
                  QWidget* widget);

public:


    static KnobWidgetDnDPtr create(const KnobGuiPtr& knob,
                                   int dimension,
                                   QWidget* widget);

    ~KnobWidgetDnD();

    QWidget* getWidget() const;

    void keyPress(QKeyEvent* e);
    void keyRelease(QKeyEvent* e);
    bool mousePress(QMouseEvent* e);
    bool mouseMove(QMouseEvent* e);
    void mouseRelease(QMouseEvent* e);
    bool mouseWheel(QWheelEvent* e);
    bool dragEnter(QDragEnterEvent* e);
    bool dragMove(QDragMoveEvent* e);
    bool drop(QDropEvent* e);
    void mouseEnter(QEvent* e);
    void mouseLeave(QEvent* e);
    // the focus that a window deactivation or the knob's right-click menu takes from the widget, and gives back, keeps
    // the user input given before it (focusIn() and focusOut() take the widget's focus event)
    void focusOut(const QFocusEvent* e);
    void focusIn(const QFocusEvent* e);

private:
    void startDrag();

    std::unique_ptr<KnobWidgetDnDPrivate> _imp;
};

NATRON_NAMESPACE_EXIT

#endif // KNOBWIDGETDND_H
