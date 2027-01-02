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

#include "KnobTypes.h"

#include <cfloat>
#include <limits>
#include <cmath>
#include <locale>
#include <sstream>
#include <algorithm> // min, max, any_of
#include <cassert>
#include <iostream>
#include <stdexcept>
#include <sstream> // stringstream

#include <QDebug>
#include <QThread>
#include <QCoreApplication>

#include "Global/MathUtils.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Bezier.h"
#include "Engine/BezierCP.h"
#include "Engine/Curve.h"
#include "Engine/EffectInstance.h"
#include "Engine/Format.h"
#include "Engine/Image.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobSerialization.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/RotoContext.h"
#include "Engine/TimeLine.h"
#include "Engine/Transform.h"
#include "Engine/Variant.h"
#include "Engine/ViewIdx.h"

NATRON_NAMESPACE_ENTER

//using std::make_pair;
//using std::pair;

/******************************KnobInt**************************************/
KnobInt::KnobInt(KnobHolder* holder,
                 const std::string &label,
                 int dimension,
                 bool declaredByPlugin)
    : KnobIntBase(holder, label, dimension, declaredByPlugin)
    , _increments(dimension, 1)
    , _disableSlider(false)
    , _isRectangle(false)
{
}

KnobInt::KnobInt(KnobHolder* holder,
                 const QString &label,
                 int dimension,
                 bool declaredByPlugin)
    : KnobIntBase(holder, label.toStdString(), dimension, declaredByPlugin)
    , _increments(dimension, 1)
    , _disableSlider(false)
    , _isRectangle(false)
{
}

void
KnobInt::disableSlider()
{
    _disableSlider = true;
}

bool
KnobInt::isSliderDisabled() const
{
    return _disableSlider;
}

void
KnobInt::setIncrement(int incr,
                      int index)
{
    if (incr <= 0) {
        qDebug() << "Attempting to set the increment of an int param to a value lesser or equal to 0";

        return;
    }

    if ( index >= (int)_increments.size() ) {
        throw std::runtime_error("KnobInt::setIncrement , dimension out of range");
    }
    _increments[index] = incr;
    Q_EMIT incrementChanged(_increments[index], index);
}

void
KnobInt::setIncrement(const std::vector<int> &incr)
{
    assert( (int)incr.size() == getDimension() );
    _increments = incr;
    for (U32 i = 0; i < _increments.size(); ++i) {
        if (_increments[i] <= 0) {
            qDebug() << "Attempting to set the increment of an int param to a value lesser or equal to 0";
            continue;
        }
        Q_EMIT incrementChanged(_increments[i], i);
    }
}

const std::vector<int> &
KnobInt::getIncrements() const
{
    return _increments;
}

bool
KnobInt::canAnimate() const
{
    return true;
}

const std::string KnobInt::_typeNameStr("Int");
const std::string &
KnobInt::typeNameStatic()
{
    return _typeNameStr;
}

const std::string &
KnobInt::typeName() const
{
    return typeNameStatic();
}

/******************************KnobBool**************************************/

KnobBool::KnobBool(KnobHolder* holder,
                   const std::string &label,
                   int dimension,
                   bool declaredByPlugin)
    : KnobBoolBase(holder, label, dimension, declaredByPlugin)
{
}

KnobBool::KnobBool(KnobHolder* holder,
                   const QString &label,
                   int dimension,
                   bool declaredByPlugin)
    : KnobBoolBase(holder, label.toStdString(), dimension, declaredByPlugin)
{
}

bool
KnobBool::canAnimate() const
{
    return canAnimateStatic();
}

const std::string KnobBool::_typeNameStr("Bool");
const std::string &
KnobBool::typeNameStatic()
{
    return _typeNameStr;
}

const std::string &
KnobBool::typeName() const
{
    return typeNameStatic();
}

/******************************KnobDouble**************************************/


// the axes of the dimensions of a normalised default value whose value is not normalised: X then Y (a 2D position or
// size); setDefaultValueAxis() sets them for the other knobs (a 1D size or position in Y)
static std::vector<ValueIsNormalizedEnum>
defaultValueAxes(int dimension)
{
    std::vector<ValueIsNormalizedEnum> axes(dimension, eValueIsNormalizedNone);
    if (dimension > 0) {
        axes[0] = eValueIsNormalizedX;
    }
    if (dimension > 1) {
        axes[1] = eValueIsNormalizedY;
    }

    return axes;
}

KnobDouble::KnobDouble(KnobHolder* holder,
                       const std::string &label,
                       int dimension,
                       bool declaredByPlugin)
    : KnobDoubleBase(holder, label, dimension, declaredByPlugin)
    , _spatial(false)
    , _isRectangle(false)
    , _increments(dimension, 1)
    , _decimals(dimension, 2)
    , _disableSlider(false)
    , _autoFoldEnabled(false)
    , _valueIsNormalized(dimension, eValueIsNormalizedNone)
    , _defaultValueAxis( defaultValueAxes(dimension) )
    , _defaultValuesAreNormalized(false)
    , _hasHostOverlayHandle(false)
{
}

KnobDouble::KnobDouble(KnobHolder* holder,
                       const QString &label,
                       int dimension,
                       bool declaredByPlugin)
    : KnobDoubleBase(holder, label.toStdString(), dimension, declaredByPlugin)
    , _spatial(false)
    , _isRectangle(false)
    , _increments(dimension, 1)
    , _decimals(dimension, 2)
    , _disableSlider(false)
    , _autoFoldEnabled(false)
    , _valueIsNormalized(dimension, eValueIsNormalizedNone)
    , _defaultValueAxis( defaultValueAxes(dimension) )
    , _defaultValuesAreNormalized(false)
    , _hasHostOverlayHandle(false)
{
    if (dimension >= 4) {
        disableSlider();
    }
}

void
KnobDouble::setHasHostOverlayHandle(bool handle)
{
    KnobHolder* holder = getHolder();

    if (holder) {
        EffectInstance* effect = dynamic_cast<EffectInstance*>(holder);
        if (!effect) {
            return;
        }
        if ( !effect->getNode() ) {
            return;
        }
        KnobDoublePtr thisSharedDouble = std::dynamic_pointer_cast<KnobDouble>(shared_from_this());
        assert(thisSharedDouble);
        if (handle) {
            effect->getNode()->addPositionInteract(thisSharedDouble,
                                                   KnobBoolPtr() /*interactive*/);
        } else {
            effect->getNode()->removePositionHostOverlay(this);
        }
        _hasHostOverlayHandle = handle;
    }
}

bool
KnobDouble::getHasHostOverlayHandle() const
{
    return _hasHostOverlayHandle;
}

void
KnobDouble::disableSlider()
{
    _disableSlider = true;
}

bool
KnobDouble::isSliderDisabled() const
{
    return _disableSlider;
}

bool
KnobDouble::canAnimate() const
{
    return true;
}

const std::string KnobDouble::_typeNameStr("Double");
const std::string &
KnobDouble::typeNameStatic()
{
    return _typeNameStr;
}

const std::string &
KnobDouble::typeName() const
{
    return typeNameStatic();
}

const std::vector<double> &
KnobDouble::getIncrements() const
{
    return _increments;
}

const std::vector<int> &
KnobDouble::getDecimals() const
{
    return _decimals;
}

void
KnobDouble::setIncrement(double incr,
                         int index)
{
    if (incr <= 0.) {
        qDebug() << "Attempting to set the increment of a double param to a value lesser or equal to 0.";

        return;
    }
    if ( index >= (int)_increments.size() ) {
        throw std::runtime_error("KnobDouble::setIncrement , dimension out of range");
    }

    _increments[index] = incr;
    Q_EMIT incrementChanged(_increments[index], index);
}

void
KnobDouble::setDecimals(int decis,
                        int index)
{
    if ( index >= (int)_decimals.size() ) {
        throw std::runtime_error("KnobDouble::setDecimals , dimension out of range");
    }

    _decimals[index] = decis;
    Q_EMIT decimalsChanged(_decimals[index], index);
}

void
KnobDouble::setIncrement(const std::vector<double> &incr)
{
    assert( incr.size() == (U32)getDimension() );
    _increments = incr;
    for (U32 i = 0; i < incr.size(); ++i) {
        Q_EMIT incrementChanged(_increments[i], i);
    }
}

void
KnobDouble::setDecimals(const std::vector<int> &decis)
{
    assert( decis.size() == (U32)getDimension() );
    _decimals = decis;
    for (U32 i = 0; i < decis.size(); ++i) {
        Q_EMIT decimalsChanged(decis[i], i);
    }
}

KnobDouble::~KnobDouble()
{
}

static void
getInputRoD(EffectInstance* effect,
            double /*time*/,
            RectD & rod)
{
    Format f;
    effect->getApp()->getProject()->getProjectDefaultFormat(&f);
    rod = f.toCanonicalFormat();
}

double
KnobDouble::denormalize(const int dimension,
                        const double time,
                        const double value) const
{
    EffectInstance* effect = dynamic_cast<EffectInstance*>( getHolder() );

    assert(effect);
    if (!effect) {
        // coverity[dead_error_line]
        return value;
    }
    RectD rod;
    getInputRoD(effect, time, rod);
    ValueIsNormalizedEnum e = getValueIsNormalized(dimension);
    if (e == eValueIsNormalizedNone) {
        // a value that is not normalised: a normalised default value, along the axis of its dimension (#3037)
        e = _defaultValueAxis[dimension];
    }
    if (e == eValueIsNormalizedX) {
        return value * rod.width();
    } else if (e == eValueIsNormalizedY) {
        return value * rod.height();
    }

    return value;
}

double
KnobDouble::normalize(const int dimension,
                      const double time,
                      const double value) const
{
    EffectInstance* effect = dynamic_cast<EffectInstance*>( getHolder() );

    assert(effect);
    if (!effect) {
        // coverity[dead_error_line]
        return value;
    }
    RectD rod;
    getInputRoD(effect, time, rod);
    ValueIsNormalizedEnum e = getValueIsNormalized(dimension);
    if (e == eValueIsNormalizedNone) {
        // a value that is not normalised: a normalised default value, along the axis of its dimension (#3037)
        e = _defaultValueAxis[dimension];
    }
    if (e == eValueIsNormalizedX) {
        return value / rod.width();
    } else if (e == eValueIsNormalizedY) {
        return value / rod.height();
    }

    return value;
}

bool
KnobDouble::computeValuesHaveModifications(int dimension,
                                           const double& value,
                                           const double& defaultValue) const
{
    // as resetToDefaultValue(): a value that is normalised (a param of a deprecated OpenFX Normalised type, or a copy
    // of one) is compared with the default as it is stored, a value in pixels with the default in pixels
    if ( _defaultValuesAreNormalized && (getValueIsNormalized(dimension) == eValueIsNormalizedNone) ) {
        double tmp = denormalize(dimension, 0, defaultValue);

        return value != tmp;
    } else {
        return value != defaultValue;
    }
}

/******************************KnobButton**************************************/

KnobButton::KnobButton(KnobHolder* holder,
                       const std::string &label,
                       int dimension,
                       bool declaredByPlugin)
    : KnobBoolBase(holder, label, dimension, declaredByPlugin)
    , _renderButton(false)
    , _checkable(false)
    , _isToolButtonAction(false)
{
    //setIsPersistent(false);
}

KnobButton::KnobButton(KnobHolder* holder,
                       const QString &label,
                       int dimension,
                       bool declaredByPlugin)
    : KnobBoolBase(holder, label.toStdString(), dimension, declaredByPlugin)
    , _renderButton(false)
    , _checkable(false)
    , _isToolButtonAction(false)
{
    //setIsPersistent(false);
}

bool
KnobButton::canAnimate() const
{
    return false;
}

const std::string KnobButton::_typeNameStr("Button");
const std::string &
KnobButton::typeNameStatic()
{
    return _typeNameStr;
}

const std::string &
KnobButton::typeName() const
{
    return typeNameStatic();
}

bool
KnobButton::trigger()
{
    return evaluateValueChange(0, getCurrentTime(), ViewIdx(0),  eValueChangedReasonUserEdited);
}

/******************************KnobChoice**************************************/

#define KNOBCHOICE_MAX_ENTRIES_HELP 40 \
    // don't show help in the tootlip if there are more entries that this

KnobChoice::KnobChoice(KnobHolder* holder,
                       const std::string &label,
                       int dimension,
                       bool declaredByPlugin)
    : KnobIntBase(holder, label, dimension, declaredByPlugin)
    , _entriesMutex()
    , _currentEntry()
    , _addNewChoice(false)
    , _isCascading(false)
    , _fixedOptions(false)
    , _restoringValue(false)
    , _optionRestoration(eOptionRestorationMatch)
{
}

KnobChoice::KnobChoice(KnobHolder* holder,
                       const QString &label,
                       int dimension,
                       bool declaredByPlugin)
    : KnobIntBase(holder, label.toStdString(), dimension, declaredByPlugin)
    , _entriesMutex()
    , _currentEntry()
    , _addNewChoice(false)
    , _isCascading(false)
    , _fixedOptions(false)
    , _restoringValue(false)
    , _optionRestoration(eOptionRestorationMatch)
{
}

KnobChoice::~KnobChoice()
{
}

void
KnobChoice::setHostCanAddOptions(bool add)
{
    _addNewChoice = add;
}

bool
KnobChoice::getHostCanAddOptions() const
{
    return _addNewChoice;
}

bool
KnobChoice::canAnimate() const
{
    return canAnimateStatic();
}

const std::string KnobChoice::_typeNameStr("Choice");
const std::string &
KnobChoice::typeNameStatic()
{
    return _typeNameStr;
}

const std::string &
KnobChoice::typeName() const
{
    return typeNameStatic();
}

void
KnobChoice::cloneExtraData(KnobI* other,
                           int dimension,
                           int otherDimension)
{
    KnobChoice* isChoice = dynamic_cast<KnobChoice*>(other);

    if (!isChoice) {
        return;
    }

    // the keyframes are other's (cloneCurves()), with the options they keep
    cloneMissingKeyframeOptions(other, 0., NULL, dimension, otherDimension);
    ignore_result( cloneActiveEntry(isChoice, dimension, otherDimension) );
}

bool
KnobChoice::cloneExtraDataAndCheckIfChanged(KnobI* other,
                                            int dimension,
                                            int otherDimension)
{
    KnobChoice* isChoice = dynamic_cast<KnobChoice*>(other);

    if (!isChoice) {
        return false;
    }

    const bool keyframeOptionsChanged = cloneMissingKeyframeOptions(other, 0., NULL, dimension, otherDimension);
    const bool entryChanged = cloneActiveEntry(isChoice, dimension, otherDimension);

    return keyframeOptionsChanged || entryChanged;
}

void
KnobChoice::cloneExtraData(KnobI* other,
                           double offset,
                           const RangeD* range,
                           int dimension,
                           int otherDimension)
{
    KnobChoice* isChoice = dynamic_cast<KnobChoice*>(other);

    if (!isChoice) {
        return;
    }

    // the keyframes are other's, shifted by offset (cloneCurves()), with the options they keep
    cloneMissingKeyframeOptions(other, offset, range, dimension, otherDimension);
    ignore_result( cloneActiveEntry(isChoice, dimension, otherDimension) );
}

bool
KnobChoice::cloneActiveEntry(const KnobChoice* other,
                             int dimension,
                             int otherDimension)
{
    // The active entry is dimension 0's (onInternalValueChanged()). A copy into another dimension leaves it. A copy of
    // another dimension of other into dimension 0 gives it a value that has no active entry: the menu is never set
    // and shows the option at that value. Otherwise the copy gets other's active entry as it is, empty if other was
    // never set. other may be slaved to this knob: its active entry is then this one's, so it is read before the lock.
    if (dimension > 0) {
        return false;
    }
    const ChoiceOption otherEntry = (otherDimension > 0) ? ChoiceOption() : other->getActiveEntryIfSet();
    QMutexLocker k(&_entriesMutex);
    const bool changed = (_currentEntry.id != otherEntry.id);
    _currentEntry = otherEntry;

    return changed;
}

bool
KnobChoice::cloneMissingKeyframeOptions(KnobI* other,
                                        double offset,
                                        const RangeD* range,
                                        int dimension,
                                        int otherDimension)
{
    KnobChoice* isChoice = dynamic_cast<KnobChoice*>(other);

    if ( !isChoice || (isChoice == this) ) {
        return false;
    }
    // as cloneCurves(): every dimension, or dimension from otherDimension (dimension if -1)
    const int nDims = getDimension();
    const int firstDim = (dimension == -1) ? 0 : dimension;
    const int lastDim = (dimension == -1) ? nDims - 1 : dimension;
    std::vector<std::map<double, MissingKeyframeOption> > otherOptions;
    {
        // other's lock only, then this one's (as Curve::clone()): locking both could deadlock
        QMutexLocker k(&isChoice->_entriesMutex);
        otherOptions = isChoice->_missingKeyframeOptions;
    }
    bool changed = false;
    QMutexLocker k(&_entriesMutex);
    for (int dim = firstDim; dim <= lastDim && dim < nDims; ++dim) {
        const int otherDim = (dimension == -1) ? dim : ( (otherDimension == -1) ? dimension : otherDimension );
        std::map<double, MissingKeyframeOption> options;
        if ( otherDim < (int)otherOptions.size() ) {
            const std::map<double, MissingKeyframeOption>& from = otherOptions[otherDim];
            for (std::map<double, MissingKeyframeOption>::const_iterator it = from.begin(); it != from.end(); ++it) {
                // the range is in other's times (Curve::clone())
                if ( range && ( (it->first < range->min) || (it->first > range->max) ) ) {
                    continue;
                }
                // (the load of other keeps it, not this knob's: MissingKeyframeOption::provisional)
                if (it->second.provisional) {
                    continue;
                }
                MissingKeyframeOption& option = options[it->first + offset];
                option = it->second;
                option.warnAtLoadEnd = false; // (the load of other warns)
            }
        }
        if ( dim < (int)_missingKeyframeOptions.size() ) {
            changed |= (_missingKeyframeOptions[dim] != options);
            _missingKeyframeOptions[dim].swap(options);
        } else if ( !options.empty() ) {
            _missingKeyframeOptions.resize(dim + 1);
            _missingKeyframeOptions[dim].swap(options);
            changed = true;
        }
    }

    return changed;
}

void
KnobChoice::keyframeSet_virtual(int dimension,
                                double time)
{
    // a keyframe that the user, Python or the plug-in sets has that value, even the default; a restoration (the load,
    // remapKeyframeOptions(), setKeyframeOfMissingOption()) keeps the option of the keyframe
    if (_restoringValue) {
        return;
    }
    QMutexLocker k(&_entriesMutex);
    eraseMissingKeyframeOption_locked(dimension, time);
}

void
KnobChoice::keyframeRemoved_virtual(int dimension,
                                    double time)
{
    QMutexLocker k(&_entriesMutex);
    eraseMissingKeyframeOption_locked(dimension, time);
}

void
KnobChoice::animationRemoved_virtual(int dimension)
{
    QMutexLocker k(&_entriesMutex);
    if ( dimension < (int)_missingKeyframeOptions.size() ) {
        _missingKeyframeOptions[dimension].clear();
    }
}

void
KnobChoice::keyframeMoved_virtual(int dimension,
                                  double oldTime,
                                  const KeyFrame& newKey)
{
    QMutexLocker k(&_entriesMutex);
    if ( dimension >= (int)_missingKeyframeOptions.size() ) {
        return;
    }
    std::map<double, MissingKeyframeOption>& missing = _missingKeyframeOptions[dimension];
    const std::map<double, MissingKeyframeOption>::iterator found = missing.find(oldTime);
    if ( found == missing.end() ) {
        // no keyframe was at the new time (the curve doesn't move a keyframe onto another one)
        missing.erase( newKey.getTime() );

        return;
    }
    MissingKeyframeOption option = found->second;
    missing.erase(found);
    if ( option.index == (int)newKey.getValue() ) {
        // moved, or transformed without changing its value: it keeps its option
        missing[newKey.getTime()] = option;
    } else {
        missing.erase( newKey.getTime() );
    }
}

void
KnobChoice::keyframesCloned_virtual(int dimension,
                                    const Curve& curve)
{
    // a keyframe that the new curve has at the same time, with the same index, keeps its option (e.g. the keyframes
    // that an undo did not change); the others lose it, as when they are set (setKeyframeOptionIDs() gives an undo
    // the options of its keyframes back)
    const KeyFrameSet keys = curve.getKeyFrames_mt_safe();
    QMutexLocker k(&_entriesMutex);

    if ( dimension >= (int)_missingKeyframeOptions.size() ) {
        return;
    }
    std::map<double, MissingKeyframeOption>& missing = _missingKeyframeOptions[dimension];
    for (std::map<double, MissingKeyframeOption>::iterator it = missing.begin(); it != missing.end(); ) {
        const KeyFrameSet::const_iterator key = keys.find( KeyFrame(it->first, 0.) );
        if ( ( key != keys.end() ) && ( (int)key->getValue() == it->second.index ) ) {
            ++it;
        } else {
            missing.erase(it++);
        }
    }
}


void
KnobChoice::onInternalValueChanged(int dimension,
                                   double time,
                                   ViewSpec /*view*/)
{
    // the active entry is the one of the first dimension (a view pair has two, OfxViewPairInstance)
    if (dimension > 0) {
        return;
    }
    // by-pass any master/slave link here
    int index = getValueAtTime(time, dimension, ViewSpec::current(), true, true);
    QMutexLocker k(&_entriesMutex);

    if (!_restoringValue) {
        // a value that the load didn't set (the user, Python, the plug-in): the saved option of
        // eOptionRestorationSavedIndex must not replace it when the plug-in sets other options
        _savedOptionID.clear();
    }

    if ( (_optionRestoration == eOptionRestorationIndex) && !_entries.empty() &&
         ( (index < 0) || ( index >= (int)_entries.size() ) ) ) {
        // an index that is not an option is shown as the first option, as it is read
        index = 0;
    }
    if ( (index >= 0) && ( index < (int)_entries.size() ) ) {
        _currentEntry = _entries[index];
    }
}

int
KnobChoice::optionIndexOrFirst(int index) const
{
    QMutexLocker k(&_entriesMutex);

    return ( (index >= 0) && ( index < (int)_entries.size() ) ) ? index : 0;
}

void
KnobChoice::setKeepsValueOfMissingOption(bool keep)
{
    QMutexLocker k(&_entriesMutex);

    _keepsValueOfMissingOption = keep;
}

void
KnobChoice::keepKeyframeIndex(int dimension,
                              double time)
{
    const CurvePtr curve = getCurve(ViewIdx(0), dimension, true);
    KeyFrame key;
    if ( !curve || !curve->getKeyFrameWithTime(time, &key) ) {
        return;
    }
    QMutexLocker k(&_entriesMutex);
    // no option: remapKeyframeOptions() keeps the index (keyframeOptionID_locked())
    setMissingKeyframeOption_locked(dimension, time, std::string(), (int)key.getValue(), false, false);
    _hasKeptKeyframeIndices = true;
}

void
KnobChoice::selectOptionAtKeptValue(bool onceOptionsSet)
{
    {
        // nothing to do for almost every menu, on each refresh of the node's metadata
        QMutexLocker k(&_entriesMutex);
        if (!_keepsValueOfMissingOption && !_hasKeptKeyframeIndices) {
            return;
        }
        if (onceOptionsSet && !_optionsSetWithInputsConnected) {
            // the plug-in hasn't set the options of the connected inputs yet: it may in another action (e.g. when it
            // is told of the new input, after this refresh), and the kept indices are into those options
            return;
        }
    }
    if ( hasUnconnectedInput() ) {
        return;
    }
    // read before locking _entriesMutex (they lock the values)
    const int defaultIndex = getDefaultValue(0);
    const int value = isAnimated(0) ? -1 : getValue();
    int replacement = -1;
    std::vector<std::pair<std::pair<int, double>, int> > keyReplacements; // ((dimension, time), index)
    {
        QMutexLocker k(&_entriesMutex);
        _optionsSetWithInputsConnected = false;
        if (_hasKeptKeyframeIndices) {
            // the keyframes whose index was kept (keepKeyframeIndex(), forgetSavedOption()) follow their options
            // again; an index that is not an option gets the default, as at a load (#2486)
            _hasKeptKeyframeIndices = false;
            for (std::size_t dim = 0; dim < _missingKeyframeOptions.size(); ++dim) {
                std::map<double, MissingKeyframeOption>& missing = _missingKeyframeOptions[dim];
                for (std::map<double, MissingKeyframeOption>::iterator it = missing.begin(); it != missing.end(); ) {
                    if ( it->second.id.empty() && !it->second.provisional ) {
                        if ( !_entries.empty() && !isOption_locked(it->second.index) ) {
                            keyReplacements.push_back( std::make_pair( std::make_pair( (int)dim, it->first ),
                                                                       replacementIndex_locked(defaultIndex, NULL) ) );
                        }
                        missing.erase(it++);
                    } else {
                        ++it;
                    }
                }
            }
        }
        if (_keepsValueOfMissingOption) {
            _keepsValueOfMissingOption = false;
            if ( !isActiveEntryPresentInEntries_locked() && (value >= 0) && !_entries.empty() ) {
                if ( isOption_locked(value) ) {
                    // a menu whose options come from its inputs (a layer menu); a menu with fixed options keeps the
                    // option that the plug-in removed, as Natron 2.5 did, which a later version of the plug-in may
                    // add again
                    if (!_fixedOptions) {
                        _currentEntry = _entries[value];
                    }
                } else {
                    // a kept value that is not an option, which the plug-in would read: the default, as at a load
                    // (#2486)
                    replacement = replacementIndex_locked(defaultIndex, NULL);
                }
            }
        }
    }
    if ( (replacement < 0) && keyReplacements.empty() ) {
        return;
    }
    // a restoration, as findAndSetOldChoice(): no instance-changed action
    RestoringValueScope restoring(this);
    blockValueChanges();
    const KnobChanges_RAII changes( getHolder() );
    if (replacement >= 0) {
        setValue(replacement);
    }
    for (std::size_t i = 0; i < keyReplacements.size(); ++i) {
        setValueAtTime(keyReplacements[i].first.second, keyReplacements[i].second, ViewSpec::all(), keyReplacements[i].first.first);
    }
    unblockValueChanges();
}

void
KnobChoice::findAndSetOldChoice()
{
    if (_optionRestoration == eOptionRestorationIndex) {
        // the value is an index, which the owner remaps (OfxParamToKnob::onProjectViewsChanged()): only the
        // active entry follows the new options
        const int index = getValue();
        QMutexLocker k(&_entriesMutex);
        if ( _entries.empty() ) {
            _currentEntry = ChoiceOption();
        } else {
            _currentEntry = _entries[( (index >= 0) && ( index < (int)_entries.size() ) ) ? index : 0];
        }

        return;
    }

    int found = -1;
    // read the default before locking _entriesMutex (it locks the values)
    const int defaultIndex = getDefaultValue(0);
    // an animated value is its keyframes, which stay as they are: setValue() would set one at the current frame; only
    // the active entry follows the new options
    const bool animated = isAnimated(0);
    // the missing option that stays the active entry, if the value becomes the default
    ChoiceOption missing;
    // the plug-in sets the options of the connected inputs: selectOptionAtKeptValue() may follow
    const bool inputsConnected = !hasUnconnectedInput();
    {
        QMutexLocker k(&_entriesMutex);

        if (inputsConnected) {
            _optionsSetWithInputsConnected = true;
        }
        if ( !_currentEntry.id.empty() ) {
            ChoiceOption matched;
            // exactly: an option that the plug-in appends later, when it rebuilds its options one at a time, is
            // selected again, not one whose ID differs by case only
            found = matchOption_locked(_currentEntry.id, &matched, false);
            if (found != -1) {
                _currentEntry = matched;
            } else if (_keepsValueOfMissingOption) {
                // a menu of a project of Natron 2.5 or older (setKeepsValueOfMissingOption()), as in Natron 2.5: the
                // value stays, and the plug-in reads the option at it; the missing option stays the active entry,
                // which the next options may have (a plug-in may set them one at a time), until the plug-in has set
                // the options of its connected inputs (selectOptionAtKeptValue())
            } else if ( !_entries.empty() ) {
                // The selected option is not in the new options: the value is the default (or the first option), as
                // for a StrChoice param, so that the plug-in doesn't read the option that is now at the old index
                // (#2624). The option stays the active entry, so that it is selected again if the plug-in adds it
                // (e.g. while it rebuilds its options one at a time, or a layer menu whose input gets the layer
                // back), and the menu shows it as missing otherwise.
                found = replacementIndex_locked(defaultIndex, NULL);
                missing = _currentEntry;
            }
        }
    }
    if ( (found != -1) && !animated ) {
        // Make sure we don't call knobChanged if we found the value
        RestoringValueScope restoring(this);
        blockValueChanges();
        const KnobChanges_RAII changes( getHolder() );
        setValue(found);
        unblockValueChanges();
    }
    if (animated) {
        // the menu shows the option at the current frame, which the render gets (remapKeyframeOptions() ran first): a
        // keyframe whose option is missing shows the option that it has meanwhile, as after a frame change or a load
        const int index = getValue();
        QMutexLocker k(&_entriesMutex);
        if ( (index >= 0) && ( index < (int)_entries.size() ) ) {
            _currentEntry = _entries[index];
        }
    } else if ( !missing.id.empty() ) {
        // setValue() made the default the active entry (onInternalValueChanged())
        QMutexLocker k(&_entriesMutex);
        _currentEntry = missing;
    }
}

bool
KnobChoice::keyframesFollowOptionIDs() const
{
    return (_optionRestoration == eOptionRestorationExactIDOrDefault) || (_optionRestoration == eOptionRestorationMatch);
}

CurvePtr
KnobChoice::keyframeCurve(int dim) const
{
    KnobHolder* holder = getHolder();
    if ( holder && !holder->isSetValueCurrentlyPossible() ) {
        // the sets are queued (a render): the GUI curve has their keyframes (addQueuedKeyFrameToGuiCurve())
        const CurvePtr guiCurve = guiCurveForQueuedKeys(ViewIdx(0), dim);
        if (guiCurve) {
            return guiCurve->isAnimated() ? guiCurve : CurvePtr();
        }
    }

    return isAnimated(dim) ? getCurve(ViewIdx(0), dim, true) : CurvePtr();
}

void
KnobChoice::remapKeyframeOptions(const std::vector<ChoiceOption>& oldEntries,
                                 bool isEdit)
{
    // read the default before locking _entriesMutex (it locks the values)
    const int defaultIndex = getDefaultValue(0);
    // The active entry as it is (empty if the menu was never set), restored below. Not getActiveEntry(): restored, the
    // option at the value's index, among the new options, would become the active entry, a missing option that the
    // project files save (e.g. Shuffle's layer menu, "none" before its inputs are connected).
    ChoiceOption active;
    {
        QMutexLocker k(&_entriesMutex);
        active = _currentEntry;
    }
    std::vector<int> changedDims;

    for (int dim = 0; dim < getDimension(); ++dim) {
        const CurvePtr curve = keyframeCurve(dim);
        if (!curve) {
            continue;
        }
        // This is a restoration, not an edit: the curves get the new indices at once, even during a render, where a
        // set would be queued and the next change of the options (a plug-in may rebuild them one at a time) would read
        // the old indices. During a render, the main thread's curve is the GUI curve, which the internal curve gets
        // when the render ends (dequeueValuesSet()); the keyframes that the internal curve has get them now too.
        const CurvePtr internalCurve = getCurve(ViewIdx(0), dim, true);
        const bool onGuiCurve = (curve != internalCurve);
        bool dimChanged = false;
        const KeyFrameSet keys = curve->getKeyFrames_mt_safe();
        for (KeyFrameSet::const_iterator it = keys.begin(); it != keys.end(); ++it) {
            const double time = it->getTime();
            const int old = (int)it->getValue();
            int index = old;
            {
                QMutexLocker k(&_entriesMutex);
                // the option of the keyframe: the option that it keeps, or its option in oldEntries
                const std::string optionID = keyframeOptionID_locked(dim, time, old, oldEntries);
                if ( optionID.empty() ) {
                    // an index that was not an option keeps it
                    continue;
                }
                index = matchOption_locked(optionID, NULL, false); // exactly, as findAndSetOldChoice()
                if (index >= 0) {
                    eraseMissingKeyframeOption_locked(dim, time);
                } else {
                    // missing: the default, as the value (findAndSetOldChoice()), or the first option, or the same
                    // index while there are no options; the keyframe keeps its option, which it gets again if the
                    // plug-in adds it (a plug-in may rebuild its options one at a time). A keyframe that the load
                    // keeps until it has finished keeps its saved index meanwhile (the options may come later), and
                    // gets the default then, with a warning (forgetSavedOption()).
                    const bool heldToLoadEnd = defaultAtLoadEnd_locked(dim, time);
                    index = heldToLoadEnd ? -1 : replacementIndex_locked(defaultIndex, NULL);
                    if (index < 0) {
                        index = old;
                    }
                    const bool atLoadEnd = (index == old) && heldToLoadEnd;
                    setMissingKeyframeOption_locked(dim, time, optionID, index, atLoadEnd, atLoadEnd);
                }
            }
            if (index != old) {
                KeyFrame key(*it);
                key.setValue(index);
                curve->addKeyFrame(key);
                KeyFrame internalKey;
                if ( onGuiCurve && internalCurve->getKeyFrameWithTime(time, &internalKey) ) {
                    internalCurve->addKeyFrame(key);
                }
                dimChanged = true;
            }
        }
        if (dimChanged) {
            if (onGuiCurve) {
                // the internal curve gets the GUI curve when the render ends, with the queued keyframes
                setGuiCurveHasChanged(ViewIdx(0), dim, true);
                if (_signalSlotHandler) {
                    _signalSlotHandler->s_redrawGuiCurve(eCurveChangeReasonInternal, ViewIdx(0), dim);
                }
            } else {
                guiCurveCloneInternalCurve(eCurveChangeReasonInternal, ViewIdx(0), dim, eValueChangedReasonNatronInternalEdited);
            }
            changedDims.push_back(dim);
        }
    }
    if ( changedDims.empty() ) {
        return;
    }
    const double now = getCurrentTime();
    if (isEdit) {
        // an undo or a paste: one change, as a set, which also makes the option at the current time the active entry
        KnobChanges_RAII changes( getHolder() );
        for (std::size_t i = 0; i < changedDims.size(); ++i) {
            evaluateValueChange(changedDims[i], now, ViewIdx(0), eValueChangedReasonNatronInternalEdited);
        }
        changes.end();

        return;
    }
    {
        // the plug-in set the options: it gets no instance-changed action for the values that follow them
        RestoringValueScope restoring(this);
        blockValueChanges();
        const KnobChanges_RAII changes( getHolder() );
        for (std::size_t i = 0; i < changedDims.size(); ++i) {
            evaluateValueChange(changedDims[i], now, ViewIdx(0), eValueChangedReasonNatronInternalEdited);
        }
        unblockValueChanges();
    }
    // evaluateValueChange() made the option at the current time the active entry (findAndSetOldChoice() sets it next)
    QMutexLocker k(&_entriesMutex);
    _currentEntry = active;
}

std::string
KnobChoice::keyframeOptionID_locked(int dim,
                                    double time,
                                    int index,
                                    const std::vector<ChoiceOption>& entries) const
{
    if ( dim < (int)_missingKeyframeOptions.size() ) {
        const std::map<double, MissingKeyframeOption>& missing = _missingKeyframeOptions[dim];
        const std::map<double, MissingKeyframeOption>::const_iterator found = missing.find(time);
        if ( ( found != missing.end() ) && (found->second.index == index) ) {
            return found->second.id;
        }
    }

    return ( (index >= 0) && ( index < (int)entries.size() ) ) ? entries[index].id : std::string();
}

void
KnobChoice::setMissingKeyframeOption_locked(int dim,
                                            double time,
                                            const std::string& optionID,
                                            int index,
                                            bool provisional,
                                            bool defaultAtLoadEnd)
{
    if ( (int)_missingKeyframeOptions.size() <= dim ) {
        _missingKeyframeOptions.resize(dim + 1);
    }
    MissingKeyframeOption& missing = _missingKeyframeOptions[dim][time];
    missing.id = optionID;
    missing.index = index;
    missing.provisional = provisional;
    missing.defaultAtLoadEnd = defaultAtLoadEnd;
}

void
KnobChoice::eraseMissingKeyframeOption_locked(int dim,
                                              double time)
{
    if ( dim < (int)_missingKeyframeOptions.size() ) {
        _missingKeyframeOptions[dim].erase(time);
    }
}

std::vector<int>
KnobChoice::validDisplayOrder(const std::vector<int>& displayOrder,
                              std::size_t nEntries)
{
    if ( displayOrder.size() != nEntries ) {
        return std::vector<int>();
    }
    std::vector<bool> seen(nEntries, false);
    bool identity = true;
    for (std::size_t k = 0; k < nEntries; ++k) {
        const int index = displayOrder[k];
        if ( (index < 0) || ( index >= (int)nEntries ) || seen[index] ) {
            return std::vector<int>();
        }
        seen[index] = true;
        identity = identity && ( index == static_cast<int>(k) );
    }
    if (identity) {
        // the natural order: OFX 1.5.1's default kOfxParamPropChoiceOrder, 0..n-1, is not an order set by
        // the plug-in (#1898)
        return std::vector<int>();
    }

    return displayOrder;
}

bool
KnobChoice::populateChoices(const std::vector<ChoiceOption> &entries,
                            const std::vector<int>& displayOrder)
{
    bool hasChanged = false;
    std::vector<ChoiceOption> oldEntries;
    {
        QMutexLocker l(&_entriesMutex);
        oldEntries.swap(_entries);
        _entries = entries;
        _displayOrder = validDisplayOrder( displayOrder, entries.size() );
        forgetMissingOptionAppendedAtLoad_locked();
        for (std::size_t i = 0; i < _entries.size(); ++i) {

            // The ID cannot be empty, this is the only way to uniquely identify the choice.
            assert(!_entries[i].id.empty());

            // If the label is not set, use the ID
            if (_entries[i].label.empty()) {
                _entries[i].label = _entries[i].id;
            }
        }
        hasChanged = true;

    }

    /*
       Try to restore the last choice.
     */
    if (hasChanged) {
        // the keyframes first: the active entry of an animated param is the option at the current frame
        if ( keyframesFollowOptionIDs() ) {
            remapKeyframeOptions(oldEntries);
        }
        findAndSetOldChoice();

        if (_signalSlotHandler) {
            _signalSlotHandler->s_helpChanged();
        }
        Q_EMIT populated();
    }

    return hasChanged;
} // KnobChoice::populateChoices

void
KnobChoice::resetChoices()
{
    std::vector<ChoiceOption> oldEntries;
    {
        QMutexLocker l(&_entriesMutex);
        oldEntries.swap(_entries);
        _displayOrder.clear();
        forgetMissingOptionAppendedAtLoad_locked();
    }
    if ( keyframesFollowOptionIDs() ) {
        // the keyframes keep their options, for the options that the plug-in adds next
        remapKeyframeOptions(oldEntries);
    }
    findAndSetOldChoice();
    if (_signalSlotHandler) {
        _signalSlotHandler->s_helpChanged();
    }
    Q_EMIT entriesReset();
}

void
KnobChoice::appendChoice(const ChoiceOption& entry)
{
    std::vector<ChoiceOption> oldEntries;
    {
        QMutexLocker l(&_entriesMutex);
        oldEntries = _entries;
        _entries.push_back(entry);
        // (the option that the load appended is one of the options now: the plug-in appends its own after it)
        forgetMissingOptionAppendedAtLoad_locked();
        if ( !_displayOrder.empty() ) {
            _displayOrder.push_back( (int)_entries.size() - 1 );
        }
        ChoiceOption& opt = _entries.back();

        // If label is empty, set to the option id
        if (opt.label.empty()) {
            opt.label = opt.id;
        }
    }

    if ( keyframesFollowOptionIDs() ) {
        // a keyframe that keeps the option gets it
        remapKeyframeOptions(oldEntries);
    }
    findAndSetOldChoice();
    if (_signalSlotHandler) {
        _signalSlotHandler->s_helpChanged();
    }
    Q_EMIT entryAppended();
}

std::vector<ChoiceOption>
KnobChoice::getEntries_mt_safe() const
{
    QMutexLocker l(&_entriesMutex);

    return _entries;
}

void
KnobChoice::setDisplayOrder(const std::vector<int>& displayOrder)
{
    {
        QMutexLocker l(&_entriesMutex);
        std::vector<int> order = validDisplayOrder( displayOrder, _entries.size() );
        if (order == _displayOrder) {
            return;
        }
        _displayOrder.swap(order);
    }
    Q_EMIT populated();
}

std::vector<int>
KnobChoice::getExplicitDisplayOrder_mt_safe() const
{
    QMutexLocker l(&_entriesMutex);

    return _displayOrder;
}

std::vector<int>
KnobChoice::getDisplayOrder_mt_safe() const
{
    QMutexLocker l(&_entriesMutex);

    if ( !_displayOrder.empty() ) {
        return _displayOrder;
    }
    std::vector<int> order( _entries.size() );
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = (int)i;
    }

    return order;
}

bool
KnobChoice::isActiveEntryPresentInEntries_locked() const
{
    if ( _currentEntry.id.empty() ) {
        return true;
    }

    return std::any_of( _entries.begin(), _entries.end(), [this](const ChoiceOption& e) { return e.id == _currentEntry.id; } );
}

bool
KnobChoice::isActiveEntryPresentInEntries() const
{
    QMutexLocker k(&_entriesMutex);

    return isActiveEntryPresentInEntries_locked();
}

std::string
KnobChoice::getPendingOptionID() const
{
    // (a StrChoice param stores the enum of its value: "The host stores the string value rather than the index of the
    // option", OFX 1.5 "String-Valued Choice Parameters")
    QMutexLocker k(&_entriesMutex);

    return ( !keepsPendingOption_locked() || isActiveEntryPresentInEntries_locked() ) ? std::string() : _currentEntry.id;
}

bool
KnobChoice::keepsPendingOption_locked() const
{
    if ( (_optionRestoration == eOptionRestorationIndex) || (_optionRestoration == eOptionRestorationExactIDOrDefault) ) {
        return false;
    }

    // A menu with fixed options keeps the option at its index (setMissingOptionFromScript(), #3038), but one that has
    // no option yet keeps the option that a script set, which is pending: e.g. WriteOIIO's outputChannels, whose
    // options the encoder sets in its create instance action, and which a Python project sets before (a decoder or
    // encoder that the project creates again from the state of its node gets it, AppInstance::runPythonProjectScript())
    // So does a menu that keeps its value while its options lack the selected one, as Natron 2.5 did
    // (setKeepsValueOfMissingOption()): a layer menu of a project of Natron 2.5 whose plug-in sets its options only
    // once its input is connected keeps the described options until then, and the saved option is pending.
    return !_fixedOptions || _entries.empty() || _keepsValueOfMissingOption;
}

ChoiceOption
KnobChoice::getEntry(int v) const
{
    QMutexLocker l(&_entriesMutex);

    if ( (int)_entries.size() <= v || v < 0) {
        throw std::runtime_error( std::string("KnobChoice::getEntry: index out of range") );
    }

    return _entries[v];
}

int
KnobChoice::getNumEntries() const
{
    QMutexLocker l(&_entriesMutex);

    return (int)_entries.size();
}

void
KnobChoice::setActiveEntry(const ChoiceOption& opt)
{
    QMutexLocker l(&_entriesMutex);
    _currentEntry = opt;
}


void
KnobChoice::setMissingOptionFromScript(const ChoiceOption& option,
                                       bool appends)
{
    // read the value and the default before locking _entriesMutex (they lock the values)
    const int index = getValue();
    const int defaultIndex = getDefaultValue(0);
    const bool animated = isAnimated(0);
    QMutexLocker l(&_entriesMutex);

    if ( (_optionRestoration == eOptionRestorationSavedIndex) && isOption_locked(index) ) {
        _currentEntry = _entries[index];
        _savedOptionID = option.id;

        return;
    }
    // a plug-in that may keep the option reads it, as after an .ntp load (choiceRestoration())
    const int appended = (animated || !appends) ? -1 : appendMissingOptionAtLoad_locked(option.id, index);
    if (appended >= 0) {
        l.unlock();
        Q_EMIT entryAppended();
        setValue(appended, ViewSpec::all(), 0);
        // the appended option is the active entry, so that it is selected again when the plug-in sets its options
        // (setValue() doesn't set it while the script runs)
        l.relock();
        _currentEntry = option;

        return;
    }
    // the index that the script set before stays if it is an option (a Python project writes the saved index of the
    // .ntp file before the option, exportKnobValues()); otherwise the default (or the first option), as an .ntp load
    // gives it (choiceRestoration()), so that the plug-in doesn't read an index that is not an option (#2486)
    const int replacement = ( animated || isOption_locked(index) ) ? -1 : replacementIndex_locked(defaultIndex, NULL);
    l.unlock();
    if ( (replacement >= 0) && (replacement != index) ) {
        setValue(replacement, ViewSpec::all(), 0);
    }
    // (setValue() made the option at replacement the active entry, onInternalValueChanged())
    l.relock();
    _currentEntry = option;
    _missingAtLoad = (replacement >= 0);
}

ChoiceOption
KnobChoice::getActiveEntryIfSet() const
{
    const std::pair<int, KnobIPtr> master = getMaster(0);

    if (master.second) {
        const KnobChoice* isChoice = dynamic_cast<const KnobChoice*>( master.second.get() );
        if (isChoice) {
            return isChoice->getActiveEntryIfSet();
        }
    }
    QMutexLocker l(&_entriesMutex);

    return _currentEntry;
}

ChoiceOption
KnobChoice::getActiveEntry()
{
    std::pair<int, KnobIPtr> master = getMaster(0);

    if (master.second) {
        KnobChoice* isChoice = dynamic_cast<KnobChoice*>( master.second.get() );
        if (isChoice) {
            return isChoice->getActiveEntry();
        }
    }
    // read the value before locking _entriesMutex (it locks the values)
    const int activeIndex = getValue();
    QMutexLocker l(&_entriesMutex);

    if ( !_currentEntry.id.empty() ) {
        return _currentEntry;
    }
    // a menu that was never set: the option at its index, which doesn't become the active entry, so that the menu stays
    // at its index when the plug-in sets other options, whoever read it (findAndSetOldChoice())
    if ( (activeIndex >= 0) && ( activeIndex < (int)_entries.size() ) ) {
        return _entries[activeIndex];
    }

    return ChoiceOption();
}

std::string
KnobChoice::getHintToolTipFull() const
{
    assert( QThread::currentThread() == qApp->thread() );

    // a copy: the other mutexes (hint...) are not taken while _entriesMutex is held
    std::vector<ChoiceOption> entries;
    std::vector<int> displayOrder;
    {
        QMutexLocker l(&_entriesMutex);
        entries = _entries;
        displayOrder = _displayOrder;
    }
    int gothelp = 0;

    // list values that either have help or have label != id
    if ( !entries.empty() ) {
        assert( entries.size() == entries.size() );
        for (U32 i = 0; i < entries.size(); ++i) {
            if ( !entries.empty() && ( (entries[i].id != entries[i].label) || !entries[i].tooltip.empty() ) ) {
                ++gothelp;
            }
        }
    }

    if (gothelp > KNOBCHOICE_MAX_ENTRIES_HELP) {
        // too many entries
        gothelp = 0;
    }
    std::stringstream ss;
    if ( !getHintToolTip().empty() ) {
        ss << StrUtils::trim_copy( getHintToolTip() );
        if (gothelp) {
            // if there are per-option help strings, separate them from main hint
            ss << "\n\n";
        }
    }
    // param may have no hint but still have per-option help
    if (gothelp) {
        // in the order of the menu (kOfxParamPropChoiceOrder)
        const bool natural = ( displayOrder.size() != entries.size() );
        for (U32 k = 0; k < entries.size(); ++k) {
            const U32 i = natural ? k : (U32)displayOrder[k];
            if ( !entries[i].tooltip.empty() ) { // no help line is needed if help is unavailable for this option
                std::string entry = StrUtils::trim_copy(entries[i].label);
                std::replace_if(entry.begin(), entry.end(), ::isspace, ' ');
                if (entries[i].label != entries[i].id) {
                    entry += "  (" + entries[i].id + ")";
                }
                std::string help = StrUtils::trim_copy(entries[i].tooltip);
                std::replace_if(help.begin(), help.end(), ::isspace, ' ');
                if ( isHintInMarkdown() ) {
                    ss << "* **" << entry << "**";
                } else {
                    ss << entry;
                }
                ss << ": ";
                ss << help;
                if (k < entries.size() - 1) {
                    ss << '\n';
                }
            }
        }
    }

    return ss.str();
} // KnobChoice::getHintToolTipFull

KnobHelper::ValueChangedReturnCodeEnum
KnobChoice::setValueFromID(const std::string & value,
                              int dimension,
                              bool turnOffAutoKeying)
{
    int i;
    {
        QMutexLocker k(&_entriesMutex);
        // the active entry is the one of the first dimension
        i = matchOption_locked(value, (dimension == 0) ? &_currentEntry : NULL);
    }
    if (i >= 0) {
        return setValue(i, ViewIdx(0), dimension, turnOffAutoKeying);
    }
    /*{
        QMutexLocker k(&_entriesMutex);
        _currentEntryLabel = value;
       }
       return setValue(-1, ViewIdx(0), dimension, turnOffAutoKeying);*/
    return eValueChangedReturnCodeNothingChanged;
}

void
KnobChoice::setDefaultValueFromIDWithoutApplying(const std::string & value,
                                                    int dimension)
{
    int i;
    {
        QMutexLocker k(&_entriesMutex);
        i = matchOption_locked(value, 0);
    }
    if (i >= 0) {
        return setDefaultValueWithoutApplying(i, dimension);
    }
    throw std::runtime_error(std::string("KnobChoice::setDefaultValueFromLabel: unknown label ") + value);
}

void
KnobChoice::setDefaultValueFromID(const std::string & value,
                                     int dimension)
{
    int i;
    {
        QMutexLocker k(&_entriesMutex);
        i = matchOption_locked(value, 0);
    }
    if (i >= 0) {
        return setDefaultValue(i, dimension);
    }
    throw std::runtime_error(std::string("KnobChoice::setDefaultValueFromLabel: unknown label ") + value);
}

int
KnobChoice::matchOption_locked(const std::string& optionID,
                               ChoiceOption* matchedEntry,
                               bool caseInsensitive) const
{
    if (_optionRestoration != eOptionRestorationExactIDOrDefault) {
        // a view param (eOptionRestorationIndex) finds a view as a choice finds an option
        return choiceMatch(optionID, _entries, matchedEntry);
    }
    // the exact ID, else the only ID that differs by letter case only: a plug-in that changed the case of an option ID
    // (#2953), like the case-insensitive step of choiceMatch(), but only if one option matches
    int caseVariant = -1;
    bool ambiguous = false;
    for (std::size_t i = 0; i < _entries.size(); ++i) {
        if (_entries[i].id == optionID) {
            if (matchedEntry) {
                *matchedEntry = _entries[i];
            }

            return (int)i;
        }
        if ( caseInsensitive && StrUtils::iequals(_entries[i].id, optionID) ) {
            ambiguous = ambiguous || (caseVariant >= 0);
            caseVariant = (int)i;
        }
    }
    if ( (caseVariant < 0) || ambiguous ) {
        return -1;
    }
    if (matchedEntry) {
        *matchedEntry = _entries[caseVariant];
    }

    return caseVariant;
}

std::string
KnobChoice::getEntryID_mt_safe(int index) const
{
    QMutexLocker l(&_entriesMutex);

    return ( (index >= 0) && ( index < (int)_entries.size() ) ) ? _entries[index].id : std::string();
}

// try to match entry id first, then label
static
const std::string&
entryStr(const ChoiceOption& opt, int s)
{
    return s == 0 ? opt.id : opt.label;
}

static
bool BothAreSpaces(char lhs, char rhs) { return (lhs == rhs) && (lhs == ' '); }

// Choice restoration tries several options to restore a choice value:
// 1- exact string match, same index
// 2- exact string match, other index
// 3- exact string match before the first '\t', other index
// 4- case-insensistive string match, other index
// 5- paren/bracket-insensitive match (for WriteFFmpeg's format and codecs)
// 6- if the choice ends with " 1" try to match exactly everything before that  (for formats with PAR=1, where the PAR was removed)
// returns index if choice was matched, -1 if not matched
//#pragma message WARN("choiceMatch() should be moved into filterKnobChoiceOptionCompat().")
// TODO: choiceMatch() should be moved into filterKnobChoiceOptionCompat()
// TODO: filterKnobChoiceOptionCompat() should be used everywhere instead of choiceMatch()
int
KnobChoice::choiceMatch(const std::string& choice,
                        const std::vector<ChoiceOption>& entries,
                        ChoiceOption* matchedEntry)
{
    if (entries.size() == 0) {
        // no match

        return -1;
    }
    
    // try to match entry id first, then label
    for (int s = 0; s < 2; ++s) {
        // 2- try exact match, other index
        for (std::size_t i = 0; i < entries.size(); ++i) {
            if (entryStr(entries[i], s) == choice) {
                if (matchedEntry) {
                    *matchedEntry = entries[i];
                }
                return i;
            }
        }

        // 3- match the part before '\t' with the part before '\t'. This is for value-tab-description options such as in the WriteFFmpeg codec
        std::size_t choicetab = choice.find('\t'); // returns string::npos if no tab was found
        std::string choicemain = choice.substr(0, choicetab); // gives the entire string if no tabs were found
        for (std::size_t i = 0; i < entries.size(); ++i) {
            const ChoiceOption& entry(entries[i]);

            // There is no real reason for an id to contain a tab, but let us search for it anyway
            std::size_t entryidtab = entry.id.find('\t'); // returns string::npos if no tab was found
            std::string entryidmain = entry.id.substr(0, entryidtab); // gives the entire string if no tabs were found

            if (entryidmain == choicemain) {
                if (matchedEntry) {
                    *matchedEntry = entries[i];
                }
                return i;
            }

            // The label may contain a tab
            std::size_t entrytab = entry.label.find('\t'); // returns string::npos if no tab was found
            std::string entrymain = entry.label.substr(0, entrytab); // gives the entire string if no tabs were found

            if (entrymain == choicemain) {
                if (matchedEntry) {
                    *matchedEntry = entries[i];
                }
                return i;
            }
        }

        // 4- case-insensitive match
        for (std::size_t i = 0; i < entries.size(); ++i) {
            if ( StrUtils::iequals(entryStr(entries[i], s), choice) ) {
                if (matchedEntry) {
                    *matchedEntry = entries[i];
                }
                return i;
            }
        }

        // 5- paren/bracket-insensitive match (for WriteFFmpeg's format and codecs, parameter names "format" and "codec" in fr.inria.openfx.WriteFFmpeg)
        std::string choiceparen = choice;
        std::replace( choiceparen.begin(), choiceparen.end(), '[', '(');
        std::replace( choiceparen.begin(), choiceparen.end(), ']', ')');
        for (std::size_t i = 0; i < entries.size(); ++i) {
            std::string entryparen = entryStr(entries[i], s);
            std::replace( entryparen.begin(), entryparen.end(), '[', '(');
            std::replace( entryparen.begin(), entryparen.end(), ']', ')');

            if (choiceparen == entryparen) {
                if (matchedEntry) {
                    *matchedEntry = entries[i];
                }
                return i;
            }
        }

        // 6- handle old format strings, like "square_256  256 x 256  1":
        // - remove duplicate spaces
        // - if the choice ends with " 1" try to match exactly everything before that  (for formats with par=1, where the PAR was removed)
        // - if the choice contains " x ", try to remove one space before and after the x
        // Note: the parameter name is "outputFormat" in project serialization
        {
            bool choiceformatfound = false;
            std::string choiceformat = StrUtils::trim_copy(choice); // trim leading and trailing whitespace
            if (choiceformat != choice) {
                choiceformatfound = true;
            }
            if (choiceformat.find("  ") != std::string::npos) { // remove duplicate spaces
                std::string::iterator new_end = std::unique(choiceformat.begin(), choiceformat.end(), BothAreSpaces);
                choiceformat.erase(new_end, choiceformat.end());
                choiceformatfound = true;
            }
            if (choiceformat.find(" 1", choiceformat.size() - 2) != std::string::npos) { // remove " 1" at the end
                choiceformat.resize(choiceformat.size() - 2);
                choiceformatfound = true;
            }
            if (choiceformat.find(" x ") != std::string::npos) { // remove spaces around 'x'
                StrUtils::replace_first(choiceformat, " x ", "x");
                choiceformatfound = true;
            }
            if (choiceformatfound) {
                for (std::size_t i = 0; i < entries.size(); ++i) {
                    if (entryStr(entries[i], s) == choiceformat) {
                        if (matchedEntry) {
                            *matchedEntry = entries[i];
                        }
                        return i;

                    }
                }
            }
        }
    } // for s

    // no match
    return -1;
}

int
KnobChoice::restorationIndex_locked(int savedIndex,
                                    const std::string& optionID,
                                    ChoiceOption* matchedEntry) const
{
    if ( (savedIndex >= 0) && ( savedIndex < (int)_entries.size() ) && (_entries[savedIndex].id == optionID) ) {
        // we're lucky, entry hasn't changed
        if (matchedEntry) {
            *matchedEntry = _entries[savedIndex];
        }

        return savedIndex;
    }

    // try to find the same label at some other index
    return matchOption_locked(optionID, matchedEntry);
}

int
KnobChoice::replacementIndex_locked(int defaultIndex,
                                    MissingOptionEnum* what) const
{
    if ( _entries.empty() ) {
        return -1;
    }
    const bool isDefault = isOption_locked(defaultIndex);
    if (what) {
        *what = isDefault ? eMissingOptionUsingDefault : eMissingOptionUsingFirst;
    }

    return isDefault ? defaultIndex : 0;
}

int
KnobChoice::choiceRestorationId(KnobChoice* knob,
                                const std::string &optionID)
{
    assert(knob);

    int serializedIndex = knob->getValue();
    if (_optionRestoration == eOptionRestorationIndex) {
        // the saved index (choiceRestoration() restores every dimension, restoreIndices())
        return serializedIndex;
    }

    QMutexLocker k(&_entriesMutex);
    if (_optionRestoration == eOptionRestorationSavedIndex) {
        // the saved index if it is an option, whatever its text now; else the match of the saved option. The plug-in
        // may set other options when it creates its instance: the saved option is kept until then
        // (restoreSavedOption()).
        _savedOptionID = optionID;
        if ( isOption_locked(serializedIndex) ) {
            _currentEntry = _entries[serializedIndex];

            return serializedIndex;
        }
    }

    return restorationIndex_locked(serializedIndex, optionID, &_currentEntry);
}

int
KnobChoice::uniqueLabelIndex_mt_safe(const std::string& label) const
{
    QMutexLocker k(&_entriesMutex);
    int found = -1;

    for (std::size_t i = 0; i < _entries.size(); ++i) {
        if (_entries[i].label == label) {
            if (found >= 0) {
                // two options have this label: neither is the saved one for sure
                return -1;
            }
            found = (int)i;
        }
    }

    return found;
}

void
KnobChoice::restoreSavedOption()
{
    QMutexLocker k(&_entriesMutex);

    if ( !_savedOptionID.empty() ) {
        _currentEntry = ChoiceOption(_savedOptionID);
    }
}

std::string
KnobChoice::getSavedOptionID() const
{
    QMutexLocker k(&_entriesMutex);

    return _savedOptionID;
}

bool
KnobChoice::forgetSavedOption(bool removeAppendedOption)
{
    // first: the value may change
    const bool changed = removeAppendedOption && removeMissingOptionAppendedAtLoad();
    // read the default before locking _entriesMutex (it locks the values)
    const int defaultIndex = getDefaultValue(0);
    // the keyframes whose saved option is still missing: they get the default, as at the load of a removed option
    // (restoreKeyframeOptions())
    struct Replaced
    {
        int dim = 0;
        double time = 0.;
        std::string optionID;
        int saved = -1;
        int index = 0;
        MissingOptionEnum what = eMissingOptionUsingDefault;
        ChoiceOption used;
        bool warnOnly = false; // the keyframe already has the replacement
    };
    std::vector<Replaced> replaced;
    std::vector<std::pair<int, double> > kept; // (dimension, time)
    // the value (read before locking _entriesMutex, as the default), if the load replaced a missing active entry by
    // the default, or the first option, and the options are fixed: the option was removed, a warning, as for the
    // keyframes (the options of another menu may still come, e.g. the layers of an input)
    const int value = isAnimated(0) ? -1 : getValue();
    std::string missingOption;
    ChoiceOption used;
    // the option may come with an input that is not connected (#3152): the warnings say so, as for the keyframes whose
    // warning waited for the end of the load (restoreKeyframeOptions()); not for a StrChoice param, whose options are
    // the plug-in's
    const bool inputNotConnected = (_optionRestoration != eOptionRestorationExactIDOrDefault) && hasUnconnectedInput();
    {
        QMutexLocker k(&_entriesMutex);

        _savedOptionID.clear();
        if ( _missingAtLoad && _fixedOptions && isOption_locked(value) && !isActiveEntryPresentInEntries_locked() ) {
            missingOption = _currentEntry.id;
            used = _entries[value];
        }
        _missingAtLoad = false;
        for (std::size_t dim = 0; dim < _missingKeyframeOptions.size(); ++dim) {
            std::map<double, MissingKeyframeOption>& missing = _missingKeyframeOptions[dim];
            for (std::map<double, MissingKeyframeOption>::iterator it = missing.begin(); it != missing.end(); ) {
                MissingKeyframeOption& option = it->second;
                if (option.warnAtLoadEnd) {
                    // the load gave the keyframe the default (restoreKeyframeOptions()), and its option is still
                    // missing (it would have no entry if the plug-in had set it since): the warning
                    option.warnAtLoadEnd = false;
                    if ( isOption_locked(option.index) ) {
                        Replaced r;
                        r.dim = (int)dim;
                        r.time = it->first;
                        r.optionID = option.id;
                        r.index = option.index;
                        r.what = (option.index == defaultIndex) ? eMissingOptionUsingDefault : eMissingOptionUsingFirst;
                        r.used = _entries[option.index];
                        r.warnOnly = true;
                        replaced.push_back(r);
                    }
                }
                if (!option.provisional) {
                    ++it;
                } else if (option.defaultAtLoadEnd) {
                    // the keyframe keeps its option, which it gets if the plug-in adds it; with no options, its index
                    option.provisional = option.defaultAtLoadEnd = false;
                    if ( !_entries.empty() ) {
                        Replaced r;
                        r.dim = (int)dim;
                        r.time = it->first;
                        r.optionID = option.id;
                        r.saved = option.index;
                        r.index = replacementIndex_locked(defaultIndex, &r.what);
                        r.used = _entries[r.index];
                        option.index = r.index;
                        replaced.push_back(r);
                    }
                    ++it;
                } else if ( option.id.empty() && inputNotConnected && isOption_locked(option.index) ) {
                    // a keyframe of an older file, without its option ID, on a node whose input is not connected:
                    // its index is into the options for the connected inputs, which it keeps until they come, as
                    // Natron 2.5 kept it (keepKeyframeIndex(), selectOptionAtKeptValue()); an index that is not an
                    // option gets the default now (#2486), below
                    option.provisional = false;
                    _hasKeptKeyframeIndices = true;
                    ++it;
                } else {
                    if ( option.id.empty() ) {
                        // a keyframe of an older file, without its option ID, which kept its saved index for the
                        // options that the plug-in sets while the node loads: the default if it is still not an
                        // option (#2486), below
                        kept.push_back( std::make_pair( (int)dim, it->first ) );
                    }
                    missing.erase(it++);
                }
            }
        }
    }
    for (std::size_t i = 0; i < kept.size(); ++i) {
        const int dim = kept[i].first;
        const double time = kept[i].second;
        const CurvePtr curve = getCurve(ViewIdx(0), dim, true);
        KeyFrame key;
        if ( !curve || !curve->getKeyFrameWithTime(time, &key) ) {
            continue;
        }
        Replaced r;
        r.dim = dim;
        r.time = time;
        r.saved = (int)key.getValue();
        {
            QMutexLocker k(&_entriesMutex);
            if ( _entries.empty() || isOption_locked(r.saved) ) {
                continue;
            }
            r.index = replacementIndex_locked(defaultIndex, &r.what);
            r.used = _entries[r.index];
        }
        replaced.push_back(r);
    }
    for (std::size_t i = 0; i < replaced.size(); ++i) {
        if (!replaced[i].warnOnly) {
            // a restoration: the keyframe keeps its option (keyframeSet_virtual()), and the plug-in gets no
            // instance-changed action for it (as remapKeyframeOptions())
            RestoringValueScope restoring(this);
            blockValueChanges();
            setValueAtTime(replaced[i].time, replaced[i].index, ViewSpec::all(), replaced[i].dim);
            unblockValueChanges();
        }
        warnMissingKeyframeOption(replaced[i].time, replaced[i].optionID, replaced[i].saved, replaced[i].what, replaced[i].used,
                                  inputNotConnected);
    }
    if ( !missingOption.empty() ) {
        warnMissingOption(missingOption, (value == defaultIndex) ? eMissingOptionUsingDefault : eMissingOptionUsingFirst, used,
                          inputNotConnected);
    }

    return changed;
}

int
KnobChoice::appendMissingOptionAtLoad_locked(const std::string& optionID,
                                             int savedIndex)
{
    if ( !_appendsMissingOptionAtLoad || (_optionRestoration != eOptionRestorationMatch) || optionID.empty() ) {
        return -1;
    }
    if (_missingOptionAppendedAtLoad) {
        // a script that sets the option again: the option that it appended, not another one
        return (_entries.back().id == optionID) ? (int)_entries.size() - 1 : -1;
    }
    // the saved file has the ID of the option, not its label
    _entries.push_back( ChoiceOption(optionID, optionID, std::string()) );
    const int index = (int)_entries.size() - 1;
    if ( !_displayOrder.empty() ) {
        _displayOrder.push_back(index);
    }
    _missingOptionAppendedAtLoad = true;
    _savedIndexAtLoad = savedIndex;

    return index;
}

bool
KnobChoice::hasMissingOptionAppendedAtLoad() const
{
    QMutexLocker k(&_entriesMutex);

    return _missingOptionAppendedAtLoad;
}

bool
KnobChoice::removeMissingOptionAppendedAtLoad()
{
    // read the value and the default before locking _entriesMutex (they lock the values)
    const int value = getValue();
    const int defaultIndex = getDefaultValue(0);
    int replacement = -1;
    ChoiceOption missing;
    {
        QMutexLocker k(&_entriesMutex);
        if (!_missingOptionAppendedAtLoad) {
            return false;
        }
        const int savedIndex = _savedIndexAtLoad;
        forgetMissingOptionAppendedAtLoad_locked();
        if (!_fixedOptions) {
            // the host may add options (kNatronOfxParamPropChoiceHostCanAddOptions), or the plug-in set its own options
            // before a script appended it (setMissingOptionFromScript()) and has not set them since: it stays one of
            // the options, as the plug-in keeps it, until the plug-in sets them again
            return false;
        }
        // the options of the describe, which the plug-in didn't replace (it set none on the instance during the load):
        // the value as without the appended option
        const int appended = (int)_entries.size() - 1;
        missing = _entries.back();
        _entries.pop_back();
        if ( !_displayOrder.empty() ) {
            _displayOrder.erase( std::remove( _displayOrder.begin(), _displayOrder.end(), appended ), _displayOrder.end() );
            _displayOrder = validDisplayOrder( _displayOrder, _entries.size() );
        }
        if (value == appended) {
            // the value as when the load doesn't append the option: a saved index that is an option stays, as in
            // Natron 2.5 ("the host should only store the index"); otherwise the default, with a warning
            // (forgetSavedOption())
            if ( isOption_locked(savedIndex) ) {
                replacement = savedIndex;
            } else {
                replacement = replacementIndex_locked(defaultIndex, NULL);
                _missingAtLoad = (replacement >= 0);
            }
        }
    }
    if (replacement >= 0) {
        // a restoration, as findAndSetOldChoice()
        RestoringValueScope restoring(this);
        blockValueChanges();
        const KnobChanges_RAII changes( getHolder() );
        setValue(replacement);
        unblockValueChanges();
    }
    {
        // setValue() made the option at replacement the active entry (onInternalValueChanged()): the missing option
        // stays the active entry
        QMutexLocker k(&_entriesMutex);
        if (replacement >= 0) {
            _currentEntry = ChoiceOption(missing.id);
        }
    }
    if (_signalSlotHandler) {
        _signalSlotHandler->s_helpChanged();
    }
    Q_EMIT populated();

    return (replacement >= 0);
}

bool
KnobChoice::hasUnconnectedInput() const
{
    const EffectInstance* effect = dynamic_cast<const EffectInstance*>( getHolder() );
    const NodePtr node = effect ? effect->getNode() : NodePtr();

    if (!node) {
        return false;
    }
    // an optional input (e.g. the A input of a Merge, which is often left empty) doesn't count: a menu that follows
    // an input follows a required one. While the effect is created (the menus of an OpenFX plug-in are populated as
    // its parameters are made, populateChoices()), the inputs don't exist yet, and none is connected.
    const bool inputsExist = node->areInputsInitialized();
    for (int i = 0; i < node->getNInputs(); ++i) {
        if ( !effect->isInputMask(i) && !effect->isInputOptional(i) && ( !inputsExist || !node->getInput(i) ) ) {
            return true;
        }
    }

    return false;
}

bool
KnobChoice::defaultAtLoadEnd_locked(int dim,
                                    double time) const
{
    if ( dim >= (int)_missingKeyframeOptions.size() ) {
        return false;
    }
    const std::map<double, MissingKeyframeOption>::const_iterator found = _missingKeyframeOptions[dim].find(time);

    return ( found != _missingKeyframeOptions[dim].end() ) && found->second.defaultAtLoadEnd;
}

int
KnobChoice::matchOption_mt_safe(const std::string& optionID) const
{
    QMutexLocker k(&_entriesMutex);

    return matchOption_locked(optionID, 0);
}

// the text that the menu shows for an option
static QString
optionLabel(const ChoiceOption& option)
{
    return QString::fromUtf8( ( option.label.empty() ? option.id : option.label ).c_str() );
}

void
KnobChoice::warnMissingOption(const std::string& optionID,
                              MissingOptionEnum what,
                              const ChoiceOption& used,
                              bool inputNotConnected) const
{
    QString format;
    switch (what) {
    case eMissingOptionUsingDefault:
        format = inputNotConnected ? tr("Warning: parameter \"%1\" (%2): the option \"%3\" is not available while an input is not connected, using the default \"%4\".")
                 : tr("Warning: parameter \"%1\" (%2): the option \"%3\" does not exist, using the default \"%4\".");
        break;
    case eMissingOptionUsingFirst:
        format = inputNotConnected ? tr("Warning: parameter \"%1\" (%2): the option \"%3\" is not available while an input is not connected, and neither is the default: using the first option \"%4\".")
                 : tr("Warning: parameter \"%1\" (%2): the option \"%3\" does not exist, and neither does the default: using the first option \"%4\".");
        break;
    case eMissingOptionUnchanged:
        format = tr("Warning: parameter \"%1\" (%2): the option \"%3\" does not exist, the value stays \"%4\".");
        break;
    case eMissingOptionUsingMainView:
        format = tr("Warning: parameter \"%1\" (%2): the view \"%3\" does not exist, using the main view \"%4\".");
        break;
    }
    // one pass: a label or an option that contains "%3" is not substituted again
    reportKnobWarning( *this, format.arg( QString::fromUtf8( getLabel().c_str() ),
                                          QString::fromUtf8( getName().c_str() ),
                                          QString::fromUtf8( optionID.c_str() ),
                                          optionLabel(used) ) );
}

void
KnobChoice::warnMissingKeyframeOption(double time,
                                      const std::string& optionID,
                                      int savedIndex,
                                      MissingOptionEnum what,
                                      const ChoiceOption& used,
                                      bool inputNotConnected) const
{
    assert(what == eMissingOptionUsingDefault || what == eMissingOptionUsingFirst);
    const bool first = (what == eMissingOptionUsingFirst);
    QString format;
    if ( !optionID.empty() && inputNotConnected ) {
        format = first ? tr("Warning: parameter \"%1\" (%2): the option \"%4\" of the keyframe at frame %3 is not available while an input is not connected, and neither is the default: using the first option \"%5\".")
                 : tr("Warning: parameter \"%1\" (%2): the option \"%4\" of the keyframe at frame %3 is not available while an input is not connected, using the default \"%5\".");
    } else if ( optionID.empty() ) {
        format = first ? tr("Warning: parameter \"%1\" (%2): the keyframe at frame %3 has the option index %4, which is not an option, and the default is not one either: using the first option \"%5\".")
                 : tr("Warning: parameter \"%1\" (%2): the keyframe at frame %3 has the option index %4, which is not an option, using the default \"%5\".");
    } else {
        format = first ? tr("Warning: parameter \"%1\" (%2): the option \"%4\" of the keyframe at frame %3 does not exist, and neither does the default: using the first option \"%5\".")
                 : tr("Warning: parameter \"%1\" (%2): the option \"%4\" of the keyframe at frame %3 does not exist, using the default \"%5\".");
    }
    // one pass: a label or an option that contains "%4" is not substituted again
    reportKnobWarning( *this, format.arg( QString::fromUtf8( getLabel().c_str() ),
                                          QString::fromUtf8( getName().c_str() ),
                                          QString::number(time),
                                          optionID.empty() ? QString::number(savedIndex) : QString::fromUtf8( optionID.c_str() ),
                                          optionLabel(used) ) );
}

KnobChoice::KeyframeOptionIDs
KnobChoice::getKeyframeOptionIDs() const
{
    KeyframeOptionIDs ids;
    if (_optionRestoration == eOptionRestorationIndex) {
        // the keyframes of a view param are view indices, which a load restores as such (choiceRestoration())
        return ids;
    }
    const int nDims = getDimension();

    for (int i = 0; i < nDims; ++i) {
        // the curve that the project saves (ValueSerialization::save())
        const CurvePtr curve = isAnimated(i) ? getCurve(ViewIdx(0), i, true) : CurvePtr();
        if (!curve) {
            continue;
        }
        ids.resize(nDims);
        const KeyFrameSet keys = curve->getKeyFrames_mt_safe();
        QMutexLocker k(&_entriesMutex);
        for (KeyFrameSet::const_iterator it = keys.begin(); it != keys.end(); ++it) {
            // a keyframe whose option is missing saves it
            ids[i][it->getTime()] = keyframeOptionID_locked(i, it->getTime(), (int)it->getValue(), _entries);
        }
    }

    return ids;
}

void
KnobChoice::setKeyframeOptionIDs(const KeyframeOptionIDs& ids)
{
    if ( !keyframesFollowOptionIDs() ) {
        return;
    }
    const int nDims = std::min( getDimension(), (int)ids.size() );
    for (int dim = 0; dim < nDims; ++dim) {
        const CurvePtr curve = keyframeCurve(dim);
        if ( !curve || ids[dim].empty() ) {
            continue;
        }
        const KeyFrameSet keys = curve->getKeyFrames_mt_safe();
        QMutexLocker k(&_entriesMutex);
        for (KeyFrameSet::const_iterator it = keys.begin(); it != keys.end(); ++it) {
            const std::map<double, std::string>::const_iterator found = ids[dim].find( it->getTime() );
            if ( found == ids[dim].end() ) {
                continue;
            }
            const int index = (int)it->getValue();
            const bool isOption = (index >= 0) && ( index < (int)_entries.size() );
            if ( found->second.empty() || ( isOption && (found->second == _entries[index].id) ) ) {
                eraseMissingKeyframeOption_locked( dim, it->getTime() );
            } else {
                setMissingKeyframeOption_locked( dim, it->getTime(), found->second, index );
            }
        }
    }
    // a keyframe whose option is in the menu now gets it (an edit: the param changes)
    remapKeyframeOptions(getEntries_mt_safe(), true);
}

KnobChoice::KeyframeOptions
KnobChoice::copyKeyframeOptions(int dimension) const
{
    KeyframeOptions options;
    // the keyframes that a project saves (getKeyframeOptionIDs())
    const CurvePtr curve = ( (dimension >= 0) && ( dimension < getDimension() ) && isAnimated(dimension) &&
                             (_optionRestoration != eOptionRestorationIndex) ) ? getCurve(ViewIdx(0), dimension, true) : CurvePtr();
    if (!curve) {
        return options;
    }
    const KeyFrameSet keys = curve->getKeyFrames_mt_safe();
    QMutexLocker k(&_entriesMutex);
    for (KeyFrameSet::const_iterator it = keys.begin(); it != keys.end(); ++it) {
        const double time = it->getTime();
        const int index = (int)it->getValue();
        KeyframeOption& option = options[time];
        option.id = keyframeOptionID_locked(dimension, time, index, _entries);
        if ( dimension < (int)_missingKeyframeOptions.size() ) {
            const std::map<double, MissingKeyframeOption>::const_iterator found = _missingKeyframeOptions[dimension].find(time);
            option.missing = ( found != _missingKeyframeOptions[dimension].end() ) && (found->second.index == index);
        }
    }

    return options;
}

void
KnobChoice::pasteKeyframeOptions(const KeyframeOptions& options,
                                 int dimension)
{
    if ( options.empty() || (dimension < 0) || ( dimension >= getDimension() ) ) {
        return;
    }
    KeyframeOptionIDs ids(dimension + 1);
    for (KeyframeOptions::const_iterator it = options.begin(); it != options.end(); ++it) {
        const KeyframeOption& option = it->second;
        // "": the keyframe keeps its index (setKeyframeOptionIDs())
        const bool kept = !option.id.empty() && ( option.missing || hasOption_mt_safe(option.id) );
        ids[dimension][it->first] = kept ? option.id : std::string();
    }
    setKeyframeOptionIDs(ids);
}

void
ChoiceKeyframeOptionStates::record(const KnobIPtr& knob)
{
    const KnobChoicePtr choice = std::dynamic_pointer_cast<KnobChoice>(knob);

    if (!choice) {
        return;
    }
    for (std::size_t i = 0; i < _records.size(); ++i) {
        if (_records[i].knob.lock() == knob) {
            return;
        }
    }
    Record r;
    r.knob = knob;
    r.ids = choice->getKeyframeOptionIDs();
    _records.push_back(r);
}

void
ChoiceActiveEntryState::record(const KnobIPtr& knob)
{
    const KnobChoicePtr choice = std::dynamic_pointer_cast<KnobChoice>(knob);

    if (!choice || _recorded) {
        return;
    }
    _knob = knob;
    _entry = choice->getActiveEntryIfSet();
    _recorded = true;
}

void
ChoiceActiveEntryState::restore() const
{
    const KnobChoicePtr choice = std::dynamic_pointer_cast<KnobChoice>( _knob.lock() );

    // (the active entry of an animated menu is the option at the current frame)
    if ( choice && !choice->isAnimated(0) ) {
        choice->restoreActiveEntry(_entry);
    }
}

void
KnobChoice::onDefaultValueRestored(int dimension)
{
    // (the active entry is the one of the first dimension)
    if (dimension > 0) {
        return;
    }
    // A reset on another thread (e.g. ChoiceParam.restoreDefaultValue() in a Python callback of a render) restores the
    // active entry on the main thread, where restoreActiveEntry() must run and where the value read is the one that
    // the main thread sees: the reset when it was set at once (NatronRenderer, or a node that doesn't render), or the
    // value before it when it is queued while its node renders, which dequeueValuesSet() then sets (a value that
    // changes makes its option the active entry there, and one that doesn't gets back the entry restored here,
    // onQueuedValuesDequeued()). A menu whose value is already the default and that shows a missing option is
    // cleared that way, as on the main thread. The restore goes with the holder's changes (postToMainThread()), which
    // a NatronRenderer render handles too, while it waits and when it ends, though it runs no event loop.
    if ( qApp && ( QThread::currentThread() != qApp->thread() ) ) {
        const std::weak_ptr<KnobI> weakKnob = weak_from_this();
        const auto restore = [weakKnob]() {
            const KnobChoicePtr choice = std::dynamic_pointer_cast<KnobChoice>( weakKnob.lock() );
            if (choice) {
                choice->restoreDefaultActiveEntry();
            }
        };
        KnobHolder* holder = getHolder();
        if (holder) {
            holder->postToMainThread(restore);
        } else {
            // a knob without a holder: run by the event loop only (handleChangesPostedToMainThread() doesn't)
            QMetaObject::invokeMethod(qApp, restore, Qt::QueuedConnection);
        }

        return;
    }
    restoreDefaultActiveEntry();
}

void
KnobChoice::restoreDefaultActiveEntry()
{
    // (only the menus that keep a missing option, as getPendingOptionID(), and an animated one's active entry is the
    // option at the current frame)
    if ( isAnimated(0) ) {
        return;
    }
    {
        QMutexLocker k(&_entriesMutex);
        if ( !keepsPendingOption_locked() ) {
            return;
        }
    }
    // A new menu is set to its default option by the default value set at its creation (setDefaultValue(), which
    // resets to it: the value changes from 0, onInternalValueChanged()), and a default of 0 leaves it never set. A reset
    // gives it that state again, also when its value was already the default (a set to the same value sets nothing), and
    // a menu created by setDefaultValue() keeps it, as in Natron 2.5.
    const int def = getDefaultValue(0);
    // A value-change handler of the reset, run by its setValue(), may have chosen another option, with its active
    // entry: the refresh of a mask channel menu selects Color.A by its ID, the 2nd option of an alpha-only input, where
    // the default, the 5th option, is not an option (Node::refreshChannelSelectors()). That choice stays: an empty
    // active entry with its index would be Color.R in the menu of an RGBA input (#3098). A reset during a render is
    // queued, and so is the handler's choice, which the handler made when the reset was queued (it is not told of the
    // reset again when the render ends, Knob<T>::dequeueValuesSet()): the value read here is then the handler's (on the
    // main thread, the value of the last queued set), and when the render is over, the queued values make its option the
    // active entry, which no entry restored here replaces.
    if ( getOwnValue() != def ) {
        return;
    }
    ChoiceOption entry;
    {
        QMutexLocker k(&_entriesMutex);
        if ( (def > 0) && ( def < (int)_entries.size() ) ) {
            entry = _entries[def];
        }
    }
    restoreActiveEntry(entry, def);
}

int
KnobChoice::getOwnValue()
{
    // by-pass the master of a slaved menu, as onInternalValueChanged() does: the active entry is this menu's
    return getValueAtTime(getCurrentTime(), 0, ViewSpec::current(), true, true);
}

void
KnobChoice::restoreActiveEntry(const ChoiceOption& opt,
                               int valueAfterQueuedValues)
{
    // Main thread only, as dequeueValuesSet() and onQueuedValuesDequeued(): no value is queued or dequeued between the
    // count and the update below
    assert( QThread::currentThread() == qApp->thread() );
    const std::size_t queued = getQueuedValuesCount();
    QMutexLocker k(&_entriesMutex);

    _currentEntry = opt;
    _entryAfterQueuedValues = opt;
    _valueAfterQueuedValues = valueAfterQueuedValues;
    _queuedValuesAtRestore = queued;
}

void
KnobChoice::onQueuedValuesDequeued(std::size_t queuedCount)
{
    // read the value before locking _entriesMutex (it locks the values)
    const int value = getOwnValue();
    QMutexLocker k(&_entriesMutex);

    // the queued values were set (and their options made the active entry): give back the entry that
    // restoreActiveEntry() gave during the render, if no value was queued after it, and if the value is still the one
    // it was given for: a value-change handler of a reset that chose another option keeps it (#3098, see
    // restoreDefaultActiveEntry())
    if ( (_queuedValuesAtRestore > 0) && (queuedCount == _queuedValuesAtRestore) &&
         ( (_valueAfterQueuedValues < 0) || (value == _valueAfterQueuedValues) ) ) {
        _currentEntry = _entryAfterQueuedValues;
    }
    _queuedValuesAtRestore = 0;
    _valueAfterQueuedValues = -1;
}

void
ChoiceKeyframeOptionStates::restore() const
{
    for (std::size_t i = 0; i < _records.size(); ++i) {
        const KnobChoicePtr choice = std::dynamic_pointer_cast<KnobChoice>( _records[i].knob.lock() );
        if (choice) {
            choice->setKeyframeOptionIDs(_records[i].ids);
        }
    }
}

void
KnobChoice::setKeyframeOfMissingOption(double time,
                                       int dimension,
                                       const std::string& optionID)
{
    // as in an .ntp load (restoreKeyframeOptions()): while an input is not connected, the option may come with it, and
    // the warning comes when the load has finished, at the end of the node tree that the script creates
    // (AppInstance::notifyInputsConnectedInNodeTree(), forgetSavedOption()), if the option is still missing then
    // (#3152)
    const KnobHolder* holder = getHolder();
    const AppInstancePtr app = holder ? holder->getApp() : AppInstancePtr();
    const bool warnAtLoadEnd = app && app->isCreatingNodeTree() && (_optionRestoration != eOptionRestorationExactIDOrDefault) &&
                               hasUnconnectedInput();
    // read the default before locking _entriesMutex (it locks the values)
    const int defaultIndex = getDefaultValue(0);
    int index = (defaultIndex >= 0) ? defaultIndex : 0;
    MissingOptionEnum what = eMissingOptionUsingDefault;
    ChoiceOption used;
    {
        QMutexLocker k(&_entriesMutex);
        if ( !_entries.empty() ) {
            // as restoreKeyframeOptions(): the default, or the first option if the default is not one of the options
            if ( defaultIndex >= (int)_entries.size() ) {
                index = 0;
                what = eMissingOptionUsingFirst;
            }
            used = _entries[index];
        }
        setMissingKeyframeOption_locked(dimension, time, optionID, index);
        if (warnAtLoadEnd) {
            _missingKeyframeOptions[dimension][time].warnAtLoadEnd = true;
        }
    }
    {
        // a restoration: the keyframe keeps its option (keyframeSet_virtual())
        RestoringValueScope restoring(this);
        setValueAtTime(time, index, ViewSpec::all(), dimension);
    }
    if (!warnAtLoadEnd) {
        warnMissingKeyframeOption(time, optionID, -1, what, used);
    }
}

void
KnobChoice::restoreKeyframeOptions(const KeyframeOptionIDs& keyframeOptionIDs)
{
    // the value of a StrChoice param is its option ID: a removed one gives the default, whatever the saved index
    const bool strChoice = (_optionRestoration == eOptionRestorationExactIDOrDefault);
    // the options are there when the project loads: a saved option that is not one of them was removed
    const bool knownOptions = hasKnownOptions();
    // the options of a menu that the plug-in described may still change when the inputs are connected (a layer menu
    // whose options the plug-in sets only when a clip changes, #3152): while an input is not connected (during a
    // project load, until the load has finished), its warning comes when the load has finished (forgetSavedOption()),
    // if the option is still missing then
    const bool warnAtLoadEnd = !strChoice && hasUnconnectedInput();
    // read the default before locking _entriesMutex (it locks the values)
    const int defaultIndex = getDefaultValue(0);
    const int nDims = getDimension();
    bool changed = false;
    {
        QMutexLocker k(&_entriesMutex);
        _missingKeyframeOptions.clear();
    }

    for (int dim = 0; dim < nDims; ++dim) {
        const CurvePtr curve = isAnimated(dim) ? getCurve(ViewIdx(0), dim, true) : CurvePtr();
        if (!curve) {
            continue;
        }
        const std::map<double, std::string>* savedIDs = ( dim < (int)keyframeOptionIDs.size() ) ? &keyframeOptionIDs[dim] : NULL;
        const KeyFrameSet keys = curve->getKeyFrames_mt_safe();
        for (KeyFrameSet::const_iterator it = keys.begin(); it != keys.end(); ++it) {
            const int saved = (int)it->getValue();
            std::string optionID;
            if (savedIDs) {
                std::map<double, std::string>::const_iterator found = savedIDs->find( it->getTime() );
                if ( found != savedIDs->end() ) {
                    optionID = found->second;
                }
            }
            int index = saved;
            bool replaced = false; // the default, or the first option, replaces a missing option
            bool warn = false; // the option was removed: a warning in the load log
            MissingOptionEnum what = eMissingOptionUsingDefault;
            ChoiceOption used;
            {
                QMutexLocker k(&_entriesMutex);
                const bool savedIsOption = (saved >= 0) && ( saved < (int)_entries.size() );
                if ( !optionID.empty() ) {
                    // as choiceRestorationId(): the saved index of a menu without option IDs, whatever its text now
                    if ( (_optionRestoration != eOptionRestorationSavedIndex) || !savedIsOption ) {
                        const int matched = restorationIndex_locked(saved, optionID, NULL);
                        if (matched >= 0) {
                            index = matched;
                        } else if (_optionRestoration == eOptionRestorationSavedIndex) {
                            // the saved index is not an option of the describe: the options that the plug-in may
                            // set while the node loads may have it, as for the static value (restoreSavedOption());
                            // the default if it is still missing when the load has finished (forgetSavedOption())
                            setMissingKeyframeOption_locked(dim, it->getTime(), optionID, saved, true, true);
                        } else {
                            // As for the static value (choiceRestoration()): the default if the saved index is not
                            // an option (#2486), or if the param is a StrChoice param; otherwise the saved index, as
                            // in Natron 2.5 ("the host should only store the index", also for a menu with fixed
                            // options, #3151). A warning if the options are known (the plug-in removed the option).
                            // The options may come later (e.g. from the inputs): the keyframe keeps its option, which
                            // it gets then (remapKeyframeOptions()).
                            replaced = strChoice || !savedIsOption;
                            warn = replaced && knownOptions;
                            if ( !replaced || _entries.empty() ) {
                                setMissingKeyframeOption_locked(dim, it->getTime(), optionID, saved);
                            }
                        }
                    } else {
                        // the saved index; the options that the plug-in may set while the node loads find the saved
                        // option, as for the static value (restoreSavedOption())
                        setMissingKeyframeOption_locked(dim, it->getTime(), optionID, saved, true);
                    }
                } else if (_optionRestoration != eOptionRestorationExactIDOrDefault) {
                    // An older file: the index is into the options that the menu had when it was saved, which the
                    // plug-in may set again while the node loads (e.g. from the inputs, or a menu that it rebuilds
                    // from a file): the keyframe keeps it, not the option at that index now.
                    setMissingKeyframeOption_locked(dim, it->getTime(), std::string(), saved, true);
                } else {
                    // an older file: an index into the options of the plug-in, the option IDs of a StrChoice param
                    replaced = warn = !savedIsOption;
                }
                if ( replaced && !_entries.empty() ) {
                    // "it is recommended that the host use the default value" (OFX StrChoice params), or the first
                    // option if the default is not one of the options
                    index = replacementIndex_locked(defaultIndex, &what);
                    used = _entries[index];
                    if ( !optionID.empty() ) {
                        // the keyframe keeps its option, which it gets if the plug-in adds it (remapKeyframeOptions())
                        setMissingKeyframeOption_locked(dim, it->getTime(), optionID, index);
                        if (warn && warnAtLoadEnd) {
                            _missingKeyframeOptions[dim][it->getTime()].warnAtLoadEnd = true;
                            warn = false;
                        }
                    }
                } else {
                    warn = false;
                }
            }
            if (index != saved) {
                setValueAtTime(it->getTime(), index, ViewSpec::all(), dim);
                changed = true;
            }
            if (warn) {
                warnMissingKeyframeOption(it->getTime(), optionID, saved, what, used);
            }
        }
    }
    if (changed) {
        // the active entry is the option at the current time (setValueAtTime() made it the one of the keyframe)
        const int index = getValue(0);
        QMutexLocker k(&_entriesMutex);
        if ( (index >= 0) && ( index < (int)_entries.size() ) ) {
            _currentEntry = _entries[index];
        }
    }
}

void
KnobChoice::restoreIndices(KnobI* knob,
                           const std::vector<std::string>& optionIDs)
{
    assert(knob);
    clone(knob);
    restoreSecretAndEnabled(*knob);
    restoreOptions(optionIDs);
    // the active entry follows the value
    findAndSetOldChoice();
}

void
KnobChoice::restoreOptions(const std::vector<std::string>& optionIDs)
{
    // Each dimension as a choice menu (choiceRestorationId(), choiceRestoration()): the saved index if its option
    // is the saved option ID, else the option that matches the ID, else the saved index (an index that is not an
    // option is read as the main view). A dimension driven by keyframes keeps its indices: the keyframes save no
    // view names (when the views of the project change, OfxParamToKnob::onProjectViewsChanged() remaps them).
    const int nDims = std::min( getDimension(), (int)optionIDs.size() );
    for (int i = 0; i < nDims; ++i) {
        // (an empty ID: the saved index was not an option; choiceMatch() would match it with an option that has no
        // label, as the views have)
        if ( isAnimated(i) || optionIDs[i].empty() ) {
            continue;
        }
        const int saved = getValue(i);
        int index;
        {
            QMutexLocker k(&_entriesMutex);
            index = restorationIndex_locked(saved, optionIDs[i], NULL);
        }
        if ( (index >= 0) && (index != saved) ) {
            setValue(index, ViewSpec::all(), i, eValueChangedReasonNatronInternalEdited, NULL);
        }
    }
}

void
KnobChoice::choiceRestoration(KnobChoice* knob,
                              const std::string &optionID,
                              int id,
                              const std::vector<std::string>& dimensionOptionIDs,
                              const KeyframeOptionIDs& keyframeOptionIDs)
{
    assert(knob);
    // the values that the load sets keep the saved option of eOptionRestorationSavedIndex (onInternalValueChanged())
    RestoringValueScope restoring(this);

    if (_optionRestoration == eOptionRestorationIndex) {
        // every dimension, by its saved option ID and its saved index
        restoreIndices(knob, dimensionOptionIDs);

        return;
    }

    ///Clone first and then handle restoration of the static value
    clone(knob);
    restoreSecretAndEnabled(*knob);


    // read the default and the saved index (the value that clone() set) before locking _entriesMutex (they lock the
    // values)
    const int defaultIndex = getDefaultValue(0);
    const int savedIndex = getValue();
    const bool strChoice = (_optionRestoration == eOptionRestorationExactIDOrDefault);
    const bool animated = isAnimated(0);
    bool replaced = false; // the default, or the first option, replaces a removed option of a StrChoice param
    bool appended = false; // the missing option was appended to the options (appendMissingOptionAtLoad_locked())
    MissingOptionEnum what = eMissingOptionUsingDefault;
    ChoiceOption used;
    ChoiceOption missing; // the missing option of another menu, which stays its active entry
    {
        QMutexLocker k(&_entriesMutex);
        if ( (id < 0) && !strChoice && !animated && !optionID.empty() ) {
            // A plug-in that may keep the option (a layer menu whose input doesn't have the layer, which it keeps as it
            // does when the input loses it) reads it: it is appended to the options and selected until the plug-in
            // sets its own (setAppendsMissingOptionAtLoad()).
            const int index = appendMissingOptionAtLoad_locked(optionID, savedIndex);
            if (index >= 0) {
                id = index;
                appended = true;
            }
        }
        if ( (id < 0) && !_entries.empty() && ( strChoice || ( !optionID.empty() && !isOption_locked(savedIndex) ) ) ) {
            // The option is missing: "it is recommended that the host use the default value" (OFX StrChoice params),
            // or the first option if the default is not one of the options (as HostSupport's
            // StrChoiceInstance::hostValue()). Another menu gets it too when its saved index is not an option, which
            // the plug-in would read (#2486), and keeps the option as its active entry: the options that the plug-in
            // sets later may have it (e.g. a layer menu, whose options come from the inputs), and the menu shows it as
            // missing otherwise. The options of a StrChoice param are the plug-in's: the option was removed, with a
            // warning now; another menu with fixed options gets it when the load has finished (forgetSavedOption()).
            // (A saved index that is an option stays, as in Natron 2.5: "the host should only store the index", and
            // the text of an option may have changed; and so does the index of a file that saved no option.)
            id = replacementIndex_locked(defaultIndex, &what);
            if (strChoice) {
                replaced = true;
                used = _entries[id];
            } else {
                missing = ChoiceOption(optionID);
                _missingAtLoad = true;
            }
        }
        if ( (id >= 0) && ( id < (int)_entries.size() ) ) {
            // we found a reasonable id
            _currentEntry = _entries[id]; // avoid numerous warnings in the GUI
        } else {
            _currentEntry.id = optionID;
        }
    }

    if (appended) {
        // the plug-in's options get it before the value (OfxParamToKnob::onChoiceMenuEntryAppended())
        Q_EMIT entryAppended();
    }
    if (id >= 0) {
        setValue(id, ViewSpec::all(), 0, eValueChangedReasonNatronInternalEdited, NULL, true);
    }
    if ( !missing.id.empty() ) {
        // setValue() made the option at id the active entry (onInternalValueChanged())
        QMutexLocker k(&_entriesMutex);
        _currentEntry = missing;
    }
    if (replaced) {
        warnMissingOption(optionID, what, used);
    }

    restoreKeyframeOptions(keyframeOptionIDs);
}

void
KnobChoice::onKnobAboutToAlias(const KnobIPtr &slave)
{
    KnobChoice* isChoice = dynamic_cast<KnobChoice*>( slave.get() );

    if (isChoice) {
        // the param of a group that an OpenFX view param is an alias of holds view indices too: its menus follow the
        // views of the project as the view param's do (its mode is not saved with the group's user knobs, so a
        // loaded project gets it here, when the alias is made again)
        std::vector<std::string> optionIDs;
        if (isChoice->getOptionRestoration() == eOptionRestorationIndex) {
            // A loaded group param (.ntp, .py, a PyPlug, a paste) has the options that were saved with it, the views
            // of the file: each dimension gets the view of the same name among the project's views, as the view
            // param itself does (restoreIndices()). A param that already has the project's views keeps its values.
            const int nDims = getDimension();
            optionIDs.resize(nDims);
            for (int i = 0; i < nDims; ++i) {
                if ( !isAnimated(i) ) {
                    optionIDs[i] = getEntryID_mt_safe( getValue(i) );
                }
            }
            setOptionRestoration(eOptionRestorationIndex);
        }
        populateChoices( isChoice->getEntries_mt_safe(), isChoice->getExplicitDisplayOrder_mt_safe() );
        restoreOptions(optionIDs);
        selectOptionAtValueIfUnset();
    }
}

void
KnobChoice::selectOptionAtValueIfUnset()
{
    if ( isAnimated(0) ) {
        return;
    }
    // read the value before locking _entriesMutex (it locks the values)
    const int index = getValue();
    QMutexLocker k(&_entriesMutex);
    if ( _currentEntry.id.empty() && isOption_locked(index) ) {
        _currentEntry = _entries[index];
    }
}

void
KnobChoice::onOriginalKnobPopulated()
{
    KnobChoice* isChoice = dynamic_cast<KnobChoice*>( sender() );

    if (!isChoice) {
        return;
    }
    populateChoices( isChoice->getEntries_mt_safe(), isChoice->getExplicitDisplayOrder_mt_safe() );
    // the first options of the node's menu, which had none when the alias was made (onKnobAboutToAlias())
    selectOptionAtValueIfUnset();
}

void
KnobChoice::onOriginalKnobEntriesReset()
{
    resetChoices();
}

void
KnobChoice::onOriginalKnobEntryAppend()
{
    KnobChoice* isChoice = dynamic_cast<KnobChoice*>( sender() );

    if (!isChoice) {
        return;
    }

    populateChoices( isChoice->getEntries_mt_safe(), isChoice->getExplicitDisplayOrder_mt_safe() );
    selectOptionAtValueIfUnset();
}

void
KnobChoice::handleSignalSlotsForAliasLink(const KnobIPtr& alias,
                                          bool connect)
{
    assert(alias);
    KnobChoice* aliasIsChoice = dynamic_cast<KnobChoice*>( alias.get() );
    if (!aliasIsChoice) {
        return;
    }
    if (connect) {
        QObject::connect( this, SIGNAL(populated()), aliasIsChoice, SLOT(onOriginalKnobPopulated()) );
        QObject::connect( this, SIGNAL(entriesReset()), aliasIsChoice, SLOT(onOriginalKnobEntriesReset()) );
        QObject::connect( this, SIGNAL(entryAppended()), aliasIsChoice,
                          SLOT(onOriginalKnobEntryAppend()) );
    } else {
        QObject::disconnect( this, SIGNAL(populated()), aliasIsChoice, SLOT(onOriginalKnobPopulated()) );
        QObject::disconnect( this, SIGNAL(entriesReset()), aliasIsChoice, SLOT(onOriginalKnobEntriesReset()) );
        QObject::disconnect( this, SIGNAL(entryAppended()), aliasIsChoice,
                             SLOT(onOriginalKnobEntryAppend()) );
    }
}

/******************************KnobSeparator**************************************/

KnobSeparator::KnobSeparator(KnobHolder* holder,
                             const std::string &label,
                             int dimension,
                             bool declaredByPlugin)
    : KnobBoolBase(holder, label, dimension, declaredByPlugin)
{
}

KnobSeparator::KnobSeparator(KnobHolder* holder,
                             const QString &label,
                             int dimension,
                             bool declaredByPlugin)
    : KnobBoolBase(holder, label.toStdString(), dimension, declaredByPlugin)
{
}

bool
KnobSeparator::canAnimate() const
{
    return false;
}

const std::string KnobSeparator::_typeNameStr("Separator");
const std::string &
KnobSeparator::typeNameStatic()
{
    return _typeNameStr;
}

const std::string &
KnobSeparator::typeName() const
{
    return typeNameStatic();
}

/******************************KnobColor**************************************/

/**
 * @brief A color knob with of variable dimension. Each color is a double ranging in [0. , 1.]
 * In dimension 1 the knob will have a single channel being a gray-scale
 * In dimension 3 the knob will have 3 channel R,G,B
 * In dimension 4 the knob will have R,G,B and A channels.
 **/

KnobColor::KnobColor(KnobHolder* holder,
                     const std::string &label,
                     int dimension,
                     bool declaredByPlugin)
    : KnobDoubleBase(holder, label, dimension, declaredByPlugin)
    , _allDimensionsEnabled(true)
    , _simplifiedMode(false)
{
    //dimension greater than 4 is not supported. Dimension 2 doesn't make sense.
    assert(dimension == 1 || dimension == 3 ||  dimension == 4);
    if (dimension != 1 && dimension != 3 && dimension != 4) {
        throw std::logic_error("A color Knob can only have dimension 1, 3 or 4");
    }
}

KnobColor::KnobColor(KnobHolder* holder,
                     const QString &label,
                     int dimension,
                     bool declaredByPlugin)
    : KnobDoubleBase(holder, label.toStdString(), dimension, declaredByPlugin)
    , _allDimensionsEnabled(true)
    , _simplifiedMode(false)
{
    //dimension greater than 4 is not supported. Dimension 2 doesn't make sense.
    assert(dimension == 1 || dimension == 3 ||  dimension == 4);
    if (dimension != 1 && dimension != 3 && dimension != 4) {
        throw std::logic_error("A color Knob can only have dimension 1, 3 or 4");
    }
}

void
KnobColor::onDimensionSwitchToggled(bool b)
{
    _allDimensionsEnabled = b;
}

bool
KnobColor::areAllDimensionsEnabled() const
{
    return _allDimensionsEnabled;
}

bool
KnobColor::canAnimate() const
{
    return true;
}

const std::string
KnobColor::_typeNameStr("Color");
const std::string &
KnobColor::typeNameStatic()
{
    return _typeNameStr;
}

const std::string &
KnobColor::typeName() const
{
    return typeNameStatic();
}

void
KnobColor::setSimplified(bool simp)
{
    _simplifiedMode = simp;
}

bool
KnobColor::isSimplified() const
{
    return _simplifiedMode;
}

/******************************KnobString**************************************/


KnobString::KnobString(KnobHolder* holder,
                       const std::string &label,
                       int dimension,
                       bool declaredByPlugin)
    : AnimatingKnobStringHelper(holder, label, dimension, declaredByPlugin)
    , _multiLine(false)
    , _richText(false)
    , _customHtmlText(false)
    , _isLabel(false)
    , _isCustom(false)
{
}

KnobString::KnobString(KnobHolder* holder,
                       const QString &label,
                       int dimension,
                       bool declaredByPlugin)
    : AnimatingKnobStringHelper(holder, label.toStdString(), dimension, declaredByPlugin)
    , _multiLine(false)
    , _richText(false)
    , _customHtmlText(false)
    , _isLabel(false)
    , _isCustom(false)
{
}

KnobString::~KnobString()
{
}

bool
KnobString::canAnimate() const
{
    return canAnimateStatic();
}

const std::string KnobString::_typeNameStr("String");
const std::string &
KnobString::typeNameStatic()
{
    return _typeNameStr;
}

const std::string &
KnobString::typeName() const
{
    return typeNameStatic();
}

void
KnobString::setAsLabel()
{
    setAnimationEnabled(false); //< labels cannot animate
    _isLabel = true;
}

/******************************KnobBytes**************************************/

KnobBytes::KnobBytes(KnobHolder* holder,
                     const std::string &label,
                     int dimension,
                     bool declaredByPlugin)
    : KnobStringBase(holder, label, dimension, declaredByPlugin)
{
}

KnobBytes::~KnobBytes()
{
}

bool
KnobBytes::canAnimate() const
{
    return canAnimateStatic();
}

const std::string KnobBytes::_typeNameStr("Bytes");
const std::string &
KnobBytes::typeNameStatic()
{
    return _typeNameStr;
}

const std::string &
KnobBytes::typeName() const
{
    return typeNameStatic();
}

std::size_t
KnobBytes::maxLength()
{
    // base64 makes 4 bytes from 3, and a Qt 5 QByteArray holds less than INT_MAX bytes
    return (std::size_t)( (std::numeric_limits<int>::max() - 1024) / 4 ) * 3;
}

std::size_t
KnobBytes::maxExportLength()
{
    // 4 bytes in the script per byte of data, and half of the script for the rest of it
    return (std::size_t)(std::numeric_limits<int>::max() / 8);
}

// (a text that a String knob wouldn't hold by chance, and that can't be base64: '-' and ':')
const std::string KnobBytes::_serializationPrefix("natron-bytes-base64:");

std::string
KnobBytes::encodeForSerialization(const std::string& data)
{
    if ( data.empty() ) {
        return _serializationPrefix;
    }
    const QByteArray encoded = QByteArray::fromRawData( data.data(), (int)data.size() ).toBase64();

    return _serializationPrefix + std::string( encoded.constData(), (std::size_t)encoded.size() );
}

bool
KnobBytes::isSerializedBytes(const std::string& text)
{
    return text.compare(0, _serializationPrefix.size(), _serializationPrefix) == 0;
}

bool
KnobBytes::decodeFromSerialization(const std::string& text,
                                   std::string* data)
{
    data->clear();
    if ( !isSerializedBytes(text) ) {
        return false;
    }
    const std::size_t n = text.size() - _serializationPrefix.size();
    if (n == 0) {
        return true;
    }
    if ( n > (std::size_t)std::numeric_limits<int>::max() ) {
        return false;
    }
    const QByteArray::FromBase64Result decoded = QByteArray::fromBase64Encoding(QByteArray::fromRawData( text.data() + _serializationPrefix.size(), (int)n ),
                                                                                QByteArray::AbortOnBase64DecodingErrors);
    if (!decoded) {
        return false;
    }
    data->assign( decoded.decoded.constData(), (std::size_t)decoded.decoded.size() );

    return true;
}

void
KnobBytes::stringToVariant(const KnobI* knob,
                           const std::string& value,
                           Variant* variant)
{
    if ( dynamic_cast<const KnobBytes*>(knob) ) {
        variant->setValue( QByteArray( value.data(), (int)value.size() ) );
    } else {
        variant->setValue( QString::fromUtf8( value.c_str() ) );
    }
}

std::string
KnobBytes::stringFromVariant(const KnobI* knob,
                             const Variant& variant)
{
    if ( dynamic_cast<const KnobBytes*>(knob) ) {
        const QByteArray data = variant.toByteArray();

        return std::string( data.constData(), (std::size_t)data.size() );
    }

    return variant.toString().toStdString();
}

/******************************KnobGroup**************************************/

KnobGroup::KnobGroup(KnobHolder* holder,
                     const std::string &label,
                     int dimension,
                     bool declaredByPlugin)
    : KnobBoolBase(holder, label, dimension, declaredByPlugin)
    , _isTab(false)
    , _isToolButton(false)
    , _isDialog(false)
{
}

KnobGroup::KnobGroup(KnobHolder* holder,
                     const QString &label,
                     int dimension,
                     bool declaredByPlugin)
    : KnobBoolBase(holder, label.toStdString(), dimension, declaredByPlugin)
    , _isTab(false)
    , _isToolButton(false)
    , _isDialog(false)
{
}

void
KnobGroup::setAsTab()
{
    _isTab = true;
}

bool
KnobGroup::isTab() const
{
    return _isTab;
}

void
KnobGroup::setAsToolButton(bool b)
{
    _isToolButton = b;
}

bool
KnobGroup::getIsToolButton() const
{
    return _isToolButton;
}

void
KnobGroup::setAsDialog(bool b)
{
    _isDialog = b;
}

bool
KnobGroup::getIsDialog() const
{
    return _isDialog;
}

bool
KnobGroup::canAnimate() const
{
    return false;
}

const std::string KnobGroup::_typeNameStr("Group");
const std::string &
KnobGroup::typeNameStatic()
{
    return _typeNameStr;
}

const std::string &
KnobGroup::typeName() const
{
    return typeNameStatic();
}

namespace {
// Whether k is one of children. It compares the owners (the control blocks) rather than lock() each child, which
// costs two atomic operations per child: adding the N parameters of a plug-in to their group or page, each checked
// against the children before it, took 0.1 s at N = 11520. A child that has expired can't share the owner of k,
// which is alive, so the result is that of _children[i].lock() == k.
bool
hasChild(const std::vector<KnobIWPtr>& children,
         const KnobIPtr& k)
{
    return std::any_of( children.begin(), children.end(), [&k](const KnobIWPtr & child) {
        return !child.owner_before(k) && !k.owner_before(child);
    } );
}
} // anonymous namespace

void
KnobGroup::addKnob(const KnobIPtr& k)
{
    if ( !isUserKnob() && k->isUserKnob() ) {
        return;
    }

    if ( hasChild(_children, k) ) {
        return;
    }

    k->resetParent();

    _children.push_back(k);
    k->setParentKnob( shared_from_this() );
}

void
KnobGroup::removeKnob(KnobI* k)
{
    for (std::vector<KnobIWPtr>::iterator it = _children.begin(); it != _children.end(); ++it) {
        if (it->lock().get() == k) {
            _children.erase(it);

            return;
        }
    }
}

bool
KnobGroup::moveOneStepUp(KnobI* k)
{
    for (U32 i = 0; i < _children.size(); ++i) {
        if (_children[i].lock().get() == k) {
            if (i == 0) {
                return false;
            }
            KnobIWPtr tmp = _children[i - 1];
            _children[i - 1] = _children[i];
            _children[i] = tmp;

            return true;
        }
    }
    throw std::invalid_argument("Given knob does not belong to this group");
}

bool
KnobGroup::moveOneStepDown(KnobI* k)
{
    for (U32 i = 0; i < _children.size(); ++i) {
        if (_children[i].lock().get() == k) {
            if (i == _children.size() - 1) {
                return false;
            }
            KnobIWPtr tmp = _children[i + 1];
            _children[i + 1] = _children[i];
            _children[i] = tmp;

            return true;
        }
    }
    throw std::invalid_argument("Given knob does not belong to this group");
}

void
KnobGroup::insertKnob(int index,
                      const KnobIPtr& k)
{
    if ( !isUserKnob() && k->isUserKnob() ) {
        return;
    }

    if ( hasChild(_children, k) ) {
        return;
    }

    k->resetParent();

    if ( index >= (int)_children.size() ) {
        _children.push_back(k);
    } else {
        std::vector<KnobIWPtr>::iterator it = _children.begin();
        std::advance(it, index);
        _children.insert(it, k);
    }
    k->setParentKnob( shared_from_this() );
}

std::vector<KnobIPtr>
KnobGroup::getChildren() const
{
    std::vector<KnobIPtr> ret;

    for (std::size_t i = 0; i < _children.size(); ++i) {
        KnobIPtr k = _children[i].lock();
        if (k) {
            ret.push_back(k);
        }
    }

    return ret;
}

/******************************PAGE_KNOB**************************************/

KnobPage::KnobPage(KnobHolder* holder,
                   const std::string &label,
                   int dimension,
                   bool declaredByPlugin)
    : KnobBoolBase(holder, label, dimension, declaredByPlugin)
    , _isToolBar(false)
{
    setIsPersistent(false);
}

KnobPage::KnobPage(KnobHolder* holder,
                   const QString &label,
                   int dimension,
                   bool declaredByPlugin)
    : KnobBoolBase(holder, label.toStdString(), dimension, declaredByPlugin)
    , _isToolBar(false)
{
    setIsPersistent(false);
}

bool
KnobPage::canAnimate() const
{
    return false;
}

const std::string KnobPage::_typeNameStr("Page");
const std::string &
KnobPage::typeNameStatic()
{
    return _typeNameStr;
}

const std::string &
KnobPage::typeName() const
{
    return typeNameStatic();
}

std::vector<KnobIPtr>
KnobPage::getChildren() const
{
    std::vector<KnobIPtr> ret;

    for (std::size_t i = 0; i < _children.size(); ++i) {
        KnobIPtr k = _children[i].lock();
        if (k) {
            ret.push_back(k);
        }
    }

    return ret;
}

void
KnobPage::addKnob(const KnobIPtr &k)
{
    if ( !isUserKnob() && k->isUserKnob() ) {
        return;
    }
    if ( hasChild(_children, k) ) {
        return;
    }


    k->resetParent();

    _children.push_back(k);
    k->setParentKnob( shared_from_this() );
}

void
KnobPage::insertKnob(int index,
                     const KnobIPtr& k)
{
    if ( !isUserKnob() && k->isUserKnob() ) {
        return;
    }

    if ( hasChild(_children, k) ) {
        return;
    }

    k->resetParent();

    if ( index >= (int)_children.size() ) {
        _children.push_back(k);
    } else {
        std::vector<KnobIWPtr>::iterator it = _children.begin();
        std::advance(it, index);
        _children.insert(it, k);
    }
    k->setParentKnob( shared_from_this() );
}

void
KnobPage::removeKnob(KnobI* k)
{
    for (std::vector<KnobIWPtr>::iterator it = _children.begin(); it != _children.end(); ++it) {
        if (it->lock().get() == k) {
            _children.erase(it);

            return;
        }
    }
}

bool
KnobPage::moveOneStepUp(KnobI* k)
{
    for (U32 i = 0; i < _children.size(); ++i) {
        if (_children[i].lock().get() == k) {
            if (i == 0) {
                return false;
            }
            KnobIWPtr tmp = _children[i - 1];
            _children[i - 1] = _children[i];
            _children[i] = tmp;

            return true;
        }
    }
    throw std::invalid_argument("Given knob does not belong to this page");
}

bool
KnobPage::moveOneStepDown(KnobI* k)
{
    for (U32 i = 0; i < _children.size(); ++i) {
        if (_children[i].lock().get() == k) {
            if (i == _children.size() - 1) {
                return false;
            }
            KnobIWPtr tmp = _children[i + 1];
            _children[i + 1] = _children[i];
            _children[i] = tmp;

            return true;
        }
    }
    throw std::invalid_argument("Given knob does not belong to this page");
}

/******************************KnobParametric**************************************/


KnobParametric::KnobParametric(KnobHolder* holder,
                               const std::string &label,
                               int dimension,
                               bool declaredByPlugin)
    : KnobDoubleBase(holder, label, dimension, declaredByPlugin)
    , _curvesMutex()
    , _curves(dimension)
    , _defaultCurves(dimension)
    , _curvesColor(dimension)
    , _curvesChangesBrackets(0)
    , _curvesChangedInBrackets()
{
    for (int i = 0; i < dimension; ++i) {
        RGBAColourD color;
        color.r = color.g = color.b = color.a = 1.;
        _curvesColor[i] = color;
        _curves[i] = std::make_shared<Curve>(this, i);
        _defaultCurves[i] = std::make_shared<Curve>(this, i);
    }
}

KnobParametric::KnobParametric(KnobHolder* holder,
                               const QString &label,
                               int dimension,
                               bool declaredByPlugin)
    : KnobDoubleBase(holder, label.toStdString(), dimension, declaredByPlugin)
    , _curvesMutex()
    , _curves(dimension)
    , _defaultCurves(dimension)
    , _curvesColor(dimension)
    , _curvesChangesBrackets(0)
    , _curvesChangedInBrackets()
{
    for (int i = 0; i < dimension; ++i) {
        RGBAColourD color;
        color.r = color.g = color.b = color.a = 1.;
        _curvesColor[i] = color;
        _curves[i] = std::make_shared<Curve>(this, i);
        _defaultCurves[i] = std::make_shared<Curve>(this, i);
    }
}

void
KnobParametric::setPeriodic(bool periodic)
{
    for (std::size_t i = 0; i < _curves.size(); ++i) {
        _curves[i]->setPeriodic(periodic);
        _defaultCurves[i]->setPeriodic(periodic);
    }
}


const std::string KnobParametric::_typeNameStr("Parametric");
const std::string &
KnobParametric::typeNameStatic()
{
    return _typeNameStr;
}

bool
KnobParametric::canAnimate() const
{
    return false;
}

const std::string &
KnobParametric::typeName() const
{
    return typeNameStatic();
}

void
KnobParametric::setCurveColor(int dimension,
                              double r,
                              double g,
                              double b)
{
    ///only called in the main thread
    assert( QThread::currentThread() == qApp->thread() );
    ///Mt-safe as it never changes

    assert( dimension < (int)_curvesColor.size() );
    _curvesColor[dimension].r = r;
    _curvesColor[dimension].g = g;
    _curvesColor[dimension].b = b;

    Q_EMIT curveColorChanged(dimension);
}

void
KnobParametric::getCurveColor(int dimension,
                              double* r,
                              double* g,
                              double* b)
{
    ///Mt-safe as it never changes

    assert( dimension < (int)_curvesColor.size() );
    std::pair<int, KnobIPtr>  master = getMaster(dimension);
    if (master.second) {
        KnobParametric* m = dynamic_cast<KnobParametric*>( master.second.get() );
        assert(m);

        return m->getCurveColor(dimension, r, g, b);
    } else {
        *r = _curvesColor[dimension].r;
        *g = _curvesColor[dimension].g;
        *b = _curvesColor[dimension].b;
    }
}

void
KnobParametric::setParametricRange(double min,
                                   double max)
{
    ///only called in the main thread
    assert( QThread::currentThread() == qApp->thread() );
    ///Mt-safe as it never changes

    for (U32 i = 0; i < _curves.size(); ++i) {
        _curves[i]->setXRange(min, max);
    }
}

std::pair<double, double> KnobParametric::getParametricRange() const
{
    ///Mt-safe as it never changes
    assert( !_curves.empty() );

    return _curves.front()->getXRange();
}

CurvePtr
KnobParametric::getDefaultParametricCurve(int dimension) const
{
    assert( dimension >= 0 && dimension < (int)_curves.size() );
    std::pair<int, KnobIPtr>  master = getMaster(dimension);
    if (master.second) {
        KnobParametric* m = dynamic_cast<KnobParametric*>( master.second.get() );
        assert(m);

        return m->getDefaultParametricCurve(dimension);
    } else {
        return _defaultCurves[dimension];
    }
}

CurvePtr KnobParametric::getParametricCurve(int dimension) const
{
    ///Mt-safe as Curve is MT-safe and the pointer is never deleted

    assert( dimension < (int)_curves.size() );
    std::pair<int, KnobIPtr>  master = getMaster(dimension);
    if (master.second) {
        KnobParametric* m = dynamic_cast<KnobParametric*>( master.second.get() );
        assert(m);

        return m->getParametricCurve(dimension);
    } else {
        return _curves[dimension];
    }
}

void
KnobParametric::notifyCurveChanged(int dimension)
{
    {
        QMutexLocker l(&_curvesMutex);
        if (_curvesChangesBrackets > 0) {
            _curvesChangedInBrackets.insert(dimension);

            return;
        }
    }
    Q_EMIT curveChanged(dimension);
}

void
KnobParametric::beginCurvesChanges()
{
    {
        QMutexLocker l(&_curvesMutex);
        ++_curvesChangesBrackets;
    }
    KnobDoubleBase::beginCurvesChanges();
    for (const CurvePtr& curve : _curves) {
        curve->beginChanges();
    }
}

bool
KnobParametric::endCurvesChanges()
{
    std::set<int> changed;
    {
        QMutexLocker l(&_curvesMutex);
        if (_curvesChangesBrackets <= 0) {
            return false;
        }
        if (--_curvesChangesBrackets == 0) {
            changed.swap(_curvesChangedInBrackets);
        }
    }
    for (const CurvePtr& curve : _curves) {
        curve->endChanges();
    }
    // the curves first, then the value change (KnobHelper::endCurvesChanges()), as for a single control point
    for (int dimension : changed) {
        Q_EMIT curveChanged(dimension);
    }

    return KnobDoubleBase::endCurvesChanges();
}

StatusEnum
KnobParametric::addControlPoint(ValueChangedReasonEnum reason,
                                int dimension,
                                double key,
                                double value,
                                KeyframeTypeEnum interpolation)
{
    ///Mt-safe as Curve is MT-safe
    if ( ( dimension >= (int)_curves.size() ) ||
         !MathUtils::isFinite(key) || // reject NaN and infinity (works with -ffast-math)
         !MathUtils::isFinite(value) ) {
        return eStatusFailed;
    }

    KeyFrame k(key, value);
    k.setInterpolation(interpolation);
    _curves[dimension]->addKeyFrame(k);
    notifyCurveChanged(dimension);
    evaluateValueChange(0, getCurrentTime(), ViewSpec::all(), reason);

    return eStatusOK;
}

StatusEnum
KnobParametric::addControlPoint(ValueChangedReasonEnum reason,
                                int dimension,
                                double key,
                                double value,
                                double leftDerivative,
                                double rightDerivative,
                                KeyframeTypeEnum interpolation)
{
    ///Mt-safe as Curve is MT-safe
    if ( ( dimension >= (int)_curves.size() ) ||
         !MathUtils::isFinite(key) || // reject NaN and infinity (works with -ffast-math)
         !MathUtils::isFinite(value) ||
         !MathUtils::isFinite(leftDerivative) ||
         !MathUtils::isFinite(rightDerivative) ) {
        return eStatusFailed;
    }

    KeyFrame k(key, value, leftDerivative, rightDerivative);
    k.setInterpolation(interpolation);
    _curves[dimension]->addKeyFrame(k);
    notifyCurveChanged(dimension);
    evaluateValueChange(0, getCurrentTime(), ViewSpec::all(), reason);

    return eStatusOK;
}

StatusEnum
KnobParametric::getValue(int dimension,
                         double parametricPosition,
                         double *returnValue) const
{
    ///Mt-safe as Curve is MT-safe
    if ( dimension >= (int)_curves.size() ) {
        return eStatusFailed;
    }
    try {
        const CurvePtr curve = getParametricCurve(dimension);
        // "The default default value of a parametric curve is to be an identity lookup" (ofxParametricParam.h): a curve
        // without control points (a plug-in that set none on the descriptor, or deleted them all) is the identity
        // (Curve::getValueAt() gives 0 for a curve without keyframes), within the minimum and maximum of the curve, which
        // getValueAt() also applies to a curve with points, with the same comparisons (Curve::clampValueToCurveYRange()):
        // a NaN position stays NaN, and a minimum above the maximum, which a plug-in may set, is no undefined behaviour
        if (curve->getKeyFramesCount() == 0) {
            const Curve::YRange range = curve->getCurveYRange();
            double value = parametricPosition;
            if (value > range.max) {
                value = range.max;
            } else if (value < range.min) {
                value = range.min;
            }
            *returnValue = value;
        } else {
            *returnValue = curve->getValueAt(parametricPosition);
        }
    } catch (...) {
        return eStatusFailed;
    }

    return eStatusOK;
}

StatusEnum
KnobParametric::getNControlPoints(int dimension,
                                  int *returnValue) const
{
    ///Mt-safe as Curve is MT-safe
    if ( dimension >= (int)_curves.size() ) {
        return eStatusFailed;
    }
    *returnValue =  getParametricCurve(dimension)->getKeyFramesCount();

    return eStatusOK;
}

StatusEnum
KnobParametric::getNthControlPoint(int dimension,
                                   int nthCtl,
                                   double *key,
                                   double *value) const
{
    ///Mt-safe as Curve is MT-safe
    if ( dimension >= (int)_curves.size() ) {
        return eStatusFailed;
    }
    KeyFrame kf;
    bool ret = getParametricCurve(dimension)->getKeyFrameWithIndex(nthCtl, &kf);
    if (!ret) {
        return eStatusFailed;
    }
    *key = kf.getTime();
    *value = kf.getValue();

    return eStatusOK;
}

StatusEnum
KnobParametric::getNthControlPoint(int dimension,
                                   int nthCtl,
                                   double *key,
                                   double *value,
                                   double *leftDerivative,
                                   double *rightDerivative) const
{
    ///Mt-safe as Curve is MT-safe
    if ( dimension >= (int)_curves.size() ) {
        return eStatusFailed;
    }
    KeyFrame kf;
    bool ret = getParametricCurve(dimension)->getKeyFrameWithIndex(nthCtl, &kf);
    if (!ret) {
        return eStatusFailed;
    }
    *key = kf.getTime();
    *value = kf.getValue();
    *leftDerivative = kf.getLeftDerivative();
    *rightDerivative = kf.getRightDerivative();

    return eStatusOK;
}

StatusEnum
KnobParametric::setNthControlPointInterpolation(ValueChangedReasonEnum reason,
                                                int dimension,
                                                int nThCtl,
                                                KeyframeTypeEnum interpolation)
{
    ///Mt-safe as Curve is MT-safe
    if ( dimension >= (int)_curves.size() ) {
        return eStatusFailed;
    }
    try {
        _curves[dimension]->setKeyFrameInterpolation(interpolation, nThCtl);
    } catch (...) {
        return eStatusFailed;
    }

    notifyCurveChanged(dimension);
    evaluateValueChange(0, getCurrentTime(), ViewSpec::all(), reason);

    return eStatusOK;
}

StatusEnum
KnobParametric::setNthControlPoint(ValueChangedReasonEnum reason,
                                   int dimension,
                                   int nthCtl,
                                   double key,
                                   double value)
{
    ///Mt-safe as Curve is MT-safe
    if ( ( dimension >= (int)_curves.size() ) ||
         !MathUtils::isFinite(key) || // reject NaN and infinity (works with -ffast-math)
         !MathUtils::isFinite(value) ) {
        return eStatusFailed;
    }
    try {
        _curves[dimension]->setKeyFrameValueAndTime(key, value, nthCtl);
    } catch (...) {
        return eStatusFailed;
    }

    notifyCurveChanged(dimension);
    evaluateValueChange(0, getCurrentTime(), ViewSpec::all(), reason);

    return eStatusOK;
}

StatusEnum
KnobParametric::setNthControlPoint(ValueChangedReasonEnum reason,
                                   int dimension,
                                   int nthCtl,
                                   double key,
                                   double value,
                                   double leftDerivative,
                                   double rightDerivative)
{
    ///Mt-safe as Curve is MT-safe
    if ( ( dimension >= (int)_curves.size() ) ||
         !MathUtils::isFinite(key) || // reject NaN and infinity (works with -ffast-math)
         !MathUtils::isFinite(value) ||
         !MathUtils::isFinite(leftDerivative) ||
         !MathUtils::isFinite(rightDerivative) ) {
        return eStatusFailed;
    }
    int newIdx;
    try {
        _curves[dimension]->setKeyFrameValueAndTime(key, value, nthCtl, &newIdx);
    } catch (...) {
        return eStatusFailed;
    }

    // The control point keeps the derivatives: it becomes free, unless it is broken. A control point with automatic
    // derivatives (smooth...) gets the ones computed from the control points (#2009).
    KeyFrame k;
    if ( _curves[dimension]->getKeyFrameWithIndex(newIdx, &k) && (k.getInterpolation() != eKeyframeTypeFree) &&
         ( k.getInterpolation() != eKeyframeTypeBroken) ) {
        _curves[dimension]->setKeyFrameInterpolation(eKeyframeTypeFree, newIdx);
    }
    _curves[dimension]->setKeyFrameDerivatives(leftDerivative, rightDerivative, newIdx);
    notifyCurveChanged(dimension);
    evaluateValueChange(0, getCurrentTime(), ViewSpec::all(), reason);

    return eStatusOK;
}

StatusEnum
KnobParametric::deleteControlPoint(ValueChangedReasonEnum reason,
                                   int dimension,
                                   int nthCtl)
{
    ///Mt-safe as Curve is MT-safe
    if ( dimension >= (int)_curves.size() ) {
        return eStatusFailed;
    }
    try {
        _curves[dimension]->removeKeyFrameWithIndex(nthCtl);
    } catch (...) {
        return eStatusFailed;
    }
    notifyCurveChanged(dimension);
    evaluateValueChange(0, getCurrentTime(), ViewSpec::all(), reason);

    return eStatusOK;
}

StatusEnum
KnobParametric::deleteAllControlPoints(ValueChangedReasonEnum reason,
                                       int dimension)
{
    ///Mt-safe as Curve is MT-safe
    if ( dimension >= (int)_curves.size() ) {
        return eStatusFailed;
    }
    _curves[dimension]->clearKeyFrames();
    notifyCurveChanged(dimension);
    evaluateValueChange(0, getCurrentTime(), ViewSpec::all(), reason);

    return eStatusOK;
}

void
KnobParametric::cloneExtraData(KnobI* other,
                               int dimension,
                               int otherDimension)
{
    KnobParametric* isParametric = dynamic_cast<KnobParametric*>(other);

    if (!isParametric) {
        return;
    }
    if (dimension == -1) {
        int dimMin = std::min( getDimension(), isParametric->getDimension() );
        for (int i = 0; i < dimMin; ++i) {
            _curves[i]->clone(*isParametric->_curves[i]);
        }
    } else {
        if (otherDimension == -1) {
            otherDimension = dimension;
        }
        assert( dimension >= 0 && dimension < getDimension() && otherDimension >= 0 && otherDimension < other->getDimension() );
        _curves[dimension]->clone(*isParametric->_curves[otherDimension]);
    }
}

bool
KnobParametric::cloneExtraDataAndCheckIfChanged(KnobI* other,
                                                int dimension,
                                                int otherDimension)
{
    ///Mt-safe as Curve is MT-safe
    KnobParametric* isParametric = dynamic_cast<KnobParametric*>(other);

    if (!isParametric) {
        return false;
    }
    bool hasChanged = false;
    if (dimension == -1) {
        int dimMin = std::min( getDimension(), isParametric->getDimension() );
        for (int i = 0; i < dimMin; ++i) {
            hasChanged |= _curves[i]->cloneAndCheckIfChanged(*isParametric->_curves[i]);
        }
    } else {
        if (otherDimension == -1) {
            otherDimension = dimension;
        }
        assert( dimension >= 0 && dimension < getDimension() && otherDimension >= 0 && otherDimension < other->getDimension() );
        hasChanged |= _curves[dimension]->cloneAndCheckIfChanged(*isParametric->_curves[otherDimension]);
    }

    return hasChanged;
}

void
KnobParametric::cloneExtraData(KnobI* other,
                               double /*offset*/,
                               const RangeD* /*range*/,
                               int dimension,
                               int otherDimension)
{
    // The parametric curves are functions of the parametric variable, not of time: the time offset and the
    // frame range (of paramCopy() in the OFX parameter suite) do not apply to them.
    cloneExtraData(other, dimension, otherDimension);
}

void
KnobParametric::saveParametricCurves(std::list<Curve >* curves) const
{
    for (U32 i = 0; i < _curves.size(); ++i) {
        curves->push_back(*_curves[i]);
    }
}

void
KnobParametric::loadParametricCurves(const std::list<Curve > & curves)
{
    assert( !_curves.empty() );
    int i = 0;
    for (std::list<Curve >::const_iterator it = curves.begin(); it != curves.end(); ++it) {
        _curves[i]->clone(*it);
        ++i;
    }
}

void
KnobParametric::resetExtraToDefaultValue(int dimension)
{
    StatusEnum s = deleteAllControlPoints(eValueChangedReasonNatronInternalEdited, dimension);

    Q_UNUSED(s);
    _curves[dimension]->clone(*_defaultCurves[dimension]);
    notifyCurveChanged(dimension);
}

void
KnobParametric::setDefaultCurvesFromCurves()
{
    assert( _curves.size() == _defaultCurves.size() );
    for (std::size_t i = 0; i < _curves.size(); ++i) {
        _defaultCurves[i]->clone(*_curves[i]);
    }
    // the curves were counted as changes from the (empty) defaults when they were added: a new node saved its
    // default curves, which a Python project, which sets them again, didn't (#2017)
    computeHasModifications();
}

bool
KnobParametric::hasModificationsVirtual(int dimension) const
{
    assert( dimension >= 0 && dimension < (int)_curves.size() );
    // compare the counts first: copying the control points of the curve at each change of one of them would make
    // setting N control points O(N^2)
    if ( _defaultCurves[dimension]->getKeyFramesCount() != _curves[dimension]->getKeyFramesCount() ) {
        return true;
    }
    KeyFrameSet defKeys = _defaultCurves[dimension]->getKeyFrames_mt_safe();
    KeyFrameSet keys = _curves[dimension]->getKeyFrames_mt_safe();
    if ( defKeys.size() != keys.size() ) {
        return true;
    }
    KeyFrameSet::iterator itO = defKeys.begin();
    for (KeyFrameSet::iterator it = keys.begin(); it != keys.end(); ++it, ++itO) {
        if (*it != *itO) {
            return true;
        }
    }

    return false;
}

void
KnobParametric::onKnobAboutToAlias(const KnobIPtr& slave)
{
    KnobParametric* isParametric = dynamic_cast<KnobParametric*>( slave.get() );

    if (isParametric) {
        _defaultCurves.resize( isParametric->_defaultCurves.size() );
        _curvesColor.resize( isParametric->_curvesColor.size() );
        assert( _curvesColor.size() == _defaultCurves.size() );
        for (std::size_t i = 0; i < isParametric->_defaultCurves.size(); ++i) {
            _defaultCurves[i] = std::make_shared<Curve>(this, i);
            _defaultCurves[i]->clone(*isParametric->_defaultCurves[i]);
            _curvesColor[i] = isParametric->_curvesColor[i];
        }
    }
}

/******************************KnobTable**************************************/


KnobTable::KnobTable(KnobHolder* holder,
                     const std::string &label,
                     int dimension,
                     bool declaredByPlugin)
    : KnobStringBase(holder, label, dimension, declaredByPlugin)
{
}

KnobTable::KnobTable(KnobHolder* holder,
                     const QString &label,
                     int dimension,
                     bool declaredByPlugin)
    : KnobStringBase(holder, label.toStdString(), dimension, declaredByPlugin)
{
}

KnobTable::~KnobTable()
{
}

void
KnobTable::getTableSingleCol(std::list<std::string>* table)
{
    std::list<std::vector<std::string> > tmp;

    getTable(&tmp);
    for (std::list<std::vector<std::string> >::iterator it = tmp.begin(); it != tmp.end(); ++it) {
        table->push_back( (*it)[0] );
    }
}

void
KnobTable::getTable(std::list<std::vector<std::string> >* table)
{
    decodeFromKnobTableFormat(getValue(), table);
}

void
KnobTable::decodeFromKnobTableFormat(const std::string& value,
                                     std::list<std::vector<std::string> >* table)
{
    QString raw = QString::fromUtf8( value.c_str() );

    if ( raw.isEmpty() ) {
        return;
    }
    const int colsCount = getColumnsCount();
    assert(colsCount > 0);

    // The value may come from a script or a file: a value that is not a table throws, in every build (#3136)
    const auto wronglyEncoded = [this]() {
        KnobHolder* holder = getHolder();
        QString knobName;
        EffectInstance* effect = dynamic_cast<EffectInstance*>(holder);
        if (effect) {
            knobName += QString::fromUtf8( effect->getNode()->getFullyQualifiedName().c_str() );
            knobName += QString::fromUtf8(".");
        }
        knobName += QString::fromUtf8( getName().c_str() );
        QString err = tr("%1 table is wrongly encoded, check your project file or report an issue to the developers").arg(knobName);

        return std::logic_error( err.toStdString() );
    };

    QString startTag = QString::fromUtf8("<%1>");
    QString endTag = QString::fromUtf8("</%1>");
    int lastFoundIndex = 0;

    for (;; ) {
        std::vector<std::string> row;
        for (int colIndex = 0; colIndex < colsCount; ++colIndex) {
            QString colLabel = QString::fromUtf8( getColumnLabel(colIndex).c_str() );
            const QString startToFind = startTag.arg(colLabel);
            const QString endToFind = endTag.arg(colLabel);

            lastFoundIndex = raw.indexOf(startToFind, lastFoundIndex);
            if (lastFoundIndex == -1) {
                // the end of the table (a last row without all its columns is dropped, as it always was)
                return;
            }

            lastFoundIndex += startToFind.size();

            int endNamePos = raw.indexOf(endToFind, lastFoundIndex);
            if (endNamePos == -1) {
                throw wronglyEncoded();
            }

            std::string value = raw.mid(lastFoundIndex, endNamePos - lastFoundIndex).toStdString();
            lastFoundIndex = endNamePos;


            // In order to use XML tags, the text inside the tags has to be unescaped.
            value = Project::unescapeXML(value);

            row.push_back(value);
        }
        table->push_back(row);
    }
} // KnobTable::decodeFromKnobTableFormat

std::string
KnobTable::encodeToKnobTableFormatSingleCol(const std::list<std::string>& table)
{
    std::list<std::vector<std::string> > tmp;

    for (std::list<std::string>::const_iterator it = table.begin(); it != table.end(); ++it) {
        std::vector<std::string> vec;
        vec.push_back(*it);
        tmp.push_back(vec);
    }

    return encodeToKnobTableFormat(tmp);
}

std::string
KnobTable::encodeToKnobTableFormat(const std::list<std::vector<std::string> >& table)
{
    std::stringstream ss;


    for (std::list<std::vector<std::string> >::const_iterator it = table.begin(); it != table.end(); ++it) {
        // In order to use XML tags, the text inside the tags has to be escaped.
        for (std::size_t c = 0; c < it->size(); ++c) {
            std::string label = getColumnLabel(c);
            ss << "<" << label << ">";
            std::string value = Project::escapeXML( (*it)[c] );
            ss << value;
            ss << "</" << label << ">";
        }
    }

    return ss.str();
}

void
KnobTable::setTableSingleCol(const std::list<std::string>& table)
{
    std::list<std::vector<std::string> > tmp;

    for (std::list<std::string>::const_iterator it = table.begin(); it != table.end(); ++it) {
        std::vector<std::string> vec;
        vec.push_back(*it);
        tmp.push_back(vec);
    }
    setTable(tmp);
}

void
KnobTable::setTable(const std::list<std::vector<std::string> >& table)
{
    setValue( encodeToKnobTableFormat(table) );
}

void
KnobTable::appendRowSingleCol(const std::string& row)
{
    std::vector<std::string> tmp;

    tmp.push_back(row);
    appendRow(tmp);
}

void
KnobTable::appendRow(const std::vector<std::string>& row)
{
    std::list<std::vector<std::string> > table;

    getTable(&table);
    table.push_back(row);
    setTable(table);
}

void
KnobTable::insertRowSingleCol(int index,
                              const std::string& row)
{
    std::vector<std::string> tmp;

    tmp.push_back(row);
    insertRow(index, tmp);
}

void
KnobTable::insertRow(int index,
                     const std::vector<std::string>& row)
{
    std::list<std::vector<std::string> > table;

    getTable(&table);
    if ( (index < 0) || ( index >= (int)table.size() ) ) {
        table.push_back(row);
    } else {
        std::list<std::vector<std::string> >::iterator pos = table.begin();
        std::advance(pos, index);
        table.insert(pos, row);
    }

    setTable(table);
}

void
KnobTable::removeRow(int index)
{
    std::list<std::vector<std::string> > table;

    getTable(&table);
    if ( (index < 0) || ( index >= (int)table.size() ) ) {
        return;
    }
    std::list<std::vector<std::string> >::iterator pos = table.begin();
    std::advance(pos, index);
    table.erase(pos);
    setTable(table);
}

const std::string KnobLayers::_typeNameStr("Layers");
const std::string&
KnobLayers::typeNameStatic()
{
    return _typeNameStr;
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_KnobTypes.cpp"
