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

#include "Curve.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <cassert>
#include <limits>
#include <stdexcept>
#include <vector>

#include "Engine/AppManager.h"

#include "Engine/CurvePrivate.h"
#include "Engine/Interpolation.h"
#include "Engine/KnobTypes.h"
#include "Engine/KnobFile.h"
#include "Engine/Smooth1D.h"

NATRON_NAMESPACE_ENTER


NATRON_NAMESPACE_ANONYMOUS_ENTER

struct KeyFrameCloner
{
    KeyFrame operator()(const KeyFrame & kf) const
    {
        return KeyFrame(kf);
    }
};

class KeyFrameTimePredicate
{
public:
    KeyFrameTimePredicate(double t)
        : _t(t)
    {
    };

    bool operator()(const KeyFrame & f)
    {
        return f.getTime() == _t;
    }

private:
    double _t;
};

NATRON_NAMESPACE_ANONYMOUS_EXIT


/************************************KEYFRAME************************************/

KeyFrame::KeyFrame()
    : _time(0.)
    , _value(0.)
    , _leftDerivative(0.)
    , _rightDerivative(0.)
    , _interpolation(eKeyframeTypeSmooth)
{
}

KeyFrame::KeyFrame(double time,
                   double initialValue,
                   double leftDerivative,
                   double rightDerivative,
                   KeyframeTypeEnum interpolation)
    : _time(time)
    , _value(initialValue)
    , _leftDerivative(leftDerivative)
    , _rightDerivative(rightDerivative)
    , _interpolation(interpolation)
{
    assert( !std::isnan(_time) && !std::isinf(_time) );
    assert( !std::isnan(_value) && !std::isinf(_value) );
    assert( !std::isnan(_leftDerivative) && !std::isinf(_leftDerivative) );
    assert( !std::isnan(_rightDerivative) && !std::isinf(_rightDerivative) );
}

KeyFrame::KeyFrame(const KeyFrame & other)
    : _time(other._time)
    , _value(other._value)
    , _leftDerivative(other._leftDerivative)
    , _rightDerivative(other._rightDerivative)
    , _interpolation(other._interpolation)
{
    assert( !std::isnan(_time) && !std::isinf(_time) );
    assert( !std::isnan(_value) && !std::isinf(_value) );
    assert( !std::isnan(_leftDerivative) && !std::isinf(_leftDerivative) );
    assert( !std::isnan(_rightDerivative) && !std::isinf(_rightDerivative) );
}

void
KeyFrame::operator=(const KeyFrame & o)
{
    _time = o._time;
    _value = o._value;
    _leftDerivative = o._leftDerivative;
    _rightDerivative = o._rightDerivative;
    _interpolation = o._interpolation;
    assert( !std::isnan(_time) && !std::isinf(_time) );
    assert( !std::isnan(_value) && !std::isinf(_value) );
    assert( !std::isnan(_leftDerivative) && !std::isinf(_leftDerivative) );
    assert( !std::isnan(_rightDerivative) && !std::isinf(_rightDerivative) );
}

KeyFrame::~KeyFrame()
{
}

void
KeyFrame::setLeftDerivative(double leftDerivative)
{
    _leftDerivative = leftDerivative;
    assert( !std::isnan(_leftDerivative) && !std::isinf(_leftDerivative) );
}

void
KeyFrame::setRightDerivative(double rightDerivative)
{
    _rightDerivative = rightDerivative;
    assert( !std::isnan(_rightDerivative) && !std::isinf(_rightDerivative) );
}

void
KeyFrame::setValue(double value)
{
    _value = value;
    assert( !std::isnan(_value) && !std::isinf(_value) );
}

void
KeyFrame::setTime(double time)
{
    _time = time;
    assert( !std::isnan(_time) && !std::isinf(_time) );
}

void
KeyFrame::setInterpolation(KeyframeTypeEnum interp)
{
    _interpolation = interp;
}

KeyframeTypeEnum
KeyFrame::getInterpolation() const
{
    return _interpolation;
}

double
KeyFrame::getValue() const
{
    return _value;
}

double
KeyFrame::getTime() const
{
    return _time;
}

double
KeyFrame::getLeftDerivative() const
{
    return _leftDerivative;
}

double
KeyFrame::getRightDerivative() const
{
    return _rightDerivative;
}

/************************************CURVEPATH************************************/

Curve::Curve()
    : _imp(new CurvePrivate)
{
}

Curve::Curve(KnobI *owner,
             int dimensionInOwner)
    : _imp(new CurvePrivate)
{
    assert(owner);
    _imp->owner = owner;
    _imp->dimensionInOwner = dimensionInOwner;
    //std::string typeName = _imp->owner->typeName(); // crashes because the Knob constructor is not finished at this point
    bool found = false;
    // use RTTI to guess curve type
    if (!found) {
        KnobDouble* k = dynamic_cast<KnobDouble*>(owner);
        if (k) {
            _imp->type = CurvePrivate::eCurveTypeDouble;
            found = true;
        }
    }
    if (!found) {
        KnobColor* k = dynamic_cast<KnobColor*>(owner);
        if (k) {
            _imp->type = CurvePrivate::eCurveTypeDouble;
            found = true;
        }
    }
    if (!found) {
        KnobInt* k = dynamic_cast<KnobInt*>(owner);
        if (k) {
            _imp->type = CurvePrivate::eCurveTypeInt;
            found = true;
        }
    }
    if (!found) {
        KnobChoice* k = dynamic_cast<KnobChoice*>(owner);
        if (k) {
            _imp->type = CurvePrivate::eCurveTypeIntConstantInterp;
            found = true;
        }
    }
    if (!found) {
        KnobString* k = dynamic_cast<KnobString*>(owner);
        if (k) {
            _imp->type = CurvePrivate::eCurveTypeString;
            found = true;
        }
    }
    if (!found) {
        KnobFile* k = dynamic_cast<KnobFile*>(owner);
        if (k) {
            _imp->type = CurvePrivate::eCurveTypeString;
            found = true;
        }
    }
    if (!found) {
        KnobOutputFile* k = dynamic_cast<KnobOutputFile*>(owner);
        if (k) {
            _imp->type = CurvePrivate::eCurveTypeString;
            found = true;
        }
    }
    if (!found) {
        KnobPath* k = dynamic_cast<KnobPath*>(owner);
        if (k) {
            _imp->type = CurvePrivate::eCurveTypeString;
            found = true;
        }
    }
    if (!found) {
        KnobBool* k = dynamic_cast<KnobBool*>(owner);
        if (k) {
            _imp->type = CurvePrivate::eCurveTypeBool;
            found = true;
        }
    }

    if (!found) {
        KnobParametric* parametric = dynamic_cast<KnobParametric*>(owner);
        if (parametric) {
            _imp->isParametric = true;
            found = true;
        }
    }
    assert(found);
}

Curve::Curve(const Curve & other)
    : _imp( new CurvePrivate )
{
    *this = other;
}

Curve::~Curve()
{
    clearKeyFrames();
}

void
Curve::setPeriodic(bool periodic)
{
    std::lock_guard<std::recursive_mutex> k(_imp->_lock);
    _imp->isPeriodic = periodic;
    _imp->clearKeyFrames();
}

bool
Curve::isCurvePeriodic() const
{
    return _imp->isPeriodic;
}

void
Curve::operator=(const Curve & other)
{
    std::lock_guard<std::recursive_mutex> lo(other._imp->_lock);
    // the keyframes of other, with up to date derivatives
    other.refreshPendingDerivatives_internal();
    *_imp = *other._imp;
}

void
Curve::clearKeyFrames()
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    _imp->clearKeyFrames();
}

bool
Curve::areKeyFramesTimeClampedToIntegers() const
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    return !_imp->isParametric;
}

void
Curve::clone(const Curve & other)
{
    // Read other's keys and flag under other's lock only, before locking this:
    // locking both (A.clone(B) and B.clone(A) at the same time) could deadlock.
    KeyFrameSet otherKeys;
    bool mustRefreshDerivatives;
    {
        std::lock_guard<std::recursive_mutex> lo(other._imp->_lock);
        other.refreshPendingDerivatives_internal();
        otherKeys = other._imp->keyFrames;
        mustRefreshDerivatives = other._imp->mustRefreshDerivatives;
    }
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    _imp->clearKeyFrames();
    std::transform( otherKeys.begin(), otherKeys.end(), std::inserter( _imp->keyFrames, _imp->keyFrames.begin() ), KeyFrameCloner() );
    // The flag is not propagated to this curve: it is set explicitly only on the curves of
    // the temporary knobs of KnobSerialization (see setMustRefreshDerivatives()), and the
    // final curve, cloned from them, keeps no flag.
    if (mustRefreshDerivatives) {
        // other was loaded from a file with NaN values: its derivatives must be recomputed
        // with this curve's properties (e.g. periodicity)
        refreshAutomaticDerivatives();
    }
    onCurveChanged();
}

void
Curve::setMustRefreshDerivatives()
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    _imp->mustRefreshDerivatives = true;
}

bool
Curve::getMustRefreshDerivatives() const
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    return _imp->mustRefreshDerivatives;
}

void
Curve::refreshAutomaticDerivatives()
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    refreshAutomaticDerivatives_internal();
}

bool
Curve::cloneAndCheckIfChanged(const Curve& other)
{
    // Read other's keys and flag under other's lock only, before locking this (see clone()).
    KeyFrameSet otherKeys;
    bool mustRefreshDerivatives;
    {
        std::lock_guard<std::recursive_mutex> lo(other._imp->_lock);
        other.refreshPendingDerivatives_internal();
        otherKeys = other._imp->keyFrames;
        mustRefreshDerivatives = other._imp->mustRefreshDerivatives;
    }
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);
    // compared with other's keyframes, whose derivatives are up to date
    refreshPendingDerivatives_internal();

    if (mustRefreshDerivatives) {
        // other was loaded from a file with NaN values (#1267): copy the keys and recompute
        // the derivatives with this curve's properties (e.g. periodicity), as clone() does.
        // This is the last step of loading a project (Node::loadKnob() -> cloneAndUpdateGui()).
        _imp->clearKeyFrames();
        std::transform( otherKeys.begin(), otherKeys.end(), std::inserter( _imp->keyFrames, _imp->keyFrames.begin() ), KeyFrameCloner() );
        refreshAutomaticDerivatives();
        onCurveChanged();

        return true;
    }

    bool hasChanged = false;

    if ( otherKeys.size() != _imp->keyFrames.size() ) {
        hasChanged = true;
    }
    if (!hasChanged) {
        assert( otherKeys.size() == _imp->keyFrames.size() );
        KeyFrameSet::iterator oit = otherKeys.begin();
        for (KeyFrameSet::iterator it = _imp->keyFrames.begin(); it != _imp->keyFrames.end(); ++it, ++oit) {
            if (*it != *oit) {
                hasChanged = true;
                break;
            }
        }
    }
    if (hasChanged) {
        _imp->clearKeyFrames();
        std::transform( otherKeys.begin(), otherKeys.end(), std::inserter( _imp->keyFrames, _imp->keyFrames.begin() ), KeyFrameCloner() );
        onCurveChanged();
    }

    return hasChanged;
}

void
Curve::clone(const Curve & other,
             double offset,
             const RangeD* range)
{
    KeyFrameSet otherKeys = other.getKeyFrames_mt_safe();
    // NULL means all the keyframes. In paramCopy() from the OFX parameter suite, [0, 0] also means all the
    // keyframes: OfxKeyFrame::copyFrom() passes NULL then.
    bool copyRange = range != NULL;
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    _imp->clearKeyFrames();
    for (KeyFrameSet::iterator it = otherKeys.begin(); it != otherKeys.end(); ++it) {
        double time = it->getTime();
        if ( copyRange && ( (time < range->min) || (time > range->max) ) ) {
            continue;
        }
        KeyFrame k(*it);
        if (offset != 0) {
            k.setTime(time + offset);
        }
        _imp->keyFrames.insert(k);
    }
    onCurveChanged();
}

double
Curve::getMinimumTimeCovered() const
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    assert( !_imp->keyFrames.empty() );

    return ( *_imp->keyFrames.begin() ).getTime();
}

double
Curve::getMaximumTimeCovered() const
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    assert( !_imp->keyFrames.empty() );

    return ( *_imp->keyFrames.rbegin() ).getTime();
}

bool
Curve::addKeyFrame(KeyFrame key)
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    // bool, string and choice keyframes are constant. A new keyframe of an int parameter is constant too, unless its
    // plug-in set the parameter's interpolation (kOfxParamInterpType, KnobI::setDefaultKeyFrameInterpolation()); a
    // keyframe that replaces one at the same time takes the interpolation of the keyframe it replaces, which the user
    // may have changed in the Curve Editor, whatever the interpolation it comes with (a keyframe pasted from a double
    // parameter, for example)
    if ( (_imp->type == CurvePrivate::eCurveTypeBool) || (_imp->type == CurvePrivate::eCurveTypeString) ||
         ( _imp->type == CurvePrivate::eCurveTypeIntConstantInterp) ) {
        key.setInterpolation(eKeyframeTypeConstant);
    } else if (_imp->type == CurvePrivate::eCurveTypeInt) {
        KeyframeTypeEnum ownerInterp = eKeyframeTypeNone;
        const bool hasInterp = _imp->owner && _imp->owner->getDefaultKeyFrameInterpolation(&ownerInterp);
        if (!hasInterp) {
            const KeyFrameSet::const_iterator replaced = _imp->keyFrames.find(key);
            const bool isNew = ( replaced == _imp->keyFrames.end() );
            key.setInterpolation(isNew ? eKeyframeTypeConstant : replaced->getInterpolation());
        }
    }

    std::pair<KeyFrameSet::iterator, bool> it = addKeyFrameNoUpdate(key);

    it.first = evaluateCurveChanged(it.first);

    return it.second;
}

std::pair<KeyFrameSet::iterator, bool> Curve::addKeyFrameNoUpdate(const KeyFrame & cp)
{
    // PRIVATE - should not lock
    if (!_imp->isParametric) { //< if keyframes are clamped to integers
        std::pair<KeyFrameSet::iterator, bool> newKey = _imp->keyFrames.insert(cp);
        // keyframe at this time exists, erase and insert again
        bool addedKey = true;
        if (!newKey.second) {
            _imp->keyFrames.erase(newKey.first);
            newKey = _imp->keyFrames.insert(cp);
            assert(newKey.second);
            addedKey = false;
        }

        return std::make_pair(newKey.first, addedKey);
    } else {
        bool addedKey = true;
        double paramEps = NATRON_CURVE_X_SPACING_EPSILON;
        // the first keyframe closer than paramEps, if any (the keyframes are sorted by time)
        KeyFrameSet::iterator it = _imp->keyFrames.lower_bound( KeyFrame(cp.getTime() - paramEps, 0.) );
        for (; it != _imp->keyFrames.end() && it->getTime() < cp.getTime() + paramEps; ++it) {
            if (std::abs( it->getTime() - cp.getTime() ) < paramEps) {
                _imp->keyFrames.erase(it);
                addedKey = false;
                break;
            }
        }
        std::pair<KeyFrameSet::iterator, bool> newKey = _imp->keyFrames.insert(cp);
        newKey.second = addedKey;

        return newKey;
    }
}

void
Curve::removeKeyFrame(KeyFrameSet::const_iterator it)
{
    // PRIVATE - should not lock
    const double time = it->getTime();

    _imp->keyFrames.erase(it);
    refreshAutomaticDerivatives_internal(time, time);
    onCurveChanged();
}

void
Curve::removeKeyFrameWithIndex(int index)
{
    if (index == -1) {
        return;
    }
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    removeKeyFrame( atIndex(index) );
}

void
Curve::removeKeyFrameWithTime(double time)
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);
    KeyFrameSet::iterator it = find(time);

    if ( it == _imp->keyFrames.end() ) {
        throw std::out_of_range("Curve::removeKeyFrameWithTime: non-existent keyframe");
    }

    removeKeyFrame(it);
}

void
Curve::removeKeyFramesBeforeTime(double time,
                                 std::list<int>* keyframeRemoved)
{
    KeyFrameSet newSet;
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    for (KeyFrameSet::iterator it = _imp->keyFrames.begin(); it != _imp->keyFrames.end(); ++it) {
        if (it->getTime() < time) {
            keyframeRemoved->push_back( it->getTime() );
            continue;
        }
        newSet.insert(*it);
    }
    _imp->keyFrames = newSet;
    refreshAutomaticDerivatives_internal();
    onCurveChanged();
}

void
Curve::removeKeyFramesAfterTime(double time,
                                std::list<int>* keyframeRemoved)
{
    KeyFrameSet newSet;
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    for (KeyFrameSet::iterator it = _imp->keyFrames.begin(); it != _imp->keyFrames.end(); ++it) {
        if (it->getTime() > time) {
            keyframeRemoved->push_back( it->getTime() );
            continue;
        }
        newSet.insert(*it);
    }
    _imp->keyFrames = newSet;
    refreshAutomaticDerivatives_internal();
    onCurveChanged();
}

bool
Curve::getKeyFrameWithIndex(int index,
                            KeyFrame* k) const
{
    assert(k);
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);
    if ( (index < 0) || ( (int)_imp->keyFrames.size() <= index ) ) {
        return false;
    }
    refreshPendingDerivatives_internal();
    *k = *atIndex(index);

    return true;
}

bool
Curve::getNearestKeyFrameWithTime(double time,
                                  KeyFrame* k) const
{
    assert(k);
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);
    refreshPendingDerivatives_internal();
    if ( _imp->keyFrames.empty() ) {
        return false;
    }
    if (_imp->keyFrames.size() == 1) {
        *k = *_imp->keyFrames.begin();

        return true;
    }

    KeyFrame kt(time, 0.); // virtual keyframe at t for comparison
    KeyFrameSet::const_iterator lower = _imp->keyFrames.lower_bound(kt);
    if ( lower == _imp->keyFrames.end() ) {
        // all elements are before, take the last one
        *k = *_imp->keyFrames.rbegin();

        return true;
    }
    if (lower->getTime() >= time) {
        // we are before the first element, return it
        *k = *lower;

        return true;
    }
    KeyFrameSet::const_iterator upper = _imp->keyFrames.upper_bound(kt);
    if ( upper == _imp->keyFrames.end() ) {
        // no element after this one, return the lower bound
        *k = *lower;

        return true;
    }

    // upper and lower are both valid iterators, take the closest one
    assert(time - lower->getTime() > 0);
    assert(upper->getTime() - time > 0);

    if ( (upper->getTime() - time) < ( time - lower->getTime() ) ) {
        *k = *upper;
    } else {
        *k = *lower;
    }

    return true;
}

bool
Curve::getPreviousKeyframeTime(double time,
                               KeyFrame* k) const
{
    assert(k);
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);
    refreshPendingDerivatives_internal();
    if ( _imp->keyFrames.empty() ) {
        return false;
    }
    KeyFrameSet::const_iterator upper = _imp->keyFrames.end();
    for (KeyFrameSet::const_iterator it = _imp->keyFrames.begin(); it != _imp->keyFrames.end(); ++it) {
        if (it->getTime() > time) {
            upper = it;
            break;
        } else if (it->getTime() == time) {
            if ( it == _imp->keyFrames.begin() ) {
                return false;
            } else {
                --it;
                *k = *it;

                return true;
            }
        }
    }
    if ( upper == _imp->keyFrames.end() ) {
        *k = *_imp->keyFrames.rbegin();

        return true;
    } else if ( upper == _imp->keyFrames.begin() ) {
        return false;
    } else {
        ///If we reach here the previous keyframe is exactly the previous to upper because we already checked
        ///in the for loop that the previous key wasn't equal to the given time
        --upper;
        assert(upper->getTime() < time);
        *k = *upper;

        return true;
    }
}

bool
Curve::getNextKeyframeTime(double time,
                           KeyFrame* k) const
{
    assert(k);
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);
    refreshPendingDerivatives_internal();
    if ( _imp->keyFrames.empty() ) {
        return false;
    }
    KeyFrameSet::const_iterator upper = _imp->keyFrames.end();
    for (KeyFrameSet::const_iterator it = _imp->keyFrames.begin(); it != _imp->keyFrames.end(); ++it) {
        if (it->getTime() > time) {
            upper = it;
            break;
        }
    }
    if ( upper == _imp->keyFrames.end() ) {
        return false;
    } else {
        *k = *upper;

        return true;
    }
}

int
Curve::getNKeyFramesInRange(double first,
                            double last) const
{
    int ret = 0;
    std::lock_guard<std::recursive_mutex> k(_imp->_lock);
    KeyFrameSet::const_iterator upper = _imp->keyFrames.end();

    for (KeyFrameSet::const_iterator it = _imp->keyFrames.begin(); it != _imp->keyFrames.end(); ++it) {
        if (it->getTime() >= first) {
            upper = it;
            break;
        }
    }
    for (; upper != _imp->keyFrames.end(); ++upper) {
        if (upper->getTime() >= last) {
            break;
        }
        ++ret;
    }

    return ret;
}

bool
Curve::getKeyFrameWithTime(double time,
                           KeyFrame* k) const
{
    assert(k);
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);
    // (a time without a keyframe doesn't need the derivatives: e.g. Knob<T>::setValueAtTime() of a new keyframe)
    if ( find(time) == _imp->keyFrames.end() ) {
        return false;
    }
    refreshPendingDerivatives_internal();
    *k = *find(time);

    return true;
}

// xMax - xMin, the period of a periodic curve, or 0 if a curve with this range is not periodic: an empty range,
// or the default one, which is unbounded ([lowest(), max()]); its difference overflows, which debug builds trap
// (SIGFPE when a keyframe is set).
static double
periodOfRange(double xMin,
              double xMax)
{
    if ( !(xMax > xMin) ) {
        return 0.;
    }
    // the half-difference never overflows
    if ( (xMax * 0.5 - xMin * 0.5) > (std::numeric_limits<double>::max() * 0.5) ) {
        return 0.;
    }
    // volatile: the optimizer must not compute the difference before the test above (clang -O2 did)
    const volatile double max = xMax;

    return max - xMin;
}

/// Bring t back into the half-open period [firstKeyTime, firstKeyTime + period), which starts
/// at the first keyframe of a periodic curve (period > 0).
/// The period must be half-open: a keyframe at firstKeyTime + period is the same point as the
/// first keyframe, and t = firstKeyTime + period must not use the zero-width segment between
/// them (see #1267).
static double
wrapIntoPeriod(double t,
               double firstKeyTime,
               double period)
{
    assert(period > 0.);
    if (t < firstKeyTime || t >= firstKeyTime + period) {
        // This brings t into firstKeyTime - period < t < firstKeyTime + period
        t = std::fmod(t - firstKeyTime, period ) + firstKeyTime;
        if (t < firstKeyTime) {
            t += period;
        }
        if (t >= firstKeyTime + period) {
            // rounding error in the line above
            t = firstKeyTime;
        }
        // (with large times, firstKeyTime + period may round to firstKeyTime)
        assert( t >= firstKeyTime && (t < firstKeyTime + period || firstKeyTime + period == firstKeyTime) );
    }

    return t;
}

/// compute interpolation parameters from keyframes and an iterator
/// to the next keyframe (the first with time > t)
static void
interParams(const KeyFrameSet &keyFrames,
            bool isPeriodic,
            double xMin,
            double xMax,
            double *t,
            KeyFrameSet::const_iterator itup,
            double *tcur,
            double *vcur,
            double *vcurDerivRight,
            KeyframeTypeEnum *interp,
            double *tnext,
            double *vnext,
            double *vnextDerivLeft,
            KeyframeTypeEnum *interpNext)
{

    assert(keyFrames.size() >= 1);
    assert( itup == keyFrames.end() || *t < itup->getTime() );
    const double period = periodOfRange(xMin, xMax);
    if (period == 0.) {
        isPeriodic = false;
    }
    if (isPeriodic) {
        // If the curve is periodic, bring t back into the period that starts at the first keyframe.
        assert(xMin < xMax);
        *t = wrapIntoPeriod(*t, keyFrames.begin()->getTime(), period);
        itup = keyFrames.upper_bound(KeyFrame(*t, 0.));
    }
    if ( itup == keyFrames.begin() ) {
        // We are in the case where all keys have a greater time
        // If periodic, we are in between xMin and the first keyframe
        if (isPeriodic) {
            *tnext = itup->getTime();
            *vnext = itup->getValue();
            *vnextDerivLeft = itup->getLeftDerivative();
            *interpNext = itup->getInterpolation();
            KeyFrameSet::const_reverse_iterator last =  keyFrames.rbegin();
            *tcur = last->getTime() - period;
            *vcur = last->getValue();
            *vcurDerivRight = last->getRightDerivative();
            *interp = last->getInterpolation();
        } else {
            *tnext = itup->getTime();
            *vnext = itup->getValue();
            *vnextDerivLeft = itup->getLeftDerivative();
            *interpNext = itup->getInterpolation();
            *tcur = *tnext - 1.;
            *vcur = *vnext;
            *vcurDerivRight = 0.;
            *interp = eKeyframeTypeNone;
        }

    } else if ( itup == keyFrames.end() ) {

        // We are in the case where no key has a greater time
        // If periodic, we are in-between the last keyframe and xMax
        if (isPeriodic) {
            KeyFrameSet::const_iterator next = keyFrames.begin();
            KeyFrameSet::const_reverse_iterator prev = keyFrames.rbegin();
            *tcur = prev->getTime();
            *vcur = prev->getValue();
            *vcurDerivRight = prev->getRightDerivative();
            *interp = prev->getInterpolation();
            *tnext = next->getTime() + period;
            *vnext = next->getValue();
            *vnextDerivLeft = next->getLeftDerivative();
            *interpNext = next->getInterpolation();
        } else {

            KeyFrameSet::const_reverse_iterator itlast = keyFrames.rbegin();
            *tcur = itlast->getTime();
            *vcur = itlast->getValue();
            *vcurDerivRight = itlast->getRightDerivative();
            *interp = itlast->getInterpolation();
            *tnext = *tcur + 1.;
            *vnext = *vcur;
            *vnextDerivLeft = 0.;
            *interpNext = eKeyframeTypeNone;
        }
        
    } else {
        // between two keyframes
        // get the last keyframe with time <= t
        KeyFrameSet::const_iterator itcur = itup;
        --itcur;
        assert(itcur->getTime() <= *t);
        *tcur = itcur->getTime();
        *vcur = itcur->getValue();
        *vcurDerivRight = itcur->getRightDerivative();
        *interp = itcur->getInterpolation();
        *tnext = itup->getTime();
        *vnext = itup->getValue();
        *vnextDerivLeft = itup->getLeftDerivative();
        *interpNext = itup->getInterpolation();
    }
}

Curve::Segment
Curve::segmentAt(const KeyFrameSet& keys,
                 bool isPeriodic,
                 double xMin,
                 double xMax,
                 double t)
{
    if ( keys.empty() ) {
        throw std::invalid_argument("Curve::segmentAt: no keyframes");
    }
    Segment s;
    s.t = t;
    interParams(keys, isPeriodic, xMin, xMax, &s.t, keys.upper_bound( KeyFrame(t, 0.) ),
                &s.tcur, &s.vcur, &s.vcurDerivRight, &s.interp,
                &s.tnext, &s.vnext, &s.vnextDerivLeft, &s.interpNext);

    return s;
}

/// index of the last keyframe at or before time, or -1
static int
keyFramesAround(const KeyFrameSet& keyFrames,
                double time,
                KeyFrame* prev,
                KeyFrame* next,
                bool* hasNext)
{
    // the first keyframe after time
    KeyFrameSet::const_iterator upper = keyFrames.upper_bound( KeyFrame(time, 0.) );

    if (next) {
        assert(hasNext);
        *hasNext = ( upper != keyFrames.end() );
        if (*hasNext) {
            *next = *upper;
        }
    }
    if ( upper == keyFrames.begin() ) {
        return -1;
    }
    KeyFrameSet::const_iterator lower = upper;
    --lower;
    if (prev) {
        *prev = *lower;
    }

    return (int)std::distance(keyFrames.begin(), lower);
}

double
Curve::getValueAt(double t,
                  bool doClamp) const
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);
    refreshPendingDerivatives_internal();

    if ( _imp->keyFrames.empty() ) {
        //throw std::runtime_error("Curve has no control points!");

        // A curve with no control points is considered to be 0
        // this is to avoid returning StatFailed when KnobParametric::getValue() is called on a parametric curve without control point.
        return 0.;

        // There is no special case for a curve with one (1) keyframe: the result is a linear curve before and after the keyframe.
    //} else if (_imp->keyFrames.size() == 1) {
    //    return _imp->keyFrames.begin()->getValue();
    }

    if (_imp->type == CurvePrivate::eCurveTypeString) {
        // the keyframe values reference strings and cannot be interpolated: see getKeyFramesForDisplay_mt_safe()
        int index = keyFramesAround(_imp->keyFrames, t, NULL, NULL, NULL);

        return index < 0 ? 0. : (double)index;
    }

    double v;
#ifdef NATRON_CURVE_USE_CACHE
    std::map<double, double>::const_iterator foundCached = _imp->resultCache.find(t);
    if ( foundCached != _imp->resultCache.end() ) {
        v = foundCached->second;
    } else
#endif
    {
        // even when there is only one keyframe, there may be tangents!
        //if (_imp->keyFrames.size() == 1) {
        //    //if there's only 1 keyframe, don't bother interpolating
        //    return (*_imp->keyFrames.begin()).getValue();
        //}
        double tcur, tnext;
        double vcurDerivRight, vnextDerivLeft, vcur, vnext;
        KeyframeTypeEnum interp, interpNext;
        KeyFrame k(t, 0.);
        // find the first keyframe with time greater than t
        KeyFrameSet::const_iterator itup;
        itup = _imp->keyFrames.upper_bound(k);
        interParams(_imp->keyFrames,
                    _imp->isPeriodic,
                    _imp->xMin,
                    _imp->xMax,
                    &t,
                    itup,
                    &tcur,
                    &vcur,
                    &vcurDerivRight,
                    &interp,
                    &tnext,
                    &vnext,
                    &vnextDerivLeft,
                    &interpNext);

        v = Interpolation::interpolate(tcur, vcur,
                                       vcurDerivRight,
                                       vnextDerivLeft,
                                       tnext, vnext,
                                       t,
                                       interp,
                                       interpNext);
#ifdef NATRON_CURVE_USE_CACHE
        _imp->resultCache[t] = v;
#endif
    }

    if ( doClamp && mustClamp() ) {
        v = clampValueToCurveYRange(v);
    }

    switch (_imp->type) {
    case CurvePrivate::eCurveTypeString:
    case CurvePrivate::eCurveTypeInt:

        return std::floor(v + 0.5);
    case CurvePrivate::eCurveTypeDouble:

        return v;
    case CurvePrivate::eCurveTypeBool:

        return v >= 0.5 ? 1. : 0.;
    default:

        return v;
    }
} // getValueAt

double
Curve::getDerivativeAt(double t) const
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);
    refreshPendingDerivatives_internal();

    if ( _imp->keyFrames.empty() ) {
        throw std::runtime_error("Curve has no control points!");
    }
    assert(_imp->type == CurvePrivate::eCurveTypeDouble); // only real-valued curves can be derived

    // even when there is only one keyframe, there may be tangents!
    //if (_imp->keyFrames.size() == 1) {
    //    //if there's only 1 keyframe, don't bother interpolating
    //    return (*_imp->keyFrames.begin()).getValue();
    //}
    double tcur, tnext;
    double vcurDerivRight, vnextDerivLeft, vcur, vnext;
    KeyframeTypeEnum interp, interpNext;
    KeyFrame k(t, 0.);
    // find the first keyframe with time greater than t
    KeyFrameSet::const_iterator itup;
    itup = _imp->keyFrames.upper_bound(k);
    interParams(_imp->keyFrames,
                _imp->isPeriodic,
                _imp->xMin,
                _imp->xMax,
                &t,
                itup,
                &tcur,
                &vcur,
                &vcurDerivRight,
                &interp,
                &tnext,
                &vnext,
                &vnextDerivLeft,
                &interpNext);

    double d;

    if ( mustClamp() ) {
        Curve::YRange minmax = getCurveYRange();
        d = Interpolation::derive_clamp(tcur, vcur,
                                        vcurDerivRight,
                                        vnextDerivLeft,
                                        tnext, vnext,
                                        t,
                                        minmax.min, minmax.max,
                                        interp,
                                        interpNext);
    } else {
        d = Interpolation::derive(tcur, vcur,
                                  vcurDerivRight,
                                  vnextDerivLeft,
                                  tnext, vnext,
                                  t,
                                  interp,
                                  interpNext);
    }

    return d;
} // getDerivativeAt

double
Curve::getIntegrateFromTo(double t1,
                          double t2) const
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);
    refreshPendingDerivatives_internal();
    bool opposite = false;

    // the following assumes that t2 > t1. If it's not the case, swap them and return the opposite.
    if (t1 > t2) {
        opposite = true;
        std::swap(t1, t2);
    }

    if ( _imp->keyFrames.empty() ) {
        throw std::runtime_error("Curve has no control points!");
    }
    assert(_imp->type == CurvePrivate::eCurveTypeDouble); // only real-valued curves can be derived

    // The integral from a to b (a <= b), segment by segment. interParams() brings the times
    // into the period of a periodic curve, but the segments that follow are those of that
    // period: [a, b] must not cross the end of the period, firstKeyTime + period.
    auto integrateWithinPeriod = [this](double a,
                                        double b) -> double
    {
        if (a == b) {
            // a may be the end of the period, which interParams() would bring back to its start
            return 0.;
        }
        // even when there is only one keyframe, there may be tangents!
        double tcur, tnext;
        double vcurDerivRight, vnextDerivLeft, vcur, vnext;
        KeyframeTypeEnum interp, interpNext;
        // find the first keyframe with time strictly greater than a
        KeyFrameSet::const_iterator itup = _imp->keyFrames.upper_bound( KeyFrame(a, 0.) );
        interParams(_imp->keyFrames,
                    _imp->isPeriodic,
                    _imp->xMin,
                    _imp->xMax,
                    &a,
                    itup,
                    &tcur,
                    &vcur,
                    &vcurDerivRight,
                    &interp,
                    &tnext,
                    &vnext,
                    &vnextDerivLeft,
                    &interpNext);

        // the integral from "from" to "to" on the current segment
        auto integrateSegment = [&](double from,
                                    double to) -> double
        {
            if ( mustClamp() ) {
                Curve::YRange minmax = getCurveYRange();

                return Interpolation::integrate_clamp(tcur, vcur,
                                                      vcurDerivRight,
                                                      vnextDerivLeft,
                                                      tnext, vnext,
                                                      from, to,
                                                      minmax.min, minmax.max,
                                                      interp,
                                                      interpNext);
            }

            return Interpolation::integrate(tcur, vcur,
                                            vcurDerivRight,
                                            vnextDerivLeft,
                                            tnext, vnext,
                                            from, to,
                                            interp,
                                            interpNext);
        };

        double sum = 0.;

        // while there are still keyframes before b, add the integral up to the keyframe and advance
        while (itup != _imp->keyFrames.end() && itup->getTime() < b) {
            sum += integrateSegment( a, itup->getTime() );
            // advance
            a = itup->getTime();
            ++itup;
            interParams(_imp->keyFrames,
                        _imp->isPeriodic,
                        _imp->xMin,
                        _imp->xMax,
                        &a,
                        itup,
                        &tcur,
                        &vcur,
                        &vcurDerivRight,
                        &interp,
                        &tnext,
                        &vnext,
                        &vnextDerivLeft,
                        &interpNext);
        }

        assert( itup == _imp->keyFrames.end() || b <= itup->getTime() );

        // add the integral from the last keyframe before b to b
        return sum + integrateSegment(a, b);
    };

    const double period = periodOfRange(_imp->xMin, _imp->xMax);
    double sum;
    if ( !_imp->isPeriodic || (period == 0.) ) {
        sum = integrateWithinPeriod(t1, t2);
    } else {
        // Bring t1 into the period [firstKeyTime, periodEnd), shift t2 by the same number of
        // periods, and split [t1, t2] at the period ends: the rest of the first period, whole
        // periods, and the beginning of the last period.
        const double firstKeyTime = _imp->keyFrames.begin()->getTime();
        const double periodEnd = firstKeyTime + period;
        const double t1InPeriod = wrapIntoPeriod(t1, firstKeyTime, period);
        const double t2Shifted = t2 + (t1InPeriod - t1);
        if (t2Shifted <= periodEnd) {
            sum = integrateWithinPeriod(t1InPeriod, std::max(t1InPeriod, t2Shifted));
        } else {
            sum = integrateWithinPeriod(t1InPeriod, periodEnd);
            const double rest = t2Shifted - periodEnd; // > 0
            const double restInPeriod = std::fmod(rest, period); // exact, in [0, period)
            const double wholePeriods = (rest - restInPeriod) / period;
            if (wholePeriods > 0.) {
                sum += wholePeriods * integrateWithinPeriod(firstKeyTime, periodEnd);
            }
            sum += integrateWithinPeriod(firstKeyTime, std::min(firstKeyTime + restInPeriod, periodEnd));
        }
    }

    return opposite ? -sum : sum;
} // getIntegrateFromTo

Curve::YRange
Curve::getCurveDisplayYRange() const
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    if ( !mustClamp() ) {
        return YRange( std::numeric_limits<double>::lowest(), std::numeric_limits<double>::max() );
    }
    if (!_imp->owner) {
        return YRange(_imp->yMin, _imp->yMax);
    }

    KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase*>(_imp->owner);
    KnobIntBase* isInt = dynamic_cast<KnobIntBase*>(_imp->owner);
    if (isDouble) {
        double min = isDouble->getDisplayMinimum(_imp->dimensionInOwner);
        if (min <= std::numeric_limits<double>::lowest()) {
            min = std::numeric_limits<double>::lowest();
        }
        double max = isDouble->getDisplayMaximum(_imp->dimensionInOwner);
        if (max >= std::numeric_limits<double>::max()) {
            max = std::numeric_limits<double>::max();
        }

        return YRange(min, max);
    } else if (isInt) {
        double min = isInt->getDisplayMinimum(_imp->dimensionInOwner);
        double max = isInt->getDisplayMaximum(_imp->dimensionInOwner);

        return YRange(min, max);
    } else {
        return YRange( std::numeric_limits<double>::lowest(), std::numeric_limits<double>::max() );
    }
}

Curve::YRange Curve::getCurveYRange() const
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    if ( !mustClamp() ) {
        return YRange( std::numeric_limits<double>::lowest(), std::numeric_limits<double>::max() );
    }
    if (!_imp->owner) {
        return YRange(_imp->yMin, _imp->yMax);
    }

    KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase*>(_imp->owner);
    KnobIntBase* isInt = dynamic_cast<KnobIntBase*>(_imp->owner);
    if (isDouble) {
        double min = isDouble->getMinimum(_imp->dimensionInOwner);
        if (min <= std::numeric_limits<double>::lowest()) {
            min = std::numeric_limits<double>::lowest();
        }
        double max = isDouble->getMaximum(_imp->dimensionInOwner);
        if (max >= std::numeric_limits<double>::max()) {
            max = std::numeric_limits<double>::max();
        }

        return YRange(min, max);
    } else if (isInt) {
        double min = isInt->getMinimum(_imp->dimensionInOwner);
        double max = isInt->getMaximum(_imp->dimensionInOwner);

        return YRange(min, max);
    } else {
        return YRange( std::numeric_limits<double>::lowest(), std::numeric_limits<double>::max() );
    }

}

double
Curve::clampValueToCurveYRange(double v) const
{
    // PRIVATE - should not lock
    ////clamp to min/max if the owner of the curve is a Double or Int knob.
    YRange minmax = getCurveYRange();

    if (v > minmax.max) {
        return minmax.max;
    } else if (v < minmax.min) {
        return minmax.min;
    }

    return v;
}

bool
Curve::isAnimated() const
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    // even when there is only one keyframe, there may be tangents!
    return _imp->keyFrames.size() > 0;
}

void
Curve::setXRange(double a,
                 double b)
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    _imp->xMin = a;
    _imp->xMax = b;
}

std::pair<double, double> Curve::getXRange() const
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    return std::make_pair(_imp->xMin, _imp->xMax);
}

int
Curve::getKeyFramesCount() const
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    return (int)_imp->keyFrames.size();
}

KeyFrameSet
Curve::getKeyFrames_mt_safe() const
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);
    refreshPendingDerivatives_internal();

    return _imp->keyFrames;
}

KeyFrameSet
Curve::getKeyFramesForDisplay_mt_safe() const
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);
    refreshPendingDerivatives_internal();

    if (_imp->type != CurvePrivate::eCurveTypeString) {
        return _imp->keyFrames;
    }
    KeyFrameSet ret;
    int index = 0;
    for (KeyFrameSet::const_iterator it = _imp->keyFrames.begin(); it != _imp->keyFrames.end(); ++it, ++index) {
        KeyFrame k(*it);
        k.setValue(index);
        ret.insert(ret.end(), k);
    }

    return ret;
}

int
Curve::getKeyFramesAround(double time,
                          KeyFrame* prev,
                          KeyFrame* next,
                          bool* hasNext) const
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);
    refreshPendingDerivatives_internal();

    return keyFramesAround(_imp->keyFrames, time, prev, next, hasNext);
}

KeyFrameSet::iterator
Curve::setKeyFrameValueAndTimeNoUpdate(double value,
                                       double time,
                                       KeyFrameSet::iterator k)
{
    // PRIVATE - should not lock
    KeyFrame newKey(*k);

    // nothing special has to be done, since the derivatives are with respect to t
    newKey.setTime(time);
    newKey.setValue(value);
    _imp->keyFrames.erase(k);

    return addKeyFrameNoUpdate(newKey).first;
}

KeyFrame
Curve::setKeyFrameValueAndTimeInternal(double time, double value, int index, int* newIndex)
{
    KeyFrame ret;
    {
        std::lock_guard<std::recursive_mutex> l(_imp->_lock);
        KeyFrameSet::iterator it = atIndex(index);
        if ( it == _imp->keyFrames.end() ) {
            QString err = QString( QString::fromUtf8("No such keyframe at index %1") ).arg(index);
            throw std::invalid_argument( err.toStdString() );
        }

        if (_imp->type == CurvePrivate::eCurveTypeString) {
            // the value references a string (see StringAnimationManager): only the time can change
            value = it->getValue();
        }
        bool setTime = ( time != it->getTime() );
        bool setValue = ( value != it->getValue() );

        if (setTime || setValue) {
            const double previousTime = it->getTime();
            it = setKeyFrameValueAndTimeNoUpdate(value, time, it);
            it = evaluateCurveChanged(it, previousTime);
        }
        if (newIndex) {
            *newIndex = std::distance(_imp->keyFrames.begin(), it);
        }
        ret = *it;
    }
    return ret;
}

KeyFrame
Curve::setKeyFrameValueAndTime(double time,
                               double value,
                               int index,
                               int* newIndex)
{
    return setKeyFrameValueAndTimeInternal(time, value, index, newIndex);
}

bool
Curve::moveKeyFrameValueAndTimeInternal(const double time, const double dt, const double dv, KeyFrame* newKey)
{
    bool isFirst = false;
    bool isLast = false;
    {
        std::lock_guard<std::recursive_mutex> l(_imp->_lock);
        KeyFrameSet::iterator it = find(time);

        if (_imp->isPeriodic) {
            if (it == _imp->keyFrames.begin()) {
                isFirst = true;
            } else if (it != _imp->keyFrames.end()) {
                KeyFrameSet::iterator next = it;
                ++next;
                if (next == _imp->keyFrames.end()) {
                    isLast = true;
                }
            }
        }

        if ( it == _imp->keyFrames.end() ) {
            return false;
        }
        if ( (dt == 0) && (dv == 0) ) {
            return true;
        }

        double newX = it->getTime() + dt;
        double newY = it->getValue() + dv;
        if (_imp->type == CurvePrivate::eCurveTypeString) {
            // the value references a string (see StringAnimationManager): only the time can move
            newY = it->getValue();
        } else if (_imp->type == CurvePrivate::eCurveTypeInt) {
            newY = std::floor(newY + 0.5);
        } else if (_imp->type == CurvePrivate::eCurveTypeBool) {
            newY = newY < 0.5 ? 0 : 1;
        }

        const double previousTime = it->getTime();
        it = setKeyFrameValueAndTimeNoUpdate(newY, newX, it);
        it = evaluateCurveChanged(it, previousTime);
        if (newKey) {
            *newKey = *it;
        }
    }
    Q_UNUSED(isFirst);
    Q_UNUSED(isLast);
    return true;
}

bool
Curve::moveKeyFrameValueAndTime(const double time,
                                const double dt,
                                const double dv,
                                KeyFrame* newKey)
{
    return moveKeyFrameValueAndTimeInternal(time, dt, dv, newKey);
}

KeyFrame
Curve::setKeyFrameLeftDerivativeInternal(double value, int index, int* newIndex)
{
    KeyFrame ret;
    {
        std::lock_guard<std::recursive_mutex> l(_imp->_lock);
        KeyFrameSet::iterator it = atIndex(index);
        assert( it != _imp->keyFrames.end() );

        if ( value != it->getLeftDerivative() ) {
            KeyFrame newKey(*it);
            newKey.setLeftDerivative(value);
            it = addKeyFrameNoUpdate(newKey).first;
            it = evaluateCurveChanged(it);
        }
        if (newIndex) {
            *newIndex = std::distance(_imp->keyFrames.begin(), it);
        }
        ret = *it;
    }
    return ret;
}

KeyFrame
Curve::setKeyFrameLeftDerivative(double value,
                                 int index,
                                 int* newIndex)
{
    return setKeyFrameLeftDerivativeInternal(value, index, newIndex);
}

KeyFrame
Curve::setKeyFrameRightDerivativeInternal(double value, int index, int* newIndex)
{
    KeyFrame ret;
    {
        std::lock_guard<std::recursive_mutex> l(_imp->_lock);
        KeyFrameSet::iterator it = atIndex(index);
        assert( it != _imp->keyFrames.end() );

        if ( value != it->getRightDerivative() ) {
            KeyFrame newKey(*it);
            newKey.setRightDerivative(value);
            it = addKeyFrameNoUpdate(newKey).first;
            it = evaluateCurveChanged(it);
        }
        if (newIndex) {
            *newIndex = std::distance(_imp->keyFrames.begin(), it);
        }
        ret = *it;
    }
    return ret;

}

KeyFrame
Curve::setKeyFrameRightDerivative(double value,
                                  int index,
                                  int* newIndex)
{
    return setKeyFrameRightDerivativeInternal(value, index, newIndex);
}

KeyFrame
Curve::setKeyFrameDerivativesInternal(double left, double right, int index, int* newIndex)
{
    KeyFrame ret;
    {
        std::lock_guard<std::recursive_mutex> l(_imp->_lock);
        KeyFrameSet::iterator it = atIndex(index);
        assert( it != _imp->keyFrames.end() );

        if ( ( left != it->getLeftDerivative() ) || ( right != it->getRightDerivative() ) ) {
            KeyFrame newKey(*it);
            newKey.setLeftDerivative(left);
            newKey.setRightDerivative(right);
            it = addKeyFrameNoUpdate(newKey).first;
            it = evaluateCurveChanged(it);
        }
        if (newIndex) {
            *newIndex = std::distance(_imp->keyFrames.begin(), it);
        }
        ret = *it;
    }
    return ret;
}


KeyFrame
Curve::setKeyFrameDerivatives(double left,
                              double right,
                              int index,
                              int* newIndex)
{
    return setKeyFrameDerivativesInternal(left, right, index, newIndex);
}

KeyFrame
Curve::setKeyFrameInterpolationInternal(KeyframeTypeEnum interp, int index, int* newIndex)
{
    KeyFrame ret;
    {
        std::lock_guard<std::recursive_mutex> l(_imp->_lock);
        KeyFrameSet::iterator it = atIndex(index);
        assert( it != _imp->keyFrames.end() );

        ///if the curve is a string_curve or bool_curve the interpolation is bound to be constant.
        if ( ( (_imp->type == CurvePrivate::eCurveTypeString) || (_imp->type == CurvePrivate::eCurveTypeBool) ||
              ( _imp->type == CurvePrivate::eCurveTypeIntConstantInterp) ) && ( interp != eKeyframeTypeConstant) ) {
            return *it;
        }


        if ( interp != it->getInterpolation() ) {
            it = setKeyframeInterpolation_internal(it, interp);
        }
        if (newIndex) {
            *newIndex = std::distance(_imp->keyFrames.begin(), it);
        }
        ret = *it;
    }
    
    return ret;

}

KeyFrame
Curve::setKeyFrameInterpolation(KeyframeTypeEnum interp,
                                int index,
                                int* newIndex)
{
    return setKeyFrameInterpolationInternal(interp, index, newIndex);
}

void
Curve::setCurveInterpolation(KeyframeTypeEnum interp)
{
    {
        std::lock_guard<std::recursive_mutex> l(_imp->_lock);
        ///if the curve is a string_curve or bool_curve the interpolation is bound to be constant.
        if ( ( (_imp->type == CurvePrivate::eCurveTypeString) || (_imp->type == CurvePrivate::eCurveTypeBool) ||
               ( _imp->type == CurvePrivate::eCurveTypeIntConstantInterp) ) && ( interp != eKeyframeTypeConstant) ) {
            return;
        }
        // the derivatives are refreshed once, after all the keyframes are changed (a run of Cubic keyframes would be
        // solved again at each of them). Keyframes made Free or Broken keep the derivatives that they have, those of
        // the curve before the change: set one by one, each would keep those of the run solved again with the
        // derivatives of the keyframes before it fixed, which are its solution, so the same up to rounding. (A None
        // keyframe is not a fixed derivative for its neighbours, so None refreshes before each keyframe, as one by one.)
        const bool keepsDerivatives = (interp == eKeyframeTypeFree) || (interp == eKeyframeTypeBroken);
        if (keepsDerivatives) {
            refreshPendingDerivatives_internal();
        }
        Changes_RAII changes(this);
        for (KeyFrameSet::iterator it = _imp->keyFrames.begin(); it != _imp->keyFrames.end(); ++it) {
            if ( interp != it->getInterpolation() ) {
                it = setKeyframeInterpolation_internal(it, interp, !keepsDerivatives);
            }
        }
    }
}

KeyFrameSet::iterator
Curve::setKeyframeInterpolation_internal(KeyFrameSet::iterator it,
                                         KeyframeTypeEnum interp,
                                         bool refreshPendingFirst)
{
    ///private should not be locked
    assert( it != _imp->keyFrames.end() );
    if ( refreshPendingFirst && _imp->refreshPending && ( (interp == eKeyframeTypeFree) || (interp == eKeyframeTypeBroken) || (interp == eKeyframeTypeNone) ) ) {
        // the keyframe keeps the derivatives that it has: those after the changes made before it, in a bracket too
        // (the refresh replaces keyframes, so it is found again)
        const double time = it->getTime();
        refreshPendingDerivatives_internal();
        it = _imp->keyFrames.find( KeyFrame(time, 0.) );
        assert( it != _imp->keyFrames.end() );
    }
    KeyFrame newKey(*it);
    newKey.setInterpolation(interp);
    it = addKeyFrameNoUpdate(newKey).first;
    it = evaluateCurveChanged(it);

    return it;
}

NATRON_NAMESPACE_ANONYMOUS_ENTER

// Consecutive keyframes of a curve, the ones whose automatic derivatives are computed and their neighbours
struct KeySlice
{
    std::vector<KeyFrame> keys;
    bool startsCurve; // whether keys[0] is the first keyframe of the curve
    bool endsCurve; // whether keys.back() is the last keyframe of the curve
    double period; // > 0 if the curve is periodic: the slice is then the whole curve
};

// A neighbour of a keyframe, for the automatic derivatives of the keyframe
struct KeyNeighbour
{
    int index; // in the slice, or -1 if there is none
    double time; // its time, shifted by the period across the period boundary of a periodic curve
};

// The previous keyframe (or the next one, if isNext) of keyframe i. On a periodic curve, the previous keyframe of the
// first one is the last one, shifted by one period, and the next keyframe of the last one is the first one, shifted by
// one period.
KeyNeighbour
neighbourOf(const KeySlice& s,
            std::size_t i,
            bool isNext)
{
    const std::size_t n = s.keys.size();
    const double t = s.keys[i].getTime();

    if (!isNext && (i > 0) ) {
        return KeyNeighbour{ static_cast<int>(i) - 1, s.keys[i - 1].getTime() };
    }
    if ( isNext && (i + 1 < n) ) {
        return KeyNeighbour{ static_cast<int>(i) + 1, s.keys[i + 1].getTime() };
    }
    if ( (s.period <= 0.) || (n < 2) ) {
        // only the ends of the curve are computed without their neighbours
        assert(isNext ? s.endsCurve : s.startsCurve);

        return KeyNeighbour{ -1, t };
    }
    // Skip the keyframes that would not be strictly before (or after) t once shifted, e.g. a keyframe at
    // t + period, which is the same point as this one (see #1267). At most n - 1 keys are skipped: the loop
    // normally ends on keyframe i itself, since period > 0, but with large times t - period may round to t. The
    // degenerate neighbour that remains is then ignored (see isBetweenNeighbours()).
    if (!isNext) {
        std::size_t j = n - 1;
        for (std::size_t skipped = 1; skipped < n && s.keys[j].getTime() - s.period >= t; ++skipped) {
            --j;
        }

        return KeyNeighbour{ static_cast<int>(j), s.keys[j].getTime() - s.period };
    }
    std::size_t j = 0;
    for (std::size_t skipped = 1; skipped < n && s.keys[j].getTime() + s.period <= t; ++skipped) {
        ++j;
    }

    return KeyNeighbour{ static_cast<int>(j), s.keys[j].getTime() + s.period };
}

// Whether keyframe i has a keyframe strictly before it and one strictly after it
bool
isBetweenNeighbours(const KeySlice& s,
                    std::size_t i)
{
    const double t = s.keys[i].getTime();
    const KeyNeighbour prev = neighbourOf(s, i, false);
    const KeyNeighbour next = neighbourOf(s, i, true);

    return (prev.index >= 0) && (prev.time < t) && (next.index >= 0) && (next.time > t);
}

// The interpolation of keyframe j for the automatic derivatives of its neighbours: the first and the last keyframes of
// a curve that is not periodic have no curvature (Interpolation::autoComputeDerivatives() computes them as linear),
// unless they are free or broken, or horizontal (their derivatives are 0, as in the reference host).
KeyframeTypeEnum
typeForNeighbours(const KeySlice& s,
                  std::size_t j)
{
    const KeyframeTypeEnum type = s.keys[j].getInterpolation();
    const bool isEnd = ( (j == 0) && s.startsCurve ) || ( (j + 1 == s.keys.size()) && s.endsCurve );

    if ( (s.period <= 0.) && isEnd && (type != eKeyframeTypeFree) && (type != eKeyframeTypeBroken) && (type != eKeyframeTypeHorizontal) ) {
        return eKeyframeTypeLinear;
    }

    return type;
}

bool
hasAutomaticDerivatives(KeyframeTypeEnum type)
{
    return (type != eKeyframeTypeFree) && (type != eKeyframeTypeBroken) && (type != eKeyframeTypeNone);
}

// The derivatives of keyframe i from its neighbours, with their current derivatives
void
computeKeyDerivatives(KeySlice* s,
                      std::size_t i)
{
    KeyFrame& key = s->keys[i];
    const KeyNeighbour prev = neighbourOf(*s, i, false);
    const KeyNeighbour next = neighbourOf(*s, i, true);
    double tprev = key.getTime(), vprev = key.getValue(), vprevDerivRight = 0.;
    KeyframeTypeEnum prevType = eKeyframeTypeNone;

    if (prev.index >= 0) {
        const KeyFrame& k = s->keys[prev.index];
        tprev = prev.time;
        vprev = k.getValue();
        vprevDerivRight = k.getRightDerivative();
        prevType = typeForNeighbours(*s, prev.index);
    }
    double tnext = key.getTime(), vnext = key.getValue(), vnextDerivLeft = 0.;
    KeyframeTypeEnum nextType = eKeyframeTypeNone;
    if (next.index >= 0) {
        const KeyFrame& k = s->keys[next.index];
        tnext = next.time;
        vnext = k.getValue();
        vnextDerivLeft = k.getLeftDerivative();
        nextType = typeForNeighbours(*s, next.index);
    }
    double left, right;
    Interpolation::autoComputeDerivatives(prevType, key.getInterpolation(), nextType,
                                          tprev, vprev,
                                          key.getTime(), key.getValue(),
                                          tnext, vnext,
                                          vprevDerivRight, vnextDerivLeft,
                                          &left, &right);
    key.setLeftDerivative(left);
    key.setRightDerivative(right);
}

// The derivatives of the Cubic keyframes that have a keyframe on each side (cubicKeys, in time order; unknownOf[i] is
// the position of keyframe i in cubicKeys, or -1), together: the derivative d_i of each one is such that the curve
// has a continuous second derivative there (a cubic spline):
//   d_prev / hprev + 2 d_i (1 / hprev + 1 / hnext) + d_next / hnext = 3 ((v_i - v_prev) / hprev^2 + (v_next - v_i) / hnext^2)
// (Interpolation::autoComputeDerivatives() leaves these keyframes to this function). A neighbour seen as linear has no curvature
// (d_prev = (3 (v_i - v_prev) / hprev - d_i) / 2: the end of a natural spline, as the reference host does), and the
// derivative of any other neighbour that isn't one of them is known.
void
solveCubicDerivatives(KeySlice* s,
                      const std::vector<std::size_t>& cubicKeys,
                      const std::vector<int>& unknownOf)
{
    const std::size_t m = cubicKeys.size();

    if (m == 0) {
        return;
    }
    // row u: diag[u] d_u + coef[u][0] d_other[u][0] + coef[u][1] d_other[u][1] = rhs[u]
    std::vector<double> diag(m, 0.), rhs(m, 0.);
    std::vector<std::array<double, 2> > coef( m, std::array<double, 2>{ {0., 0.} } );
    std::vector<std::array<int, 2> > other( m, std::array<int, 2>{ {-1, -1} } );
    for (std::size_t u = 0; u < m; ++u) {
        const std::size_t i = cubicKeys[u];
        const double t = s->keys[i].getTime();
        const double v = s->keys[i].getValue();
        for (int side = 0; side < 2; ++side) {
            const bool isNext = (side == 1);
            const KeyNeighbour nb = neighbourOf(*s, i, isNext);
            const KeyFrame& k = s->keys[nb.index];
            const double h = isNext ? (nb.time - t) : (t - nb.time);
            const double delta = isNext ? (k.getValue() - v) : (v - k.getValue());
            assert(h > 0.);
            diag[u] += 2. / h;
            rhs[u] += 3. * delta / (h * h);
            if (typeForNeighbours(*s, nb.index) == eKeyframeTypeLinear) {
                diag[u] -= 0.5 / h;
                rhs[u] -= 1.5 * delta / (h * h);
            } else if (unknownOf[nb.index] >= 0) {
                coef[u][side] = 1. / h;
                other[u][side] = unknownOf[nb.index];
            } else {
                rhs[u] -= (isNext ? k.getLeftDerivative() : k.getRightDerivative()) / h;
            }
        }
    }

    // The system is strictly diagonally dominant (diag[u] >= 1.5 (1 / hprev + 1 / hnext) > the sum of the other
    // coefficients): it is solved without pivoting.
    std::vector<double> d(m);
    if (s->period <= 0.) {
        // tridiagonal: the neighbours of keyframe cubicKeys[u] that are unknowns are u - 1 and u + 1 (Thomas algorithm)
        std::vector<double> c(m, 0.);
        for (std::size_t u = 0; u < m; ++u) {
            double b = diag[u];
            double r = rhs[u];
            if (other[u][0] >= 0) {
                assert( other[u][0] == static_cast<int>(u) - 1 );
                b -= coef[u][0] * c[u - 1];
                r -= coef[u][0] * d[u - 1];
            }
            assert( (other[u][1] < 0) || ( other[u][1] == static_cast<int>(u) + 1 ) );
            c[u] = coef[u][1] / b;
            d[u] = r / b;
        }
        for (std::size_t u = m - 1; u-- > 0;) {
            d[u] -= c[u] * d[u + 1];
        }
    } else {
        // Periodic: the first and the last unknowns are also neighbours, and the row of a keyframe one period after
        // the first one (the same point) links the keyframes before the last one and after the first one, so the
        // system is not cyclic tridiagonal: dense Gaussian elimination. It takes m^2 doubles, and O(m^2) time (only
        // the rows with a coefficient below the pivot are updated; O(m^3) at most). The periodic curves are the
        // parametric curves of OFX plug-ins (kNatronOfxParamPropParametricIsPeriodic), with a few control points.
        std::vector<double> a(m * m, 0.);
        for (std::size_t u = 0; u < m; ++u) {
            a[u * m + u] = diag[u];
            for (int side = 0; side < 2; ++side) {
                if (other[u][side] >= 0) {
                    a[u * m + other[u][side]] += coef[u][side];
                }
            }
            d[u] = rhs[u];
        }
        for (std::size_t p = 0; p < m; ++p) {
            for (std::size_t r = p + 1; r < m; ++r) {
                const double f = a[r * m + p] / a[p * m + p];
                if (f != 0.) {
                    for (std::size_t col = p; col < m; ++col) {
                        a[r * m + col] -= f * a[p * m + col];
                    }
                    d[r] -= f * d[p];
                }
            }
        }
        for (std::size_t p = m; p-- > 0;) {
            for (std::size_t col = p + 1; col < m; ++col) {
                d[p] -= a[p * m + col] * d[col];
            }
            d[p] /= a[p * m + p];
        }
    }
    for (std::size_t u = 0; u < m; ++u) {
        s->keys[cubicKeys[u]].setLeftDerivative(d[u]);
        s->keys[cubicKeys[u]].setRightDerivative(d[u]);
    }
} // solveCubicDerivatives

// The derivatives of the keyframes [from, to) of the slice that are not Free or Broken, from the times, values and
// interpolations of the keyframes and the derivatives of the Free and Broken ones: not from their previous derivatives,
// so that they don't depend on the order in which the keyframes were set (#2009, #1940). The slice covers every
// keyframe whose derivatives these depend on (see Curve::refreshAutomaticDerivatives_internal()).
void
computeAutomaticDerivatives(KeySlice* s,
                            std::size_t from,
                            std::size_t to)
{
    std::vector<int> unknownOf(s->keys.size(), -1);
    std::vector<std::size_t> cubicKeys;
    std::vector<std::size_t> dependent;

    for (std::size_t i = from; i < to; ++i) {
        KeyFrame& k = s->keys[i];
        if ( hasAutomaticDerivatives( k.getInterpolation() ) ) {
            k.setLeftDerivative(0.);
            k.setRightDerivative(0.);
        }
    }
    // 1. The Smooth, Catmull-Rom, Horizontal and Constant keyframes between two keyframes: their derivatives depend
    //    on the values of their neighbours only.
    for (std::size_t i = from; i < to; ++i) {
        const KeyframeTypeEnum type = s->keys[i].getInterpolation();
        if ( !hasAutomaticDerivatives(type) ) {
            continue;
        }
        if ( !isBetweenNeighbours(*s, i) || (type == eKeyframeTypeLinear) ) {
            dependent.push_back(i);
        } else if (type == eKeyframeTypeCubic) {
            unknownOf[i] = static_cast<int>( cubicKeys.size() );
            cubicKeys.push_back(i);
        } else {
            computeKeyDerivatives(s, i);
        }
    }
    // 2. The Cubic keyframes between two keyframes, together.
    solveCubicDerivatives(s, cubicKeys, unknownOf);
    // 3. The Linear keyframes, and the first and last keyframes of a curve that is not periodic: their derivatives
    //    depend on those of their neighbours that are not linear (1. and 2.).
    for (std::size_t i : dependent) {
        computeKeyDerivatives(s, i);
    }
}

// Whether key is a Cubic keyframe between two keyframes of a curve that is not periodic
bool
isMiddleCubic(const KeyFrameSet& keys,
              KeyFrameSet::const_iterator key)
{
    return (key->getInterpolation() == eKeyframeTypeCubic) && ( key != keys.begin() ) && ( std::next(key) != keys.end() );
}

// Recompute the automatic derivatives of the keyframes of a curve that a change of its keyframes between tmin and tmax
// can affect (see Curve::refreshAutomaticDerivatives_internal())
void
refreshAutomaticDerivativesBetween(CurvePrivate* imp,
                                   double tmin,
                                   double tmax)
{
    KeyFrameSet& set = imp->keyFrames;

    if ( set.empty() ) {
        return;
    }
    const double period = imp->isPeriodic ? periodOfRange(imp->xMin, imp->xMax) : 0.;
    // The keyframes to recompute, [first, last]: on a periodic curve, all of them (its Cubic keyframes are solved
    // together). Otherwise, a change between tmin and tmax changes the derivatives of the keyframes there and of two
    // keyframes on each side (a Linear or end keyframe depends on the derivatives of its neighbours, which depend on the
    // values of theirs), and those of the whole Cubic runs among them, with the keyframes next to these runs.
    KeyFrameSet::iterator first = set.begin();
    KeyFrameSet::iterator last = std::prev( set.end() );
    if (period <= 0.) {
        first = set.lower_bound( KeyFrame(tmin, 0.) );
        for (int k = 0; k < 3 && first != set.begin(); ++k) {
            --first;
        }
        last = set.upper_bound( KeyFrame(tmax, 0.) );
        if ( last == set.end() ) {
            --last;
        }
        for (int k = 0; k < 2 && std::next(last) != set.end(); ++k) {
            ++last;
        }
        while ( isMiddleCubic(set, first) ) {
            --first;
        }
        while ( isMiddleCubic(set, last) ) {
            ++last;
        }
    }
    // the slice: the keyframes to recompute and their neighbours
    const KeyFrameSet::iterator sliceBegin = ( first == set.begin() ) ? first : std::prev(first);
    const KeyFrameSet::iterator sliceEnd = ( std::next(last) == set.end() ) ? set.end() : std::next(last, 2);
    KeySlice s;
    s.period = period;
    s.startsCurve = ( sliceBegin == set.begin() );
    s.endsCurve = ( sliceEnd == set.end() );
    s.keys.assign(sliceBegin, sliceEnd);
    const std::size_t from = (first == sliceBegin) ? 0 : 1;
    const std::size_t to = s.keys.size() - ( ( std::next(last) == sliceEnd ) ? 0 : 1 );
    computeAutomaticDerivatives(&s, from, to);
    // replace the keyframes whose derivatives changed
    KeyFrameSet::iterator it = first;
    for (std::size_t i = from; i < to; ++i) {
        const KeyFrame& k = s.keys[i];
        assert( it != set.end() && it->getTime() == k.getTime() );
        if ( ( k.getLeftDerivative() != it->getLeftDerivative() ) || ( k.getRightDerivative() != it->getRightDerivative() ) ) {
            it = set.erase(it);
            it = set.insert(it, k);
        }
        ++it;
    }
} // refreshAutomaticDerivativesBetween

NATRON_NAMESPACE_ANONYMOUS_EXIT

void
Curve::refreshAutomaticDerivatives_internal(double tmin,
                                            double tmax)
{
    // PRIVATE - should not lock
    if (_imp->changesBrackets > 0) {
        // in a bracket of changes (beginChanges()): refreshed once, over all the changes. The derivatives are a function
        // of the keyframes, so the refresh after the last change, over the union of the ranges, gives what the
        // refreshes after each change give.
        if (_imp->refreshPending) {
            _imp->pendingMin = std::min(_imp->pendingMin, tmin);
            _imp->pendingMax = std::max(_imp->pendingMax, tmax);
        } else {
            _imp->refreshPending = true;
            _imp->pendingMin = tmin;
            _imp->pendingMax = tmax;
        }

        return;
    }
    refreshAutomaticDerivativesBetween(_imp.get(), tmin, tmax);
}

void
Curve::refreshPendingDerivatives_internal() const
{
    // PRIVATE - should not lock
    if (!_imp->refreshPending) {
        return;
    }
    _imp->refreshPending = false;
    refreshAutomaticDerivativesBetween(_imp.get(), _imp->pendingMin, _imp->pendingMax);
}

void
Curve::beginChanges()
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    ++_imp->changesBrackets;
}

void
Curve::endChanges()
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    assert(_imp->changesBrackets > 0);
    if (_imp->changesBrackets <= 0) {
        return;
    }
    --_imp->changesBrackets;
    if (_imp->changesBrackets == 0) {
        refreshPendingDerivatives_internal();
    }
}

void
Curve::refreshAutomaticDerivatives_internal()
{
    // PRIVATE - should not lock
    refreshAutomaticDerivatives_internal( std::numeric_limits<double>::lowest(), std::numeric_limits<double>::max() );
}

KeyFrameSet::iterator
Curve::evaluateCurveChanged(KeyFrameSet::iterator key)
{
    // PRIVATE - should not lock
    assert( key != _imp->keyFrames.end() );

    return evaluateCurveChanged( key, key->getTime() );
}

KeyFrameSet::iterator
Curve::evaluateCurveChanged(KeyFrameSet::iterator key,
                            double previousTime)
{
    // PRIVATE - should not lock
    assert( key != _imp->keyFrames.end() );
    const double time = key->getTime();

    refreshAutomaticDerivatives_internal( std::min(time, previousTime), std::max(time, previousTime) );
    onCurveChanged();
    key = _imp->keyFrames.find( KeyFrame(time, 0.) );
    assert( key != _imp->keyFrames.end() );

    return key;
}

KeyFrameSet::const_iterator
Curve::findWithTime(const KeyFrameSet& keys,
                    double time)
{
    // the keyframes are sorted by time and have finite times: no keyframe has a NaN time, which lower_bound() can't
    // order, or an infinite one, which the KeyFrame of the search can't have (its constructor asserts a finite time)
    if ( std::isnan(time) || std::isinf(time) ) {
        return keys.end();
    }
    KeyFrameSet::const_iterator it = keys.lower_bound( KeyFrame(time, 0.) );

    return ( ( it != keys.end() ) && KeyFrameTimePredicate(time)(*it) ) ? it : keys.end();
}

KeyFrameSet::const_iterator
Curve::find(double time) const
{
    // PRIVATE - should not lock
    return findWithTime(_imp->keyFrames, time);
}

KeyFrameSet::const_iterator
Curve::atIndex(int index) const
{
    // PRIVATE - should not lock
    if ( index >= (int)_imp->keyFrames.size() ) {
        throw std::out_of_range("Curve::removeKeyFrameWithIndex: non-existent keyframe");
    }

    KeyFrameSet::iterator it = _imp->keyFrames.begin();
    std::advance(it, index);

    return it;
}

int
Curve::keyFrameIndex(double time) const
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);
    int i = 0;
    double paramEps;

    paramEps = NATRON_CURVE_X_SPACING_EPSILON;

    for (KeyFrameSet::const_iterator it = _imp->keyFrames.begin();
         it != _imp->keyFrames.end() && (it->getTime() < time + paramEps);
         ++it, ++i) {
        if (std::abs(it->getTime() - time) < paramEps) {
            return i;
        }
    }

    return -1;
}

KeyFrameSet::const_iterator
Curve::begin() const
{
    // PRIVATE - should not lock
    return _imp->keyFrames.begin();
}

KeyFrameSet::const_iterator
Curve::end() const
{
    // PRIVATE - should not lock
    return _imp->keyFrames.end();
}

bool
Curve::isYComponentMovable() const
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    return _imp->type != CurvePrivate::eCurveTypeString;
}

bool
Curve::isStringCurve() const
{
    // the type does not change after construction
    return _imp->type == CurvePrivate::eCurveTypeString;
}

bool
Curve::areKeyFramesValuesClampedToIntegers() const
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    return _imp->type == CurvePrivate::eCurveTypeInt;
}

bool
Curve::areKeyFramesValuesClampedToBooleans() const
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    return _imp->type == CurvePrivate::eCurveTypeBool;
}

void
Curve::setYRange(double yMin,
                 double yMax)
{
    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    _imp->yMin = yMin;
    _imp->yMax = yMax;
}

bool
Curve::mustClamp() const
{
    // PRIVATE - should not lock
    // unbounded is +/-DBL_MAX (an infinite bound would also be unbounded)
    return _imp->owner || _imp->yMin > std::numeric_limits<double>::lowest() || _imp->yMax < std::numeric_limits<double>::max();
}

void
Curve::onCurveChanged()
{
    // PRIVATE - should not lock
    if (_imp->owner) {
        _imp->owner->clearExpressionsResults(_imp->dimensionInOwner);
    }
#ifdef NATRON_CURVE_USE_CACHE
    _imp->resultCache.clear();
#endif
}

void
Curve::setKeyframesInternal(const KeyFrameSet& keys, bool refreshDerivatives)
{
    if (!refreshDerivatives) {
        _imp->clearKeyFrames();
        _imp->keyFrames = keys;
    } else {
        _imp->clearKeyFrames();
        for (KeyFrameSet::const_iterator it = keys.begin(); it != keys.end(); ++it) {
            std::pair<KeyFrameSet::iterator, bool> added = addKeyFrameNoUpdate(*it);
            Q_UNUSED(added);
        }
        // Now recompute auto tangents
        refreshAutomaticDerivatives_internal();
    }
    onCurveChanged();

}

void
Curve::setKeyframes(const KeyFrameSet& keys, bool refreshDerivatives)
{
    std::lock_guard<std::recursive_mutex> k(_imp->_lock);
    setKeyframesInternal(keys, refreshDerivatives);
}

void
Curve::smooth(const RangeD* range)
{
    std::vector<float> smoothedCurve;

    std::lock_guard<std::recursive_mutex> l(_imp->_lock);

    KeyFrameSet::iterator start = _imp->keyFrames.end();

    for (KeyFrameSet::iterator it = _imp->keyFrames.begin(); it != _imp->keyFrames.end(); ++it) {
        double time = it->getTime();
        if ( range != 0 ) {
            if (time < range->min) {
                continue;
            }
            if (time > range->max) {
                break;
            }
        }
        if (start == _imp->keyFrames.end()) {
            start = it;
        }
        smoothedCurve.push_back(it->getValue());
    }

    Smooth1D::laplacian_1D(smoothedCurve);

    KeyFrameSet newSet;
    if (start != _imp->keyFrames.end()) {

        // Add keyframes before range first
        for (KeyFrameSet::iterator it = _imp->keyFrames.begin(); it != start; ++it) {
            newSet.insert(*it);
        }

        // Now insert modified keyframes
        for (std::size_t i = 0; i < smoothedCurve.size(); ++i, ++start) {
            KeyFrame k(*start);
            k.setValue(smoothedCurve[i]);
            newSet.insert(k);
        }

        // Now insert original keys after range
        for (KeyFrameSet::iterator it = start; it != _imp->keyFrames.end(); ++it) {
            newSet.insert(*it);
        }

        setKeyframesInternal(newSet, true);

    }
}

NATRON_NAMESPACE_EXIT
