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

#ifndef NATRON_ENGINE_CURVE_H
#define NATRON_ENGINE_CURVE_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <vector>
#include <map>
#include <set>
#include <list>
#include <utility>

#include "Global/GlobalDefines.h"
#include "Engine/EngineFwd.h"

#define NATRON_CURVE_X_SPACING_EPSILON 1e-6

NATRON_NAMESPACE_ENTER

/**
 * @brief A KeyFrame is a lightweight pair <time,value>. These are the values that are used
 * to interpolate a Curve. The _leftDerivative and _rightDerivative can be
 * used by the interpolation method of the curve.
 **/

class KeyFrame
{
public:

    KeyFrame();

    KeyFrame(double time,
             double initialValue,
             double leftDerivative = 0.,
             double rightDerivative = 0.,
             KeyframeTypeEnum interpolation = eKeyframeTypeSmooth);

    KeyFrame(const KeyFrame & other);

    ~KeyFrame();

    void operator=(const KeyFrame & o);

    bool operator==(const KeyFrame & o) const
    {
        return o._time == _time &&
               o._value == _value &&
               o._interpolation == _interpolation &&
               o._leftDerivative == _leftDerivative &&
               o._rightDerivative == _rightDerivative;
    }

    bool operator!=(const KeyFrame & o) const
    {
        return !(*this == o);
    }

    double getValue() const;

    double getTime() const;

    double getLeftDerivative() const;

    double getRightDerivative() const;

    void setLeftDerivative(double v);

    void setRightDerivative(double v);

    void setValue(double v);

    void setTime(double time);

    void setInterpolation(KeyframeTypeEnum interp);

    KeyframeTypeEnum getInterpolation() const;

private:

    double _time;
    double _value;
    double _leftDerivative;
    double _rightDerivative;
    KeyframeTypeEnum _interpolation;

    friend class ::boost::serialization::access;
    template<class Archive>
    void serialize(Archive & ar,
                   const unsigned int version);
};

struct KeyFrame_compare_time
{
    bool operator() (const KeyFrame & lhs,
                     const KeyFrame & rhs) const
    {
        return lhs.getTime() < rhs.getTime();
    }
};

typedef std::set<KeyFrame, KeyFrame_compare_time> KeyFrameSet;


struct CurvePrivate;

class Curve
{
public:
    struct YRange {
        YRange(double min_, double max_)
            : min(min_)
            , max(max_)
        {
        }

        double min;
        double max;
    };

    /**
     * @brief An empty curve, held by no one. This constructor is used by the serialization.
     * An empty curve has a value of zero everywhere (@see getValueAt()).
     **/
    Curve();

    /**
     * @brief An empty curve, held by owner. This is the "normal" constructor.
     * An empty curve has a value of zero everywhere (@see getValueAt()).
     **/
    Curve(KnobI* owner,
          int dimensionInOwner);

    Curve(const Curve & other);

    /**
     * @brief Set the curve to be periodic, i.e: the first keyframe is considered to be equal to the last keyframe.
     * Note that this will clear all existing keyframes when called.
     **/
    void setPeriodic(bool periodic);

    bool isCurvePeriodic() const;

    ~Curve();

    void operator=(const Curve & other);

    /**
     * @brief Copies all the keyframes held by other, but does not change the pointer to the owner.
     **/
    void clone(const Curve & other);

    bool cloneAndCheckIfChanged(const Curve& other);

    /**
     * @brief Same as the other version clone except that keyframes will be offset by the given offset
     * and only the keyframes lying in the given range (all of them if range is NULL) will be copied.
     **/
    void clone(const Curve & other, double offset, const RangeD* range);

    bool isAnimated() const WARN_UNUSED_RETURN;

    /**
     * @brief Returns true if the Curve represents a string animation, in which case the user cannot
     * modify the Y component of the curve.
     **/
    bool isYComponentMovable() const WARN_UNUSED_RETURN;

    /// The keyframe values of a string curve reference strings (see StringAnimationManager and
    /// getKeyFramesForDisplay_mt_safe())
    bool isStringCurve() const WARN_UNUSED_RETURN;

    /**whether the curve will clamp possible keyframe X values to integers or not.**/
    bool areKeyFramesTimeClampedToIntegers() const WARN_UNUSED_RETURN;

    bool areKeyFramesValuesClampedToIntegers() const WARN_UNUSED_RETURN;

    bool areKeyFramesValuesClampedToBooleans() const WARN_UNUSED_RETURN;

    void setXRange(double a, double b);

    std::pair<double, double> getXRange() const WARN_UNUSED_RETURN;

    ///returns true if a keyframe was successfully added, false if it just replaced an already
    ///existing key at this time.
    bool addKeyFrame(KeyFrame key);

    void removeKeyFrameWithTime(double time);

    void removeKeyFrameWithIndex(int index);

    void removeKeyFramesBeforeTime(double time, std::list<int>* keyframeRemoved);

    void removeKeyFramesAfterTime(double time, std::list<int>* keyframeRemoved);

    bool getNearestKeyFrameWithTime(double time, KeyFrame* k) const WARN_UNUSED_RETURN;

    /**
     * @brief Returns the previous keyframe to the given time, which doesn't have to be a keyframe time
     **/
    bool getPreviousKeyframeTime(double time, KeyFrame* k) const WARN_UNUSED_RETURN;

    /**
     * @brief Returns the next keyframe to the given time, which doesn't have to be a keyframe time
     **/
    bool getNextKeyframeTime(double time, KeyFrame* k) const WARN_UNUSED_RETURN;

    bool getKeyFrameWithTime(double time, KeyFrame* k) const WARN_UNUSED_RETURN;

    /*
     * @brief Returns the number of keyframes in the range [first,last[
     */
    int getNKeyFramesInRange(double first, double last) const WARN_UNUSED_RETURN;

    bool getKeyFrameWithIndex(int index, KeyFrame* k) const WARN_UNUSED_RETURN;

    int getKeyFramesCount() const WARN_UNUSED_RETURN;

    double getMinimumTimeCovered() const WARN_UNUSED_RETURN;

    double getMaximumTimeCovered() const WARN_UNUSED_RETURN;

    /*
     * The interpolated curve value.
     * An empty curve has a value of zero everywhere/
     * The value of a string curve is the index of the keyframe at or before t (0 before the first keyframe),
     * see getKeyFramesForDisplay_mt_safe().
     */
    double getValueAt(double t, bool clamp = true) const WARN_UNUSED_RETURN;

    double getDerivativeAt(double t) const WARN_UNUSED_RETURN;

    double getIntegrateFromTo(double t1, double t2) const WARN_UNUSED_RETURN;

    KeyFrameSet getKeyFrames_mt_safe() const WARN_UNUSED_RETURN;

    /**
     * @brief Same as getKeyFrames_mt_safe(), except that the value of each keyframe of a string curve is its index.
     * The keyframe values of a string curve reference strings (see StringAnimationManager): they are only
     * meaningful within the process, and must not be shown to users or saved.
     **/
    KeyFrameSet getKeyFramesForDisplay_mt_safe() const WARN_UNUSED_RETURN;

    /**
     * @brief Find, in a single query, the last keyframe at or before time and the first keyframe after time.
     * @param prev If not NULL, receives the keyframe at or before time, if any.
     * @param next If not NULL, receives the first keyframe after time, if any; *hasNext tells whether there is one.
     * @returns the index of the keyframe at or before time, or -1 if there is none.
     **/
    int getKeyFramesAround(double time, KeyFrame* prev, KeyFrame* next, bool* hasNext) const WARN_UNUSED_RETURN;

    void clearKeyFrames();

    /**
     * @brief Set the new value and time of the keyframe positioned at index index and returns the new  keyframe.
     * Also the index of the new keyframe is returned in newIndex.
     **/
    KeyFrame setKeyFrameValueAndTime(double time, double value, int index, int* newIndex = NULL);

private:

    KeyFrame setKeyFrameValueAndTimeInternal(double time, double value, int index, int* newIndex);

public:

    /**
     * @brief Same as setKeyFrameValueAndTime but with a delta
     **/
    bool moveKeyFrameValueAndTime(const double time, const double dt, const double dv, KeyFrame* newKey = NULL);

private:

    bool moveKeyFrameValueAndTimeInternal(const double time, const double dt, const double dv, KeyFrame* newKey);

public:

    /**
     * @brief Set the left derivative  of the keyframe positioned at index index and returns the new  keyframe.
     * Also the index of the new keyframe is returned in newIndex.
     **/
    KeyFrame setKeyFrameLeftDerivative(double value, int index, int* newIndex = NULL);

private:

    KeyFrame setKeyFrameLeftDerivativeInternal(double value, int index, int* newIndex);

public:

    /**
     * @brief Set the right derivative  of the keyframe positioned at index index and returns the new keyframe.
     * Also the index of the new keyframe is returned in newIndex.
     **/
    KeyFrame setKeyFrameRightDerivative(double value, int index, int* newIndex = NULL);

private:

    KeyFrame setKeyFrameRightDerivativeInternal(double value, int index, int* nextIndex);

public:


    /**
     * @brief Set the right and left derivatives  of the keyframe positioned at index index and returns the new  keyframe.
     * Also the index of the new keyframe is returned in newIndex.
     **/
    KeyFrame setKeyFrameDerivatives(double left, double right, int index, int* newIndex = NULL);

private:

    KeyFrame setKeyFrameDerivativesInternal(double left, double right, int index, int* newIndex);

public:

    /**
     * @brief  Set the interpolation method of the keyframe positioned at index index and returns the new  keyframe.
     * Also the index of the new keyframe is returned in newIndex.
     **/
    KeyFrame setKeyFrameInterpolation(KeyframeTypeEnum interp, int index, int* newIndex = NULL);

private:

    KeyFrame setKeyFrameInterpolationInternal(KeyframeTypeEnum interp, int index, int* newIndex);

public:

    void setCurveInterpolation(KeyframeTypeEnum interp);

    YRange getCurveYRange() const WARN_UNUSED_RETURN;

    YRange getCurveDisplayYRange() const WARN_UNUSED_RETURN;

    int keyFrameIndex(double time) const WARN_UNUSED_RETURN;

    /// set the curve Y range (used for testing, when the Curve his not owned by a Knob)
    void setYRange(double yMin, double yMax);

    static KeyFrameSet::const_iterator findWithTime(const KeyFrameSet& keys, double time);

    /// The interpolation segment of keyframes that contains a time, as getValueAt() uses it.
    struct Segment
    {
        double t; ///< the time, brought into the period [first keyframe, first keyframe + period) of a periodic curve
        double tcur, vcur, vcurDerivRight; ///< the keyframe at or before t (for a periodic curve, maybe the last one shifted by -period)
        KeyframeTypeEnum interp;
        double tnext, vnext, vnextDerivLeft; ///< the keyframe after t (for a periodic curve, maybe the first one shifted by +period)
        KeyframeTypeEnum interpNext;
    };

    /**
     * @brief The segment of the keyframes keys (not empty) that contains t, for a curve with the X range
     * [xMin, xMax], periodic or not. Before the first or after the last keyframe of a non-periodic curve,
     * the segment is the one getValueAt() extrapolates with.
     **/
    static Segment segmentAt(const KeyFrameSet& keys, bool isPeriodic, double xMin, double xMax, double t) WARN_UNUSED_RETURN;

    /**
     * @brief Smooth the curve.
     * @param range, if non null the curve will only be smoothed over the given range (intersected to the keyframes range)
     **/
    void smooth(const RangeD* range);

    void setKeyframes(const KeyFrameSet& keys, bool refreshDerivatives);

    /**
     * @brief Starts a bracket of changes of the keyframes. Until the outermost bracket ends (endChanges()), the
     * automatic derivatives that the changes affect are refreshed once, over all the changes, when the curve is read
     * (the readers, e.g. getValueAt() and getKeyFrameWithTime(), refresh them first), or at the end of the bracket,
     * instead of at each change: a run of n Cubic keyframes, solved together, costs O(n) once instead of at each of
     * its n keyframes (#2465). The result is the one that the changes give one by one. Inside a bracket, the
     * keyframe that a setter returns (e.g. setKeyFrameInterpolation()) may have the derivatives from before the
     * refresh. Brackets nest, and may be opened and ended on different threads: a bracket that is never ended only
     * makes each read refresh the derivatives.
     **/
    void beginChanges();
    void endChanges();

    /// A bracket of changes (beginChanges()) of a curve, if not NULL, for the scope of this object
    class Changes_RAII
    {
        Curve* const _curve;

    public:
        explicit Changes_RAII(Curve* curve)
            : _curve(curve)
        {
            if (_curve) {
                _curve->beginChanges();
            }
        }

        ~Changes_RAII()
        {
            if (_curve) {
                _curve->endChanges();
            }
        }

        Changes_RAII(const Changes_RAII&) = delete;
        Changes_RAII& operator=(const Changes_RAII&) = delete;
    };

    /**
     * @brief Recompute the derivatives of all the keyframes that are not Free or Broken
     * (used after loading a project that contained NaN derivatives, see #1267).
     * They are a function of the keyframes (their times, values and interpolations, and the
     * derivatives of the Free and Broken ones), not of the order in which they were set (#2009).
     **/
    void refreshAutomaticDerivatives();

    /**
     * @brief Mark this curve as loaded from a file that contained non-finite values (#1267):
     * clone() and cloneAndCheckIfChanged() from this curve then recompute the automatic
     * derivatives of their target with the target's properties (e.g. periodicity).
     * The flag is never propagated by clone(): it is only set on the curves of the temporary
     * knobs of KnobSerialization::load(), which are then cloned into the real knobs.
     **/
    void setMustRefreshDerivatives();
    bool getMustRefreshDerivatives() const WARN_UNUSED_RETURN;

private:
    friend class ::boost::serialization::access;
    template<class Archive>
    void serialize(Archive & ar, const unsigned int version);

    ///////The following functions are not thread-safe
    KeyFrameSet::const_iterator find(double time) const WARN_UNUSED_RETURN;
    KeyFrameSet::const_iterator atIndex(int index) const WARN_UNUSED_RETURN;
    KeyFrameSet::const_iterator begin() const WARN_UNUSED_RETURN;
    KeyFrameSet::const_iterator end() const WARN_UNUSED_RETURN;
    YRange getCurveYRange_internal() const WARN_UNUSED_RETURN;

    void removeKeyFrame(KeyFrameSet::const_iterator it);

    double clampValueToCurveYRange(double v) const WARN_UNUSED_RETURN;

    void setKeyframesInternal(const KeyFrameSet& keys, bool refreshDerivatives);

    ///returns an iterator to the new keyframe in the keyframe set and
    ///a boolean indicating whether it removed a keyframe already existing at this time or not
    std::pair<KeyFrameSet::iterator, bool> addKeyFrameNoUpdate(const KeyFrame & cp) WARN_UNUSED_RETURN;


    /**
     * @brief Called when a keyframe/derivative is modified, indicating that the curve has changed and we must
     * evaluate any change (i.e: force a new render)
     * WARNING: The iterator "key" is invalid after this call.
     * The value pointed to by key before this call is now pointed to by the iterator returned by this function.
     **/
    KeyFrameSet::iterator evaluateCurveChanged(KeyFrameSet::iterator key) WARN_UNUSED_RETURN;
    /// the same, after key was moved from previousTime
    KeyFrameSet::iterator evaluateCurveChanged(KeyFrameSet::iterator key, double previousTime) WARN_UNUSED_RETURN;
    /// recompute the derivatives of the keyframes that are not Free or Broken (see refreshAutomaticDerivatives())
    void refreshAutomaticDerivatives_internal();
    /// the same, after a change of the keyframes between tmin and tmax (added, removed, moved or changed): only the
    /// derivatives that the change can affect are recomputed, which gives the same result as a full refresh if the
    /// other derivatives were up to date (not those of a curve loaded from a project of an older version)
    void refreshAutomaticDerivatives_internal(double tmin, double tmax);
    /// the refresh of the derivatives that a bracket of changes (beginChanges()) left pending, if any: before the
    /// keyframes are read (it doesn't change the curve, only brings its derivatives up to date)
    void refreshPendingDerivatives_internal() const;
    KeyFrameSet::iterator setKeyFrameValueAndTimeNoUpdate(double value, double time, KeyFrameSet::iterator k) WARN_UNUSED_RETURN;

    bool mustClamp() const;

    // refreshPendingFirst: a keyframe made Free, Broken or None in a bracket first gets the derivatives of the changes
    // made before it, which it keeps (false: the caller refreshed them)
    KeyFrameSet::iterator setKeyframeInterpolation_internal(KeyFrameSet::iterator it, KeyframeTypeEnum type, bool refreshPendingFirst = true);

    /**
     * @brief Called when the curve has changed to invalidate any cache relying on the curve values.
     **/
    void onCurveChanged();

private:
    std::unique_ptr<CurvePrivate> _imp;
};

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_CURVE_H
