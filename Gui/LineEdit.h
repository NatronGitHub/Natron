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

#ifndef NATRON_GUI_LINEEDIT_H
#define NATRON_GUI_LINEEDIT_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QLineEdit>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Gui/GuiFwd.h"

NATRON_NAMESPACE_ENTER

class LineEdit
    : public QLineEdit
{
    GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
    GCC_DIAG_SUGGEST_OVERRIDE_ON
    // properties
    Q_PROPERTY(int animation READ getAnimation WRITE setAnimation)
    Q_PROPERTY(bool dirty READ getDirty WRITE setDirty)
    Q_PROPERTY(bool altered READ getAltered WRITE setAltered)
    Q_PROPERTY(bool linked READ getLinked WRITE setLinked)

public:
    explicit LineEdit(QWidget* parent = 0);
    virtual ~LineEdit() OVERRIDE;

    int getAnimation() const
    {
        return animation;
    }

    void setAnimation(int v);

    bool getDirty() const
    {
        return dirty;
    }

    void setDirty(bool b);

    void setAltered(bool b);
    bool getAltered() const
    {
        return altered;
    }

    // linked (to another parameter, read-only): readable, in italic (a disabled parameter keeps the disabled look)
    void setLinked(bool b);
    bool getLinked() const
    {
        return linked;
    }

    void setReadOnly_NoFocusRect(bool readOnly);

    void setReadOnly(bool ro);

    /**
     * @brief Whether the field keeps the keyboard focus when the mouse goes over another panel or a viewer
     * (Gui::isFocusStealingPossible()): from the click that gave it the focus until its text is committed with
     * Return, and again as soon as text is typed. When Return commits it with the mouse already over another panel
     * or a viewer, that one takes the focus at once.
     **/
    bool keepsHoverFocus() const
    {
        return !committedSinceFocusIn || uncommittedEdit;
    }

    // A focus out or in of a window deactivation and its activation, or of a popup (a right-click menu): the focus
    // leaves the field for a while and comes back to it, not a new focus (also KnobWidgetDnD::focusIn())
    static bool isFocusReturning(const QFocusEvent* e);

Q_SIGNALS:

    void textDropped();

    void textPasted();

protected:

    virtual bool event(QEvent* e) OVERRIDE;
    virtual void focusInEvent(QFocusEvent* e) OVERRIDE;
    virtual void focusOutEvent(QFocusEvent* e) OVERRIDE;
    virtual void paintEvent(QPaintEvent* e) OVERRIDE;
    virtual void keyPressEvent(QKeyEvent* e) OVERRIDE;
    virtual void dropEvent(QDropEvent* e) OVERRIDE;
    virtual void dragEnterEvent(QDragEnterEvent* e) OVERRIDE;
    virtual void dragMoveEvent(QDragMoveEvent* e) OVERRIDE;
    virtual void dragLeaveEvent(QDragLeaveEvent* e) OVERRIDE;

private:

    // A field of the main window or of a floating window (the panels', the viewers' and the editors' fields), as
    // opposed to a dialog's field
    bool isInPanelWindow() const;

    // After a commit, a field of the main window or of a floating window forgets the text undo history of the
    // committed text: Undo and Redo then go to Edit > Undo and Redo (event()), never to the text of an edit that is
    // already committed
    void clearTextUndoHistory();

    // after Return, the mouse over another panel or a viewer gives it the focus (keepsHoverFocus())
    void giveFocusToPanelUnderMouse();

    int animation;
    bool dirty;
    bool altered;
    bool linked;
    // text typed since the last Return or real focus out (editingFinished()), kept by a focus out that returns
    // (isFocusReturning())
    bool uncommittedEdit;
    bool committedSinceFocusIn; // Return (editingFinished()) since the field got the focus
};

NATRON_NAMESPACE_EXIT

#endif // ifndef NATRON_GUI_LINEEDIT_H
