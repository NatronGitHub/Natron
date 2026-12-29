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

#ifndef NATRON_GUI_FEEDBACKSPINBOX_H
#define NATRON_GUI_FEEDBACKSPINBOX_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"
#include "Global/QtCompat.h"

#include "Gui/LineEdit.h"
#include "Gui/GuiFwd.h"


NATRON_NAMESPACE_ENTER

struct SpinBoxPrivate;

class SpinBox
    : public LineEdit
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON
    // properties
    Q_PROPERTY(int animation READ getAnimation WRITE setAnimation)
    Q_PROPERTY(bool dirty READ getDirty WRITE setDirty)

public:

    enum SpinBoxTypeEnum
    {
        eSpinBoxTypeInt = 0,
        eSpinBoxTypeDouble
    };

    explicit SpinBox(QWidget* parent = 0,
                     SpinBoxTypeEnum type = eSpinBoxTypeInt);

    virtual ~SpinBox() OVERRIDE;

    void setType(SpinBoxTypeEnum type);

    ///Set the digits after the decimal point.
    void decimals(int d);

    ///Min/Max of the spinbox
    void setMaximum(double t);
    void setMinimum(double b);

    double value()
    {
        return text().toDouble();
    }

    // The step of the mouse wheel and of the Up and Down keys when the increments don't depend on the position of
    // the cursor (Settings::useCursorPositionIncrements()). It is 1 by default.
    void setIncrement(double d);

    ///For the stylesheet: it controls the background color to represent the animated states of parameters
    void setAnimation(int i);
    int getAnimation() const
    {
        return animation;
    }

    ///Get a pointer to the right click menu, this can be used to add extra entries. @see KnobGuiTypes.cpp
    QMenu* getRightClickMenu();

    ///For the stylesheet: it controls whether the background should be paint in black or not.
    void setDirty(bool d);
    bool getDirty() const
    {
        return dirty;
    }

    void setUseLineColor(bool use, const QColor& color);

    /**
     * @brief Set an optional validator that will validate numbers instead of the regular double/int validator.
     * The spinbox takes ownership of the validator and will destroy it.
     **/
    void setValidator(SpinBoxValidator* validator);

    double getLastValidValueBeforeValidation() const;

    // True while valueChanged() is emitted for a typed value committed by Return or the focus out (false for the arrow
    // keys and the wheel)
    bool isCommittingTypedValue() const;

protected:

    void increment(int delta, int shift);

    virtual void wheelEvent(QWheelEvent* e) OVERRIDE;
    virtual void keyPressEvent(QKeyEvent* e) OVERRIDE;
    virtual void mouseMoveEvent(QMouseEvent* e) OVERRIDE;
    virtual void mousePressEvent(QMouseEvent* e) OVERRIDE;
    virtual void mouseReleaseEvent(QMouseEvent* e) OVERRIDE;
    virtual void focusInEvent(QFocusEvent* e) OVERRIDE;
    virtual void focusOutEvent(QFocusEvent* e) OVERRIDE;
    virtual void paintEvent(QPaintEvent* e) OVERRIDE FINAL;

    bool validateText();

    // Shows the value d as the field's unedited text: the focus out commits nothing while the text stays the same
    void setUneditedValue(double d);

    // Whether the text differs from the text that the focus out compares with (the last committed or shown value)
    bool isTextEdited() const;

    bool validateInternal();

    // Whether the text is '=' and an expression, or an expression without the '=' (letters, as in a parameter's
    // name), which the custom validator evaluates (see setValidator()); not a number, nor a formula of numbers
    bool isTextExpression() const;

    bool validateWithCustomValidator(const QString& txt);

Q_SIGNALS:

    void valueChanged(double d);

public Q_SLOTS:

    virtual void setValue(double d);

    void setValue(int d);

    /*Used internally when the user pressed enter*/
    void interpretReturn();

private:


    void setValue_internal(double d, bool reformat);

    void setText(const QString &str, int cursorPos);

    ///Used by the stylesheet , they are Q_PROPERTIES
    int animation; // 0 = no animation, 1 = interpolated, 2 = equals keyframe value
    bool dirty;

protected:

    bool ignoreWheelEvent;

private:

    std::unique_ptr<SpinBoxPrivate> _imp;
};

class KnobSpinBox
    : public SpinBox
{
public:

    KnobSpinBox(QWidget* parent,
                SpinBoxTypeEnum type,
                const KnobGuiPtr& knob,
                int dimension);

    virtual ~KnobSpinBox();

    // A refresh of the parameter (undo, redo, Python, a frame change): while the field has the focus and its text is
    // not edited, it shows the parameter's current expression, if it has one, else the value
    virtual void setValue(double d) OVERRIDE FINAL;
    using SpinBox::setValue;

    // Ends, as a real focus out, the edits kept by fields (focusOutEvent()) other than newFocus, the widget that gets
    // the focus: when the user works in another widget or window of Natron, the edit is committed, not left half-done
    // in a window that is no longer active. Nothing ends while a popup or a modal dialog is open, which give the
    // focus back. With no newFocus, every kept edit ends.
    static void endKeptEdits(const QWidget* newFocus);

    // Ends, as a real focus out, the edits kept by the fields of app's parameters only, before its project is saved
    // or closed: a field of another project's window keeps its edit, which a Save of this project has nothing to do
    // with (#3128).
    static void endKeptEditsOfProject(const AppInstance* app);

private:

    virtual void wheelEvent(QWheelEvent* e) OVERRIDE FINAL;
    virtual void enterEvent(QtCompat::QEnterEvent* e) OVERRIDE FINAL;
    virtual void leaveEvent(QEvent* e) OVERRIDE FINAL;
    virtual void keyPressEvent(QKeyEvent* e) OVERRIDE FINAL;
    virtual void keyReleaseEvent(QKeyEvent* e) OVERRIDE FINAL;
    virtual void mousePressEvent(QMouseEvent* e) OVERRIDE FINAL;
    virtual void mouseMoveEvent(QMouseEvent* e) OVERRIDE FINAL;
    virtual void mouseReleaseEvent(QMouseEvent* e) OVERRIDE FINAL;
    virtual void dragEnterEvent(QDragEnterEvent* e) OVERRIDE FINAL;
    virtual void dragMoveEvent(QDragMoveEvent* e) OVERRIDE FINAL;
    virtual void dropEvent(QDropEvent* e) OVERRIDE FINAL;
    virtual void focusInEvent(QFocusEvent* e) OVERRIDE FINAL;
    virtual void focusOutEvent(QFocusEvent* e) OVERRIDE FINAL;
    virtual void hideEvent(QHideEvent* e) OVERRIDE FINAL;

    // endKeptEdits() and endKeptEditsOfProject(): the kept edits end, except that of newFocus and, with an app, those
    // of the fields of another project's parameters
    static void endKeptEditsExcept(const QWidget* newFocus, const AppInstance* app);

    // Whether the field's parameter belongs to another project than app's
    bool isOfOtherProject(const AppInstance* app) const;

    // A FocusOut after which editing continues when the focus comes back: a switch to another application or a modal
    // dialog (not to another window of Natron), or the field's own right-click menu (not another popup, such as a menu
    // of the menu bar, whose action may need the edit committed)
    bool isEditContinuing(const QFocusEvent* e) const;

    // Return or the focus out after an edit of the shown expression: the edit sets the expression (an implied '=')
    void commitShownExpression();

    // The parameter's expression of this field's dimension, or an empty string
    QString currentExpression() const;

    // Shows expr for the user to edit it, the cursor at its end
    void showExpression(const QString& expr);

    // Shows the parameter's current value, unedited (see setUneditedValue())
    void showCurrentValue();

private:
    KnobGuiWPtr knob;
    int dimension;
    KnobWidgetDnDPtr _dnd;
    QString shownExpression; // the expression shown while the field has the focus, for the user to edit it
    bool expressionEdited; // text typed in the shown expression since the focus in or the last commit
    bool editFocused; // between the FocusIn and the FocusOut (hasFocus() is false with the GUI tests' synthetic focus)
    bool editAway; // between a FocusOut that keeps the edit (isEditContinuing()) and the next FocusIn
    bool editKept; // a FocusOut kept the edit since the FocusIn: the real focus out emits editingFinished()
};

NATRON_NAMESPACE_EXIT

#endif /* defined(NATRON_GUI_FEEDBACKSPINBOX_H_) */
