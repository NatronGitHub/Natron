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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "LineEdit.h"

#include <stdexcept>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QLineEdit>
GCC_DIAG_UNUSED_PRIVATE_FIELD_OFF
// /opt/local/include/QtGui/qmime.h:119:10: warning: private field 'type' is not used [-Wunused-private-field]
#include <QDragEnterEvent>
GCC_DIAG_UNUSED_PRIVATE_FIELD_ON
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QKeyEvent>
#include <QFocusEvent>
#include <QKeySequence>
#include <QUrl>
#include <QMimeData>
#include <QStyle>
#include <QApplication>
#include <QTimer>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Global/QtCompat.h"

#include "Gui/FloatingWidget.h"
#include "Gui/Gui.h"
#include "Gui/GuiApplicationManager.h"
#include "Gui/GuiDefines.h"
#include "Gui/GuiTest.h"
#include "Gui/PanelWidget.h"

NATRON_NAMESPACE_ENTER

LineEdit::LineEdit(QWidget* parent)
    : QLineEdit(parent)
    , animation(0)
    , dirty(false)
    , altered(false)
    , linked(false)
    , uncommittedEdit(false)
    , committedSinceFocusIn(false)
{
    setAttribute(Qt::WA_MacShowFocusRect, 0);
    setFixedHeight( TO_DPIY(NATRON_MEDIUM_BUTTON_SIZE) );
    QObject::connect( this, &QLineEdit::textEdited, this, [this]() { uncommittedEdit = true; } );
    QObject::connect( this, &QLineEdit::editingFinished, this, [this]() {
        uncommittedEdit = false;
        committedSinceFocusIn = true;
        if (GuiTest::focusWidget() == this) {
            // Return (not the focus out): queued, once the commit is done
            QTimer::singleShot( 0, this, [this]() { giveFocusToPanelUnderMouse(); } );
        }
    } );
    QObject::connect( this, &QLineEdit::editingFinished, this, &LineEdit::clearTextUndoHistory );
}

void
LineEdit::giveFocusToPanelUnderMouse()
{
    if ( (GuiTest::focusWidget() != this) || keepsHoverFocus() ) {
        // the focus went, or text was typed again
        return;
    }
    // the panel or viewer under the mouse takes the focus, as on the Enter that the mouse made while the field kept
    // the focus (PanelWidget::enterEventBase()), unless it is the field's own panel, or a window that a modal dialog
    // blocks (it gets no Enter either)
    QWidget* under = QApplication::widgetAt( GuiTest::cursorPos() );
    QWidget* modal = QApplication::activeModalWidget();
    if ( under && modal && (modal != under->window()) && !modal->isAncestorOf(under) ) {
        return;
    }
    for (QWidget* w = under; w; w = w->parentWidget()) {
        PanelWidget* panel = dynamic_cast<PanelWidget*>(w);
        if (panel) {
            if ( !w->isAncestorOf(this) && panel->enterEventBase() ) {
                GuiTest::focusGivenByMouse( panel->getWidget() );
            }

            return;
        }
    }
}

LineEdit::~LineEdit()
{
}

bool
LineEdit::isFocusReturning(const QFocusEvent* e)
{
    return (e->reason() == Qt::ActiveWindowFocusReason) || (e->reason() == Qt::PopupFocusReason);
}

void
LineEdit::focusInEvent(QFocusEvent* e)
{
    if ( !isFocusReturning(e) ) {
        committedSinceFocusIn = false;
    }
    QLineEdit::focusInEvent(e);
}

void
LineEdit::focusOutEvent(QFocusEvent* e)
{
    const bool committed = committedSinceFocusIn;
    const bool edited = uncommittedEdit;

    QLineEdit::focusOutEvent(e); // editingFinished(), also when the field gets the focus back later
    // the field keeps its state until the focus returns, else the next focus in starts afresh, whatever its reason:
    // text typed before a dialog opened is still being typed when the dialog closes, also after an earlier Return in
    // the same focus, so the field keeps the focus that its window gives back (keepsHoverFocus(),
    // Gui::isFieldFocusKeptInWindow()), also from the pointer over its panel
    if ( isFocusReturning(e) ) {
        committedSinceFocusIn = committed;
        uncommittedEdit = edited;
    } else {
        // (Qt 6's QLineEdit emits no editingFinished() when nothing was typed since a focus out that returned)
        committedSinceFocusIn = false;
        uncommittedEdit = false;
    }
}

void
LineEdit::paintEvent(QPaintEvent* e)
{
    /*QPalette p = this->palette();
       QColor c(200,200,200,255);

       p.setColor( QPalette::Highlight, c );
       p.setColor( QPalette::HighlightedText, c );
       this->setPalette( p );*/
    QLineEdit::paintEvent(e);
}

void
LineEdit::dropEvent(QDropEvent* e)
{
    if ( !e->mimeData()->hasUrls() ) {
        return;
    }

    QList<QUrl> urls = e->mimeData()->urls();
    QString path;
    if (urls.size() > 0) {
        path = urls.at(0).toLocalFile();
    }
    if ( !path.isEmpty() ) {
        setText(path);
        selectAll();
        setFocus( Qt::MouseFocusReason );
        e->acceptProposedAction();
        update();
        Q_EMIT textDropped();
    }
}

void
LineEdit::dragEnterEvent(QDragEnterEvent* e)
{
    e->acceptProposedAction();
}

void
LineEdit::dragMoveEvent(QDragMoveEvent* e)
{
    e->acceptProposedAction();
}

void
LineEdit::dragLeaveEvent(QDragLeaveEvent* e)
{
    e->accept();
}

void
LineEdit::setAnimation(int v)
{
    if (v != animation) {
        animation = v;
        style()->unpolish(this);
        style()->polish(this);
        update();
    }
}

void
LineEdit::setDirty(bool b)
{
    if (dirty != b) {
        dirty = b;
        style()->unpolish(this);
        style()->polish(this);
        update();
    }
}

void
LineEdit::setAltered(bool b)
{
    if (altered != b) {
        altered = b;
        style()->unpolish(this);
        style()->polish(this);
        update();
    }
}

void
LineEdit::setLinked(bool b)
{
    if (linked != b) {
        linked = b;
        style()->unpolish(this);
        style()->polish(this);
        update();
    }
}

void
LineEdit::setReadOnly_NoFocusRect(bool readOnly)
{
    QLineEdit::setReadOnly(readOnly);

    //setReadonly set the flag but we don't want it
    setAttribute(Qt::WA_MacShowFocusRect, 0);
}

void
LineEdit::setReadOnly(bool ro)
{
    // Should never be called since on Mac is set the WA_ShowFocusRect attribute to 1 which
    // makes the application UI redraw all its widgets for any change.
    assert(false);
    QLineEdit::setReadOnly(ro);
}

bool
LineEdit::event(QEvent* e)
{
    if (e->type() == QEvent::ShortcutOverride) {
        // Undo and Redo go to the field while text typed in it is not committed yet (by Return or the focus out):
        // they undo and redo that text. Otherwise they go to Edit > Undo and Redo (for a panel's field, the panel's
        // history), where QLineEdit would take them and undo the text of a committed edit, or nothing. In every field
        // of the main window and of the floating windows (the panels', the viewers' and the editors' fields): a
        // dialog's fields keep their own text undo. A multi-line text field is a QTextEdit, with its own text undo.
        QKeyEvent* ke = static_cast<QKeyEvent*>(e);
        const bool typing = uncommittedEdit && !isReadOnly();
        if ( isInPanelWindow() &&
             ( ( ke->matches(QKeySequence::Undo) && ( !typing || !isUndoAvailable() ) ) ||
               ( ke->matches(QKeySequence::Redo) && ( !typing || !isRedoAvailable() ) ) ) ) {
            e->ignore();

            return true;
        }
    }

    return QLineEdit::event(e);
}

bool
LineEdit::isInPanelWindow() const
{
    QWidget* w = window();

    return qobject_cast<Gui*>(w) || qobject_cast<FloatingWidget*>(w);
}

void
LineEdit::clearTextUndoHistory()
{
    if ( ( !isUndoAvailable() && !isRedoAvailable() ) || !isInPanelWindow() ) {
        return;
    }
    // QLineEdit::setText() clears the history; the text, the cursor, the selection and the modified flag (which the
    // slots of editingFinished() connected after this one may read) stay
    const bool modified = isModified();
    const int cursor = cursorPosition();
    const int selStart = selectionStart();
    const int selLength = selectedText().length();
    QLineEdit::setText( text() );
    setModified(modified);
    if (selStart < 0) {
        setCursorPosition(cursor);
    } else if (cursor == selStart) {
        setSelection(selStart + selLength, -selLength);
    } else {
        setSelection(selStart, selLength);
    }
}

void
LineEdit::keyPressEvent(QKeyEvent* e)
{
    QLineEdit::keyPressEvent(e);

    if ( e->matches(QKeySequence::Paste) ) {
        Q_EMIT textPasted();
    }
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_LineEdit.cpp"
