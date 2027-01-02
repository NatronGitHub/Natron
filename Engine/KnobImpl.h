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

#ifndef KNOBIMPL_H
#define KNOBIMPL_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include "Knob.h"

#include <limits>
#include <stdexcept>
#include <string>
#include <algorithm> // min, max
#include <cmath> // abs

#include <QString>
#include <QDebug>
#include <QCoreApplication>
#include <QThread>

#include "Global/MathUtils.h"
#include "Global/PythonUtils.h"

#include "Engine/Curve.h"
#include "Engine/AppInstance.h"
#include "Engine/Project.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"


#define EXPR_RECURSION_LEVEL() KnobHelper::ExprRecursionLevel_RAII __recursionLevelIncrementer__(this)

NATRON_NAMESPACE_ENTER

///template specializations

template <typename T>
void
Knob<T>::initMinMax()
{
}

template <>
void
KnobDoubleBase::initMinMax()
{
    for (int i = 0; i < getDimension(); ++i) {
        _minimums[i] = std::numeric_limits<double>::lowest();
        _maximums[i] = std::numeric_limits<double>::max();
        _displayMins[i] = std::numeric_limits<double>::lowest();
        _displayMaxs[i] = std::numeric_limits<double>::max();
    }
}

template <>
void
KnobIntBase::initMinMax()
{
    for (int i = 0; i < getDimension(); ++i) {
        _minimums[i] = std::numeric_limits<int>::min();
        _maximums[i] = std::numeric_limits<int>::max();
        _displayMins[i] = std::numeric_limits<int>::min();
        _displayMaxs[i] = std::numeric_limits<int>::max();
    }
}

template <typename T>
Knob<T>::Knob(KnobHolder*  holder,
              const std::string & description,
              int dimension,
              bool declaredByPlugin )
    : KnobHelper(holder, description, dimension, declaredByPlugin)
    , _valueMutex()
    , _values(dimension)
    , _guiValues(dimension)
    , _defaultValues(dimension)
    , _exprRes(dimension)
    , _exprResGeneration(0)
    , _minMaxMutex()
    , _minimums(dimension)
    , _maximums(dimension)
    , _displayMins(dimension)
    , _displayMaxs(dimension)
    , _setValuesQueueMutex()
    , _setValuesQueue()
    , _setValueRecursionLevelMutex()
    , _setValueRecursionLevel(0)
{
    initMinMax();
}

template <typename T>
Knob<T>::~Knob()
{
}

template <typename T>
void
Knob<T>::signalMinMaxChanged(const T& mini,
                             const T& maxi,
                             int dimension)
{
    if (_signalSlotHandler) {
        _signalSlotHandler->s_minMaxChanged(mini, maxi, dimension);
    }
}

template <typename T>
void
Knob<T>::signalDisplayMinMaxChanged(const T& mini,
                                    const T& maxi,
                                    int dimension)
{
    if (_signalSlotHandler) {
        _signalSlotHandler->s_displayMinMaxChanged(mini, maxi, dimension);
    }
}

template <>
void
KnobStringBase::signalMinMaxChanged(const std::string& /*mini*/,
                                    const std::string& /*maxi*/,
                                    int /*dimension*/)
{
}

template <>
void
KnobStringBase::signalDisplayMinMaxChanged(const std::string& /*mini*/,
                                           const std::string& /*maxi*/,
                                           int /*dimension*/)
{
}

template <typename T>
void
Knob<T>::setMinimum(const T& mini,
                    int dimension)
{
    T maxi;
    {
        QWriteLocker k(&_minMaxMutex);
        _minimums[dimension] = mini;
        maxi = _maximums[dimension];
    }

    signalMinMaxChanged(mini, maxi, dimension);
}

template <typename T>
void
Knob<T>::setMaximum(const T& maxi,
                    int dimension)
{
    T mini;
    {
        QWriteLocker k(&_minMaxMutex);
        _maximums[dimension] = maxi;
        mini = _minimums[dimension];
    }

    signalMinMaxChanged(mini, maxi, dimension);
}

template <typename T>
void
Knob<T>::setDisplayMinimum(const T& mini,
                           int dimension)
{
    T maxi;
    {
        QWriteLocker k(&_minMaxMutex);
        _displayMins[dimension] = mini;
        maxi = _displayMaxs[dimension];
    }

    signalDisplayMinMaxChanged(mini, maxi, dimension);
}

template <typename T>
void
Knob<T>::setDisplayMaximum(const T& maxi,
                           int dimension)
{
    T mini;
    {
        QWriteLocker k(&_minMaxMutex);
        _displayMaxs[dimension] = maxi;
        mini = _displayMins[dimension];
    }

    signalDisplayMinMaxChanged(mini, maxi, dimension);
}

template <typename T>
void
Knob<T>::setMinimumsAndMaximums(const std::vector<T> &minis,
                                const std::vector<T> &maxis)
{
    {
        QWriteLocker k(&_minMaxMutex);
        _minimums = minis;
        _maximums = maxis;
    }
    for (unsigned int i = 0; i < minis.size(); ++i) {
        signalMinMaxChanged(minis[i], maxis[i], i);
    }
}

template <typename T>
void
Knob<T>::setDisplayMinimumsAndMaximums(const std::vector<T> &minis,
                                       const std::vector<T> &maxis)
{
    {
        QWriteLocker k(&_minMaxMutex);
        _displayMins = minis;
        _displayMaxs = maxis;
    }
    for (unsigned int i = 0; i < minis.size(); ++i) {
        signalDisplayMinMaxChanged(minis[i], maxis[i], i);
    }
}

template <typename T>
const std::vector<T>&
Knob<T>::getMinimums() const
{
    return _minimums;
}

template <typename T>
const std::vector<T>&
Knob<T>::getMaximums() const
{
    return _maximums;
}

template <typename T>
const std::vector<T>&
Knob<T>::getDisplayMinimums() const
{
    return _displayMins;
}

template <typename T>
const std::vector<T>&
Knob<T>::getDisplayMaximums() const
{
    return _displayMaxs;
}

template <typename T>
T
Knob<T>::getMinimum(int dimension) const
{
    QReadLocker k(&_minMaxMutex);

    return _minimums[dimension];
}

template <typename T>
T
Knob<T>::getMaximum(int dimension) const
{
    QReadLocker k(&_minMaxMutex);

    return _maximums[dimension];
}

template <typename T>
T
Knob<T>::getDisplayMinimum(int dimension) const
{
    QReadLocker k(&_minMaxMutex);

    return _displayMins[dimension];
}

template <typename T>
T
Knob<T>::getDisplayMaximum(int dimension) const
{
    QReadLocker k(&_minMaxMutex);

    return _displayMaxs[dimension];
}

template <typename T>
T
Knob<T>::clampToMinMax(const T& value,
                       int dimension) const
{
    QReadLocker k(&_minMaxMutex);

    return std::max( (double)_minimums[dimension], std::min( (double)_maximums[dimension], (double)value ) );
}

template <>
std::string
KnobStringBase::clampToMinMax(const std::string& value,
                              int /*dimension*/) const
{
    return value;
}

template <>
bool
KnobBoolBase::clampToMinMax(const bool& value,
                            int /*dimension*/) const
{
    return value;
}

template <>
int
KnobHelper::pyObjectToType(PyObject* o)
{
    if (PyLong_Check(o)) {
        return (int)PyLong_AsLong(o);
    } else if (PyFloat_Check(o)) {
        return (int)PyFloat_AsDouble(o);
    }
    return 0;
}

template <>
bool
KnobHelper::pyObjectToType(PyObject* o)
{
    if (PyObject_IsTrue(o) == 1) {
        return true;
    } else {
        return false;
    }
}

template <>
double
KnobHelper::pyObjectToType(PyObject* o)
{
    if (PyLong_Check(o)) {
        return (double)PyLong_AsLong(o);
    } else if (PyFloat_Check(o)) {
        return PyFloat_AsDouble(o);
    }
    return 0.;
}

template <>
std::string
KnobHelper::pyObjectToType(PyObject* o)
{
    return NATRON_PYTHON_NAMESPACE::PyStringToStdString(o);
}

inline unsigned int
hashFunction(unsigned int a)
{
    a = (a ^ 61) ^ (a >> 16);
    a = a + (a << 3);
    a = a ^ (a >> 4);
    a = a * 0x27d4eb2d;
    a = a ^ (a >> 15);

    return a;
}

template <typename T>
bool
Knob<T>::evaluateExpression(const std::string& expr,
                            T* value,
                            std::string* error)
{
    PythonGILLocker pgl;
    PyObject *ret;

    ///Reset the random state to reproduce the sequence
    //randomSeed( time, hashFunction(dimension) );
    bool exprOk = executeExpression(expr, &ret, error);
    if (!exprOk) {
        return false;
    }
    *value =  pyObjectToType<T>(ret);
    Py_DECREF(ret); //< new ref
    return true;
}

template <typename T>
bool
Knob<T>::evaluateExpression(double time,
                            ViewIdx view,
                            int dimension,
                            T* value,
                            std::string* error)
{
    PythonGILLocker pgl;
    PyObject *ret;

    ///Reset the random state to reproduce the sequence
    randomSeed( time, hashFunction(dimension) );
    bool exprOk = executeExpression(time, view, dimension, &ret, error);
    if (!exprOk) {
        return false;
    }
    *value =  pyObjectToType<T>(ret);
    Py_DECREF(ret); //< new ref
    return true;
}

template <typename T>
bool
Knob<T>::evaluateExpression_pod(double time,
                                ViewIdx view,
                                int dimension,
                                double* value,
                                std::string* error)
{
    PythonGILLocker pgl;
    PyObject *ret;

    ///Reset the random state to reproduce the sequence
    randomSeed( time, hashFunction(dimension) );
    bool exprOk = executeExpression(time, view, dimension, &ret, error);
    if (!exprOk) {
        return false;
    }

    if ( PyFloat_Check(ret) ) {
        *value =  PyFloat_AsDouble(ret);
    } else if ( PyLong_Check(ret) ) {
        *value = (double)PyLong_AsLong(ret);
    } else if (PyObject_IsTrue(ret) == 1) {
        *value = 1;
    } else {
        //Strings should always fall here
        *value = 0.;
    }
    Py_DECREF(ret); //< new ref

    return true;
}

template <typename T>
typename Knob<T>::CachedExpressionResult
Knob<T>::getCachedExpressionResult(int dimension,
                                   const ExpressionResultKey& key) const
{
    CachedExpressionResult result;
    // _exprResMutex is a leaf lock: the key was computed before locking it
    std::lock_guard<std::mutex> k(_exprResMutex);
    typename FrameValueMap::const_iterator found = _exprRes[dimension].find(key);

    if ( found != _exprRes[dimension].end() ) {
        result.value = found->second;
    } else {
        result.generation = _exprResGeneration;
    }

    return result;
}

template <typename T>
void
Knob<T>::cacheExpressionResult(int dimension,
                               double time,
                               ViewIdx view,
                               const ExpressionResultKey& key,
                               unsigned int generation,
                               const T& value) const
{
    // The context may have changed during the evaluation (e.g. the timeline moved during a playback, while the
    // GUI evaluated the expression at the timeline's frame): the result may have been read in the new context.
    const std::optional<ExpressionResultKey> keyAfter = getExpressionResultKey(time, view);

    if ( !keyAfter || (*keyAfter != key) ) {
        return;
    }
    std::lock_guard<std::mutex> k(_exprResMutex);
    // If the results were cleared during the evaluation (e.g. a parameter used by the expression changed
    // in another thread), this result may be computed from the old values: return it, but don't store it,
    // else later renders would keep using it.
    if (_exprResGeneration == generation) {
        _exprRes[dimension].insert( std::make_pair(key, value) );
    }
}

template <typename T>
bool
Knob<T>::getValueFromExpression(double time,
                                ViewIdx view,
                                int dimension,
                                bool clamp,
                                T* ret)
{
    ///Prevent recursive call of the expression
    if (getExpressionRecursionLevel() > 0) {
        return false;
    }
    // an expression that is only shown is not evaluated here (KnobI::areExpressionsShownOnly()): the value is the one
    // of the selected item that it is shown from, which evaluates it with the item
    if ( areExpressionsShownOnly() ) {
        const KnobIPtr shownFrom = getExpressionShownFrom();
        Knob<T>* source = dynamic_cast<Knob<T>*>( shownFrom.get() );
        if (!source) {
            return false;
        }
        // the item's own value, not its master's, which is this knob: when the item's expression fails, the item
        // gives its own curve or value. The recursion level makes any read of this knob during the item's
        // evaluation give this knob's own value.
        EXPR_RECURSION_LEVEL();
        *ret = source->getValueAtTime(time, dimension, view, clamp, true /*byPassMaster*/);

        return true;
    }


    ///Check first if a value was already computed in the same context (#1578)
    const std::optional<ExpressionResultKey> key = getExpressionResultKey(time, view);
    unsigned int generation = 0;
    if (key) {
        const CachedExpressionResult cached = getCachedExpressionResult(dimension, *key);
        if (cached.value) {
            *ret = *cached.value;

            return true;
        }
        generation = cached.generation;
    }

    bool exprWasValid = isExpressionValid(dimension, 0);
    {
        // Evaluate without holding _valueMutex: Python takes the GIL, and an expression that holds the GIL
        // may read this knob (which locks _valueMutex)
        EXPR_RECURSION_LEVEL();
        std::string error;
        bool exprOk = evaluateExpression(time, view,  dimension, ret, &error);
        if (!exprOk) {
            setExpressionInvalid(dimension, false, error);

            return false;
        } else {
            if (!exprWasValid) {
                setExpressionInvalid(dimension, true, error);
            }
        }
    }

    if (clamp) {
        *ret =  clampToMinMax(*ret, dimension);
    }

    if (key) {
        cacheExpressionResult(dimension, time, view, *key, generation, *ret);
    }

    return true;
}

template <>
bool
KnobStringBase::getValueFromExpression_pod(double time,
                                           ViewIdx view,
                                           int dimension,
                                           bool /*clamp*/,
                                           double* ret)
{
    ///Prevent recursive call of the expression


    if (getExpressionRecursionLevel() > 0) {
        return false;
    }
    // an expression that is only shown is never evaluated (KnobI::areExpressionsShownOnly())
    if ( areExpressionsShownOnly() ) {
        return false;
    }

    bool exprWasValid = isExpressionValid(dimension, 0);
    {
        EXPR_RECURSION_LEVEL();
        std::string error;
        bool exprOk = evaluateExpression_pod(time, view,  dimension, ret, &error);
        if (!exprOk) {
            setExpressionInvalid(dimension, false, error);

            return false;
        } else {
            if (!exprWasValid) {
                setExpressionInvalid(dimension, true, error);
            }
        }
    }

    return true;
}

template <typename T>
bool
Knob<T>::getValueFromExpression_pod(double time,
                                    ViewIdx view,
                                    int dimension,
                                    bool clamp,
                                    double* ret)
{
    ///Prevent recursive call of the expression


    if (getExpressionRecursionLevel() > 0) {
        return false;
    }
    // an expression that is only shown is never evaluated (KnobI::areExpressionsShownOnly())
    if ( areExpressionsShownOnly() ) {
        return false;
    }


    ///Check first if a value was already computed in the same context (#1578)
    const std::optional<ExpressionResultKey> key = getExpressionResultKey(time, view);
    unsigned int generation = 0;
    if (key) {
        const CachedExpressionResult cached = getCachedExpressionResult(dimension, *key);
        if (cached.value) {
            *ret = *cached.value;

            return true;
        }
        generation = cached.generation;
    }


    bool exprWasValid = isExpressionValid(dimension, 0);
    {
        // Evaluate without holding _valueMutex (see getValueFromExpression()): holding it while waiting for the
        // Python GIL could deadlock with a thread that holds the GIL and reads this knob.
        EXPR_RECURSION_LEVEL();
        std::string error;
        bool exprOk = evaluateExpression_pod(time, view, dimension, ret, &error);
        if (!exprOk) {
            setExpressionInvalid(dimension, false, error);

            return false;
        } else {
            if (!exprWasValid) {
                setExpressionInvalid(dimension, true, error);
            }
        }
    }

    if (clamp) {
        *ret =  clampToMinMax(*ret, dimension);
    }

    if (key) {
        cacheExpressionResult(dimension, time, view, *key, generation, *ret);
    }

    return true;
}

template <>
std::string
KnobStringBase::getValueFromMasterAt(double time,
                                     ViewSpec view,
                                     int dimension,
                                     KnobI* master)
{
    KnobStringBase* isString = dynamic_cast<KnobStringBase* >(master);
    assert(isString); //< other data types aren't supported
    if (isString) {
        return isString->getValueAtTime(time, dimension, view, false);
    }

    // coverity[dead_error_line]
    return std::string();
}

template <>
std::string
KnobStringBase::getValueFromMaster(ViewSpec view,
                                   int dimension,
                                   KnobI* master,
                                   bool /*clamp*/)
{
    KnobStringBase* isString = dynamic_cast<KnobStringBase* >(master);
    assert(isString); //< other data types aren't supported
    if (isString) {
        return isString->getValue(dimension, view, false);
    }

    // coverity[dead_error_line]
    return std::string();
}

template <typename T>
T
Knob<T>::getValueFromMasterAt(double time,
                              ViewSpec view,
                              int dimension,
                              KnobI* master)
{
    KnobIntBase* isInt = dynamic_cast<KnobIntBase* >(master);
    KnobBoolBase* isBool = dynamic_cast<KnobBoolBase* >(master);
    KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase* >(master);
    assert( master->isTypePOD() && (isInt || isBool || isDouble) ); //< other data types aren't supported
    if (isInt) {
        return isInt->getValueAtTime(time, dimension, view);
    } else if (isBool) {
        return isBool->getValueAtTime(time, dimension, view);
    } else if (isDouble) {
        return isDouble->getValueAtTime(time, dimension, view);
    }

    return T();
}

template <typename T>
T
Knob<T>::getValueFromMaster(ViewSpec view,
                            int dimension,
                            KnobI* master,
                            bool clamp)
{
    KnobIntBase* isInt = dynamic_cast<KnobIntBase* >(master);
    KnobBoolBase* isBool = dynamic_cast<KnobBoolBase* >(master);
    KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase* >(master);
    assert( master->isTypePOD() && (isInt || isBool || isDouble) ); //< other data types aren't supported
    if (isInt) {
        return (T)isInt->getValue(dimension, view, clamp);
    } else if (isBool) {
        return (T)isBool->getValue(dimension, view, clamp);
    } else if (isDouble) {
        return (T)isDouble->getValue(dimension, view, clamp);
    }

    return T();
}

template <typename T>
T
Knob<T>::getValue(int dimension,
                  ViewSpec view,
                  bool clamp)
{
    assert( !view.isAll() );
    bool useGuiValues = QThread::currentThread() == qApp->thread();

#ifdef DEBUG
    // to put a breakpoint on a getValue on a specific Knob
    //if (getName() == "multi") {
    //    debugHook();
    //}
#endif

    if ( ( dimension >= (int)_values.size() ) || (dimension < 0) ) {
        return T();
    }
    std::string hasExpr = getExpression(dimension);
    if ( !hasExpr.empty() ) {
        T ret;
        double time = getCurrentTime();
        if ( getValueFromExpression(time, /*view*/ ViewIdx(0), dimension, clamp, &ret) ) {
            return ret;
        }
    }

    if ( isAnimated(dimension, view) ) {
        return getValueAtTime(getCurrentTime(), dimension, view, clamp);
    }

    ///if the knob is slaved to another knob, returns the other knob value
    std::pair<int, KnobIPtr> master = getMaster(dimension);
    if (master.second) {
        return getValueFromMaster(view, master.first, master.second.get(), clamp);
    }

    std::lock_guard<std::recursive_mutex> l(_valueMutex);
    if (useGuiValues) {
        if (clamp) {
            T ret = _guiValues[dimension];

            return clampToMinMax(ret, dimension);
        } else {
            return _guiValues[dimension];
        }
    } else {
        if (clamp) {
            T ret = _values[dimension];

            return clampToMinMax(ret, dimension);
        } else {
            return _values[dimension];
        }
    }
}

template <typename T>
bool
Knob<T>::getValueFromCurve(double time,
                           ViewSpec view,
                           int dimension,
                           bool useGuiCurve,
                           bool byPassMaster,
                           bool clamp,
                           T* ret)
{
    CurvePtr curve;

    if (useGuiCurve) {
        curve = getGuiCurve(view, dimension, byPassMaster);
    }
    if (!curve) {
        curve = getCurve(view, dimension, byPassMaster);
    }
    if ( curve && (curve->getKeyFramesCount() > 0) ) {
        //getValueAt already clamps to the range for us
        *ret = (T)curve->getValueAt(time, clamp);

        return true;
    }

    return false;
}

template <>
bool
KnobStringBase::getValueFromCurve(double time,
                                  ViewSpec view,
                                  int dimension,
                                  bool useGuiCurve,
                                  bool byPassMaster,
                                  bool /*clamp*/,
                                  std::string* ret)
{
    AnimatingKnobStringHelper* isStringAnimated = dynamic_cast<AnimatingKnobStringHelper* >(this);

    if (!isStringAnimated) {
        // only animating string knobs have keyframes
        return false;
    }
    CurvePtr curve;
    if (useGuiCurve) {
        curve = getGuiCurve(view, dimension, byPassMaster);
    }
    if (!curve) {
        curve = getCurve(view, dimension, byPassMaster);
    }
    if (!curve) {
        return false;
    }

    return isStringAnimated->getStringFromCurve(*curve, time, ret);
}

template<typename T>
T
Knob<T>::getValueAtTime(double time,
                        int dimension,
                        ViewSpec view,
                        bool clamp,
                        bool byPassMaster)
{
    assert( !view.isAll() );
    if  ( ( dimension >= (int)_values.size() ) || (dimension < 0) ) {
        return T();
    }

    bool useGuiValues = QThread::currentThread() == qApp->thread();
    std::string hasExpr = getExpression(dimension);
    if ( !hasExpr.empty() ) {
        T ret;
        if ( getValueFromExpression(time, /*view*/ ViewIdx(0), dimension, clamp, &ret) ) {
            return ret;
        }
    }

    ///if the knob is slaved to another knob, returns the other knob value
    std::pair<int, KnobIPtr> master = getMaster(dimension);
    if (!byPassMaster && master.second) {
        return getValueFromMasterAt( time, view, master.first, master.second.get() );
    }

    T ret;
    if ( getValueFromCurve(time, view, dimension, useGuiValues, byPassMaster, clamp, &ret) ) {
        return ret;
    }

    /*if the knob as no keys at this dimension, return the value
       at the requested dimension.*/
    if (master.second && !byPassMaster) {
        return getValueFromMaster(view, master.first, master.second.get(), clamp);
    }
    std::lock_guard<std::recursive_mutex> l(_valueMutex);
    // On the main thread, the GUI value, as getValue() returns: it has the value of a set queued during a render
    // (setValue()), which _values gets only when the render ends (dequeueValuesSet()), e.g. the old value that the undo
    // command of the next motion of an overlay drag reads (#1955)
    ret = useGuiValues ? _guiValues[dimension] : _values[dimension];
    if (clamp) {
        return clampToMinMax(ret, dimension);
    }

    return ret;
}

template <>
double
KnobStringBase::getRawCurveValueAt(double time,
                                   ViewSpec view,
                                   int dimension)
{
    CurvePtr curve  = getCurve(view, dimension, true);

    if ( curve && (curve->getKeyFramesCount() > 0) ) {
        // the index of the keyframe at or before time (see Curve::getValueAt())
        return curve->getValueAt(time, false);
    }

    return 0;
}

template <typename T>
double
Knob<T>::getRawCurveValueAt(double time,
                            ViewSpec view,
                            int dimension)
{
    CurvePtr curve  = getCurve(view, dimension, true);

    if ( curve && (curve->getKeyFramesCount() > 0) ) {
        //getValueAt already clamps to the range for us
        return curve->getValueAt(time, false); //< no clamping to range!
    }
    std::lock_guard<std::recursive_mutex> l(_valueMutex);
    T ret = _values[dimension];

    return clampToMinMax(ret, dimension);
}

template <typename T>
double
Knob<T>::getValueAtWithExpression(double time,
                                  ViewSpec view,
                                  int dimension)
{
    bool exprValid = isExpressionValid(dimension, 0);
    std::string expr = getExpression(dimension);

    if (!expr.empty() && exprValid) {
        double ret;
        if ( getValueFromExpression_pod(time, /*view*/ ViewIdx(0), dimension, false, &ret) ) {
            return ret;
        }
    }

    return getRawCurveValueAt(time, view, dimension);
}

template <typename T>
void
Knob<T>::valueToVariant(const T & v,
                        Variant* vari)
{
    KnobIntBase* isInt = dynamic_cast<KnobIntBase*>(this);
    KnobBoolBase* isBool = dynamic_cast<KnobBoolBase*>(this);
    KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase*>(this);
    if (isInt) {
        vari->setValue(v);
    } else if (isBool) {
        vari->setValue(v);
    } else if (isDouble) {
        vari->setValue(v);
    }
}

template <>
void
KnobStringBase::valueToVariant(const std::string & v,
                               Variant* vari)
{
    // KnobBytes holds raw bytes: a QByteArray, not a QString (see KnobBytes::stringToVariant())
    KnobBytes::stringToVariant(this, v, vari);
}

template<typename T>
struct Knob<T>::QueuedSetValuePrivate
{
    int dimension;
    ViewSpec view;
    T value;
    KeyFrame key;
    bool useKey;
    ValueChangedReasonEnum reason;
    bool valueChangesBlocked;
    bool valueChangeTold;
    bool keyOnGuiCurve;
    bool loadedValue;
    bool unchangedValue;

    QueuedSetValuePrivate(ViewSpec view, int dimension, const T &value, const KeyFrame &key_, bool useKey, ValueChangedReasonEnum reason_,
                          bool blockValueChanges)
        : dimension(dimension)
        , view(view)
        , value(value)
        , key(key_)
        , useKey(useKey)
        , reason(reason_)
        , valueChangesBlocked(blockValueChanges)
        , valueChangeTold(false)
        , keyOnGuiCurve(false)
        , loadedValue(false)
        , unchangedValue(false)
    {
    }
};


template<typename T>
Knob<T>::QueuedSetValue::QueuedSetValue(ViewSpec view,
                                        int dimension,
                                        const T& value,
                                        const KeyFrame& key,
                                        bool useKey,
                                        ValueChangedReasonEnum reason_,
                                        bool valueChangesBlocked)
    : _imp( new QueuedSetValuePrivate(view, dimension, value, key, useKey, reason_, valueChangesBlocked) )
{
}

template<typename T>
Knob<T>::QueuedSetValue::~QueuedSetValue()
{
}

template<typename T>
bool
Knob<T>::QueuedSetValue::keyOnGuiCurve() const
{
    return _imp->keyOnGuiCurve;
}

template<typename T>
void
Knob<T>::QueuedSetValue::setKeyOnGuiCurve()
{
    _imp->keyOnGuiCurve = true;
}

template<typename T>
bool
Knob<T>::QueuedSetValue::isLoadedValue() const
{
    return _imp->loadedValue;
}

template<typename T>
void
Knob<T>::QueuedSetValue::setLoadedValue()
{
    _imp->loadedValue = true;
}

template<typename T>
bool
Knob<T>::QueuedSetValue::isUnchangedValue() const
{
    return _imp->unchangedValue;
}

template<typename T>
void
Knob<T>::QueuedSetValue::setUnchangedValue()
{
    _imp->unchangedValue = true;
}

template<typename T>
int
Knob<T>::QueuedSetValue::dimension() const
{
    return _imp->dimension;
}

template<typename T>
ViewSpec
Knob<T>::QueuedSetValue::view() const
{
    return _imp->view;
}

template<typename T>
const T &
Knob<T>::QueuedSetValue::value() const
{
    return _imp->value;
}

template<typename T>
const KeyFrame &
Knob<T>::QueuedSetValue::key() const
{
    return _imp->key;
}

template<typename T>
bool
Knob<T>::QueuedSetValue::useKey() const
{
    return _imp->useKey;
}


template<typename T>
ValueChangedReasonEnum
Knob<T>::QueuedSetValue::reason() const
{
    return _imp->reason;
}

template<typename T>
bool
Knob<T>::QueuedSetValue::valueChangesBlocked() const
{
    return _imp->valueChangesBlocked;
}

template<typename T>
bool
Knob<T>::QueuedSetValue::valueChangeTold() const
{
    return _imp->valueChangeTold;
}

template<typename T>
void
Knob<T>::QueuedSetValue::setValueChangeTold()
{
    _imp->valueChangeTold = true;
}

template <typename T>
KnobHelper::ValueChangedReturnCodeEnum
Knob<T>::setValue(const T & v,
                  ViewSpec view,
                  int dimension,
                  ValueChangedReasonEnum reason,
                  KeyFrame* newKey,
                  bool hasChanged)
{
    if ( (dimension < 0) || ( dimension >= (int)_values.size() ) ) {
        return eValueChangedReturnCodeNothingChanged;
    }

    KnobHelper::ValueChangedReturnCodeEnum ret = eValueChangedReturnCodeNoKeyframeAdded;
    KnobHolder* holder =  getHolder();

#ifdef DEBUG
    if ( holder && (reason == eValueChangedReasonPluginEdited) ) {
        EffectInstance* isEffect = dynamic_cast<EffectInstance*>(holder);
        if (isEffect) {
            isEffect->checkCanSetValueAndWarn();
        }
    }
#endif

    // A knob that can't undo is set now: it must not start the undo command of a block of changes (paramEditBegin()),
    // or the next changes of the block would be merged into the previous undo command.
    // Same for a write that doesn't change the value (not animated, no expression, not linked, same value): its undo
    // command would undo nothing. Issue #1443: when the user drags the center of a rectangle interact, the plug-in sets
    // the position, then the size, unchanged, outside an edit block; the size made a second undo command, which
    // MultipleKnobEditsUndoCommand::mergeWith() merged into the first one or not depending on heap addresses (its subset
    // check walked maps ordered by std::owner_less, i.e. by control block, compared the stored pointers, and stopped when
    // the previous command ran out of knobs, #1445), so that the first Undo of the drag sometimes did nothing.
    // The write still goes the normal path: in Knob<T>::setValues(), when an earlier dimension changed through the undo
    // path (whose redo runs with the value changes blocked), hasChanged is true here, and the evaluateValueChange() of this
    // write is the one knob changed notification (kOfxActionInstanceChanged) of the change, as when the last dimension
    // changes. When nothing changed, the normal path changes nothing and notifies nothing.
    const auto unchangedStaticValue = [&]() {
        if ( isAnimated(dimension, view) || !getExpression(dimension).empty() || isSlave(dimension) ) {
            return false;
        }
        // also the GUI value: it holds the last value set while a set may be queued (isSetValueCurrentlyPossible())
        std::lock_guard<std::recursive_mutex> l(_valueMutex);

        return (v == _values[dimension]) && (v == _guiValues[dimension]);
    };
    if ( holder && (reason == eValueChangedReasonPluginEdited) && getKnobGuiPointer() && getCanUndo() && !unchangedStaticValue() ) {
        // The first write of a block creates its undo command: takeMultipleParamsEditCreateNewCommand() reads the level and
        // turns eMultipleParamsEditOnCreateNewCommand into eMultipleParamsEditOn atomically.
        KnobHolder::MultipleParamsEditEnum paramEditLevel = get_SetValueRecursionLevel() ?
                                                            holder->getMultipleParamsEditLevel() :
                                                            holder->takeMultipleParamsEditCreateNewCommand();
        switch (paramEditLevel) {
        case KnobHolder::eMultipleParamsEditOff:
        default:
            break;
        case KnobHolder::eMultipleParamsEditOnCreateNewCommand: {
            if ( !get_SetValueRecursionLevel() ) {
                Variant vari;
                valueToVariant(v, &vari);
                {
                    std::lock_guard<std::recursive_mutex> l(_setValueRecursionLevelMutex);
                    ++_setValueRecursionLevel;
                }
                if (_signalSlotHandler) {
                    _signalSlotHandler->s_appendParamEditChange(reason, vari, view, dimension, 0, true, false);
                }
                {
                    std::lock_guard<std::recursive_mutex> l(_setValueRecursionLevelMutex);
                    --_setValueRecursionLevel;
                }

                return ret;
            }
            break;
        }
        case KnobHolder::eMultipleParamsEditOn: {
            if ( !get_SetValueRecursionLevel() ) {
                Variant vari;
                valueToVariant(v, &vari);
                {
                    std::lock_guard<std::recursive_mutex> l(_setValueRecursionLevelMutex);
                    ++_setValueRecursionLevel;
                }
                if (_signalSlotHandler) {
                    _signalSlotHandler->s_appendParamEditChange(reason, vari, view, dimension, 0, false, false);
                }
                {
                    std::lock_guard<std::recursive_mutex> l(_setValueRecursionLevelMutex);
                    --_setValueRecursionLevel;
                }

                return ret;
            }
            break;
        }
        } // switch (paramEditLevel) {

        ///basically if we enter this if condition, for each dimension the undo stack will create a new command.
        ///the caller should have tested this prior to calling this function and correctly called editBegin() editEnd()
        ///to bracket the setValue()  calls within the same undo/redo command.
        // Outside a block, only the changes made by an interact (overlay) action are undo commands. The changes that
        // the plug-in makes in kOfxActionInstanceChanged are not: they follow a change of another parameter, whose own
        // undo and redo make the plug-in recompute them, and pushing undo commands while the undo stack undoes or
        // redoes that change would corrupt the redo history. A plug-in that wants its changes to be undoable as one
        // step (e.g. the result of an analysis) brackets them with paramEditBegin()/paramEditEnd().
        if ( holder->isDoingInteractAction() ) {
            if ( !get_SetValueRecursionLevel() ) {
                Variant vari;
                valueToVariant(v, &vari);
                if (_signalSlotHandler) {
                    _signalSlotHandler->s_setValueWithUndoStack(vari, view, dimension);
                }

                return ret;
            }
        }
    } // if ( holder && (reason == eValueChangedReasonPluginEdited) && getKnobGuiPointer() && getCanUndo() ) {


    if ( holder && ( !holder->isSetValueCurrentlyPossible() || holdForDiskRender() ) ) {
        ///If we cannot set value, queue it
        if ( holder && getEvaluateOnChange() ) {
            //We explicitly abort rendering now and do not wait for it to be done in EffectInstance::evaluate()
            //because the actual value change (which will call evaluate()) may arise well later
            holder->abortAnyEvaluationForValueChange();
        }

        KnobHelper::ValueChangedReturnCodeEnum returnValue;
        double time = getCurrentTime();
        KeyFrame k;
        CurvePtr curve;
        if (newKey) {
            // the curve that the main thread shows and edits during the render (see addQueuedKeyFrameToGuiCurve()), else the
            // internal one: e.g. after Set Key during the render, the typed value modifies that key; after the removal of the
            // only key, it is a static value
            curve = guiCurveForQueuedKeys(view, dimension);
            if (!curve) {
                curve = getCurve(view, dimension);
            }
            if (curve) {
                bool hasAnimation = curve->isAnimated();
                bool hasKeyAtTime;
                {
                    KeyFrame existingKey;
                    hasKeyAtTime = curve->getKeyFrameWithTime(time, &existingKey);
                }
                if (hasAnimation) {
                    makeKeyFrame(curve.get(), time, view, v, &k);
                    // the key, as outside a render: the callers mark it on the timeline and their undo removes it at its time
                    *newKey = k;
                }
                if (hasAnimation && hasKeyAtTime) {
                    returnValue =  eValueChangedReturnCodeKeyframeModified;
                    setInternalCurveHasChanged(view, dimension, true);
                } else if (hasAnimation) {
                    returnValue =  eValueChangedReturnCodeKeyframeAdded;
                    setInternalCurveHasChanged(view, dimension, true);
                } else {
                    returnValue =  eValueChangedReturnCodeNoKeyframeAdded;
                }
            } else {
                returnValue =  eValueChangedReturnCodeNoKeyframeAdded;
            }
        } else {
            returnValue =  eValueChangedReturnCodeNoKeyframeAdded;
        }

        // On the main thread, the holder is told of the change now (or never: with the value changes blocked, while it
        // initializes its knobs or a project loads, as outside a render, KnobHolder::appendValueChange(), endChanges();
        // else, e.g., in a project loaded over a PyPlug's script, the reset to its default of the render button of a
        // Write node started a render, and the decoder choice of a Read node, loaded again, made the decoder read its
        // file as a user edit, which guessed its color space again). The queued value is then one already told
        // (QueuedSetValue::valueChangeTold()): dequeueValuesSet() evaluates it without telling the holder again. Unless the
        // holder asks to be told when the render ends (KnobHolder::tellsHeldChangeAtRenderEnd()): the value is then one
        // not told yet, which dequeueValuesSet() tells.
        const bool onMainThread = QThread::currentThread() == qApp->thread();
        const bool loadingProject = onMainThread && holder->getApp() && holder->getApp()->getProject()->isLoadingProject();
        bool tell = false;
        if (onMainThread) {
            tell = !isValueChangesBlocked() && !holder->isInitializingKnobs() && !loadingProject;
        }
        const bool tellAtRenderEnd = tell && holder->tellsHeldChangeAtRenderEnd(this);
        if (tellAtRenderEnd) {
            tell = false;
        }
        QueuedSetValuePtr qv = std::make_shared<QueuedSetValue>( view, dimension, v, k, returnValue != eValueChangedReturnCodeNoKeyframeAdded, reason,
                                                                 isValueChangesBlocked() );
        if (onMainThread && !tellAtRenderEnd) {
            qv->setValueChangeTold();
        }
        if (onMainThread) {
            // the load's: set by the load itself on the main thread, outside the plug-in actions that it judges (a
            // KnobHolder::ValueChangesRecorder records their changes, which mark the project), or given back by it
            // (queueLoadedValues()); not a value that a render thread set meanwhile
            if ( _queueingLoadedValues || ( loadingProject && !KnobHolder::ValueChangesRecorder::current() ) ) {
                qv->setLoadedValue();
            }
        }
        if ( KnobHolder::UnchangedValuesScope::contains(this) ) {
            qv->setUnchangedValue();
        }
        bool keyAdded = false;
        if ( qv->useKey() && addQueuedKeyFrameToGuiCurve(k, view, dimension, reason, &keyAdded) ) {
            qv->setKeyOnGuiCurve();
        }
#ifdef DEBUG
        debugHook();
#endif
        {
            std::lock_guard<std::recursive_mutex> kql(_setValuesQueueMutex);
            _setValuesQueue.push_back(qv);
        }
        if (onMainThread) {
            {
                std::lock_guard<std::recursive_mutex> k(_valueMutex);
                _guiValues[dimension] = v;
            }
            // in Knob<T>::setValues(), one call after all the dimensions (KnobDimensionsChange_RAII)
            if ( tell && !KnobDimensionsChange_RAII::collectQueued(this, time, view, reason) ) {
                holder->onKnobValueChanged_public(this, reason, time, view, true);
            }

            if (_signalSlotHandler) {
                _signalSlotHandler->s_valueChanged(view, dimension, (int)reason);
            }
        }

        return returnValue;
    } else {
        ///There might be stuff in the queue that must be processed first
        dequeueValuesSet(true);
    }

    {
        std::lock_guard<std::recursive_mutex> l(_setValueRecursionLevelMutex);
        ++_setValueRecursionLevel;
    }

    {
        std::lock_guard<std::recursive_mutex> l(_valueMutex);
        hasChanged |= (v != _values[dimension]);
        _values[dimension] = v;
        _guiValues[dimension] = v;
    }

    double time;
    bool timeSet = false;

    ///Add automatically a new keyframe
    if ( isAnimationEnabled() &&
         ( getAnimationLevel(dimension) != eAnimationLevelNone) && //< if the knob is animated
         holder && //< the knob is part of a KnobHolder
         holder->getApp() && //< the app pointer is not NULL
         !holder->getApp()->getProject()->isLoadingProject() && //< we're not loading the project
         ( (reason == eValueChangedReasonUserEdited) ||
           ( reason == eValueChangedReasonPluginEdited) ||
           ( reason == eValueChangedReasonNatronGuiEdited) ||
           ( reason == eValueChangedReasonNatronInternalEdited) ) && //< the change was made by the user or plugin
         ( newKey != NULL) ) { //< the keyframe to set is not null
        time = getCurrentTime();
        timeSet = true;
        ret = setValueAtTime(time, v, view, dimension, reason, newKey);
        hasChanged = true;
    }

    if ( hasChanged && (ret == eValueChangedReturnCodeNoKeyframeAdded) ) { //the other cases already called this in setValueAtTime()
        if (!timeSet) {
            time = getCurrentTime();
        }
        // If only the static value changed, which is not the value of an animated (e.g. while a project is loading,
        // when no keyframe is added), linked or expression-driven dimension, the effective value did not change: it
        // is not recorded (see KnobHolder::ValueChangesRecorder). A lost write to a saved animated knob is.
        KnobHolder::ValueChanges* recording = KnobHolder::ValueChangesRecorder::current();
        if ( recording && !timeSet ) {
            const bool animated = isAnimated(dimension, view);
            if ( animated && holder && getIsPersistent() ) {
                recording->animatedNotSet.insert(holder);
            }
            if ( animated || !getExpression(dimension).empty() || isSlave(dimension) ) {
                recording = NULL;
            }
        }
        KnobHolder::ValueChangesRecorder recorder(recording);
        evaluateValueChange(dimension, time, view, reason);
    }
    {
        std::lock_guard<std::recursive_mutex> l(_setValueRecursionLevelMutex);
        --_setValueRecursionLevel;
        assert(_setValueRecursionLevel >= 0);
    }
    if ( !hasChanged && (ret == eValueChangedReturnCodeNoKeyframeAdded) ) {
        return eValueChangedReturnCodeNothingChanged;
    }

    return ret;
} // setValue

template <typename T>
void
Knob<T>::setValues(const T& value0,
                   const T& value1,
                   ViewSpec view,
                   ValueChangedReasonEnum reason,
                   int dimensionOffset)
{
    assert( dimensionOffset + 2 <= getDimension() );

    KnobHolder* holder = getHolder();
    EffectInstance* effect = 0;
    bool doEditEnd = false;

    if (holder) {
        effect = dynamic_cast<EffectInstance*>(holder);
        if (effect) {
            if ( effect->isDoingInteractAction() && !effect->getApp()->isCreatingPythonGroup() ) {
                effect->setMultipleParamsEditLevel(KnobHolder::eMultipleParamsEditOnCreateNewCommand);
                doEditEnd = true;
            }
        }
    }
    KeyFrame newKey;
    KnobHelper::ValueChangedReturnCodeEnum ret;
    bool hasChanged = false;
    assert(getDimension() == 2);
    KnobChanges_RAII changes( getHolder() );
    // one change of the knob, reported with all its new values: the handler sees no half-set value, and the
    // listeners of every dimension are refreshed
    KnobDimensionsChange_RAII change(this);
    ret = setValue(value0, view, 0 + dimensionOffset, reason, &newKey, hasChanged);
    hasChanged |= (ret != eValueChangedReturnCodeNothingChanged);
    ret = setValue(value1, view, 1 + dimensionOffset, reason, &newKey, hasChanged);
    hasChanged |= (ret != eValueChangedReturnCodeNothingChanged);
    Q_UNUSED(hasChanged);
    change.end();
    changes.end();
    if (doEditEnd) {
        effect->setMultipleParamsEditLevel(KnobHolder::eMultipleParamsEditOff);
    }
}

template <typename T>
void
Knob<T>::setValues(const T& value0,
                   const T& value1,
                   ViewSpec view,
                   ValueChangedReasonEnum reason)
{
    setValues(value0, value1, view, reason, 0);
}

template <typename T>
void
Knob<T>::setValues(const T& value0,
                   const T& value1,
                   const T& value2,
                   ViewSpec view,
                   ValueChangedReasonEnum reason)
{
    setValues(value0, value1, value2, view, reason, 0);
}

template <typename T>
void
Knob<T>::setValues(const T& value0,
                   const T& value1,
                   const T& value2,
                   ViewSpec view,
                   ValueChangedReasonEnum reason,
                   int dimensionOffset)
{
    assert( dimensionOffset + 3 <= getDimension() );

    KnobHolder* holder = getHolder();
    EffectInstance* effect = 0;
    bool doEditEnd = false;

    if (holder) {
        effect = dynamic_cast<EffectInstance*>(holder);
        if (effect) {
            if ( effect->isDoingInteractAction() && !effect->getApp()->isCreatingPythonGroup() ) {
                effect->setMultipleParamsEditLevel(KnobHolder::eMultipleParamsEditOnCreateNewCommand);
                doEditEnd = true;
            }
        }
    }

    KeyFrame newKey;
    KnobHelper::ValueChangedReturnCodeEnum ret;
    bool hasChanged = false;
    assert(getDimension() == 3);
    KnobChanges_RAII changes( getHolder() );
    // one change of the knob, reported with all its new values: the handler sees no half-set value, and the
    // listeners of every dimension are refreshed
    KnobDimensionsChange_RAII change(this);
    ret = setValue(value0, view,  0 + dimensionOffset, reason, &newKey, hasChanged);
    hasChanged |= (ret != eValueChangedReturnCodeNothingChanged);
    ret = setValue(value1, view, 1 + dimensionOffset, reason, &newKey, hasChanged);
    hasChanged |= (ret != eValueChangedReturnCodeNothingChanged);
    ret = setValue(value2, view, 2 + dimensionOffset, reason, &newKey, hasChanged);
    hasChanged |= (ret != eValueChangedReturnCodeNothingChanged);
    Q_UNUSED(hasChanged);
    change.end();
    changes.end();
    if (doEditEnd) {
        effect->setMultipleParamsEditLevel(KnobHolder::eMultipleParamsEditOff);
    }
}

template <typename T>
void
Knob<T>::setValues(const T& value0,
                   const T& value1,
                   const T& value2,
                   const T& value3,
                   ViewSpec view,
                   ValueChangedReasonEnum reason)
{
    KnobHolder* holder = getHolder();
    EffectInstance* effect = 0;
    bool doEditEnd = false;

    if (holder) {
        effect = dynamic_cast<EffectInstance*>(holder);
        if (effect) {
            if ( effect->isDoingInteractAction() && !effect->getApp()->isCreatingPythonGroup() ) {
                effect->setMultipleParamsEditLevel(KnobHolder::eMultipleParamsEditOnCreateNewCommand);
                doEditEnd = true;
            }
        }
    }

    KeyFrame newKey;
    KnobHelper::ValueChangedReturnCodeEnum ret;
    bool hasChanged = false;
    assert(getDimension() == 4);
    KnobChanges_RAII changes( getHolder() );
    // one change of the knob, reported with all its new values: the handler sees no half-set value, and the
    // listeners of every dimension are refreshed
    KnobDimensionsChange_RAII change(this);
    ret = setValue(value0, view, 0, reason, &newKey, hasChanged);
    hasChanged |= (ret != eValueChangedReturnCodeNothingChanged);
    ret = setValue(value1, view, 1, reason, &newKey, hasChanged);
    hasChanged |= (ret != eValueChangedReturnCodeNothingChanged);
    ret = setValue(value2, view, 2, reason, &newKey, hasChanged);
    hasChanged |= (ret != eValueChangedReturnCodeNothingChanged);
    ret = setValue(value3, view, 3, reason, &newKey, hasChanged);
    hasChanged |= (ret != eValueChangedReturnCodeNothingChanged);
    Q_UNUSED(hasChanged);
    change.end();
    changes.end();
    if (doEditEnd) {
        effect->setMultipleParamsEditLevel(KnobHolder::eMultipleParamsEditOff);
    }
}

template <typename T>
void
Knob<T>::makeKeyFrame(Curve* curve,
                      double time,
                      ViewSpec /*view*/,
                      const T& v,
                      KeyFrame* key)
{
    double keyFrameValue;

    if ( curve->areKeyFramesValuesClampedToIntegers() ) {
        keyFrameValue = std::floor(v + 0.5);
    } else if ( curve->areKeyFramesValuesClampedToBooleans() ) {
        keyFrameValue = (bool)v;
    } else {
        keyFrameValue = (double)v;
    }
    if ( !MathUtils::isFinite(keyFrameValue) ) { // reject NaN and infinity (works with -ffast-math)
        keyFrameValue = getMaximum(0);
    }
    // the interpolation and tangents of the keyframe at that time, else those of a new keyframe of the param
    *key = keyFrameForValue(*curve, time, keyFrameValue);
}

template <>
void
KnobStringBase::makeKeyFrame(Curve* /*curve*/,
                             double time,
                             ViewSpec view,
                             const std::string& v,
                             KeyFrame* key)
{
    double keyFrameValue = 0.;
    AnimatingKnobStringHelper* isStringAnimatedKnob = dynamic_cast<AnimatingKnobStringHelper*>(this);

    assert(isStringAnimatedKnob);
    if (isStringAnimatedKnob) {
        isStringAnimatedKnob->stringToKeyFrameValue(time, view, v, &keyFrameValue);
    }

    *key = KeyFrame( (double)time, keyFrameValue );
}

template<typename T>
KnobHelper::ValueChangedReturnCodeEnum
Knob<T>::setValueAtTime(double time,
                        const T & v,
                        ViewSpec view,
                        int dimension,
                        ValueChangedReasonEnum reason,
                        KeyFrame* newKey,
                        bool hasChanged)
{
    if ( (dimension < 0) || ( dimension >= (int)_values.size() ) ) {
        return eValueChangedReturnCodeNothingChanged;
    }
    assert(newKey);

    // A param that doesn't animate (e.g. kOfxParamPropAnimates 0) has one value at all times: it gets no keyframe,
    // setValueAtTime() sets that value (#2341)
    // While the script of a Python project or a PyPlug, saved when the param had keyframes, replays them, they are
    // kept: the loader then drops them and keeps the first one by time, as an .ntp load does
    // (Project::keepsKeysOfNonAnimatingKnobs(), AppInstance::runPythonProjectScript()). Until the script ends, the
    // scripts and the plug-ins that it runs see these keyframes, and a plug-in's repeated paramSetValueAtTime gets the
    // first value by time.
    if ( !isAnimationEnabled() ) {
        // a knob without a holder (a Roto item's) can't find its project: any project's window
        KnobHolder* h = getHolder();
        const bool keepKeys = h ? ( h->getApp() && h->getApp()->getProject()->keepsKeysOfNonAnimatingKnobs() ) :
                              Project::anyProjectKeepsKeysOfNonAnimatingKnobs();
        if (!keepKeys) {
            return setValue(v, view, dimension, reason, newKey, hasChanged);
        }
    }

    KnobHelper::ValueChangedReturnCodeEnum ret = eValueChangedReturnCodeNoKeyframeAdded;
    KnobHolder* holder =  getHolder();

#ifdef DEBUG
    if ( holder && (reason == eValueChangedReasonPluginEdited) ) {
        EffectInstance* isEffect = dynamic_cast<EffectInstance*>(holder);
        if (isEffect) {
            isEffect->checkCanSetValueAndWarn();
        }
    }
#endif

    // A knob that can't undo is set now: it must not start the undo command of a block of changes (paramEditBegin()),
    // or the next changes of the block would be merged into the previous undo command.
    if ( holder && (reason == eValueChangedReasonPluginEdited) && getKnobGuiPointer() && getCanUndo() ) {
        // The first write of a block creates its undo command: takeMultipleParamsEditCreateNewCommand() reads the level and
        // turns eMultipleParamsEditOnCreateNewCommand into eMultipleParamsEditOn atomically.
        KnobHolder::MultipleParamsEditEnum paramEditLevel = get_SetValueRecursionLevel() ?
                                                            holder->getMultipleParamsEditLevel() :
                                                            holder->takeMultipleParamsEditCreateNewCommand();
        switch (paramEditLevel) {
        case KnobHolder::eMultipleParamsEditOff:
        default:
            break;
        case KnobHolder::eMultipleParamsEditOnCreateNewCommand: {
            if ( !get_SetValueRecursionLevel() ) {
                {
                    std::lock_guard<std::recursive_mutex> l(_setValueRecursionLevelMutex);
                    ++_setValueRecursionLevel;
                }

                Variant vari;
                valueToVariant(v, &vari);
                if (_signalSlotHandler) {
                    _signalSlotHandler->s_appendParamEditChange(reason, vari, view, dimension, time, true, true);
                }
                {
                    std::lock_guard<std::recursive_mutex> l(_setValueRecursionLevelMutex);
                    --_setValueRecursionLevel;
                }

                return eValueChangedReturnCodeKeyframeAdded;
            }
            break;
        }
        case KnobHolder::eMultipleParamsEditOn: {
            if ( !get_SetValueRecursionLevel() ) {
                {
                    std::lock_guard<std::recursive_mutex> l(_setValueRecursionLevelMutex);
                    ++_setValueRecursionLevel;
                }

                Variant vari;
                valueToVariant(v, &vari);
                if (_signalSlotHandler) {
                    _signalSlotHandler->s_appendParamEditChange(reason, vari, view, dimension, time, false, true);
                }
                {
                    std::lock_guard<std::recursive_mutex> l(_setValueRecursionLevelMutex);
                    --_setValueRecursionLevel;
                }

                return eValueChangedReturnCodeKeyframeAdded;
            }
            break;
        }
        } // switch (paramEditLevel) {
    }


    CurvePtr curve = getCurve(view, dimension, true);
    assert(curve);
    const bool queued = holder && ( !holder->isSetValueCurrentlyPossible() || holdForDiskRender() );
    // during a render, the key from the curve that the main thread shows and edits (as setValue()): a keyframe at that
    // time keeps the interpolation that the Curve Editor gave it there
    CurvePtr keyCurve = queued ? guiCurveForQueuedKeys(view, dimension) : CurvePtr();
    makeKeyFrame(keyCurve ? keyCurve.get() : curve.get(), time, view, v, newKey);
    keyframeSet_virtual(dimension, time);


    if (queued) {
        ///If we cannot set value, queue it
        if ( holder && getEvaluateOnChange() ) {
            //We explicitly abort rendering now and do not wait for it to be done in EffectInstance::evaluate()
            //because the actual value change (which will call evaluate()) may arise well later
            holder->abortAnyEvaluationForValueChange();
        }

        QueuedSetValueAtTimePtr qv = std::make_shared<QueuedSetValueAtTime>( time, view, dimension, v, *newKey, reason, isValueChangesBlocked() );
        bool keyAdded = false;
        const bool keyOnGuiCurve = addQueuedKeyFrameToGuiCurve(*newKey, view, dimension, reason, &keyAdded);
        if (keyOnGuiCurve) {
            qv->setKeyOnGuiCurve();
        }
#ifdef DEBUG
        debugHook();
#endif
        {
            std::lock_guard<std::recursive_mutex> kql(_setValuesQueueMutex);
            _setValuesQueue.push_back(qv);
        }

        assert(curve);

        setInternalCurveHasChanged(view, dimension, true);

        if (keyOnGuiCurve) {
            // as the GUI curve sees it (see setValue())
            return keyAdded ? eValueChangedReturnCodeKeyframeAdded : eValueChangedReturnCodeKeyframeModified;
        }
        KeyFrame k;
        bool hasAnimation = curve->isAnimated();
        bool hasKeyAtTime = curve->getKeyFrameWithTime(time, &k);
        if (hasAnimation && hasKeyAtTime) {
            return eValueChangedReturnCodeKeyframeModified;
        } else {
            return eValueChangedReturnCodeKeyframeAdded;
        }
    } else {
        ///There might be stuff in the queue that must be processed first
        dequeueValuesSet(true);
    }

    KeyFrame existingKey;
    bool hasExistingKey = curve->getKeyFrameWithTime(time, &existingKey);
    if (!hasExistingKey) {
        hasChanged = true;
        ret = eValueChangedReturnCodeKeyframeAdded;
    } else {
        bool modifiedKeyFrame = ( ( existingKey.getValue() != newKey->getValue() ) ||
                                  ( existingKey.getLeftDerivative() != newKey->getLeftDerivative() ) ||
                                  ( existingKey.getRightDerivative() != newKey->getRightDerivative() ) );
        if (modifiedKeyFrame) {
            ret = eValueChangedReturnCodeKeyframeModified;
        }
        hasChanged |= modifiedKeyFrame;
    }
    bool newKeyFrame = curve->addKeyFrame(*newKey);
    if (newKeyFrame) {
        ret = eValueChangedReturnCodeKeyframeAdded;
    }


    if (holder) {
        holder->setHasAnimation(true);
    }
    guiCurveCloneInternalCurve(eCurveChangeReasonInternal, view, dimension, reason);

    if (_signalSlotHandler && newKeyFrame) {
        _signalSlotHandler->s_keyFrameSet(time, view, dimension, (int)reason, ret);
    }
    if (hasChanged) {
        evaluateValueChange(dimension, time, view, reason);
    } else {
        return eValueChangedReturnCodeNothingChanged;
    }

    return ret;
} // setValueAtTime

template<typename T>
void
Knob<T>::setValuesAtTime(double time,
                         const T& value0,
                         const T& value1,
                         ViewSpec view,
                         ValueChangedReasonEnum reason,
                         int dimensionOffset)
{
    assert( dimensionOffset + 2 <= getDimension() );
    KnobHolder* holder = getHolder();
    EffectInstance* effect = 0;
    bool doEditEnd = false;

    if (holder) {
        effect = dynamic_cast<EffectInstance*>(holder);
        if (effect) {
            if ( effect->isDoingInteractAction() && !effect->getApp()->isCreatingPythonGroup() ) {
                effect->setMultipleParamsEditLevel(KnobHolder::eMultipleParamsEditOnCreateNewCommand);
                doEditEnd = true;
            }
        }
    }
    KeyFrame newKey;
    KnobHelper::ValueChangedReturnCodeEnum ret;
    bool hasChanged = false;
    assert(getDimension() == 2);
    KnobChanges_RAII changes( getHolder() );
    // one change of the knob, reported with all its new values: the handler sees no half-set value, and the
    // listeners of every dimension are refreshed
    KnobDimensionsChange_RAII change(this);
    ret = setValueAtTime(time, value0, view, 0 + dimensionOffset, reason, &newKey, hasChanged);
    hasChanged |= (ret != eValueChangedReturnCodeNothingChanged);
    ret = setValueAtTime(time, value1, view, 1 + dimensionOffset, reason, &newKey, hasChanged);
    hasChanged |= (ret != eValueChangedReturnCodeNothingChanged);
    Q_UNUSED(hasChanged);
    change.end();
    changes.end();
    if (doEditEnd) {
        effect->setMultipleParamsEditLevel(KnobHolder::eMultipleParamsEditOff);
    }
}

template<typename T>
void
Knob<T>::setValuesAtTime(double time,
                         const T& value0,
                         const T& value1,
                         ViewSpec view,
                         ValueChangedReasonEnum reason)
{
    setValuesAtTime(time, value0, value1, view, reason, 0);
}

template<typename T>
void
Knob<T>::setValuesAtTime(double time,
                         const T& value0,
                         const T& value1,
                         const T& value2,
                         ViewSpec view,
                         ValueChangedReasonEnum reason,
                         int dimensionOffset)
{
    assert( dimensionOffset + 3 <= getDimension() );
    KnobHolder* holder = getHolder();
    EffectInstance* effect = 0;
    bool doEditEnd = false;

    if (holder) {
        effect = dynamic_cast<EffectInstance*>(holder);
        if (effect) {
            if ( effect->isDoingInteractAction() && !effect->getApp()->isCreatingPythonGroup() ) {
                effect->setMultipleParamsEditLevel(KnobHolder::eMultipleParamsEditOnCreateNewCommand);
                doEditEnd = true;
            }
        }
    }
    KeyFrame newKey;
    KnobHelper::ValueChangedReturnCodeEnum ret;
    bool hasChanged = false;
    assert(getDimension() == 3);
    KnobChanges_RAII changes( getHolder() );
    // one change of the knob, reported with all its new values: the handler sees no half-set value, and the
    // listeners of every dimension are refreshed
    KnobDimensionsChange_RAII change(this);
    ret = setValueAtTime(time, value0, view, 0 + dimensionOffset, reason, &newKey, hasChanged);
    hasChanged |= (ret != eValueChangedReturnCodeNothingChanged);
    ret = setValueAtTime(time, value1, view, 1 + dimensionOffset, reason, &newKey, hasChanged);
    hasChanged |= (ret != eValueChangedReturnCodeNothingChanged);
    ret = setValueAtTime(time, value2, view, 2 + dimensionOffset, reason, &newKey, hasChanged);
    hasChanged |= (ret != eValueChangedReturnCodeNothingChanged);
    Q_UNUSED(hasChanged);
    change.end();
    changes.end();
    if (doEditEnd) {
        effect->setMultipleParamsEditLevel(KnobHolder::eMultipleParamsEditOff);
    }
}

template<typename T>
void
Knob<T>::setValuesAtTime(double time,
                         const T& value0,
                         const T& value1,
                         const T& value2,
                         ViewSpec view,
                         ValueChangedReasonEnum reason)
{
    setValuesAtTime(time, value0, value1, value2, view, reason, 0);
}

template<typename T>
void
Knob<T>::setValuesAtTime(double time,
                         const T& value0,
                         const T& value1,
                         const T& value2,
                         const T& value3,
                         ViewSpec view,
                         ValueChangedReasonEnum reason)
{
    KnobHolder* holder = getHolder();
    EffectInstance* effect = 0;
    bool doEditEnd = false;

    if (holder) {
        effect = dynamic_cast<EffectInstance*>(holder);
        if (effect) {
            if ( effect->isDoingInteractAction() && !effect->getApp()->isCreatingPythonGroup() ) {
                effect->setMultipleParamsEditLevel(KnobHolder::eMultipleParamsEditOnCreateNewCommand);
                doEditEnd = true;
            }
        }
    }
    KeyFrame newKey;
    KnobHelper::ValueChangedReturnCodeEnum ret;
    bool hasChanged = false;
    assert(getDimension() == 4);
    KnobChanges_RAII changes( getHolder() );
    // one change of the knob, reported with all its new values: the handler sees no half-set value, and the
    // listeners of every dimension are refreshed
    KnobDimensionsChange_RAII change(this);
    ret = setValueAtTime(time, value0, view, 0, reason, &newKey, hasChanged);
    hasChanged |= (ret != eValueChangedReturnCodeNothingChanged);
    ret = setValueAtTime(time, value1, view, 1, reason, &newKey, hasChanged);
    hasChanged |= (ret != eValueChangedReturnCodeNothingChanged);
    ret = setValueAtTime(time, value2, view, 2, reason, &newKey, hasChanged);
    hasChanged |= (ret != eValueChangedReturnCodeNothingChanged);
    ret = setValueAtTime(time, value3, view, 3, reason, &newKey, hasChanged);
    hasChanged |= (ret != eValueChangedReturnCodeNothingChanged);
    Q_UNUSED(hasChanged);
    change.end();
    changes.end();
    if (doEditEnd) {
        effect->setMultipleParamsEditLevel(KnobHolder::eMultipleParamsEditOff);
    }
}

template<typename T>
void
Knob<T>::unSlaveInternal(int dimension,
                         ValueChangedReasonEnum reason,
                         bool copyState)
{
    if ( !isSlave(dimension) ) {
        return;
    }
    std::pair<int, KnobIPtr> master = getMaster(dimension);
    KnobHelperPtr masterHelper = std::dynamic_pointer_cast<KnobHelper>(master.second);

    resetMaster(dimension);

    // The signals of the master knob are connected once for all the dimensions of this knob that are
    // slaved to it (see KnobHelper::slaveToInternal()): only disconnect them if no other dimension of this
    // knob is still slaved to the same master.
    bool stillSlavedToMaster = false;
    for (int i = 0; i < getDimension(); ++i) {
        if (getMaster(i).second == master.second) {
            stillSlavedToMaster = true;
            break;
        }
    }
    if (!stillSlavedToMaster && masterHelper && masterHelper->getSignalSlotHandler() && _signalSlotHandler) {
        QObject::disconnect( masterHelper->getSignalSlotHandler().get(), SIGNAL(keyFrameSet(double,ViewSpec,int,int,bool)),
                             _signalSlotHandler.get(), SLOT(onMasterKeyFrameSet(double,ViewSpec,int,int,bool)) );
        QObject::disconnect( masterHelper->getSignalSlotHandler().get(), SIGNAL(keyFrameRemoved(double,ViewSpec,int,int)),
                             _signalSlotHandler.get(), SLOT(onMasterKeyFrameRemoved(double,ViewSpec,int,int)) );
        QObject::disconnect( masterHelper->getSignalSlotHandler().get(), SIGNAL(keyFrameMoved(ViewSpec,int,double,double)),
                             _signalSlotHandler.get(), SLOT(onMasterKeyFrameMoved(ViewSpec,int,double,double)) );
        QObject::disconnect( masterHelper->getSignalSlotHandler().get(), SIGNAL(animationRemoved(ViewSpec,int)),
                             _signalSlotHandler.get(), SLOT(onMasterAnimationRemoved(ViewSpec,int)) );
    }

    bool hasChanged = false;
    // the link disabled the knob: give it back the state that the plug-in set, if any (setEnabledByPlugin())
    setEnabled( dimension, getEnabledByPlugin(true) );
    if (copyState) {
        ///clone the master
        hasChanged |= cloneAndCheckIfChanged( master.second.get(), dimension, master.first );
        // without the master's keyframes if this knob doesn't animate, e.g. after Unlink, Declone, or the deletion of
        // the master's node (#2341)
        dropKeyFramesIfNotAnimating();
    }

    if (_signalSlotHandler) {
        if (reason == eValueChangedReasonPluginEdited && _signalSlotHandler) {
            _signalSlotHandler->s_knobSlaved(dimension, false);
        }
    }
    if (getHolder() && _signalSlotHandler) {
        getHolder()->onKnobSlaved( shared_from_this(), master.second, dimension, false );
    }
    if (masterHelper) {
        masterHelper->removeListener(this, dimension);
    }
    if (hasChanged) {
        evaluateValueChange(dimension, getCurrentTime(), ViewIdx(0), reason);
    } else {
        checkAnimationLevel(ViewSpec::all(), dimension);
    }
}

template<typename T>
KnobHelper::ValueChangedReturnCodeEnum
Knob<T>::setValue(const T & value,
                  ViewSpec view,
                  int dimension,
                  bool turnOffAutoKeying)
{
    if (turnOffAutoKeying) {
        return setValue(value, view, dimension, eValueChangedReasonNatronInternalEdited, NULL);
    } else {
        KeyFrame k;

        return setValue(value, view, dimension, eValueChangedReasonNatronInternalEdited, &k);
    }
}

template<typename T>
KnobHelper::ValueChangedReturnCodeEnum
Knob<T>::onValueChanged(const T & value,
                        ViewSpec view,
                        int dimension,
                        ValueChangedReasonEnum reason,
                        KeyFrame* newKey)
{
    assert(reason == eValueChangedReasonNatronGuiEdited || reason == eValueChangedReasonUserEdited);

    return setValue(value, view, dimension, reason, newKey);
}

template<typename T>
KnobHelper::ValueChangedReturnCodeEnum
Knob<T>::setValueFromPlugin(const T & value,
                            ViewSpec view,
                            int dimension)
{
    KeyFrame newKey;

    return setValue(value, view, dimension, eValueChangedReasonPluginEdited, &newKey);
}

template<typename T>
void
Knob<T>::setValueAtTime(double time,
                        const T & v,
                        ViewSpec view,
                        int dimension)
{
    KeyFrame k;

    ignore_result( setValueAtTime(time, v, view, dimension, eValueChangedReasonNatronInternalEdited, &k) );
}

template<typename T>
void
Knob<T>::setValueAtTimeFromPlugin(double time,
                                  const T & v,
                                  ViewSpec view,
                                  int dimension)
{
    KeyFrame k;

    ignore_result( setValueAtTime(time, v, view, dimension, eValueChangedReasonPluginEdited, &k) );
}

template<typename T>
T
Knob<T>::getKeyFrameValueByIndex(ViewSpec view,
                                 int dimension,
                                 int index,
                                 bool* ok) const
{
    ///if the knob is slaved to another knob, returns the other knob value
    std::pair<int, KnobIPtr> master = getMaster(dimension);

    if (master.second) {
        KnobIntBase* isInt = dynamic_cast<KnobIntBase* >( master.second.get() );
        KnobBoolBase* isBool = dynamic_cast<KnobBoolBase* >( master.second.get() );
        KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase* >( master.second.get() );
        assert( master.second->isTypePOD() && (isInt || isBool || isDouble) ); //< other data types aren't supported
        if (isInt) {
            return isInt->getKeyFrameValueByIndex(view, master.first, index, ok);
        } else if (isBool) {
            return isBool->getKeyFrameValueByIndex(view, master.first, index, ok);
        } else if (isDouble) {
            return isDouble->getKeyFrameValueByIndex(view, master.first, index, ok);
        }
    }

    assert( dimension < getDimension() );
    if ( !getKeyFramesCount(view, dimension) ) {
        *ok = false;

        return T();
    }

    CurvePtr curve = getCurve(view, dimension);
    assert(curve);
    KeyFrame kf;
    *ok =  curve->getKeyFrameWithIndex(index, &kf);

    return kf.getValue();
}

template<>
std::string
KnobStringBase::getKeyFrameValueByIndex(ViewSpec view,
                                        int dimension,
                                        int index,
                                        bool* ok) const
{
    ///if the knob is slaved to another knob, returns the other knob value
    std::pair<int, KnobIPtr> master = getMaster(dimension);

    if (master.second) {
        KnobStringBase* isString = dynamic_cast<KnobStringBase* >( master.second.get() );
        assert(isString); //< other data types aren't supported
        if (isString) {
            return isString->getKeyFrameValueByIndex(view, master.first, index, ok);
        }
    }

    assert( dimension < getDimension() );
    if ( !getKeyFramesCount(view, dimension) ) {
        *ok = false;

        return "";
    }

    std::string value;
    const AnimatingKnobStringHelper* animatedString = dynamic_cast<const AnimatingKnobStringHelper*>(this);
    assert(animatedString);
    if (animatedString) {
        CurvePtr curve = getCurve(view, dimension);
        assert(curve);
        KeyFrame kf;
        *ok =  curve->getKeyFrameWithIndex(index, &kf);

        if (*ok) {
            *ok = animatedString->stringFromKeyFrameValue(kf.getValue(), &value);
        }
    }

    return value;
}

template<typename T>
std::list<T>
Knob<T>::getValueForEachDimension_mt_safe() const
{
    std::lock_guard<std::recursive_mutex> l(_valueMutex);
    std::list<T> ret;

    for (U32 i = 0; i < _values.size(); ++i) {
        ret.push_back(_values[i]);
    }

    return ret;
}

template<typename T>
std::vector<T>
Knob<T>::getValueForEachDimension_mt_safe_vector() const
{
    std::lock_guard<std::recursive_mutex> l(_valueMutex);

    return _values;
}

template<typename T>
T
Knob<T>::getRawValue(int dimension) const
{
    assert( dimension >= 0 && dimension < getDimension() );
    std::lock_guard<std::recursive_mutex> l(_valueMutex);

    return _values[dimension];
}

template<typename T>
T
Knob<T>::getValueWithQueuedSets(int dimension)
{
    if ( ( dimension < 0 ) || ( dimension >= getDimension() ) || !getExpression(dimension).empty() ||
         getMaster(dimension).second ) {
        return getValue(dimension);
    }
    // an animated dimension: its value at the time, unless the edits of the render removed all its keys
    // (getCurveWithQueuedKeys()): then the static value, which it has once the render ends
    const bool animatedNow = isAnimated(dimension, ViewIdx(0));
    if (animatedNow) {
        const CurvePtr curve = getCurveWithQueuedKeys(dimension);
        if ( !curve || curve->isAnimated() ) {
            return getValue(dimension);
        }
    }
    {
        std::lock_guard<std::recursive_mutex> kql(_setValuesQueueMutex);
        // the last one is set last (dequeueValuesSet()); a key, set at a time, is in the curve
        for (typename std::list<QueuedSetValuePtr>::const_reverse_iterator it = _setValuesQueue.rbegin(); it != _setValuesQueue.rend(); ++it) {
            if ( ( (*it)->dimension() == dimension ) && !(*it)->useKey() && !dynamic_cast<const QueuedSetValueAtTime * >( it->get() ) ) {
                // clamped, as getValue() returns it
                return clampToMinMax( (*it)->value(), dimension );
            }
        }
    }

    return animatedNow ? clampToMinMax(getRawValue(dimension), dimension) : getValue(dimension);
}

template<typename T>
std::vector<T>
Knob<T>::getDefaultValues_mt_safe() const
{
    std::lock_guard<std::recursive_mutex> l(_valueMutex);
    int dims = getDimension();
    std::vector<T> ret(dims);
    for (int i = 0; i < dims; ++i) {
        ret[i] = _defaultValues[i].value;
    }
    return ret;
}

template<typename T>
T
Knob<T>::getDefaultValue(int dimension) const
{
    std::lock_guard<std::recursive_mutex> l(_valueMutex);

    return _defaultValues[dimension].value;
}

template<typename T>
bool
Knob<T>::hasDefaultValueChanged(int dimension) const
{
    std::lock_guard<std::recursive_mutex> l(_valueMutex);
    return _defaultValues[dimension].initialValue != _defaultValues[dimension].value;
}

template<typename T>
bool
Knob<T>::isDefaultValueSet(int dimension) const
{
    std::lock_guard<std::recursive_mutex> l(_valueMutex);
    return _defaultValues[dimension].defaultValueSet;
}

template<typename T>
void
Knob<T>::setDefaultValue(const T & v,
                         int dimension)
{
    assert( dimension < getDimension() );
    {
        std::lock_guard<std::recursive_mutex> l(_valueMutex);
        _defaultValues[dimension].value = v;
        if (!_defaultValues[dimension].defaultValueSet) {
            _defaultValues[dimension].defaultValueSet = true;
            _defaultValues[dimension].initialValue = v;
        }
    }
    resetToDefaultValueWithoutSecretNessAndEnabledNess(dimension);
}

template <typename T>
void
Knob<T>::setDefaultValueWithoutApplying(const T& v,
                                        int dimension)
{
    assert( dimension < getDimension() );
    {
        std::lock_guard<std::recursive_mutex> l(_valueMutex);
        _defaultValues[dimension].value = v;
        if (!_defaultValues[dimension].defaultValueSet) {
            _defaultValues[dimension].defaultValueSet = true;
            _defaultValues[dimension].initialValue = v;
        }

    }
    computeHasModifications();
}

template <typename T>
void
Knob<T>::setDefaultValuesWithoutApplying(const T& v1, const T& v2)
{
    assert(getDimension() == 2);
    {
        std::lock_guard<std::recursive_mutex> l(_valueMutex);
        _defaultValues[0].value = v1;
        if (!_defaultValues[0].defaultValueSet) {
            _defaultValues[0].defaultValueSet = true;
            _defaultValues[0].initialValue = v1;
        }

        _defaultValues[1].value = v2;
        if (!_defaultValues[1].defaultValueSet) {
            _defaultValues[1].defaultValueSet = true;
            _defaultValues[1].initialValue = v2;
        }

    }
    computeHasModifications();
}

template <typename T>
void
Knob<T>::setDefaultValuesWithoutApplying(const T& v1, const T& v2, const T& v3)
{
    assert(getDimension() == 3);
    {
        std::lock_guard<std::recursive_mutex> l(_valueMutex);
        _defaultValues[0].value = v1;
        if (!_defaultValues[0].defaultValueSet) {
            _defaultValues[0].defaultValueSet = true;
            _defaultValues[0].initialValue = v1;
        }

        _defaultValues[1].value = v2;
        if (!_defaultValues[1].defaultValueSet) {
            _defaultValues[1].defaultValueSet = true;
            _defaultValues[1].initialValue = v2;
        }

        _defaultValues[2].value = v3;
        if (!_defaultValues[2].defaultValueSet) {
            _defaultValues[2].defaultValueSet = true;
            _defaultValues[2].initialValue = v3;
        }

    }
    computeHasModifications();
}

template <typename T>
void
Knob<T>::setDefaultValuesWithoutApplying(const T& v1, const T& v2, const T& v3, const T& v4)
{
    assert(getDimension() == 4);
    {
        std::lock_guard<std::recursive_mutex> l(_valueMutex);
        _defaultValues[0].value = v1;
        if (!_defaultValues[0].defaultValueSet) {
            _defaultValues[0].defaultValueSet = true;
            _defaultValues[0].initialValue = v1;
        }

        _defaultValues[1].value = v2;
        if (!_defaultValues[1].defaultValueSet) {
            _defaultValues[1].defaultValueSet = true;
            _defaultValues[1].initialValue = v2;
        }

        _defaultValues[2].value = v3;
        if (!_defaultValues[2].defaultValueSet) {
            _defaultValues[2].defaultValueSet = true;
            _defaultValues[2].initialValue = v3;
        }

        _defaultValues[3].value = v4;
        if (!_defaultValues[3].defaultValueSet) {
            _defaultValues[3].defaultValueSet = true;
            _defaultValues[3].initialValue = v4;
        }

    }
    computeHasModifications();
}


template<typename T>
void
Knob<T>::populate()
{
    for (int i = 0; i < getDimension(); ++i) {
        _values[i] = T();
        _guiValues[i] = T();
        _defaultValues[i].value = T();
        _defaultValues[i].defaultValueSet = false;
    }
    KnobHelper::populate();
}

template<typename T>
bool
Knob<T>::isTypePOD() const
{
    return false;
}

template<>
bool
KnobIntBase::isTypePOD() const
{
    return true;
}

template<>
bool
KnobBoolBase::isTypePOD() const
{
    return true;
}

template<>
bool
KnobDoubleBase::isTypePOD() const
{
    return true;
}

template<typename T>
bool
Knob<T>::isTypeCompatible(const KnobIPtr & other) const
{
    // Raw bytes are not text: a KnobBytes and another string knob refuse each other (copy/paste, links)
    const bool isBytes = dynamic_cast<const KnobBytes*>(this) != NULL;
    const bool otherIsBytes = dynamic_cast<const KnobBytes*>( other.get() ) != NULL;

    return ( isTypePOD() == other->isTypePOD() ) && (isBytes == otherIsBytes);
}

template<typename T>
bool
Knob<T>::onKeyFrameSet(double time,
                       ViewSpec view,
                       int dimension)
{
    return setKeyFrame(keyFrameForSetKey(time, view, dimension), view, dimension, eValueChangedReasonUserEdited);
}

template<typename T>
KeyFrame
Knob<T>::keyFrameForSetKey(double time,
                           ViewSpec view,
                           int dimension)
{
    // the values queued during the last render first, or the GUI curve during a render (as other keyframe edits)
    const CurvePtr curve = getCurveForKeyFrameSet(view, dimension);
    assert(curve);
    KeyFrame key;
    makeKeyFrame(curve.get(), time, view, getValueAtTime(time, dimension, view), &key);

    return key;
}

template<typename T>
bool
Knob<T>::setKeyFrame(const KeyFrame& key,
                     ViewSpec view,
                     int dimension,
                     ValueChangedReasonEnum reason)
{
    const AnimatingKnobStringHelper* isString = dynamic_cast<const AnimatingKnobStringHelper*>(this);
    std::string str;
    if ( isString && !isString->stringFromKeyFrameValue(key.getValue(), &str) ) {
        // the value of a string keyframe must reference a string (see StringAnimationManager)
        return false;
    }

    CurvePtr curve;
    // the values queued during the last render first, or the GUI curve during a render (as other keyframe edits)
    const bool useGuiCurve = useGuiCurveForKeyFrameSet();

    if (!useGuiCurve) {
        assert( getHolder() );
        curve = getCurve(view, dimension);
    } else {
        curve = getGuiCurve(view, dimension);
        setGuiCurveHasChanged(view, dimension, true);
    }

    bool ret = curve->addKeyFrame(key);
    keyframeSet_virtual( dimension, key.getTime() );

    if (!useGuiCurve) {
        guiCurveCloneInternalCurve(eCurveChangeReasonInternal, view, dimension, reason);
        evaluateValueChange(dimension, key.getTime(), view, reason);
    }

    return ret;
}

template<typename T>
bool
Knob<T>::onKeyFrameSet(double /*time*/,
                       ViewSpec view,
                       const KeyFrame& key,
                       int dimension)
{
    return setKeyFrame(key, view, dimension, eValueChangedReasonUserEdited);
}

template<typename T>
void
Knob<T>::onTimeChanged(bool isPlayback,
                       double time)
{
    int dims = getDimension();

    if ( getIsSecret() ) {
        return;
    }
    bool shouldRefresh = false;
    for (int i = 0; i < dims; ++i) {
        if ( _signalSlotHandler && ( isAnimated( i, ViewIdx(0) ) || !getExpression(i).empty() ) ) {
            shouldRefresh = true;
        }
    }

    if (shouldRefresh) {
        checkAnimationLevel(ViewIdx(0), -1);
        if (_signalSlotHandler) {
            _signalSlotHandler->s_valueChanged(ViewSpec::all(), -1, eValueChangedReasonTimeChanged);
        }
    }
    if (evaluateValueChangeOnTimeChange() && !isPlayback) {
        KnobHolder* holder = getHolder();
        if (holder) {
            //Some knobs like KnobFile do not animate but the plug-in may need to know the time has changed
            if ( holder->isEvaluationBlocked() ) {
                holder->appendValueChange(shared_from_this(), -1, false, time, ViewIdx(0), eValueChangedReasonTimeChanged, eValueChangedReasonTimeChanged);
            } else {
                const KnobChanges_RAII changes(holder);
                holder->appendValueChange(shared_from_this(), -1, false, time, ViewIdx(0), eValueChangedReasonTimeChanged, eValueChangedReasonTimeChanged);
            }
        }
    }
}

template<typename T>
double
Knob<T>::getDerivativeAtTime(double time,
                             ViewSpec view,
                             int dimension)
{
    checkDimension(dimension, "Knob::getDerivativeAtTime");
    {
        std::string expr = getExpression(dimension);
        if ( !expr.empty() ) {
            // Compute derivative by finite differences, using values at t-0.5 and t+0.5
            return ( getValueAtTime(time + 0.5, dimension, view) - getValueAtTime(time - 0.5, dimension, view) ) / 2.;
        }
    }

    ///if the knob is slaved to another knob, returns the other knob value
    std::pair<int, KnobIPtr> master = getMaster(dimension);
    if (master.second) {
        return master.second->getDerivativeAtTime(time, view, master.first);
    }

    CurvePtr curve  = getCurve(view, dimension);
    if (curve->getKeyFramesCount() > 0) {
        return curve->getDerivativeAt(time);
    } else {
        /*if the knob as no keys at this dimension, the derivative is 0.*/
        return 0.;
    }
}

template<>
double
KnobStringBase::getDerivativeAtTime(double /*time*/,
                                    ViewSpec /*view*/,
                                    int /*dimension*/)
{
    throw std::invalid_argument("Knob<string>::getDerivativeAtTime() not available");
}

// Compute integral using Simpsons rule:
// \int_a^b f(x) dx = (b-a)/6 * (f(a) + 4f((a+b)/2) + f(b))
template<typename T>
double
Knob<T>::getIntegrateFromTimeToTimeSimpson(double time1,
                                           double time2,
                                           ViewSpec view,
                                           int dimension)
{
    double fa = getValueAtTime(time1, dimension, view);
    double fm = getValueAtTime( (time1 + time2) / 2, dimension, view );
    double fb = getValueAtTime(time2, dimension, view);

    return (time2 - time1) / 6 * (fa + 4 * fm + fb);
}

template<typename T>
double
Knob<T>::getIntegrateFromTimeToTime(double time1,
                                    double time2,
                                    ViewSpec view,
                                    int dimension)
{
    checkDimension(dimension, "Knob::getIntegrateFromTimeToTime");
    {
        std::string expr = getExpression(dimension);
        if ( !expr.empty() ) {
            // Compute integral using Simpsons rule:
            // \int_a^b f(x) dx = (b-a)/6 * (f(a) + 4f((a+b)/2) + f(b))
            // The interval from time1 to time2 is split into intervals where bounds are at integer values
            int i = std::ceil(time1);
            int j = std::floor(time2);
            if (i > j) { // no integer values in the interval
                return getIntegrateFromTimeToTimeSimpson(time1, time2, view, dimension);
            }
            double val = 0.;
            // start integrating over the interval
            // first chunk
            if (time1 < i) {
                val += getIntegrateFromTimeToTimeSimpson(time1, i, view, dimension);
            }
            // integer chunks
            for (int t = i; t < j; ++t) {
                val += getIntegrateFromTimeToTimeSimpson(t, t + 1, view, dimension);
            }
            // last chunk
            if (j < time2) {
                val += getIntegrateFromTimeToTimeSimpson(j, time2, view, dimension);
            }

            return val;
        }
    }


    ///if the knob is slaved to another knob, returns the other knob value
    std::pair<int, KnobIPtr> master = getMaster(dimension);
    if (master.second) {
        assert( master.second->isTypePOD() ); //< other data types aren't supported
        if ( master.second->isTypePOD() ) {
            return master.second->getIntegrateFromTimeToTime(time1, time2, view, master.first);
        }
    }

    CurvePtr curve  = getCurve(view, dimension);
    if (curve->getKeyFramesCount() > 0) {
        return curve->getIntegrateFromTo(time1, time2);
    } else {
        // if the knob as no keys at this dimension, the integral is trivial
        std::lock_guard<std::recursive_mutex> l(_valueMutex);

        return (double)_values[dimension] * (time2 - time1);
    }
} // >::getIntegrateFromTimeToTime

template<>
double
KnobStringBase::getIntegrateFromTimeToTimeSimpson(double /*time1*/,
                                                  double /*time2*/,
                                                  ViewSpec /*view*/,
                                                  int /*dimension*/)
{
    return 0; // dummy value
}

template<>
double
KnobStringBase::getIntegrateFromTimeToTime(double /*time1*/,
                                           double /*time2*/,
                                           ViewSpec /*view*/,
                                           int /*dimension*/)
{
    throw std::invalid_argument("Knob<string>::getIntegrateFromTimeToTime() not available");
}


template<>
void
KnobDoubleBase::resetToDefaultValueWithoutSecretNessAndEnabledNess(int dimension)
{
    KnobI::removeAnimation(ViewSpec::all(), dimension);
    double defaultV;
    {
        std::lock_guard<std::recursive_mutex> l(_valueMutex);
        defaultV = _defaultValues[dimension].value;
    }

    ///A KnobDoubleBase is not always a KnobDouble (it can also be a KnobColor)
    KnobDouble* isDouble = dynamic_cast<KnobDouble*>(this);


    clearExpression(dimension, true);
    resetExtraToDefaultValue(dimension);
    // see http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxParamPropDefaultCoordinateSystem
    if (isDouble) {
        if ( isDouble->getDefaultValuesAreNormalized() ) {
            if (isDouble->getValueIsNormalized(dimension) == eValueIsNormalizedNone) {
                // default is normalized, value is non-normalized: denormalize it!
                double time = getCurrentTime();
                defaultV = isDouble->denormalize(dimension, time, defaultV);
            }
        } else {
            if (isDouble->getValueIsNormalized(dimension) != eValueIsNormalizedNone) {
                // default is non-normalized, value is normalized: normalize it!
                double time = getCurrentTime();
                defaultV = isDouble->normalize(dimension, time, defaultV);
            }
        }
    }
    ignore_result( setValue(defaultV, ViewSpec::all(), dimension, eValueChangedReasonRestoreDefault, NULL) );
    onDefaultValueRestored(dimension);
    if (_signalSlotHandler) {
        _signalSlotHandler->s_valueChanged(ViewSpec::all(), dimension, eValueChangedReasonRestoreDefault);
    }
}

template<typename T>
void
Knob<T>::resetToDefaultValueWithoutSecretNessAndEnabledNess(int dimension)
{
    KnobI::removeAnimation(ViewSpec::all(), dimension);
    T defaultV;
    {
        std::lock_guard<std::recursive_mutex> l(_valueMutex);
        defaultV = _defaultValues[dimension].value;
    }

    clearExpression(dimension, true);
    resetExtraToDefaultValue(dimension);
    ignore_result( setValue(defaultV, ViewSpec::all(), dimension, eValueChangedReasonRestoreDefault, NULL) );
    onDefaultValueRestored(dimension);
    if (_signalSlotHandler) {
        _signalSlotHandler->s_valueChanged(ViewSpec::all(), dimension, eValueChangedReasonRestoreDefault);
    }
}

template<typename T>
void
Knob<T>::resetToDefaultValue(int dimension)
{
    resetToDefaultValueWithoutSecretNessAndEnabledNess(dimension);
    // the visible state of a project parameter is Natron's (KnobHelper::hasModificationsForSerialization()): the reset
    // of its value (Reset to default in its right-click menu, Restore Defaults) keeps it, e.g. "Natron 2.5 Alpha to
    // Color" shown in a project that comes from Natron 2.5; a new project gives the default one back
    // (Project::doResetEnd()) (#2792)
    if ( !getHolder() || !getHolder()->isProject() ) {
        setSecret( getDefaultIsSecret() );
    }
    // the state that the plug-in set, if any (setEnabledByPlugin()): the default state is the descriptor's
    setEnabled( dimension, getEnabledByPlugin( isDefaultEnabled(dimension) ) );
}

// If *all* the following conditions hold:
// - this is a double value
// - this is a non normalised spatial double parameter, i.e. kOfxParamPropDoubleType is set to one of
//   - kOfxParamDoubleTypeX
//   - kOfxParamDoubleTypeXAbsolute
//   - kOfxParamDoubleTypeY
//   - kOfxParamDoubleTypeYAbsolute
//   - kOfxParamDoubleTypeXY
//   - kOfxParamDoubleTypeXYAbsolute
// - kOfxParamPropDefaultCoordinateSystem is set to kOfxParamCoordinatesNormalised
// Knob<T>::resetToDefaultValue should denormalize
// the default value, using the input size.
// Input size be defined as the first available of:
// - the RoD of the "Source" clip
// - the RoD of the first non-mask non-optional input clip (in case there is no "Source" clip) (note that if these clips are not connected, you get the current project window, which is the default value for GetRegionOfDefinition)

// see http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxParamPropDefaultCoordinateSystem
// and http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#APIChanges_1_2_SpatialParameters
template<>
void
KnobDoubleBase::resetToDefaultValue(int dimension)
{
    KnobI::removeAnimation(ViewSpec::all(), dimension);

    ///A KnobDoubleBase is not always a KnobDouble (it can also be a KnobColor)
    KnobDouble* isDouble = dynamic_cast<KnobDouble*>(this);
    double def;

    clearExpression(dimension, true);

    {
        std::lock_guard<std::recursive_mutex> l(_valueMutex);
        def = _defaultValues[dimension].value;
    }

    resetExtraToDefaultValue(dimension);

    // see http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxParamPropDefaultCoordinateSystem
    if (isDouble) {
        if ( isDouble->getDefaultValuesAreNormalized() ) {
            if (isDouble->getValueIsNormalized(dimension) == eValueIsNormalizedNone) {
                // default is normalized, value is non-normalized: denormalize it!
                double time = getCurrentTime();
                def = isDouble->denormalize(dimension, time, def);
            }
        } else {
            if (isDouble->getValueIsNormalized(dimension) != eValueIsNormalizedNone) {
                // default is non-normalized, value is normalized: normalize it!
                double time = getCurrentTime();
                def = isDouble->normalize(dimension, time, def);
            }
        }
    }
    ignore_result( setValue(def, ViewSpec::all(), dimension, eValueChangedReasonRestoreDefault, NULL) );
    if (_signalSlotHandler) {
        _signalSlotHandler->s_valueChanged(ViewSpec::all(), dimension, eValueChangedReasonRestoreDefault);
    }
    if ( !getHolder() || !getHolder()->isProject() ) { // as Knob<T>::resetToDefaultValue()
        setSecret( getDefaultIsSecret() );
    }
    // the state that the plug-in set, if any (setEnabledByPlugin()): the default state is the descriptor's
    setEnabled( dimension, getEnabledByPlugin( isDefaultEnabled(dimension) ) );
}

template<typename T>
template<typename OTHERTYPE>
void
Knob<T>::copyValueForType(Knob<OTHERTYPE>* other,
                          int dimension,
                          int otherDimension)
{
    assert( (dimension == otherDimension) || (dimension != -1) );
    // Read other's values under other's _valueMutex only, before locking this one: holding both
    // (A.clone(B) and B.clone(A) at the same time) could deadlock (#1543). See Curve::clone().
    if (dimension == -1) {
        int dimMin = std::min( getDimension(), other->getDimension() );
        std::vector<OTHERTYPE> v = other->getValueForEachDimension_mt_safe_vector();
        // all the dimensions as one, for readDimensionsAsOne()
        MultiDimensionWriteScope mark(this);
        std::lock_guard<std::recursive_mutex> k(_valueMutex);
        for (int i = 0; i < dimMin; ++i) {
            _values[i] = v[i];
            _guiValues[i] = v[i];
        }
    } else {
        if (otherDimension == -1) {
            otherDimension = dimension;
        }
        assert( dimension >= 0 && dimension < getDimension() &&
                otherDimension >= 0 && otherDimension < other->getDimension() );
        const T otherValue = T( other->getRawValue(otherDimension) );
        std::lock_guard<std::recursive_mutex> k(_valueMutex);
        _values[dimension] = _guiValues[dimension] = otherValue;
    }
}

template<typename T>
template<typename OTHERTYPE>
bool
Knob<T>::copyValueForTypeAndCheckIfChanged(Knob<OTHERTYPE>* other,
                                           int dimension,
                                           int otherDimension)
{
    assert( (dimension == otherDimension) || (dimension != -1) );
    bool ret = false;
    // Read other's values before locking this knob (see copyValueForType()).
    if (dimension == -1) {
        int dimMin = std::min( getDimension(), other->getDimension() );
        std::vector<OTHERTYPE> v = other->getValueForEachDimension_mt_safe_vector();
        // all the dimensions as one, for readDimensionsAsOne()
        MultiDimensionWriteScope mark(this);
        std::lock_guard<std::recursive_mutex> k(_valueMutex);
        for (int i = 0; i < dimMin; ++i) {
            const T convertedV = static_cast<T>(v[i]);
            if (_values[i] != convertedV) {
                _values[i] = convertedV;
                _guiValues[i] = convertedV;
                ret = true;
            }
        }
    } else {
        if (otherDimension == -1) {
            otherDimension = dimension;
        }
        assert( dimension >= 0 && dimension < getDimension() &&
                otherDimension >= 0 && otherDimension < other->getDimension() );

        T otherValue = (T)other->getRawValue(otherDimension);
        std::lock_guard<std::recursive_mutex> k(_valueMutex);
        if (otherValue != _values[dimension]) {
            _values[dimension] = _guiValues[dimension] = otherValue;
            ret = true;
        }
    }

    return ret;
}

template<>
void
KnobStringBase::cloneValues(KnobI* other,
                            int dimension,
                            int otherDimension)
{
    KnobStringBase* isString = dynamic_cast<KnobStringBase* >(other);
    ///Can only clone strings
    assert(isString);
    if (isString) {
        copyValueForType<std::string>(isString, dimension, otherDimension);
    }
}

template<typename T>
void
Knob<T>::cloneValues(KnobI* other,
                     int dimension,
                     int otherDimension)
{
    KnobIntBase* isInt = dynamic_cast<KnobIntBase* >(other);
    KnobBoolBase* isBool = dynamic_cast<KnobBoolBase* >(other);
    KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase* >(other);
    assert(isInt || isBool || isDouble);

    // Don't lock _valueMutex here: copyValueForType*() must read other's values without holding it.
    if (isInt) {
        copyValueForType<int>(isInt, dimension, otherDimension);
    } else if (isBool) {
        copyValueForType<bool>(isBool, dimension, otherDimension);
    } else if (isDouble) {
        copyValueForType<double>(isDouble, dimension, otherDimension);
    }
}

template<>
bool
KnobStringBase::cloneValuesAndCheckIfChanged(KnobI* other,
                                             int dimension,
                                             int otherDimension)
{
    KnobStringBase* isString = dynamic_cast<KnobStringBase* >(other);
    assert( (dimension == otherDimension) || (dimension != -1) );
    ///Can only clone strings
    assert(isString);
    if (isString) {
        return copyValueForTypeAndCheckIfChanged<std::string>(isString, dimension, otherDimension);
    }

    return false;
}

template<typename T>
bool
Knob<T>::cloneValuesAndCheckIfChanged(KnobI* other,
                                      int dimension,
                                      int otherDimension)
{
    KnobIntBase* isInt = dynamic_cast<KnobIntBase* >(other);
    KnobBoolBase* isBool = dynamic_cast<KnobBoolBase* >(other);
    KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase* >(other);
    assert(isInt || isBool || isDouble);

    // Don't lock _valueMutex here: copyValueForType*() must read other's values without holding it.
    if (isInt) {
        return copyValueForTypeAndCheckIfChanged<int>(isInt, dimension, otherDimension);
    } else if (isBool) {
        return copyValueForTypeAndCheckIfChanged<bool>(isBool, dimension, otherDimension);
    } else if (isDouble) {
        return copyValueForTypeAndCheckIfChanged<double>(isDouble, dimension, otherDimension);
    }

    return false;
}

template <typename T>
void
Knob<T>::cloneExpressionsResults(KnobI* other,
                                 int dimension,
                                 int otherDimension)
{
    assert( (dimension == otherDimension) || (dimension != -1) );
    Knob<T>* otherKnob = dynamic_cast<Knob<T>* >(other);

    //Only clone expr results of the same type
    if (!otherKnob) {
        return;
    }
    if (dimension == -1) {
        int dimMin = std::min( getDimension(), other->getDimension() );
        for (int i = 0; i < dimMin; ++i) {
            FrameValueMap results;
            otherKnob->getExpressionResults(i, results);
            std::lock_guard<std::mutex> k(_exprResMutex);
            _exprRes[i] = results;
            ++_exprResGeneration;
        }
    } else {
        if (otherDimension == -1) {
            otherDimension = dimension;
        }
        FrameValueMap results;
        otherKnob->getExpressionResults(otherDimension, results);
        std::lock_guard<std::mutex> k(_exprResMutex);
        _exprRes[dimension] = results;
        ++_exprResGeneration;
    }
}

template<typename T>
void
Knob<T>::clone(KnobI* other,
               int dimension,
               int otherDimension)
{
    if (other == this) {
        return;
    }
    cloneValues(other, dimension, otherDimension);
    cloneExpressions(other, dimension, otherDimension);
    cloneCurves(other, 0, 0, dimension, otherDimension);

    if ( !isValueChangesBlocked() && _signalSlotHandler ) {
        _signalSlotHandler->s_valueChanged(ViewSpec::all(), dimension, eValueChangedReasonNatronInternalEdited);
    }
    if ( !isListenersNotificationBlocked() ) {
        refreshListenersAfterValueChange(ViewSpec::all(), eValueChangedReasonNatronInternalEdited, dimension);
    }


    cloneExtraData(other, dimension, otherDimension);
    if ( getHolder() ) {
        getHolder()->updateHasAnimation();
    }
    computeHasModifications();
}

template <typename T>
bool
Knob<T>::cloneAndCheckIfChanged(KnobI* other,
                                int dimension,
                                int otherDimension)
{
    if (other == this) {
        return false;
    }

    bool hasChanged = cloneValuesAndCheckIfChanged(other, dimension, otherDimension);
    hasChanged |= cloneExpressionsAndCheckIfChanged(other, dimension, otherDimension);
    hasChanged |= cloneCurvesAndCheckIfChanged(other, false, dimension, otherDimension);

    hasChanged |= cloneExtraDataAndCheckIfChanged(other, dimension, otherDimension);
    if (hasChanged) {
        if ( getHolder() ) {
            getHolder()->updateHasAnimation();
        }
        computeHasModifications();
    }
    if (hasChanged) {
        if (_signalSlotHandler) {
            _signalSlotHandler->s_valueChanged(ViewSpec::all(), dimension, eValueChangedReasonNatronInternalEdited);
        }
        if ( !isListenersNotificationBlocked() ) {
            refreshListenersAfterValueChange(ViewSpec::all(), eValueChangedReasonNatronInternalEdited, dimension);
        }
    }

    return hasChanged;
}

template<typename T>
void
Knob<T>::clone(KnobI* other,
               double offset,
               const RangeD* range,
               int dimension,
               int otherDimension)
{
    if (other == this) {
        return;
    }
    cloneValues(other, dimension, otherDimension);
    cloneExpressions(other, dimension, otherDimension);
    cloneCurves(other, offset, range, dimension, otherDimension);

    cloneExtraData(other, offset, range, dimension, otherDimension);
    if ( getHolder() ) {
        getHolder()->updateHasAnimation();
    }
    if (_signalSlotHandler) {
        _signalSlotHandler->s_valueChanged(ViewSpec::all(), dimension, eValueChangedReasonNatronInternalEdited);
    }
    if ( !isListenersNotificationBlocked() ) {
        refreshListenersAfterValueChange(ViewSpec::all(), eValueChangedReasonNatronInternalEdited, dimension);
    }
}

template<typename T>
void
Knob<T>::cloneAndUpdateGui(KnobI* other,
                           int dimension,
                           int otherDimension)
{
    if (other == this) {
        return;
    }

    bool hasChanged = cloneValuesAndCheckIfChanged(other, dimension, otherDimension);
    hasChanged |= cloneExpressionsAndCheckIfChanged(other, dimension, otherDimension);
    hasChanged |= cloneCurvesAndCheckIfChanged(other, true, dimension, otherDimension);

    hasChanged |= cloneExtraDataAndCheckIfChanged(other, dimension, otherDimension);

    if (hasChanged) {
        if ( getHolder() ) {
            getHolder()->updateHasAnimation();
        }
        computeHasModifications();
    }
    if (hasChanged) {
        if (_signalSlotHandler) {
            _signalSlotHandler->s_valueChanged(ViewSpec::all(), dimension, eValueChangedReasonNatronInternalEdited);
        }
        if ( !isListenersNotificationBlocked() ) {
            refreshListenersAfterValueChange(ViewSpec::all(), eValueChangedReasonNatronInternalEdited, dimension);
        }
    }
} // >::cloneAndUpdateGui

template <typename T>
void
Knob<T>::cloneDefaultValues(KnobI* other)
{
    int dims = std::min( getDimension(), other->getDimension() );

    Knob<T>* otherT = dynamic_cast<Knob<T>*>(other);
    assert(otherT);
    if (!otherT) {
        // coverity[dead_error_line]
        return;
    }

    std::vector<DefaultValue> otherDef;
    {
        std::lock_guard<std::recursive_mutex> l(otherT->_valueMutex);
        otherDef = otherT->_defaultValues;
    }
    for (int i = 0; i < dims; ++i) {
        if (otherDef[i].defaultValueSet) {
            setDefaultValueWithoutApplying(otherDef[i].value, i);
        }
    }
}

// The GUI curve that gets the keys of the sets queued during a render: on the main thread, for a dimension that isn't slaved
// (its GUI curve is its master's, the key is on its own curve); NULL otherwise
template <typename T>
CurvePtr
Knob<T>::guiCurveForQueuedKeys(ViewSpec view,
                               int dimension) const
{
    if ( ( QThread::currentThread() != qApp->thread() ) || isSlave(dimension) ) {
        return CurvePtr();
    }

    return getGuiCurve(view, dimension);
}

// The GUI curve gets the key of a set queued during a render at once, as the GUI value of a static dimension gets the value,
// so that the main thread reads the value it set (getValueAtTime() reads the GUI curve there): e.g. the undo command of
// the next motion of an overlay drag reads it as its old value (#1955). The internal curve gets it in dequeueValuesSet().
template <typename T>
bool
Knob<T>::addQueuedKeyFrameToGuiCurve(const KeyFrame& key,
                                     ViewSpec view,
                                     int dimension,
                                     ValueChangedReasonEnum reason,
                                     bool* added)
{
    CurvePtr guiCurve = guiCurveForQueuedKeys(view, dimension);
    if (!guiCurve) {
        return false;
    }
    // the views (curve editor, dope sheet, timeline keyframe marks) show it at once, as for a key set outside a render
    // (setValueAtTime()); dequeueValuesSet() emits no s_keyFrameSet, so the mark is added once, and only by the motion of a
    // drag that added the key to the GUI curve
    *added = guiCurve->addKeyFrame(key);
    if (_signalSlotHandler) {
        _signalSlotHandler->s_redrawGuiCurve(eCurveChangeReasonInternal, view, dimension);
        _signalSlotHandler->s_keyFrameSet(key.getTime(), view, dimension, (int)reason, *added);
    }

    return true;
}

template <typename T>
CurvePtr
Knob<T>::getCurveWithQueuedKeys(int dimension) const
{
    const CurvePtr curve = getCurve(ViewIdx(0), dimension, true);
    if (!curve) {
        return curve;
    }
    // (the GUI curve before the queue, in the lock order of dequeueValuesSet())
    const CurvePtr guiCurve = guiCurveEditedDuringRender(dimension);
    // the keys queued on this dimension, in the order that dequeueValuesSet() sets them, but not those queued on the
    // GUI curve, which has them already
    std::vector<KeyFrame> keys;
    {
        std::lock_guard<std::recursive_mutex> kql(_setValuesQueueMutex);
        for (const QueuedSetValuePtr& queued : _setValuesQueue) {
            if ( ( queued->dimension() == dimension ) &&
                 ( queued->useKey() || dynamic_cast<const QueuedSetValueAtTime * >( queued.get() ) ) &&
                 !( guiCurve && queued->keyOnGuiCurve() ) ) {
                keys.push_back( queued->key() );
            }
        }
    }
    if ( !guiCurve && keys.empty() ) {
        return curve;
    }
    // (outside the lock of the queue: a change of the copy clears the expression results of this knob, Curve::onCurveChanged())
    const CurvePtr copy = std::make_shared<Curve>(guiCurve ? *guiCurve : *curve);
    for (const KeyFrame& key : keys) {
        copy->addKeyFrame(key);
    }

    return copy;
}

template <typename T>
void
Knob<T>::removeQueuedKeyFrames(int dimension,
                               double time)
{
    std::lock_guard<std::recursive_mutex> kql(_setValuesQueueMutex);
    for (typename std::list<QueuedSetValuePtr>::iterator it = _setValuesQueue.begin(); it != _setValuesQueue.end();) {
        const QueuedSetValuePtr& queued = *it;
        if ( ( queued->dimension() == dimension ) &&
             ( queued->useKey() || dynamic_cast<const QueuedSetValueAtTime * >( queued.get() ) ) &&
             !queued->keyOnGuiCurve() &&
             ( std::abs(queued->key().getTime() - time) < NATRON_CURVE_X_SPACING_EPSILON ) ) {
            it = _setValuesQueue.erase(it);
        } else {
            ++it;
        }
    }
}

template <typename T>
std::size_t
Knob<T>::getQueuedValuesCount() const
{
    std::lock_guard<std::recursive_mutex> kql(_setValuesQueueMutex);

    return _setValuesQueue.size();
}

template <typename T>
bool
Knob<T>::dequeueValuesSet(bool disableEvaluation)
{
    if ( holdForDiskRender() ) {
        // still held, also when the values were queued for another reason: set when the render ends
        // (KnobHelper::takeKnobsHeldForDiskRender())
        return false;
    }
    std::map<int, ValueChangedReasonEnum> dimensionChanged;
    // the dimensions changed by values that the holder was told of already (QueuedSetValue::valueChangeTold()):
    // evaluated as the others (the hash, the metadata, the listeners, the GUI), without telling the holder again; and
    // those that were set on the main thread with their value changes blocked: evaluated as such a set outside a render
    // (the hash, the GUI). Values set on another thread with their changes blocked are not evaluated.
    std::map<int, ValueChangedReasonEnum> toldChanged, blockedChanged;
    bool ret = false;
    std::size_t queuedCount = 0;

    std::set<int> guiCurveCopied;
    // Whether the queue changed the project (KnobHolder::UnchangedValuesScope): not if the knob is not saved, nor if
    // each dimension that changed has no keyframe and no curve edit, and its last queued value is a value of a project
    // load (QueuedSetValue::isLoadedValue(): e.g. the saved one that the load gave back over a value that a plug-in
    // replaced during a render that overlapped the load), or its queued values are only such values or values set in an
    // UnchangedValuesScope (a file path that a save made relative to the new folder of the project), or it ends with
    // the value that it had (e.g. a value that a plug-in's render set, then set back). A curve edited during the render
    // (a key moved or deleted) changed it.
    std::vector<T> valuesBefore;
    std::set<int> keyChanged;
    std::map<int, bool> lastIsUnchanged; // the dimensions set by a value, and whether it is one of those above
    {
        // the curves edited during the render and the queued values, of all the dimensions as one, for
        // readDimensionsAsOne(); not the handlers that the changes call below
        MultiDimensionWriteScope mark(this);
        cloneGuiCurvesIfNeeded(dimensionChanged);
        // The dimensions whose GUI curve was edited during the render (e.g. an undo that removed a key) were just copied
        // to the internal curve: it has the keys queued on the GUI curve already, without those the edit removed, which
        // must not come back (addQueuedKeyFrameToGuiCurve())
        for (std::map<int, ValueChangedReasonEnum>::const_iterator it = dimensionChanged.begin(); it != dimensionChanged.end(); ++it) {
            guiCurveCopied.insert(it->first);
        }
        std::lock_guard<std::recursive_mutex> kql(_setValuesQueueMutex);
        std::lock_guard<std::recursive_mutex> k(_valueMutex);
        valuesBefore = _values;
        for (typename std::list<QueuedSetValuePtr>::const_iterator it = _setValuesQueue.begin(); it != _setValuesQueue.end(); ++it) {
            QueuedSetValueAtTime* isAtTime = dynamic_cast<QueuedSetValueAtTime*>( it->get() );
            if ( isAtTime || (*it)->useKey() ) {
                keyChanged.insert( (*it)->dimension() );
            } else {
                // (an unchanged value is the one before it in another form: an edit queued before it still counts)
                bool& isUnchanged = lastIsUnchanged.emplace( (*it)->dimension(), true ).first->second;
                isUnchanged = (*it)->isLoadedValue() || ( (*it)->isUnchangedValue() && isUnchanged );
            }
            std::map<int, ValueChangedReasonEnum>* changed = &dimensionChanged;
            if ( (*it)->valueChangeTold() ) {
                changed = (*it)->valueChangesBlocked() ? &blockedChanged : &toldChanged;
            } else if ( (*it)->valueChangesBlocked() ) {
                changed = 0;
            }

            const bool keyCopied = (*it)->keyOnGuiCurve() && ( guiCurveCopied.count( (*it)->dimension() ) > 0 );

            if (!isAtTime) {
                if ( (*it)->useKey() ) {
                    CurvePtr curve = keyCopied ? CurvePtr() : getCurve( (*it)->view(), (*it)->dimension() );
                    if (curve) {
                        curve->addKeyFrame( (*it)->key() );
                    }

                    if ( getHolder() ) {
                        getHolder()->setHasAnimation(true);
                    }
                } else {
                    if ( _values[(*it)->dimension()] != (*it)->value() ) {
                        _values[(*it)->dimension()] = (*it)->value();
                        _guiValues[(*it)->dimension()] = (*it)->value();
                        if (changed) {
                            changed->insert( std::make_pair( (*it)->dimension(), (*it)->reason() ) );
                        }
                    }
                }
            } else {
                CurvePtr curve = keyCopied ? CurvePtr() : getCurve( (*it)->view(), (*it)->dimension() );
                if (curve) {
                    KeyFrame existingKey;
                    const KeyFrame& key = (*it)->key();
                    bool hasKey = curve->getKeyFrameWithTime( key.getTime(), &existingKey );
                    if ( !hasKey || ( existingKey.getTime() != key.getTime() ) || ( existingKey.getValue() != key.getValue() ) ||
                         ( existingKey.getLeftDerivative() != key.getLeftDerivative() ) ||
                         ( existingKey.getRightDerivative() != key.getRightDerivative() ) ) {
                        if (changed) {
                            changed->insert( std::make_pair( (*it)->dimension(), (*it)->reason() ) );
                        }
                        curve->addKeyFrame( key );
                    }
                }

                if ( getHolder() ) {
                    getHolder()->setHasAnimation(true);
                }
            }
        }
        queuedCount = _setValuesQueue.size();
        _setValuesQueue.clear();
    }
    cloneInternalCurvesIfNeeded(dimensionChanged);

    clearExpressionsResultsIfNeeded(dimensionChanged);

    // a dimension is evaluated once, as the change that tells the most
    for (std::map<int, ValueChangedReasonEnum>::const_iterator it = dimensionChanged.begin(); it != dimensionChanged.end(); ++it) {
        toldChanged.erase(it->first);
        blockedChanged.erase(it->first);
    }
    for (std::map<int, ValueChangedReasonEnum>::const_iterator it = toldChanged.begin(); it != toldChanged.end(); ++it) {
        blockedChanged.erase(it->first);
    }
    const bool changed = !dimensionChanged.empty() || !toldChanged.empty() || !blockedChanged.empty();
    ret |= changed;

    bool unchanged = changed && getHolder();
    if ( unchanged && getIsPersistent() ) {
        std::lock_guard<std::recursive_mutex> k(_valueMutex);
        for (const std::map<int, ValueChangedReasonEnum>* dimensions : { &blockedChanged, &toldChanged, &dimensionChanged }) {
            for (std::map<int, ValueChangedReasonEnum>::const_iterator it = dimensions->begin(); unchanged && it != dimensions->end(); ++it) {
                const int dim = it->first;
                const std::map<int, bool>::const_iterator last = lastIsUnchanged.find(dim);
                const std::size_t index = static_cast<std::size_t>(dim);
                unchanged = ( guiCurveCopied.count(dim) == 0 ) && ( keyChanged.count(dim) == 0 ) && ( last != lastIsUnchanged.end() ) &&
                            ( last->second || ( ( index < valuesBefore.size() ) && ( index < _values.size() ) && (_values[index] == valuesBefore[index]) ) );
            }
        }
    }
    if (!disableEvaluation && changed) {
        std::unique_ptr<KnobHolder::UnchangedValuesScope> unchangedScope;
        if (unchanged) {
            unchangedScope.reset( new KnobHolder::UnchangedValuesScope(this) );
        }
        const KnobChanges_RAII changes( getHolder() );
        const double time = getCurrentTime();
        // each class is reported in its own brackets (reportValueChange()); a dimension is in one class only (above)
        for (const std::map<int, ValueChangedReasonEnum>* dimensions : { &blockedChanged, &toldChanged, &dimensionChanged }) {
            // the dimensions set with the same reason during the render are one change of the knob
            std::map<ValueChangedReasonEnum, std::set<int> > dimensionsByReason;
            for (std::map<int, ValueChangedReasonEnum>::const_iterator it = dimensions->begin(); it != dimensions->end(); ++it) {
                dimensionsByReason[it->second].insert(it->first);
            }
            const bool told = (dimensions != &dimensionChanged);
            if (told) {
                blockValueChanges();
            }
            for (std::map<ValueChangedReasonEnum, std::set<int> >::iterator it = dimensionsByReason.begin(); it != dimensionsByReason.end(); ++it) {
                evaluateValueChanges(it->second, time, ViewIdx(0), it->first);
            }
            if (told) {
                unblockValueChanges();
            }
            if ( (dimensions == &toldChanged) && !dimensionsByReason.empty() ) {
                // what KnobHolder::endChanges() does for a change not blocked, besides telling the holder
                if ( getHolder() && getIsMetadataSlave() ) {
                    getHolder()->requestMetadataRefresh();
                }
                if ( !isListenersNotificationBlocked() ) {
                    for (std::map<ValueChangedReasonEnum, std::set<int> >::iterator it = dimensionsByReason.begin(); it != dimensionsByReason.end(); ++it) {
                        refreshListenersAfterValueChange(ViewIdx(0), it->first, (it->second.size() == 1) ? *it->second.begin() : -1);
                    }
                }
            }
        }
    }
    onQueuedValuesDequeued(queuedCount);

    return ret;
} // >::dequeueValuesSet

template <typename T>
bool
Knob<T>::computeValuesHaveModifications(int /*dimension*/,
                                        const T& value,
                                        const T& defaultValue) const
{
    return value != defaultValue;
}

template <typename T>
void
Knob<T>::computeHasModifications()
{
    bool oneChanged = false;

    for (int i = 0; i < getDimension(); ++i) {
        bool hasModif = false;
        std::string expr = getExpression(i);
        if ( !expr.empty() ) {
            hasModif = true;
        }

        if (!hasModif) {
            CurvePtr c = getCurve(ViewIdx(0), i);
            if ( c && c->isAnimated() ) {
                hasModif = true;
            }
        }

        if (!hasModif) {
            std::pair<int, KnobIPtr> master = getMaster(i);
            if (master.second) {
                hasModif = true;
            }
        }

        ///Check expressions too in the future
        if (!hasModif) {
            std::lock_guard<std::recursive_mutex> k(_valueMutex);
            if ( computeValuesHaveModifications(i, _values[i], _defaultValues[i].value) ) {
                hasModif = true;
            }
        }


        if (!hasModif) {
            hasModif |= hasModificationsVirtual(i);
        }

        oneChanged |= setHasModifications(i, hasModif, true);
    }
    if (oneChanged && _signalSlotHandler) {
        _signalSlotHandler->s_hasModificationsChanged();
    }
}

template <typename T>
void
Knob<T>::dropKeyFramesIfNotAnimating()
{
    // A knob that can't animate at all (a button, a page) has no keyframes to follow
    if ( !canAnimate() || isAnimationEnabled() ) {
        return;
    }
    for (int i = 0; i < getDimension(); ++i) {
        // The value of the first keyframe, which is also the value before it, as openfx-io's plug-ins keep when they
        // find saved keyframes (#2341). From the knob's own curve, not from an expression or a master.
        const CurvePtr curve = getCurve(ViewIdx(0), i, true /*byPassMaster*/);
        KeyFrame firstKey;
        T v;
        if ( !curve || !curve->getKeyFrameWithIndex(0, &firstKey) ||
             !getValueFromCurve(firstKey.getTime(), ViewIdx(0), i, false /*useGuiCurve*/, true /*byPassMaster*/, false /*clamp*/, &v) ) {
            continue;
        }
        if ( isSlave(i) ) {
            // A linked dimension shows its master's keyframes, which stay: its own ones (e.g. those that a Python
            // project replayed before it restored the link) are dropped, as an .ntp load drops them before the links,
            // and its own value, which an Unlink without copy gives back, is the first one's
            curve->clearKeyFrames();
            {
                std::lock_guard<std::recursive_mutex> l(_valueMutex);
                _guiValues[i] = _values[i] = v;
            }
            guiCurveCloneInternalCurve(eCurveChangeReasonInternal, ViewIdx(0), i, eValueChangedReasonNatronInternalEdited);
            // the value changed without setValue(): a save must see it as modified
            computeHasModifications();
            continue;
        }
        removeAnimation(ViewSpec::all(), i);
        ignore_result( setValue(v, ViewSpec::all(), i, eValueChangedReasonNatronInternalEdited, NULL) );
    }
}

template <typename T>
void
Knob<T>::copyValuesFromCurve(int dim)
{
    double time = getCurrentTime();
    assert(dim >= 0 && dim < getDimension());
    T v = getValueAtTime(time, dim);
    std::lock_guard<std::recursive_mutex> l(_valueMutex);
    _guiValues[dim] = _values[dim] = v;

}

NATRON_NAMESPACE_EXIT

#endif // KNOBIMPL_H
