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

#include "SpinBox.h"

#include <cassert>
#include <cmath>
#include <algorithm> // min, max
#include <stdexcept>
#include <limits>
#include <vector>

GCC_DIAG_UNUSED_PRIVATE_FIELD_OFF
// /opt/local/include/QtGui/qmime.h:119:10: warning: private field 'type' is not used [-Wunused-private-field]
#include <QWheelEvent>
GCC_DIAG_UNUSED_PRIVATE_FIELD_ON
#include <QDoubleValidator>
#include <QIntValidator>
#include <QStyle> // QtWidgets
#include <QApplication>
#include <QDebug>
#include <QMenu>
#include <QPainter>
#include <QThread>
#include <QTimer>
#include <QPointer>

#include "Engine/Variant.h"
#include "Engine/Settings.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Utils.h"

#include "Gui/GuiApplicationManager.h"
#include "Gui/GuiMacros.h"
#include "Gui/GuiTest.h"
#include "Gui/KnobGui.h"
#include "Gui/KnobUndoCommand.h"
#include "Gui/KnobWidgetDnD.h"
#include "Gui/SpinBoxValidator.h"

#define SPINBOX_MAX_WIDTH 50
#define SPINBOX_MIN_WIDTH 35

NATRON_NAMESPACE_ENTER

namespace {
// the KnobSpinBox fields whose FocusOut kept the edit (some may have got the focus back since), for endKeptEdits()
std::vector<QPointer<KnobSpinBox> >&
keptEditFields()
{
    static std::vector<QPointer<KnobSpinBox> > fields;

    return fields;
}
} // anonymous namespace


struct SpinBoxPrivate
{
    enum SpinBoxMouseState
    {
        eSpinBoxMouseStateIdle,
        eSpinBoxMouseStateDragging
    };

    SpinBox::SpinBoxTypeEnum type;
    SpinBoxMouseState ms;

    /*the precision represents the number of digits after the decimal point.
       For the 'g' and 'G' formats, the precision represents the maximum number
       of significant digits (trailing zeroes are omitted)*/
    int decimals; // for the double spinbox only
    double increment;
    int currentDelta; // accumulates the deltas from wheelevents
    // the part of the steps of an integer spin box that is not a whole number yet, in units of its value (a step of
    // a tenth of the increment, with Control, moves it after ten steps), when the increments don't depend on the
    // position of the cursor, and the value it was left at: it is dropped when the value changed since, from
    // elsewhere (typed, undone), when the direction changes, and at a whole step
    double intStepRemainder;
    double intStepValue;
    Variant mini, maxi;
    QDoubleValidator* doubleValidator;
    QIntValidator* intValidator;
    QString valueWhenEnteringFocus;
    bool hasChangedSinceLastValidation;
    double valueAfterLastValidation;
    bool valueInitialized; //< false when setValue has never been called yet.
    bool useLineColor;
    QColor lineColor;
    SpinBoxValidator* customValidator;
    QPoint lastMousePos;
    bool committingTypedValue; // see SpinBox::isCommittingTypedValue()


    SpinBoxPrivate(SpinBox::SpinBoxTypeEnum type)
        : type(type)
        , ms(eSpinBoxMouseStateIdle)
        , decimals(2)
        , increment(1.0)
        , currentDelta(0)
        , intStepRemainder(0.)
        , intStepValue(0.)
        , mini()
        , maxi()
        , doubleValidator(0)
        , intValidator(0)
        , valueWhenEnteringFocus()
        , hasChangedSinceLastValidation(false)
        , valueAfterLastValidation(0)
        , valueInitialized(false)
        , useLineColor(false)
        , lineColor(Qt::black)
        , customValidator(0)
        , lastMousePos()
        , committingTypedValue(false)
    {
    }

    QString setNum(double cur);
};

SpinBox::SpinBox(QWidget* parent,
                 SpinBoxTypeEnum type)
    : LineEdit(parent)
    , animation(0)
    , dirty(false)
    , ignoreWheelEvent(false)
    , _imp( new SpinBoxPrivate(type) )
{
    QObject::connect( this, SIGNAL(returnPressed()), this, SLOT(interpretReturn()) );

    setValue(0);
    setMaximumWidth( TO_DPIX(SPINBOX_MAX_WIDTH) );
    setMinimumWidth( TO_DPIX(SPINBOX_MIN_WIDTH) );
    setFocusPolicy(Qt::WheelFocus); // mouse wheel gives focus too - see also SpinBox::focusInEvent()
    decimals(_imp->decimals);

    setType(type);
}

SpinBox::~SpinBox()
{
    switch (_imp->type) {
    case eSpinBoxTypeDouble:
        delete _imp->doubleValidator;
        break;
    case eSpinBoxTypeInt:
        delete _imp->intValidator;
        break;
    }
    delete _imp->customValidator;
}

void
SpinBox::setType(SpinBoxTypeEnum type)
{
    _imp->type = type;
    delete _imp->doubleValidator;
    _imp->doubleValidator = 0;
    delete _imp->intValidator;
    _imp->intValidator = 0;
    switch (_imp->type) {
    case eSpinBoxTypeDouble:
        _imp->mini.setValue<double>(std::numeric_limits<double>::lowest());
        _imp->maxi.setValue<double>(std::numeric_limits<double>::max());
        _imp->doubleValidator = new QDoubleValidator;
        _imp->doubleValidator->setTop(std::numeric_limits<double>::max());
        _imp->doubleValidator->setBottom(std::numeric_limits<double>::lowest());
        setValue_internal(value(), true);
        break;
    case eSpinBoxTypeInt:
        _imp->intValidator = new QIntValidator;
        _imp->mini.setValue<int>(std::numeric_limits<int>::min());
        _imp->maxi.setValue<int>(std::numeric_limits<int>::max());
        _imp->intValidator->setTop(std::numeric_limits<int>::max());
        _imp->intValidator->setBottom(std::numeric_limits<int>::min());
        setValue_internal( (int)std::floor(value() + 0.5), true );

        break;
    }
}

void
SpinBox::setValue_internal(double d,
                           bool reformat)
{
    if ( ( d == text().toDouble() ) && !reformat && _imp->valueInitialized ) {
        // the value is already OK
        return;
    }

    int pos = cursorPosition();
    QString str;
    switch (_imp->type) {
    case eSpinBoxTypeDouble: {
        str.setNum(d, 'f', _imp->decimals);
        double toDouble = str.toDouble();
        if (d != toDouble) {
            // Display the full precision, so that the displayed number always reflects the internal value
            // 1+1e-15 should be displayed as 1.000000000000001, not 1
            // The precision should be set to digits10+1 (i.e. 16 for double)
            // see also:
            // - https://github.com/jbeder/yaml-cpp/issues/197
            // - https://stackoverflow.com/questions/4738768/printing-double-without-losing-precision
            str.setNum(d, 'g', std::numeric_limits<double>::digits10 + 1);
        }
        break;
    }
    case eSpinBoxTypeInt:
        str.setNum( (int)d );
        break;
    }
    assert( !str.isEmpty() );

    ///Remove trailing 0s by hand...
    int decimalPtPos = str.indexOf( QLatin1Char('.') );
    if (decimalPtPos != -1) {
        int i = str.size() - 1;
        while ( i > decimalPtPos && str.at(i) == QLatin1Char('0') ) {
            --i;
        }
        ///let 1 trailing 0
        if (i < str.size() - 1) {
            ++i;
        }
        str = str.left(i + 1);
    }

    // The following removes leading zeroes, but this is not necessary
    /*
       int i = 0;
       bool skipFirst = false;
       if (str.at(0) == '-') {
       skipFirst = true;
       ++i;
       }
       while (i < str.size() && i == '0') {
       ++i;
       }
       if (i > int(skipFirst)) {
       str = str.remove(int(skipFirst), i - int(skipFirst));
       }
     */
    _imp->valueWhenEnteringFocus = str;
    setText(str, pos);
    _imp->valueInitialized = true;
}

void
SpinBox::setText(const QString &str,
                 int cursorPos)
{
    QLineEdit::setText(str);

    //qDebug() << "text:" << str << " cursorpos: " << cursorPos;
    // Without focus, show the beginning of the number: a long number shows its first digits (#174).
    setCursorPosition( hasFocus() ? cursorPos : 0 );
    _imp->hasChangedSinceLastValidation = false;
    _imp->valueAfterLastValidation = value();
}

bool
SpinBox::isCommittingTypedValue() const
{
    return _imp->committingTypedValue;
}

double
SpinBox::getLastValidValueBeforeValidation() const
{
    return _imp->valueAfterLastValidation;
}

void
SpinBox::setValue(double d)
{
    setValue_internal(d, false);
}

void
SpinBox::setValue(int d)
{
    setValue( (double)d );
}

void
SpinBox::interpretReturn()
{
    if ( validateText() ) {
        //setValue_internal(text().toDouble(), true, true); // force a reformat
        _imp->committingTypedValue = true;
        Q_EMIT valueChanged( value() );
        _imp->committingTypedValue = false;
    }
    // the text shown now is committed (or was put back): the focus out has nothing more to commit
    _imp->valueWhenEnteringFocus = text();
}

QString
SpinBoxPrivate::setNum(double cur)
{
    switch (type) {
    case SpinBox::eSpinBoxTypeInt:

        return QString().setNum( (int)cur );
    case SpinBox::eSpinBoxTypeDouble:
    default:

        return QString().setNum(cur, 'f', decimals);
    }
}

// common function for wheel up/down and key up/down
// delta is in wheel units: a delta of 120 means to increment by 1
void
SpinBox::increment(int delta,
                   int shift) // shift = 1 means to increment * 10, shift = -1 means / 10
{
    bool ok;
    QString str = text();
    //qDebug() << "increment from " << str;
    const double oldVal = str.toDouble(&ok);

    if (!ok) {
        // Not a valid double value, don't do anything
        return;
    }

    bool useCursorPositionIncr = appPTR->getCurrentSettings()->useCursorPositionIncrements();

    // First, treat the standard case: use the Knob increment
    if (!useCursorPositionIncr) {
        double val = oldVal;
        const double inc = ipow(10., shift) * delta * _imp->increment / 120.;
        double maxiD = 0.;
        double miniD = 0.;
        switch (_imp->type) {
        case eSpinBoxTypeDouble: {
            maxiD = _imp->maxi.toDouble();
            miniD = _imp->mini.toDouble();
            val += inc;
            break;
        }
        case eSpinBoxTypeInt: {
            maxiD = _imp->maxi.toInt();
            miniD = _imp->mini.toInt();
            // the whole part of the steps so far (rounded towards zero), the rest for the next ones; ten tenths
            // make one, not 0.999...
            if ( (oldVal != _imp->intStepValue) || (inc * _imp->intStepRemainder < 0.) || (std::abs(inc) >= 1.) ) {
                _imp->intStepRemainder = 0.;
            }
            _imp->intStepRemainder += inc;
            const double nearest = std::round(_imp->intStepRemainder);
            if (std::abs(_imp->intStepRemainder - nearest) < 1e-9) {
                _imp->intStepRemainder = nearest;
            }
            const int whole = (int)_imp->intStepRemainder;
            val += whole;
            _imp->intStepRemainder -= whole;
            break;
        }
        }
        const double unclamped = val;
        val = std::max( miniD, std::min(val, maxiD) );
        if (val != unclamped) {
            _imp->intStepRemainder = 0.; // at the minimum or the maximum
        }
        _imp->intStepValue = val;
        if (val != oldVal) {
            setValue(val);
            Q_EMIT valueChanged(val);
        }

        return;
    }

    // From here on, we treat the positin-based increment.

    if ( (str.indexOf( QLatin1Char('e') ) != -1) || (str.indexOf( QLatin1Char('E') ) != -1) ) {
        // Sorry, we don't handle numbers with an exponent, although these are valid doubles
        return;
    }

    _imp->currentDelta += delta;
    int inc_int = _imp->currentDelta / 120; // the number of integert increments
    // Update the current delta, which contains the accumulated error
    _imp->currentDelta -= inc_int * 120;

    if (inc_int == 0) {
        // Nothing is changed, just return
        return;
    }

    // Within the value, we modify:
    // - if there is no selection, the first digit right after the cursor (or if it is an int and the cursor is at the end, the last digit)
    // - if there is a selection, the first digit after the start of the selection
    int len = str.size(); // used for chopping spurious characters
    if (len <= 0) {
        return; // should never happen
    }
    // The position in str of the digit to modify in str() (may be equal to str.size())
    int pos = ( hasSelectedText() ? selectionStart() : cursorPosition() );
    //if (pos == len) { // select the last character?
    //    pos = len - 1;
    //}
    // The position of the decimal dot
    int dot = str.indexOf( QLatin1Char('.') );
    if (dot == -1) {
        dot = str.size();
    }

    // Now, chop trailing and leading whitespace (and update len, pos and dot)

    // Leading whitespace
    while ( len > 0 && str[0].isSpace() ) {
        str.remove(0, 1);
        --len;
        if (pos > 0) {
            --pos;
        }
        --dot;
        assert(dot >= 0);
        assert(len > 0);
    }
    // Trailing whitespace
    while ( len > 0 && str[len - 1].isSpace() ) {
        str.remove(len - 1, 1);
        --len;
        if (pos > len) {
            --pos;
        }
        if (dot > len) {
            --dot;
        }
        assert(len > 0);
    }
    assert( oldVal == str.toDouble() ); // check that the value hasn't changed due to whitespace manipulation

    // On int types, there should not be any dot
    if ( (_imp->type == eSpinBoxTypeInt) && (len > dot) ) {
        // Remove anything after the dot, including the dot
        str.resize(dot);
        len = dot;
    }

    // Adjust pos so that it doesn't point to a dot or a sign
    assert( 0 <= pos && pos <= str.size() );
    while ( pos < str.size() &&
            ( pos == dot || str[pos] == QLatin1Char('+') || str[pos] == QLatin1Char('-') ) ) {
        ++pos;
    }
    assert(len >= pos);

    // Set the shift (may have to be done twice due to the dot)
    pos -= shift;
    if (pos == dot) {
        pos -= shift;
    }

    // Now, add leading and trailing zeroes so that pos is a valid digit position
    // (beware of the sign!)
    // Trailing zeroes:
    // (No trailing zeroes on int, of course)
    assert( len == str.size() );
    if ( (_imp->type == eSpinBoxTypeInt) && (pos >= len) ) {
        // If this is an int and we are beyond the last position, change the last digit
        pos = len - 1;
        // also reset the shift if it was negative
        if (shift < 0) {
            shift = 0;
        }
    }
    while ( pos >= str.size() ) {
        assert(_imp->type == eSpinBoxTypeDouble);
        // Add trailing zero, maybe preceded by a dot
        if (pos == dot) {
            str.append( QLatin1Char('.') );
            ++pos; // increment pos, because we just added a '.', and next iteration will add a '0'
            ++len;
        } else {
            assert(pos > dot);
            str.append( QLatin1Char('0') );
            ++len;
        }
        assert( pos >= (str.size() - 1) );
    }
    // Leading zeroes:
    bool hasSign = ( str[0] == QLatin1Char('-') || str[0] == QLatin1Char('+') );
    while ( pos < 0 || ( pos == 0 && ( str[0] == QLatin1Char('-') || str[0] == QLatin1Char('+') ) ) ) {
        // Add leading zero
        str.insert( hasSign ? 1 : 0, QLatin1Char('0') );
        ++pos;
        ++dot;
        ++len;
    }
    assert( len == str.size() );
    assert( 0 <= pos && pos < str.size() && str[pos].isDigit() );

    QString noDotStr = str;
    int noDotLen = len;
    if (dot != len) {
        // Remove the dot
        noDotStr.remove(dot, 1);
        --noDotLen;
    }
    assert( (_imp->type == eSpinBoxTypeInt && noDotLen == dot) || noDotLen >= dot );
    double val = oldVal; // The value, as a double
    if ( (noDotLen > 16) && (16 >= dot) ) {
        // don't handle more than 16 significant digits (this causes over/underflows in the following)
        assert( noDotLen == noDotStr.size() );
        noDotLen = 16;
        noDotStr.resize(noDotLen);
    }
    qlonglong llval = noDotStr.toLongLong(&ok); // The value, as a long long int
    if (!ok) {
        // Not a valid long long value, don't do anything
        return;
    }
    int llpowerOfTen = dot - noDotLen; // llval must be post-multiplied by this power of ten
    assert(llpowerOfTen <= 0);
    // check that val and llval*10^llPowerOfTen are close enough (relative error should be less than 1e-8)
    assert(std::abs(val * ipow(10., -llpowerOfTen) - llval) / std::max( qlonglong(1), std::abs(llval) ) < 1e-8);


    // If pos is at the end
    if ( pos == str.size() ) {
        switch (_imp->type) {
        case eSpinBoxTypeDouble:
            if ( dot == str.size() ) {
                str += QString::fromUtf8(".0");
                len += 2;
                ++pos;
            } else {
                str += QLatin1Char('0');
                ++len;
            }
            break;
        case eSpinBoxTypeInt:
            // take the character before
            --pos;
            break;
        }
    }

    // Compute the full value of the increment
    assert( len == str.size() );
    assert(pos != dot);
    assert( 0 <= pos && pos < len && str[pos].isDigit() );

    int powerOfTen = dot - pos - (pos < dot); // the power of ten
    assert( (_imp->type == eSpinBoxTypeDouble) || ( powerOfTen >= 0 && dot == str.size() ) );

    if (powerOfTen - llpowerOfTen > 16) {
        // too many digits to handle, don't do anything

        // (may overflow when adjusting llval)
        return;
    }

    double inc = inc_int * ipow(10., powerOfTen);

    // Check that we are within the authorized range
    double maxiD, miniD;
    switch (_imp->type) {
    case eSpinBoxTypeInt:
        maxiD = _imp->maxi.toInt();
        miniD = _imp->mini.toInt();
        break;
    case eSpinBoxTypeDouble:
    default:
        maxiD = _imp->maxi.toDouble();
        miniD = _imp->mini.toDouble();
        break;
    }
    val += inc;
    if ( (val < miniD) || (maxiD < val) ) {
        // out of the authorized range, don't do anything
        return;
    }

    // Adjust llval so that the increment becomes an int, and avoid rounding errors
    if (powerOfTen >= llpowerOfTen) {
        llval += inc_int * ipow(10., powerOfTen - llpowerOfTen);
    } else {
        llval *= ipow(10., llpowerOfTen - powerOfTen);
        llpowerOfTen -= llpowerOfTen - powerOfTen;
        llval += inc_int;
    }
    // check that val and llval*10^llPowerOfTen are still close enough (relative error should be less than 1e-8)
    assert(std::abs(val / ipow(10., llpowerOfTen) - llval) / std::max( qlonglong(1), std::abs(llval) ) < 1e-8);

    QString newStr;
    newStr.setNum(llval);
    bool newStrHasSign = newStr[0] == QLatin1Char('+') || newStr[0] == QLatin1Char('-');
    // the position of the decimal dot
    int newDot = newStr.size() + llpowerOfTen;
    // add leading zeroes if newDot is not a valid position (beware of sign!)
    while ( newDot <= int(newStrHasSign) ) {
        newStr.insert( int(newStrHasSign), QLatin1Char('0') );
        ++newDot;
    }
    assert( 0 <= newDot && newDot <= newStr.size() );
    assert( newDot == newStr.size() || newStr[newDot].isDigit() );
    if ( newDot != newStr.size() ) {
        assert(_imp->type == eSpinBoxTypeDouble);
        newStr.insert( newDot, QLatin1Char('.') );
    }
    // Check that the backed string is close to the wanted value (relative error should be less than 1e-8)
    assert( (newStr.toDouble() - val) / std::max( 1e-8, std::abs(val) ) < 1e-8 );
    // The new cursor position
    int newPos = newDot + (pos - dot);
    // Remove the shift (may have to be done twice due to the dot)
    newPos += shift;
    if (newPos == newDot) {
        // adjust newPos
        newPos += shift;
    }

    assert( 0 <= newDot && newDot <= newStr.size() );

    // Now, add leading and trailing zeroes so that newPos is a valid digit position
    // (beware of the sign!)
    // Trailing zeroes:
    while ( newPos >= newStr.size() ) {
        assert(_imp->type == eSpinBoxTypeDouble);
        // Add trailing zero, maybe preceded by a dot
        if (newPos == newDot) {
            newStr.append( QLatin1Char('.') );
        } else {
            assert(newPos > newDot);
            newStr.append( QLatin1Char('0') );
        }
        assert( newPos >= (newStr.size() - 1) );
    }
    // Leading zeroes:
    bool newHasSign = ( newStr[0] == QLatin1Char('-') || newStr[0] == QLatin1Char('+') );
    while ( newPos < 0 || ( newPos == 0 && ( newStr[0] == QLatin1Char('-') || newStr[0] == QLatin1Char('+') ) ) ) {
        // add leading zero
        newStr.insert( newHasSign ? 1 : 0, QLatin1Char('0') );
        ++newPos;
        ++newDot;
    }
    assert( 0 <= newPos && newPos < newStr.size() && newStr[newPos].isDigit() );

    // Set the text and cursor position
    //qDebug() << "increment setting text to " << newStr;
    setText(newStr, newPos);
    // Set the selection
    assert( newPos + 1 <= newStr.size() );
    setSelection(newPos + 1, -1);
    Q_EMIT valueChanged( value() );
    // the value is set: the focus out has nothing more to commit (as after setValue() in the increment by the
    // parameter's step above), else it commits it again, as an undo step that changes nothing
    _imp->valueWhenEnteringFocus = text();
} // increment

void
SpinBox::wheelEvent(QWheelEvent* e)
{
    if (ignoreWheelEvent) {
        return LineEdit::wheelEvent(e);
    }
    if ( (e->angleDelta().x() != 0) ||
         ( e->angleDelta().y() == 0) ||
         !isEnabled() ||
         isReadOnly() ||
         // the wheel is only effective when the widget has the focus (click it first, then wheel); that of the GUI
         // tests too (GuiTest::focusWidget())
         ( GuiTest::focusWidget() != this ) ) {
        return;
    }
    int delta = e->angleDelta().y();
    int shift = 0;
    if ( modCASIsShift(e) ) {
        shift = 1;
    }
    if ( modCASIsControl(e) ) {
        shift = -1;
    }
    increment(delta, shift);
}

void
SpinBox::focusInEvent(QFocusEvent* e)
{
    //qDebug() << "focusin";

    // don't give focus if this is a wheelEvent
    if (e->reason() == Qt::MouseFocusReason) {
        Qt::MouseButtons buttons = QApplication::mouseButtons();
        if ( !(buttons & Qt::LeftButton) && !(buttons & Qt::RightButton) ) {
            GuiTest::clearFocus(this); // this->clearFocus(), and the synthetic focus of the GUI tests

            return;
        }
    } else if ( (e->reason() == Qt::OtherFocusReason) || (e->reason() == Qt::TabFocusReason) ) {
        // If the user tabbed into it or hovered it, select all text
        //selectAll(); // moves the cursor to the end
        int l = text().length();
        // selects and moves the cursor to the start
        // (to show the first part of large numbers)
        setSelection(l, -l);
    }
    _imp->valueWhenEnteringFocus = text();
    LineEdit::focusInEvent(e);
}

void
SpinBox::setUneditedValue(double d)
{
    setValue_internal(d, true);
}

bool
SpinBox::isTextEdited() const
{
    return text() != _imp->valueWhenEnteringFocus;
}

void
SpinBox::focusOutEvent(QFocusEvent* e)
{
    //qDebug() << "focusout";
    QString str = text();

    if (str != _imp->valueWhenEnteringFocus) {
        if ( validateText() ) {
            //setValue_internal(text().toDouble(), true, true); // force a reformat
            bool ok;
            QString newValueStr = text();
            double newValue = newValueStr.toDouble(&ok);

            if (!ok) {
                newValueStr = _imp->valueWhenEnteringFocus;
                newValue = newValueStr.toDouble(&ok);
                assert(ok);
            }
            const int pos = cursorPosition();
            const int selection = selectionStart();
            const int length = selectionLength();
            QLineEdit::setText(newValueStr); // puts the cursor at the end, with no selection
            if ( isFocusReturning(e) ) {
                // the typing goes on there when the focus comes back
                if (selection >= 0) {
                    setSelection(selection == pos ? selection + length : selection,
                                 selection == pos ? -length : length);
                } else {
                    setCursorPosition(pos);
                }
            }
            _imp->committingTypedValue = true;
            Q_EMIT valueChanged(newValue);
            _imp->committingTypedValue = false;
        }
    } else {
        bool ok;
        double v = str.toDouble(&ok);
        Q_UNUSED(v);
        if (!ok) {
            QLineEdit::setText(_imp->valueWhenEnteringFocus);
        }
    }
    LineEdit::focusOutEvent(e);
    if ( !isFocusReturning(e) ) {
        // QLineEdit::setText() puts the cursor at the end, and the field scrolls to show it: a number that
        // doesn't fit (e.g. 32258.06451612903, the result of 100000/3.1) would show its last digits (#174).
        // Show its beginning. Not for a context menu or a window switch, after which editing continues.
        home(false);
    }
}

void
SpinBox::keyPressEvent(QKeyEvent* e)
{
    //qDebug() << "keypress";
    if ( isEnabled() && !isReadOnly() ) {
        if ( (e->key() == Qt::Key_Up) || (e->key() == Qt::Key_Down) ) {
            int delta = (e->key() == Qt::Key_Up) ? 120 : -120;
            int shift = 0;
            if ( modCASIsShift(e) ) {
                shift = 1;
            }
            if ( modCASIsControl(e) ) {
                shift = -1;
            }
            increment(delta, shift);
        } else {
            _imp->hasChangedSinceLastValidation = true;
            QLineEdit::keyPressEvent(e);
            if ( (e->key() == Qt::Key_Return) || (e->key() == Qt::Key_Enter) ) {
                selectAll(); // select the whole text so that it can be easily typed again, https://github.com/MrKepzie/Natron/issues/1737
                ///Return and enter emit editingFinished() in parent implementation but do not accept the shortcut either
                e->accept();
            }
        }
    } else {
        QLineEdit::keyPressEvent(e);
        if ( (e->key() == Qt::Key_Return) || (e->key() == Qt::Key_Enter) ) {
            ///Return and enter emit editingFinished() in parent implementation but do not accept the shortcut either
            e->accept();
        }
    }
}

void
SpinBox::setValidator(SpinBoxValidator* validator)
{
    _imp->customValidator = validator;
}

bool
SpinBox::validateWithCustomValidator(const QString& txt)
{
    if (_imp->customValidator) {
        double valueToDisplay;
        if ( _imp->customValidator->validateInput(txt, &valueToDisplay) ) {
            setValue_internal(_imp->type == eSpinBoxTypeDouble ? valueToDisplay : (int)valueToDisplay, true);

            return true;
        }
    }
    setValue_internal(_imp->valueAfterLastValidation, true);

    return false;
}

bool
SpinBox::isTextExpression() const
{
    QString txt = text().trimmed();
    if ( txt.isEmpty() || !_imp->customValidator ) {
        return false;
    }
    const QValidator* validator = _imp->doubleValidator;
    if (_imp->type == eSpinBoxTypeInt) {
        validator = _imp->intValidator;
    }
    int pos = 0;
    if (validator->validate(txt, pos) != QValidator::Invalid) {
        return false; // a number (1e5 included)
    }
    if ( txt.startsWith( QLatin1Char('=') ) ) {
        return true;
    }
    for (const QChar c : txt) {
        if ( c.isLetter() || ( c == QLatin1Char('_') ) ) {
            return true;
        }
    }

    return false; // a formula of numbers (2*3, or 1.5 in an integer field)
}

bool
SpinBox::validateInternal()
{
    QString txt = text();
    const QValidator* validator = 0;

    if (_imp->type == eSpinBoxTypeDouble) {
        validator = _imp->doubleValidator;
    } else {
        assert(_imp->type == eSpinBoxTypeInt);
        validator = _imp->intValidator;
    }
    assert(validator);
    int tmp;
    QValidator::State st = QValidator::Invalid;
    if ( !txt.isEmpty() ) {
        st = validator->validate(txt, tmp);
    }
    double val;
    double maxiD, miniD;
    if (_imp->type == eSpinBoxTypeDouble) {
        val = txt.toDouble();
        maxiD = _imp->maxi.toDouble();
        miniD = _imp->mini.toDouble();
    } else {
        assert(_imp->type == eSpinBoxTypeInt);
        val = (double)txt.toInt();
        maxiD = _imp->maxi.toInt();
        miniD = _imp->mini.toInt();
    }
    if (st == QValidator::Invalid) {
        return validateWithCustomValidator(txt);
    } else if ( (val < miniD) ||
                (val > maxiD) ) {
        setValue_internal(_imp->valueAfterLastValidation, true);

        return false;
    } else {
        setValue_internal(val, false);

        return true;
    }
}

void
SpinBox::mousePressEvent(QMouseEvent *e)
{
    _imp->lastMousePos = e->pos();
    _imp->ms = SpinBoxPrivate::eSpinBoxMouseStateDragging;
    QLineEdit::mousePressEvent(e);
}

void
SpinBox::mouseReleaseEvent(QMouseEvent* e)
{
    _imp->ms = SpinBoxPrivate::eSpinBoxMouseStateIdle;
    QLineEdit::mouseReleaseEvent(e);
}

void
SpinBox::mouseMoveEvent(QMouseEvent *e)
{
    if ( modCASIsAlt(e) && (_imp->ms ==  SpinBoxPrivate::eSpinBoxMouseStateDragging) ) {
        // as for the wheel: not in a read-only field (a disabled or linked parameter), and only with the focus
        if ( isEnabled() &&
             !isReadOnly() &&
             ( GuiTest::focusWidget() == this ) ) {
            // Multiply by some amount to resemble a wheel event
            int delta = ( e->x() - _imp->lastMousePos.x() ) * 3;
            int shift = 0;
            if ( modCASIsShift(e) ) {
                shift = 1;
            }
            if ( modCASIsControl(e) ) {
                shift = -1;
            }
            increment(delta, shift);
        }
        /*QString str = text();
           int pos = cursorPosition();
           if (pos < 0) {
            pos = 0;
           } else if (pos >= str.size()) {
            pos = str.size() - 1;
           }
           // There is a decimal, check if we increment after the decimal point or before
           int decimalPtPos = str.indexOf( QLatin1Char('.') );
           double incr = 0;
           if (decimalPtPos != -1) {
            if (pos == decimalPtPos) {
           ++pos;
            }
            if (pos < decimalPtPos) {
                incr = (decimalPtPos - pos) * 10.;
            } else {
                assert(pos > decimalPtPos);
                incr = 1. / ((pos - decimalPtPos) * 10.);
            }
           } else {
            incr = (str.size() - pos) * 10.;
           }

           double dx = e->x() - _imp->lastMousePos.x();
           if (dx < 0) {
            incr = -incr;
           }

           double val = value();
           val += incr;
           setValue_internal(val, false);*/
    } else {
        QLineEdit::mouseMoveEvent(e);
    }
    _imp->lastMousePos = e->pos();
}

bool
SpinBox::validateText()
{
    if (!_imp->hasChangedSinceLastValidation) {
        return true;
    }


    return validateInternal();
} // validateText

void
SpinBox::decimals(int d)
{
    _imp->decimals = d;
}

void
SpinBox::setMaximum(double t)
{
    switch (_imp->type) {
    case eSpinBoxTypeDouble:
        _imp->maxi.setValue<double>(t);
        _imp->doubleValidator->setTop(t);
        break;
    case eSpinBoxTypeInt:
        _imp->maxi.setValue<int>( (int)t );
        _imp->intValidator->setTop(t);
        break;
    }
}

void
SpinBox::setMinimum(double b)
{
    switch (_imp->type) {
    case eSpinBoxTypeDouble:
        _imp->mini.setValue<double>(b);
        _imp->doubleValidator->setBottom(b);
        break;
    case eSpinBoxTypeInt:
        _imp->mini.setValue<int>(b);
        _imp->intValidator->setBottom(b);
        break;
    }
}

void
SpinBox::setIncrement(double d)
{
    _imp->increment = d;
}

void
SpinBox::setAnimation(int i)
{
    if (animation != i) {
        animation = i;
        style()->unpolish(this);
        style()->polish(this);
        update();
    }
}

void
SpinBox::setDirty(bool d)
{
    if (dirty != d) {
        dirty = d;
        style()->unpolish(this);
        style()->polish(this);
        update();
    }
}

QMenu*
SpinBox::getRightClickMenu()
{
    QMenu* menu =  createStandardContextMenu();

    menu->setFont( QApplication::font() ); // necessary
    return menu;
}

void
SpinBox::paintEvent(QPaintEvent* e)
{
    LineEdit::paintEvent(e);

    if (_imp->useLineColor) {
        QPainter p(this);
        p.setPen(_imp->lineColor);
        int h = height() - 1;
        p.drawLine(0, h - 1, width() - 1, h - 1);
    }
}

void
SpinBox::setUseLineColor(bool use,
                         const QColor& color)
{
    _imp->useLineColor = use;
    _imp->lineColor = color;
    update();
}

KnobSpinBox::KnobSpinBox(QWidget* parent,
                         SpinBoxTypeEnum type,
                         const KnobGuiPtr& knob,
                         int dimension)
    : SpinBox(parent, type)
    , knob(knob)
    , dimension(dimension)
    , _dnd( KnobWidgetDnD::create(knob, dimension, this) )
    , shownExpression()
    , expressionEdited(false)
    , editFocused(false)
    , editAway(false)
    , editKept(false)
{
    QObject::connect( this, &QLineEdit::textEdited, this, [this]() {
        if ( !shownExpression.isEmpty() ) {
            expressionEdited = true;
        }
    } );
}

KnobSpinBox::~KnobSpinBox()
{
}

void
KnobSpinBox::enterEvent(QtCompat::QEnterEvent* e)
{
    _dnd->mouseEnter(e);
    SpinBox::enterEvent(e);
}

void
KnobSpinBox::leaveEvent(QEvent* e)
{
    _dnd->mouseLeave(e);
    SpinBox::leaveEvent(e);
}

void
KnobSpinBox::wheelEvent(QWheelEvent* e)
{
    if ( !shownExpression.isEmpty() ) {
        // the field shows the expression: the wheel doesn't set a value hidden under it
        return;
    }
    bool mustIgnore = false;

    if ( !_dnd->mouseWheel(e) ) {
        mustIgnore = true;
        ignoreWheelEvent = true;
    }
    SpinBox::wheelEvent(e);
    if (mustIgnore) {
        ignoreWheelEvent = false;
    }
}

void
KnobSpinBox::keyPressEvent(QKeyEvent* e)
{
    _dnd->keyPress(e);
    if ( !shownExpression.isEmpty() && isEnabled() && !isReadOnly() &&
         ( (e->key() == Qt::Key_Up) || (e->key() == Qt::Key_Down) ) ) {
        // the field shows the expression: the arrow keys don't set a value hidden under it
        e->accept();

        return;
    }
    if ( !shownExpression.isEmpty() && isEnabled() && !isReadOnly() &&
         ( (e->key() == Qt::Key_Return) || (e->key() == Qt::Key_Enter) ) ) {
        // the field shows the expression: Return sets the edited expression (SpinBox would set its result as a
        // value), or does nothing if it wasn't edited
        if (expressionEdited) {
            commitShownExpression();
        }
        selectAll();
        Q_EMIT editingFinished(); // committed: Undo and Redo go to the panel's history again (LineEdit)
        e->accept();

        return;
    }
    SpinBox::keyPressEvent(e);
    if ( editFocused && ( (e->key() == Qt::Key_Return) || (e->key() == Qt::Key_Enter) ) ) {
        // '=' and an expression typed in a field without one: the validator set it, and the field, which keeps the
        // focus, shows it, as at a focus in (SpinBox showed its result after the validator, also when the refresh
        // of the new expression had shown it)
        const QString expr = currentExpression();
        if ( !expr.isEmpty() ) {
            showExpression(expr);
            selectAll();
        }
    }
}

void
KnobSpinBox::keyReleaseEvent(QKeyEvent* e)
{
    _dnd->keyRelease(e);
    SpinBox::keyReleaseEvent(e);
}

void
KnobSpinBox::mousePressEvent(QMouseEvent* e)
{
    if ( !_dnd->mousePress(e) ) {
        SpinBox::mousePressEvent(e);
    }
}

void
KnobSpinBox::mouseMoveEvent(QMouseEvent* e)
{
    if ( !_dnd->mouseMove(e) ) {
        SpinBox::mouseMoveEvent(e);
    }
}

void
KnobSpinBox::mouseReleaseEvent(QMouseEvent* e)
{
    _dnd->mouseRelease(e);
    SpinBox::mouseReleaseEvent(e);
}

void
KnobSpinBox::dragEnterEvent(QDragEnterEvent* e)
{
    if ( !_dnd->dragEnter(e) ) {
        SpinBox::dragEnterEvent(e);
    }
}

void
KnobSpinBox::dragMoveEvent(QDragMoveEvent* e)
{
    if ( !_dnd->dragMove(e) ) {
        SpinBox::dragMoveEvent(e);
    }
}

void
KnobSpinBox::dropEvent(QDropEvent* e)
{
    if ( !_dnd->drop(e) ) {
        SpinBox::dropEvent(e);
    }
}

void
KnobSpinBox::focusInEvent(QFocusEvent* e)
{
    _dnd->focusIn(e);
    if (editAway) {
        // the focus comes back after the field's right-click menu or a window switch, which kept the text being
        // edited (focusOutEvent()), usually with the same reason, or by a click if another widget of the inactive
        // window took the focus meanwhile: the text stays, unless the parameter's expression changed meanwhile (the
        // menu's Clear expression, the Edit Expression dialog, Python). Not SpinBox::focusInEvent(): the text it
        // would take as the unedited one is the edited text.
        editAway = false;
        if ( currentExpression() == shownExpression ) {
            LineEdit::focusInEvent(e);

            return;
        }
        // that edit is gone: the field starts afresh, from the parameter's value
        editKept = false;
        showCurrentValue();
    }
    shownExpression.clear();
    expressionEdited = false;
    editFocused = true;
    SpinBox::focusInEvent(e);
    if (!editFocused) {
        // a wheel over the field: SpinBox refused the focus, and its clearFocus() sent the FocusOut
        return;
    }

    //Set the expression so the user can edit it easily
    const QString expr = currentExpression();
    if ( !expr.isEmpty() ) {
        showExpression(expr);
    }
}

QString
KnobSpinBox::currentExpression() const
{
    KnobGuiPtr knobUI = knob.lock();
    KnobIPtr internalKnob = knobUI ? knobUI->getKnob() : KnobIPtr();

    return internalKnob ? QString::fromUtf8( internalKnob->getExpression(dimension).c_str() ) : QString();
}

void
KnobSpinBox::showExpression(const QString& expr)
{
    shownExpression = expr;
    QLineEdit::setText(shownExpression);
    end(false);
}

void
KnobSpinBox::setValue(double d)
{
    if (!editFocused) {
        SpinBox::setValue(d);

        return;
    }
    if (expressionEdited) {
        if ( ( text() != shownExpression ) && ( currentExpression() == shownExpression ) ) {
            // an edit of the shown expression is pending: the text stays
            return;
        }
        // the edit was undone in the field (its own text undo), or the parameter's expression changed meanwhile (the
        // menu's Clear expression, which runs after the menu gave the focus back, the Edit Expression dialog, an
        // undo or redo from the panel's buttons, Python): nothing is pending. The field shows the value or, focused,
        // the parameter's expression below, as focusInEvent() does when the expression changed while the focus was
        // away
        expressionEdited = false;
        if (editAway) {
            // the focus is away: the field shows the value, as an unfocused one, and the next FocusIn starts a new
            // edit
            editAway = false;
            editKept = false;
            editFocused = false;
            shownExpression.clear();
            setUneditedValue(d);

            return;
        }
    }
    const QString expr = currentExpression();
    if ( expr.isEmpty() ) {
        if ( !shownExpression.isEmpty() ) {
            // the expression is gone (undo, the right-click menu, Python): the field shows the value
            shownExpression.clear();
            setUneditedValue(d);
        } else {
            SpinBox::setValue(d);
        }
    } else if ( !shownExpression.isEmpty() || !isTextEdited() ) {
        // the field shows the parameter's expression, which may have changed (undo, redo, Python), not its value
        if (expr != shownExpression) {
            showExpression(expr);
        }
    } else if ( isTextEdited() && isTextExpression() ) {
        // '=' and an expression typed in the field and not committed yet: the text stays (a refresh while the focus
        // is away, e.g. the menu's Set Key, or while it is typed; at Return, the validator then shows the result,
        // and keyPressEvent() the expression it set)
    } else {
        // a number or a formula of numbers typed in the field and not committed yet
        SpinBox::setValue(d);
    }
}

void
KnobSpinBox::commitShownExpression()
{
    expressionEdited = false;
    KnobGuiPtr knobUI = knob.lock();
    KnobIPtr internalKnob = knobUI ? knobUI->getKnob() : KnobIPtr();
    if (!internalKnob) {
        return;
    }
    QString typed = text().trimmed();
    if ( typed.startsWith( QLatin1Char('=') ) ) {
        typed = typed.mid(1).trimmed();
    }
    // the parameter's expression, not the one shown at the focus in: an undo or Python may have changed it since
    const QString current = currentExpression();
    if ( typed == current.trimmed() ) {
        return;
    }
    // a folded field edits every dimension, as a value typed in it does
    const int exprDimension = knobUI->getAllDimensionsVisible() ? dimension : -1;
    const std::string expr = typed.toStdString();
    bool hasRetVariable = internalKnob->isExpressionUsingRetVariable(dimension);
    if ( !expr.empty() ) {
        const int validatedDimension = std::max(exprDimension, 0);
        const auto isValid = [&](const std::string & expression, bool withRet) {
            try {
                std::string result;
                internalKnob->validateExpression(expression, validatedDimension, withRet, &result);
            } catch (...) {
                return false;
            }

            return true;
        };
        if ( !isValid(expr, hasRetVariable) ) {
            // over an expression that sets ret, a one-line text that doesn't (a number, a formula) is its value
            if ( !hasRetVariable || typed.contains( QLatin1Char('\n') ) || !isValid(expr, false) ) {
                // an invalid expression: the expression stays, and the field shows it again
                if ( current.isEmpty() ) {
                    shownExpression.clear();
                    showCurrentValue();
                } else {
                    showExpression(current);
                }

                return;
            }
            hasRetVariable = false;
        }
    }
    // an empty text clears the expression
    knobUI->pushUndoCommand( new SetExpressionCommand(internalKnob, hasRetVariable, exprDimension, expr) );
    const QString newExpression = currentExpression();
    if ( newExpression.isEmpty() ) {
        shownExpression.clear();
        showCurrentValue();
    } else {
        showExpression(newExpression);
    }
}

void
KnobSpinBox::showCurrentValue()
{
    KnobGuiPtr knobUI = knob.lock();
    KnobIPtr internalKnob = knobUI ? knobUI->getKnob() : KnobIPtr();
    if ( KnobDoubleBasePtr isDouble = std::dynamic_pointer_cast<KnobDoubleBase>(internalKnob) ) {
        setUneditedValue( isDouble->getValue(dimension) );
    } else if ( KnobIntBasePtr isInt = std::dynamic_pointer_cast<KnobIntBase>(internalKnob) ) {
        setUneditedValue( isInt->getValue(dimension) );
    }
}

void
KnobSpinBox::focusOutEvent(QFocusEvent* e)
{
    _dnd->focusOut(e);
    if ( isEditContinuing(e) && ( !shownExpression.isEmpty() || ( isTextEdited() && isTextExpression() ) ) ) {
        // the field's right-click menu or a window switch while the field shows the expression, or while '=' and an
        // expression is typed in it: editing continues when the focus comes back, so the text stays, not committed
        // (a half-typed expression would be refused, and its text lost, or set before it is finished). Return or a
        // real focus out commits it. Not SpinBox::focusOutEvent(), which commits the text, and without the
        // editingFinished() of QLineEdit (Natron's menu is not parented to the field, so QLineEdit emits it): the
        // edit is not finished (LineEdit would take it as committed and forget its text undo history). QLineEdit
        // still resets its own "edited" flag, so the real focus out emits editingFinished() itself. editFocused
        // stays true: a refresh of the value doesn't replace the text.
        editAway = true;
        editKept = true;
        keptEditFields().push_back( QPointer<KnobSpinBox>(this) );
        const QSignalBlocker blocker(this);
        LineEdit::focusOutEvent(e);

        return;
    }
    const bool kept = editKept;
    editAway = false;
    editKept = false;
    editFocused = false;
    if ( !shownExpression.isEmpty() ) {
        // the expression shown while the field had the focus: an edit sets the expression; then, or if it wasn't
        // edited, the field shows the value again and commits nothing (also when the expression was cleared
        // meanwhile, from the right-click menu)
        if (expressionEdited) {
            commitShownExpression();
        }
        showCurrentValue();
    }
    shownExpression.clear();
    expressionEdited = false;
    SpinBox::focusOutEvent(e);
    if (kept) {
        // the FocusOut that kept the edit reset QLineEdit's "edited" flag, so QLineEdit emitted it above only if text
        // was typed since: emit it in any case (twice then, which LineEdit's slots don't mind)
        Q_EMIT editingFinished();
    }
}

void
KnobSpinBox::endKeptEdits(const QWidget* newFocus)
{
    assert( QThread::currentThread() == qApp->thread() ); // fields, focus events
    if ( newFocus && ( QApplication::activePopupWidget() || QApplication::activeModalWidget() ) ) {
        return;
    }
    endKeptEditsExcept(newFocus, 0);
}

void
KnobSpinBox::endKeptEditsOfProject(const AppInstance* app)
{
    endKeptEditsExcept(0, app);
}

void
KnobSpinBox::endKeptEditsExcept(const QWidget* newFocus,
                                const AppInstance* app)
{
    std::vector<QPointer<KnobSpinBox> > fields;
    fields.swap( keptEditFields() );
    for (std::size_t i = 0; i < fields.size(); ++i) {
        KnobSpinBox* field = fields[i].data();
        if ( !field || !field->editAway ) {
            continue; // deleted, or the focus came back to it
        }
        if ( (field == newFocus) || ( app && field->isOfOtherProject(app) ) ) {
            keptEditFields().push_back(fields[i]);
            continue;
        }
        QFocusEvent out(QEvent::FocusOut, Qt::OtherFocusReason);
        field->focusOutEvent(&out);
    }
}

bool
KnobSpinBox::isOfOtherProject(const AppInstance* app) const
{
    KnobGuiPtr knobUI = knob.lock();
    KnobIPtr internalKnob = knobUI ? knobUI->getKnob() : KnobIPtr();
    KnobHolder* holder = internalKnob ? internalKnob->getHolder() : 0;
    AppInstancePtr fieldApp = holder ? holder->getApp() : AppInstancePtr();

    // a field whose parameter or project is gone belongs to no other project: its edit ends, as before
    return fieldApp && (fieldApp.get() != app);
}

bool
KnobSpinBox::isEditContinuing(const QFocusEvent* e) const
{
    if (e->reason() == Qt::ActiveWindowFocusReason) {
        // Qt has already activated the next window: none, or a modal dialog, which give the focus back to this
        // window; another window of Natron is where the user works now, and the edit is committed there. A popup
        // is not such a window: on X11 the window manager may activate the field's right-click menu as it closes,
        // after the menu's FocusIn gave the focus back to the field (the next FocusIn continues the edit)
        const QWidget* active = GuiTest::activeWindow();

        return !active || QApplication::activeModalWidget() || (active->windowType() == Qt::Popup);
    }
    if (e->reason() != Qt::PopupFocusReason) {
        return false;
    }
    KnobGuiPtr knobUI = knob.lock();

    return knobUI && knobUI->isRightClickMenu( QApplication::activePopupWidget() );
}

void
KnobSpinBox::hideEvent(QHideEvent* e)
{
    if ( editAway && !e->spontaneous() ) {
        // the field is hidden (its panel closed) while the focus is away with a kept edit: no FocusIn will come
        // back to it, and it would show the typed text when it is shown again. The edit ends as at a real focus
        // out, as Qt ends that of a field that has the focus when its panel is closed; but if the panel closes
        // because its node is removed (by a script while no window of Natron is active: a user action in Natron
        // ends the edit first, see endKeptEdits()), the edit is dropped: an expression set then would be evaluated
        // without its node. The node is deactivated only after its panel is closed (Node::deactivate()), hence the
        // check once the events are processed.
        QTimer::singleShot( 0, this, [this]() {
            if ( !editAway || isVisible() ) {
                return; // the focus came back, or the field is shown again
            }
            KnobGuiPtr knobUI = knob.lock();
            KnobIPtr internalKnob = knobUI ? knobUI->getKnob() : KnobIPtr();
            KnobHolder* holder = internalKnob ? internalKnob->getHolder() : 0;
            EffectInstance* effect = dynamic_cast<EffectInstance*>(holder);
            NodePtr node = effect ? effect->getNode() : NodePtr();
            if ( !holder || ( effect && ( !node || !node->isActivated() ) ) ) {
                // no parameter or holder left, or the node is removed: nothing to commit the edit to
                editAway = false;
                editKept = false;
                editFocused = false;
                shownExpression.clear();
                expressionEdited = false;
                // not showCurrentValue(): the value of a removed node's parameter with an expression can't be
                // evaluated. The number shown before the edit replaces the typed text; the panel, shown again if the
                // removal is undone, refreshes it (setValue(), which changes nothing if the text reads as the value).
                setUneditedValue( getLastValidValueBeforeValidation() );
                Q_EMIT editingFinished();
            } else {
                QFocusEvent out(QEvent::FocusOut, Qt::OtherFocusReason);
                focusOutEvent(&out);
            }
        } );
    }
    SpinBox::hideEvent(e);
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_SpinBox.cpp"
