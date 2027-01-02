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

#include "PyParameter.h"

#include <algorithm>
#include <cassert>
#include <iostream>
#include <stdexcept>
#include <string>

#include <QtCore/QDebug>

#include "Engine/EffectInstance.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/RotoDrawableItem.h"
#include "Engine/AppManager.h"
#include "Engine/AppInstance.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobSerialization.h"
#include "Engine/Curve.h"
#include "Engine/ViewIdx.h"

NATRON_NAMESPACE_ENTER
NATRON_PYTHON_NAMESPACE_ENTER

// Records that the Python API changes a knob (what: its value, default or state, AppInstance::KnobSetByScriptEnum),
// for AppInstance::recordKnobSetByProjectScript(): while a Python project's script runs, what the script set and in
// which order (the decoder of a Read node keeps it when it reads its file, and the decoders of a project written by
// hand are told of it, AppInstance::runPythonProjectScript()), and in any script that creates nodes, the knobs whose
// state it set
template <typename K>
static void
recordSetByProjectScript(const std::shared_ptr<K>& knob,
                         AppInstance::KnobSetByScriptEnum what)
{
    KnobHolder* holder = knob ? knob->getHolder() : 0;
    AppInstancePtr app = holder ? holder->getApp() : AppInstancePtr();

    if (app) {
        app->recordKnobSetByProjectScript(knob, what);
    }
}

// While an undo group is open (App.beginUndoGroup()), records the state of a knob before the Python API
// changes it, so that the group can undo the change (see PythonUndoGroupCommand).
template <typename K>
static void
recordForUndoGroup(const std::shared_ptr<K>& knob)
{
    if (!knob) {
        return;
    }
    recordSetByProjectScript(knob, AppInstance::eKnobSetByScriptValue);
    KnobHolder* holder = knob->getHolder();
    AppInstancePtr app = holder ? holder->getApp() : AppInstancePtr();
    // (recordKnobForUndoGroup() does nothing off the main thread, e.g. in a render callback)
    if ( app && (app->getUndoGroupDepth() > 0) ) {
        app->recordKnobForUndoGroup(knob);
    }
}

// A Param refers to its parameter (knob) weakly: the knob goes away with its node (Effect.destroy()), or with
// UserParamHolder.removeParam(). Using such a Param raises RuntimeError, as Shiboken does for a deleted C++ object,
// instead of returning 0, "" or False, or doing nothing (#1615). This sets the Python error and returns the null
// knob: the caller then returns a dummy value, which the binding drops, since it checks PyErr_Occurred() after the
// call (the code injected by typesystem_engine.xml must check it too).
// identity: getScriptName() and getLabel(), which answer for the parameters of a deleted node too, as Effect's do.
template <typename K>
static std::shared_ptr<K>
knobOrRaise(std::shared_ptr<K> knob,
            bool identity = false)
{
    if (!knob) {
        PyErr_SetString(PyExc_RuntimeError, "The parameter was deleted: its node was destroyed, or removeParam() removed it");

        return knob;
    }
    // the parameters of a deleted node (kept for undo) refuse every use, as the node does
    EffectInstance* effect = identity ? 0 : dynamic_cast<EffectInstance*>( knob->getHolder() );
    if ( effect && raiseIfNodeDeleted( effect->getNode().get() ) ) {
        return std::shared_ptr<K>();
    }

    return knob;
}

// Whether the knob has the dimension. The knobs assert the dimensions that C++ gives them, or throw an exception that
// can't go through the Python bindings (they don't translate C++ exceptions): Python can give any dimension. Out of
// range, the Python API does nothing and returns 0 or False, as getValue(dimension) and setValue(value, dimension)
// do (#1743).
template <typename K>
static bool
hasDimension(const std::shared_ptr<K>& knob,
             int dimension)
{
    return knob && (dimension >= 0) && ( dimension < knob->getDimension() );
}

// Where the parameter is, for the messages: "app2", or "the preferences" for an application-global parameter. Its
// holder is not null (see KnobI::areOfDifferentApps()).
static std::string
appOfKnob(const KnobI* knob)
{
    const AppInstancePtr app = knob->getHolder()->getApp();

    return app ? "app" + std::to_string(app->getAppID() + 1) : std::string("the preferences");
}

// Whether the two parameters are in the projects of two different application instances, or in a project and in the
// preferences, which cannot be linked (see KnobI::areOfDifferentApps()): then this sets a ValueError, which the binding
// raises.
static bool
raiseIfOfDifferentApps(const KnobI* thisKnob,
                       const KnobI* otherKnob)
{
    if ( !KnobI::areOfDifferentApps(thisKnob, otherKnob) ) {
        return false;
    }
    const std::string message = "Cannot link parameters of different projects: this parameter is in "
                                + appOfKnob(thisKnob) + ", the other one in " + appOfKnob(otherKnob);
    PyErr_SetString( PyExc_ValueError, message.c_str() );

    return true;
}

// The interpolation of the keyframes added to a numeric parameter (KnobI::setDefaultKeyFrameInterpolation()): one that
// a keyframe can have without its own tangents. Free, Broken and None set a ValueError, which the binding raises.
static void
setDefaultInterpolationOrRaise(const KnobIPtr& knob,
                               KeyframeTypeEnum interpolation,
                               const char* function)
{
    if (!knob) {
        return;
    }
    if ( KnobI::isDefaultKeyFrameInterpolation(interpolation) ) {
        knob->setDefaultKeyFrameInterpolation(interpolation);

        return;
    }
    const std::string message = std::string(function) + ": the interpolation of new keyframes must be eKeyframeTypeConstant, "
                                "eKeyframeTypeLinear, eKeyframeTypeSmooth, eKeyframeTypeCatmullRom, eKeyframeTypeCubic or "
                                "eKeyframeTypeHorizontal";
    PyErr_SetString( PyExc_ValueError, message.c_str() );
}

// The interpolation of the keyframes added to a numeric parameter: the one set, else Natron's (Constant on an Int
// parameter, Smooth on the others)
static KeyframeTypeEnum
defaultInterpolationOf(const KnobIPtr& knob)
{
    if (!knob) {
        return eKeyframeTypeNone;
    }
    KeyframeTypeEnum interpolation = eKeyframeTypeNone;
    if ( knob->getDefaultKeyFrameInterpolation(&interpolation) ) {
        return interpolation;
    }

    return knob->getBaseKeyFrameInterpolation();
}

Param::Param(const KnobIPtr& knob)
    : _knob(knob)
{
}

Param::~Param()
{
}

Param*
Param::getParent() const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return 0;
    }
    KnobIPtr parent = knob->getParentKnob();

    if (parent) {
        return new Param(parent);
    } else {
        return 0;
    }
}

int
Param::getNumDimensions() const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return 0;
    }
    return knob->getDimension();
}

QString
Param::getScriptName() const
{
    KnobIPtr knob = knobOrRaise(getInternalKnob(), true /*identity*/);

    if (!knob) {
        return QString();
    }
    return QString::fromUtf8( knob->getPythonName().c_str() );
}

QString
Param::getLabel() const
{
    KnobIPtr knob = knobOrRaise(getInternalKnob(), true /*identity*/);

    if (!knob) {
        return QString();
    }
    return QString::fromUtf8( knob->getLabel().c_str() );
}

QString
Param::getTypeName() const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return QString();
    }
    return QString::fromUtf8( knob->typeName().c_str() );
}

QString
Param::getHelp() const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return QString();
    }
    return QString::fromUtf8( knob->getHintToolTip().c_str() );
}

void
Param::setHelp(const QString& help)
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if ( !knob || !knob->isUserKnob() ) {
        return;
    }
    knob->setHintToolTip( help.toStdString() );
}

bool
Param::getIsVisible() const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return false;
    }
    return !knob->getIsSecret();
}

void
Param::setVisible(bool visible)
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return;
    }
    recordSetByProjectScript(knob, AppInstance::eKnobSetByScriptState);
    knob->setSecret(!visible);
}

void
Param::setVisibleByDefault(bool visible)
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return;
    }
    knob->setSecretByDefault(!visible);
}

bool
Param::getIsEnabled(int dimension) const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if ( !hasDimension(knob, dimension) ) {
        return false;
    }
    return knob->isEnabled(dimension);
}

void
Param::setEnabled(bool enabled,
                  int dimension)
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if ( !hasDimension(knob, dimension) ) {
        return;
    }
    recordSetByProjectScript(knob, AppInstance::eKnobSetByScriptState);
    knob->setEnabled(dimension, enabled);
}

void
Param::setEnabledByDefault(bool enabled)
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return;
    }
    knob->setDefaultAllDimensionsEnabled(enabled);
}

bool
Param::getIsPersistent() const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return false;
    }
    return knob->getIsPersistent();
}

void
Param::setPersistent(bool persistent)
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if ( !knob || !knob->isUserKnob() ) {
        return;
    }
    knob->setIsPersistent(persistent);
}

bool
Param::getEvaluateOnChange() const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return false;
    }
    return knob->getEvaluateOnChange();
}

void
Param::setEvaluateOnChange(bool eval)
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if ( !knob || !knob->isUserKnob() ) {
        return;
    }
    knob->setEvaluateOnChange(eval);
}

bool
Param::getCanAnimate() const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return false;
    }
    return knob->canAnimate();
}

void
Param::beginCurvesChanges()
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return;
    }
    knob->beginCurvesChanges();
}

void
Param::endCurvesChanges()
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return;
    }
    if ( !knob->endCurvesChanges() ) {
        PyErr_SetString(PyExc_RuntimeError, "Param.endCurvesChanges(): no bracket of beginCurvesChanges() is open");
    }
}

CurvesChanges*
Param::curvesChanges()
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return nullptr;
    }

    return new CurvesChanges(knob);
}

CurvesChanges::CurvesChanges(const KnobIPtr& knob)
    : _knob(knob)
    , _open(false)
{
}

CurvesChanges::~CurvesChanges()
{
    try {
        end();
    } catch (const std::exception& e) {
        qDebug() << "Param.curvesChanges(): exception while ending the bracket:" << e.what();
    } catch (...) {
        qDebug() << "Param.curvesChanges(): exception while ending the bracket";
    }
}

void
CurvesChanges::begin()
{
    KnobIPtr knob = _knob.lock();

    if (knob && !_open) {
        knob->beginCurvesChanges();
        _open = true;
    }
}

void
CurvesChanges::end()
{
    KnobIPtr knob = _knob.lock();

    if (knob && _open) {
        _open = false;
        ignore_result( knob->endCurvesChanges() );
    }
}

bool
Param::getIsAnimationEnabled() const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return false;
    }
    return knob->isAnimationEnabled();
}

void
Param::setAnimationEnabled(bool e)
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if ( !knob || !knob->isUserKnob() ) {
        return;
    }
    knob->setAnimationEnabled(e);
    // a parameter that doesn't animate has no keyframes (#2341)
    knob->dropKeyFramesIfNotAnimating();
}

bool
Param::getAddNewLine()
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return false;
    }
    return knob->isNewLineActivated();
}

void
Param::setAddNewLine(bool a)
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if ( !knob || !knob->isUserKnob() ) {
        return;
    }

    KnobIPtr parentKnob = knob->getParentKnob();
    if (parentKnob) {
        KnobGroup* parentIsGrp = dynamic_cast<KnobGroup*>( parentKnob.get() );
        KnobPage* parentIsPage = dynamic_cast<KnobPage*>( parentKnob.get() );
        assert(parentIsGrp || parentIsPage);
        KnobsVec children;
        if (parentIsGrp) {
            children = parentIsGrp->getChildren();
        } else if (parentIsPage) {
            children = parentIsPage->getChildren();
        }
        for (U32 i = 0; i < children.size(); ++i) {
            if (children[i] == knob) {
                if (i > 0) {
                    children[i - 1]->setAddNewLine(a);
                }
                break;
            }
        }
    }
}

bool
Param::copy(Param* other,
            int dimension)
{
    if (!other) {
        return false;
    }
    KnobIPtr thisKnob = knobOrRaise( _knob.lock() );
    KnobIPtr otherKnob = knobOrRaise( other->_knob.lock() );

    if ( !thisKnob || !otherKnob || !thisKnob->isTypeCompatible(otherKnob) ) {
        return false;
    }
    // -1: all the dimensions that both have
    if ( (dimension != -1) && ( !hasDimension(thisKnob, dimension) || !hasDimension(otherKnob, dimension) ) ) {
        return false;
    }
    recordForUndoGroup(thisKnob);
    thisKnob->cloneAndUpdateGui(otherKnob.get(), dimension);
    // the keyframes of other are not copied into a parameter that doesn't animate (#2341)
    thisKnob->dropKeyFramesIfNotAnimating();

    return true;
}

bool
Param::slaveTo(Param* other,
               int thisDimension,
               int otherDimension)
{
    if (!other) {
        return false;
    }
    KnobIPtr thisKnob = knobOrRaise( _knob.lock() );
    KnobIPtr otherKnob = knobOrRaise( other->_knob.lock() );

    if ( !thisKnob || !otherKnob || !KnobI::areTypesCompatibleForSlave( thisKnob.get(), otherKnob.get() ) ) {
        return false;
    }
    if ( (thisDimension < 0) || ( thisDimension >= thisKnob->getDimension() ) || (otherDimension < 0) || ( otherDimension >= otherKnob->getDimension() ) ) {
        return false;
    }
    if ( raiseIfOfDifferentApps( thisKnob.get(), otherKnob.get() ) ) {
        return false;
    }

    recordForUndoGroup(thisKnob);
    return thisKnob->slaveTo(thisDimension, otherKnob, otherDimension);
}

void
Param::unslave(int dimension)
{
    KnobIPtr thisKnob = knobOrRaise( _knob.lock() );

    if ( !hasDimension(thisKnob, dimension) ) {
        return;
    }
    recordForUndoGroup(thisKnob);
    thisKnob->unSlave(dimension, false);
}

double
Param::random(double min,
              double max) const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return 0;
    }
    return knob->random(min, max);
}

double
Param::random(double min,
              double max,
              double time,
              unsigned int seed) const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return 0;
    }
    return knob->random(min, max, time, seed);
}

int
Param::randomInt(int min,
                 int max)
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return 0;
    }
    return knob->randomInt(min, max);
}

int
Param::randomInt(int min,
                 int max,
                 double time,
                 unsigned int seed) const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return 0;
    }
    return knob->randomInt(min, max, time, seed);
}

double
Param::curve(double time,
             int dimension) const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if ( !hasDimension(knob, dimension) ) {
        return 0.;
    }
    return knob->getRawCurveValueAt(time, ViewSpec::current(), dimension);
}

bool
Param::setAsAlias(Param* other)
{
    if (!other) {
        return false;
    }
    KnobIPtr otherKnob = knobOrRaise( other->_knob.lock() );
    KnobIPtr thisKnob = knobOrRaise( getInternalKnob() );
    if ( !otherKnob || !thisKnob || ( otherKnob->typeName() != thisKnob->typeName() ) ||
         ( otherKnob->getDimension() != thisKnob->getDimension() ) ) {
        return false;
    }
    if ( raiseIfOfDifferentApps( thisKnob.get(), otherKnob.get() ) ) {
        return false;
    }
    // the alias is a link of each dimension (getMaster()), which an undo group restores
    recordForUndoGroup(thisKnob);
    recordForUndoGroup(otherKnob);

    return otherKnob->setKnobAsAliasOfThis(thisKnob, true);
}

void
Param::setIconFilePath(const QString& icon)
{
    KnobIPtr thisKnob = knobOrRaise( _knob.lock() );
    if (!thisKnob) {
        return;
    }
    thisKnob->setIconLabel( icon.toStdString() );
}

AnimatedParam::AnimatedParam(const KnobIPtr& knob)
    : Param(knob)
{
}

AnimatedParam::~AnimatedParam()
{
}

bool
AnimatedParam::getIsAnimated(int dimension) const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if ( !hasDimension(knob, dimension) ) {
        return false;
    }
    return knob->isAnimated( dimension, ViewSpec::current() );
}

int
AnimatedParam::getNumKeys(int dimension) const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if ( !hasDimension(knob, dimension) ) {
        return 0;
    }
    return knob->getKeyFramesCount(ViewSpec::current(), dimension);
}

int
AnimatedParam::getKeyIndex(double time,
                           int dimension) const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if ( !hasDimension(knob, dimension) ) {
        return -1; // as for a time without a keyframe
    }
    return knob->getKeyFrameIndex(ViewSpec::current(), dimension, time);
}

bool
AnimatedParam::getKeyTime(int index,
                          int dimension,
                          double* time) const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if ( !hasDimension(knob, dimension) ) {
        *time = 0.;
        return false;
    }
    return knob->getKeyFrameTime(ViewSpec::current(), index, dimension, time);
}

void
AnimatedParam::deleteValueAtTime(double time,
                                 int dimension)
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if ( !hasDimension(knob, dimension) ) {
        return;
    }
    recordForUndoGroup(knob);
    knob->deleteValueAtTime(eCurveChangeReasonInternal, time, ViewSpec::all(), dimension, false);
}

void
AnimatedParam::removeAnimation(int dimension)
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if ( !hasDimension(knob, dimension) ) {
        return;
    }
    recordForUndoGroup(knob);
    knob->removeAnimation(ViewSpec::all(), dimension);
}

double
AnimatedParam::getDerivativeAtTime(double time,
                                   int dimension) const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    // a string is constant: its knob throws std::invalid_argument, which can't go through Python
    if ( !hasDimension(knob, dimension) || dynamic_cast<const KnobStringBase*>( knob.get() ) ) {
        return 0.;
    }
    return knob->getDerivativeAtTime(time, ViewSpec::current(), dimension);
}

double
AnimatedParam::getIntegrateFromTimeToTime(double time1,
                                          double time2,
                                          int dimension) const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    // a string is constant: its knob throws std::invalid_argument, which can't go through Python
    if ( !hasDimension(knob, dimension) || dynamic_cast<const KnobStringBase*>( knob.get() ) ) {
        return 0.;
    }
    return knob->getIntegrateFromTimeToTime(time1, time2, ViewSpec::current(), dimension);
}

int
AnimatedParam::getCurrentTime() const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return 0;
    }
    return knob->getCurrentTime();
}

bool
AnimatedParam::setInterpolationAtTime(double time,
                                      KeyframeTypeEnum interpolation,
                                      int dimension)
{
    // KnobHelper::setInterpolationAtTime() and moveDerivativesAtTime() also edit the curves of the GUI: main thread
    // only (#2523)
    if ( raiseIfNotMainThread("AnimatedParam.setInterpolationAtTime()") ) {
        return false;
    }
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if ( !hasDimension(knob, dimension) ) {
        return false;
    }
    KeyFrame newKey;

    recordForUndoGroup(knob);
    return knob->setInterpolationAtTime(eCurveChangeReasonInternal, ViewSpec::current(), dimension, time, interpolation, &newKey);
}

KeyframeTypeEnum
AnimatedParam::getInterpolationAtTime(double time,
                                      int dimension) const
{
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    if (!knob) {
        return eKeyframeTypeNone;
    }
    // NULL if the dimension does not exist
    CurvePtr curve = knob->getCurve(ViewSpec::current(), dimension);
    KeyFrame key;
    if ( !curve || !curve->getKeyFrameWithTime(time, &key) ) {
        return eKeyframeTypeNone;
    }

    return key.getInterpolation();
}

bool
AnimatedParam::setDerivativesAtTime(double time,
                                    double left,
                                    double right,
                                    int dimension)
{
    if ( raiseIfNotMainThread("AnimatedParam.setDerivativesAtTime()") ) {
        return false;
    }
    KnobIPtr knob = knobOrRaise( getInternalKnob() );

    // False, not an exception, for a dimension that does not exist; int, bool and choice curves are constant
    if ( !hasDimension(knob, dimension) || !dynamic_cast<KnobDoubleBase*>( knob.get() ) ) {
        return false;
    }
    recordForUndoGroup(knob);

    return knob->moveDerivativesAtTime(eCurveChangeReasonInternal, ViewSpec::current(), dimension, time, left, right);
}

void
Param::_addAsDependencyOf(int fromExprDimension,
                          Param* param,
                          int thisDimension)
{
    //from expr is in the dimension of expressionKnob
    //thisDimension is in the dimesnion of getValueCallerKnob

    KnobIPtr expressionKnob = knobOrRaise( param->_knob.lock() );
    KnobIPtr getValueCallerKnob = knobOrRaise( _knob.lock() );

    if (!expressionKnob || !getValueCallerKnob) {
        return;
    }
    if ( (fromExprDimension < 0) || ( fromExprDimension >= expressionKnob->getDimension() ) ) {
        return;
    }
    // -1: all the dimensions; a dimension out of range, getValue(-2) or getValue(5), reads nothing
    if ( (thisDimension < -1) || ( thisDimension >= getValueCallerKnob->getDimension() ) ) {
        return;
    }
    if (getValueCallerKnob == expressionKnob) {
        return;
    }

    getValueCallerKnob->addListener(true, fromExprDimension, thisDimension, expressionKnob);
}

bool
AnimatedParam::setExpression(const QString& expr,
                             bool hasRetVariable,
                             int dimension)
{
    KnobIPtr thisKnob = knobOrRaise( _knob.lock() );
    if (!thisKnob) {
        return false;
    }
    if ( (dimension < 0) || ( dimension >= thisKnob->getDimension() ) ) {
        return false;
    }
    const std::string oldExpression = thisKnob->getExpression(dimension);
    const bool oldHasRetVariable = thisKnob->isExpressionUsingRetVariable(dimension);
    const bool oldIsValid = thisKnob->isExpressionValid(dimension, 0);
    // a parameter of a Roto item: its node's application
    KnobHolder* holder = thisKnob->getExpressionHolder();
    AppInstancePtr app = holder ? holder->getApp() : AppInstancePtr();
    // While a project or a PyPlug loads (the script of a Python project, of a PyPlug or a toolset, a PyPlug of an .ntp
    // project), the expression is set as an .ntp load sets it: an invalid one keeps its text, and one that fails at the
    // current frame only also keeps its function, which evaluates at the other frames (#2078). It still returns False.
    const bool loading = app && ( app->isCreatingPythonGroup() || app->getProject()->isLoadingProject() ||
                                  app->getProject()->isRunningPythonProjectScript() );
    bool ok = false;
    std::string error;
    try {
        recordForUndoGroup(thisKnob);
        thisKnob->setExpression(dimension, expr.toStdString(), hasRetVariable, !loading);
        ok = !loading || thisKnob->isExpressionValid(dimension, &error);
    } catch (const std::exception& e) {
        error = e.what();
    } catch (...) {
    }
    // Keep returning False (no exception, for the scripts that test the result), but say why, else the failure is easy
    // to miss (#1250)
    if ( !ok && app && !error.empty() ) {
        std::string name = thisKnob->getName();
        // a parameter of a Roto item: the item's name
        std::string itemName;
        if ( thisKnob->getExpressionItemScriptName(&itemName) ) {
            name = itemName + '.' + name;
        }
        EffectInstance* effect = dynamic_cast<EffectInstance*>(holder);
        if ( effect && effect->getNode() ) {
            name = effect->getNode()->getFullyQualifiedName() + '.' + name;
        }
        // In GUI sessions, the error starts with the whole generated script (with two lines per
        // node of the group): only keep the Python error
        const std::string pythonError("Python error:\n");
        std::size_t found = error.find(pythonError);
        if (found != std::string::npos) {
            error = error.substr( found + pythonError.size() );
        }
        app->appendPlainTextToScriptEditor( QString::fromUtf8("setExpression(): invalid expression on %1 (dimension %2): %3")
                                            .arg( QString::fromUtf8( name.c_str() ) )
                                            .arg(dimension)
                                            .arg( QString::fromUtf8( error.c_str() ) ).toStdString() );
    }

    // The value of the parameter changes with its expression: tell its holder (e.g. kOfxActionInstanceChanged for an
    // OpenFX plug-in, and the onParamChanged callback) and re-render, as the GUI does (SetExpressionCommand), with the
    // reason of setValue() (#1336). As setValue(), only if something changed, e.g. an invalid expression of a loaded
    // project that the same text makes valid again. Outside a load, a failed setExpression() also removes the previous
    // expression.
    const std::string newExpression = thisKnob->getExpression(dimension);
    if ( (newExpression != oldExpression) ||
         ( !newExpression.empty() && ( (thisKnob->isExpressionUsingRetVariable(dimension) != oldHasRetVariable) ||
                                       (thisKnob->isExpressionValid(dimension, 0) != oldIsValid) ) ) ) {
        thisKnob->evaluateValueChange(dimension, thisKnob->getCurrentTime(), ViewIdx(0), eValueChangedReasonNatronInternalEdited);
    }

    return ok;
}

QString
AnimatedParam::getExpression(int dimension,
                             bool* hasRetVariable) const
{
    *hasRetVariable = false;
    KnobIPtr thisKnob = knobOrRaise( _knob.lock() );
    if ( !hasDimension(thisKnob, dimension) ) {
        return QString();
    }
    QString ret = QString::fromUtf8( thisKnob->getExpression(dimension).c_str() );

    *hasRetVariable = thisKnob->isExpressionUsingRetVariable(dimension);

    return ret;
}

///////////// IntParam

IntParam::IntParam(const KnobIntPtr& knob)
    : AnimatedParam( std::dynamic_pointer_cast<KnobI>(knob) )
    , _intKnob(knob)
{
}

IntParam::~IntParam()
{
}

int
IntParam::get() const
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if (!knob) {
        return 0;
    }

    return knob->getValue();
}

Int2DTuple
Int2DParam::get() const
{
    Int2DTuple ret = {0, 0};
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if (!knob) {
        return ret;
    }

    // all the dimensions, none half set by another thread
    knob->readDimensionsAsOne([&]() {
        ret.x = knob->getValue(0);
        ret.y = knob->getValue(1);
    });

    return ret;
}

Int3DTuple
Int3DParam::get() const
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    Int3DTuple ret = {0, 0, 0};
    if (!knob) {
        return ret;
    }

    // all the dimensions, none half set by another thread
    knob->readDimensionsAsOne([&]() {
        ret.x = knob->getValue(0);
        ret.y = knob->getValue(1);
        ret.z = knob->getValue(2);
    });

    return ret;
}

int
IntParam::get(double frame) const
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if (!knob) {
        return 0;
    }

    return knob->getValueAtTime(frame, 0);
}

Int2DTuple
Int2DParam::get(double frame) const
{
    Int2DTuple ret = {0, 0};
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if (!knob) {
        return ret;
    }

    // all the dimensions, none half set by another thread
    knob->readDimensionsAsOne([&]() {
        ret.x = knob->getValueAtTime(frame, 0);
        ret.y = knob->getValueAtTime(frame, 1);
    });

    return ret;
}

Int3DTuple
Int3DParam::get(double frame) const
{
    Int3DTuple ret = {0, 0, 0};
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if (!knob) {
        return ret;
    }

    // all the dimensions, none half set by another thread
    knob->readDimensionsAsOne([&]() {
        ret.x = knob->getValueAtTime(frame, 0);
        ret.y = knob->getValueAtTime(frame, 1);
        ret.z = knob->getValueAtTime(frame, 2);
    });

    return ret;
}

void
IntParam::set(int x)
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if (!knob) {
        return;
    }
    recordForUndoGroup(knob);
    knob->setValue(x, ViewSpec::current(), 0);
}

void
Int2DParam::set(int x,
                int y)
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if (!knob) {
        return;
    }
    const KnobChanges_RAII changes( knob->getHolder() );
    // one change of the parameter: the callbacks see all the new values (KnobDimensionsChange_RAII)
    KnobDimensionsChange_RAII change(knob);
    recordForUndoGroup(knob);
    knob->setValue(x, ViewSpec::current(), 0);
    recordForUndoGroup(knob);
    knob->setValue(y, ViewSpec::current(), 1);
    change.end();
}

void
Int3DParam::set(int x,
                int y,
                int z)
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if (!knob) {
        return;
    }

    const KnobChanges_RAII changes( knob->getHolder() );
    KnobDimensionsChange_RAII change(knob); // one change of the parameter
    recordForUndoGroup(knob);
    knob->setValue(x, ViewSpec::current(), 0);
    recordForUndoGroup(knob);
    knob->setValue(y, ViewSpec::current(), 1);
    recordForUndoGroup(knob);
    knob->setValue(z, ViewSpec::current(), 2);
    change.end();
}

void
IntParam::set(int x,
              double frame)
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if (!knob) {
        return;
    }
    recordForUndoGroup(knob);
    knob->setValueAtTime(frame, x, ViewSpec::current(), 0);
}

void
Int2DParam::set(int x,
                int y,
                double frame)
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if (!knob) {
        return;
    }
    recordForUndoGroup(knob);
    knob->setValuesAtTime(frame, x, y, ViewSpec::current(), eValueChangedReasonNatronInternalEdited);
}

void
Int3DParam::set(int x,
                int y,
                int z,
                double frame)
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if (!knob) {
        return;
    }
    recordForUndoGroup(knob);
    knob->setValuesAtTime(frame, x, y, z, ViewSpec::current(), eValueChangedReasonNatronInternalEdited);
}

int
IntParam::getValue(int dimension) const
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if (!knob) {
        return 0;
    }
    return knob->getValue(dimension);
}

void
IntParam::setValue(int value,
                   int dimension)
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if (!knob) {
        return;
    }
    recordForUndoGroup(knob);
    knob->setValue(value, ViewSpec::current(), dimension);
}

int
IntParam::getValueAtTime(double time,
                         int dimension) const
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if (!knob) {
        return 0;
    }
    return knob->getValueAtTime(time, dimension);
}

void
IntParam::setValueAtTime(int value,
                         double time,
                         int dimension)
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if (!knob) {
        return;
    }
    recordForUndoGroup(knob);
    knob->setValueAtTime(time, value, ViewSpec::current(), dimension);
}

void
IntParam::setDefaultValue(int value,
                          int dimension)
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return;
    }
    recordSetByProjectScript(knob, AppInstance::eKnobSetByScriptDefault);
    knob->setDefaultValueWithoutApplying(value, dimension);
}

// The default value of a dimension of knob, or 0, as getValue(dimension), without the knob or the dimension
template <typename T, typename KNOB>
static T
defaultValueOf(const std::shared_ptr<KNOB>& knob,
               int dimension)
{
    if (!knob) {
        return T();
    }
    const std::vector<T> defaultValues = knob->getDefaultValues_mt_safe();

    return ( (dimension >= 0) && ( dimension < (int)defaultValues.size() ) ) ? defaultValues[dimension] : T();
}

int
IntParam::getDefaultValue(int dimension) const
{
    return defaultValueOf<int>(knobOrRaise( _intKnob.lock() ), dimension);
}

void
IntParam::restoreDefaultValue(int dimension)
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return;
    }
    recordForUndoGroup(knob);
    knob->resetToDefaultValueWithoutSecretNessAndEnabledNess(dimension);
}

void
IntParam::setMinimum(int minimum,
                     int dimension)
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return;
    }
    knob->setMinimum(minimum, dimension);
}

int
IntParam::getMinimum(int dimension) const
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return 0;
    }
    return knob->getMinimum(dimension);
}

void
IntParam::setMaximum(int maximum,
                     int dimension)
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if ( !hasDimension(knob, dimension) || !knob->isUserKnob() ) {
        return;
    }
    knob->setMaximum(maximum, dimension);
}

int
IntParam::getMaximum(int dimension) const
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return 0;
    }
    return knob->getMaximum(dimension);
}

void
IntParam::setDisplayMinimum(int minimum,
                            int dimension)
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if ( !hasDimension(knob, dimension) || !knob->isUserKnob() ) {
        return;
    }
    knob->setDisplayMinimum(minimum, dimension);
}

int
IntParam::getDisplayMinimum(int dimension) const
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return 0;
    }
    return knob->getDisplayMinimum(dimension);
}

void
IntParam::setDisplayMaximum(int maximum,
                            int dimension)
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return;
    }
    knob->setDisplayMaximum(maximum, dimension);
}

int
IntParam::getDisplayMaximum(int dimension) const
{
    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return 0;
    }
    return knob->getDisplayMaximum(dimension);
}

void
IntParam::setDefaultInterpolation(KeyframeTypeEnum interpolation)
{
    setDefaultInterpolationOrRaise(knobOrRaise( _intKnob.lock() ), interpolation, "IntParam.setDefaultInterpolation()");
}

KeyframeTypeEnum
IntParam::getDefaultInterpolation() const
{
    return defaultInterpolationOf( knobOrRaise( _intKnob.lock() ) );
}

int
IntParam::addAsDependencyOf(int fromExprDimension,
                            Param* param,
                            int thisDimension)
{
    _addAsDependencyOf(fromExprDimension, param, thisDimension);

    KnobIntPtr knob = knobOrRaise( _intKnob.lock() );
    if (!knob) {
        return 0;
    }
    return knob->getValue();
}

//////////// DoubleParam

DoubleParam::DoubleParam(const KnobDoublePtr& knob)
    : AnimatedParam( std::dynamic_pointer_cast<KnobI>(knob) )
    , _doubleKnob(knob)
{
}

DoubleParam::~DoubleParam()
{
}

double
DoubleParam::get() const
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if (!knob) {
        return 0.;
    }
    return knob->getValue(0);
}

Double2DTuple
Double2DParam::get() const
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    Double2DTuple ret = {0., 0.};
    if (!knob) {
        return ret;
    }

    // all the dimensions, none half set by another thread
    knob->readDimensionsAsOne([&]() {
        ret.x = knob->getValue(0);
        ret.y = knob->getValue(1);
    });

    return ret;
}

Double3DTuple
Double3DParam::get() const
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    Double3DTuple ret = {0., 0., 0.};
    if (!knob) {
        return ret;
    }

    // all the dimensions, none half set by another thread
    knob->readDimensionsAsOne([&]() {
        ret.x = knob->getValue(0);
        ret.y = knob->getValue(1);
        ret.z = knob->getValue(2);
    });

    return ret;
}

double
DoubleParam::get(double frame) const
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if (!knob) {
        return 0.;
    }
    return knob->getValueAtTime(frame, 0);
}

Double2DTuple
Double2DParam::get(double frame) const
{
    Double2DTuple ret = {0., 0.};
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if (!knob) {
        return ret;
    }

    // all the dimensions, none half set by another thread
    knob->readDimensionsAsOne([&]() {
        ret.x = knob->getValueAtTime(frame, 0);
        ret.y = knob->getValueAtTime(frame, 1);
    });

    return ret;
}

Double3DTuple
Double3DParam::get(double frame) const
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    Double3DTuple ret = {0., 0., 0.};
    if (!knob) {
        return ret;
    }

    // all the dimensions, none half set by another thread
    knob->readDimensionsAsOne([&]() {
        ret.x = knob->getValueAtTime(frame, 0);
        ret.y = knob->getValueAtTime(frame, 1);
        ret.z = knob->getValueAtTime(frame, 2);
    });

    return ret;
}

void
DoubleParam::set(double x)
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if (!knob) {
        return;
    }
    recordForUndoGroup(knob);
    knob->setValue(x, ViewSpec::current(), 0);
}

void
Double2DParam::set(double x,
                   double y)
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if (!knob) {
        return;
    }

    recordForUndoGroup(knob);
    knob->setValues(x, y, ViewSpec::current(), eValueChangedReasonNatronInternalEdited);
}

void
Double3DParam::set(double x,
                   double y,
                   double z)
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if (!knob) {
        return;
    }

    recordForUndoGroup(knob);
    knob->setValues(x, y, z, ViewSpec::current(), eValueChangedReasonNatronInternalEdited);
}

void
DoubleParam::set(double x,
                 double frame)
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if (!knob) {
        return;
    }
    recordForUndoGroup(knob);
    return knob->setValueAtTime(frame, x, ViewSpec::current(), 0);
}

void
Double2DParam::set(double x,
                   double y,
                   double frame)
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if (!knob) {
        return;
    }

    recordForUndoGroup(knob);
    knob->setValuesAtTime(frame, x, y, ViewSpec::current(), eValueChangedReasonNatronInternalEdited);
}

void
Double2DParam::setUsePointInteract(bool use)
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if (!knob) {
        return;
    }
    return knob->setHasHostOverlayHandle(use);
}


void
Double2DParam::setCanAutoFoldDimensions(bool can)
{
    std::shared_ptr<KnobDouble> knob = knobOrRaise( _doubleKnob.lock() );
    if (!knob) {
        return;
    }
    return knob->setCanAutoFoldDimensions(can);
}


void
Double3DParam::set(double x,
                   double y,
                   double z,
                   double frame)
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if (!knob) {
        return;
    }

    recordForUndoGroup(knob);
    knob->setValuesAtTime(frame, x, y, z, ViewSpec::current(), eValueChangedReasonNatronInternalEdited);
}

double
DoubleParam::getValue(int dimension) const
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if (!knob) {
        return 0.;
    }
    return knob->getValue(dimension);
}

void
DoubleParam::setValue(double value,
                      int dimension)
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if (!knob) {
        return;
    }
    recordForUndoGroup(knob);
    knob->setValue(value, ViewSpec::current(), dimension);
}

double
DoubleParam::getValueAtTime(double time,
                            int dimension) const
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if (!knob) {
        return 0.;
    }
    return knob->getValueAtTime(time, dimension);
}

void
DoubleParam::setValueAtTime(double value,
                            double time,
                            int dimension)
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if (!knob) {
        return;
    }
    recordForUndoGroup(knob);
    return knob->setValueAtTime(time, value, ViewSpec::current(), dimension);
}

void
DoubleParam::setDefaultValue(double value,
                             int dimension)
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return;
    }
    recordSetByProjectScript(knob, AppInstance::eKnobSetByScriptDefault);
    knob->setDefaultValueWithoutApplying(value, dimension);
}

double
DoubleParam::getDefaultValue(int dimension) const
{
    return defaultValueOf<double>(knobOrRaise( _doubleKnob.lock() ), dimension);
}

void
DoubleParam::restoreDefaultValue(int dimension)
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return;
    }
    recordForUndoGroup(knob);
    knob->resetToDefaultValueWithoutSecretNessAndEnabledNess(dimension);
}

void
DoubleParam::setValueIsNormalized(ValueIsNormalizedEnum state,
                                  int dimension)
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    // only a user param, as setMaximum(): the OFX conversion of a plug-in's param relies on its normalisation, and a
    // project saves it only for user params
    if ( !hasDimension(knob, dimension) || !knob->isUserKnob() ) {
        return;
    }
    knob->setValueIsNormalized(dimension, state);
}

ValueIsNormalizedEnum
DoubleParam::getValueIsNormalized(int dimension) const
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return eValueIsNormalizedNone;
    }

    return knob->getValueIsNormalized(dimension);
}

void
DoubleParam::setDefaultValueIsNormalized(ValueIsNormalizedEnum axis,
                                         int dimension)
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    // only a user param, as setValueIsNormalized()
    if ( !hasDimension(knob, dimension) || !knob->isUserKnob() ) {
        return;
    }
    knob->setDefaultValueIsNormalized(dimension, axis);
}

ValueIsNormalizedEnum
DoubleParam::getDefaultValueIsNormalized(int dimension) const
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return eValueIsNormalizedNone;
    }

    return knob->getDefaultValueIsNormalized(dimension);
}

void
DoubleParam::setMinimum(double minimum,
                        int dimension)
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return;
    }
    knob->setMinimum(minimum, dimension);
}

double
DoubleParam::getMinimum(int dimension) const
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return 0.;
    }
    return knob->getMinimum(dimension);
}

void
DoubleParam::setMaximum(double maximum,
                        int dimension)
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if ( !hasDimension(knob, dimension) || !knob->isUserKnob() ) {
        return;
    }
    knob->setMaximum(maximum, dimension);
}

double
DoubleParam::getMaximum(int dimension) const
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return 0.;
    }
    return knob->getMaximum(dimension);
}

void
DoubleParam::setDisplayMinimum(double minimum,
                               int dimension)
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if ( !hasDimension(knob, dimension) || !knob->isUserKnob() ) {
        return;
    }
    knob->setDisplayMinimum(minimum, dimension);
}

double
DoubleParam::getDisplayMinimum(int dimension) const
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return 0.;
    }
    return knob->getDisplayMinimum(dimension);
}

void
DoubleParam::setDisplayMaximum(double maximum,
                               int dimension)
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return;
    }
    return knob->setDisplayMaximum(maximum, dimension);
}

double
DoubleParam::getDisplayMaximum(int dimension) const
{
    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return 0.;
    }
    return knob->getDisplayMaximum(dimension);
}

void
DoubleParam::setDefaultInterpolation(KeyframeTypeEnum interpolation)
{
    setDefaultInterpolationOrRaise(knobOrRaise( _doubleKnob.lock() ), interpolation, "DoubleParam.setDefaultInterpolation()");
}

KeyframeTypeEnum
DoubleParam::getDefaultInterpolation() const
{
    return defaultInterpolationOf( knobOrRaise( _doubleKnob.lock() ) );
}

double
DoubleParam::addAsDependencyOf(int fromExprDimension,
                               Param* param,
                               int thisDimension)
{
    _addAsDependencyOf(fromExprDimension, param, thisDimension);

    KnobDoublePtr knob = knobOrRaise( _doubleKnob.lock() );
    if (!knob) {
        return 0.;
    }
    return knob->getValue();
}

////////ColorParam

ColorParam::ColorParam(const KnobColorPtr& knob)
    : AnimatedParam( std::dynamic_pointer_cast<KnobI>(knob) )
    , _colorKnob(knob)
{
}

ColorParam::~ColorParam()
{
}

ColorTuple
ColorParam::get() const
{
    ColorTuple ret = {0., 0., 0., 0.};
    KnobColorPtr knob = knobOrRaise( _colorKnob.lock() );
    if (!knob) {
        return ret;
    }
    // all the dimensions, none half set by another thread
    knob->readDimensionsAsOne([&]() {
        ret.r = knob->getValue(0);
        ret.g = knob->getValue(1);
        ret.b = knob->getValue(2);
        ret.a = knob->getDimension() == 4 ? knob->getValue(3) : 1.;
    });

    return ret;
}

ColorTuple
ColorParam::get(double frame) const
{
    ColorTuple ret = {0., 0., 0., 0.};
    KnobColorPtr knob = knobOrRaise( _colorKnob.lock() );
    if (!knob) {
        return ret;
    }
    // all the dimensions, none half set by another thread
    knob->readDimensionsAsOne([&]() {
        ret.r = knob->getValueAtTime(frame, 0);
        ret.g = knob->getValueAtTime(frame, 1);
        ret.b = knob->getValueAtTime(frame, 2);
        ret.a = knob->getDimension() == 4 ? knob->getValueAtTime(frame, 3) : 1.;
    });

    return ret;
}

void
ColorParam::set(double r,
                double g,
                double b,
                double a)
{
    KnobColorPtr knob = knobOrRaise( _colorKnob.lock() );
    if (!knob) {
        return;
    }
    const KnobChanges_RAII changes( knob->getHolder() );
    KnobDimensionsChange_RAII change(knob); // one change of the parameter
    recordForUndoGroup(knob);
    knob->setValue(r, ViewSpec::current(), 0);
    recordForUndoGroup(knob);
    knob->setValue(g, ViewSpec::current(), 1);
    recordForUndoGroup(knob);
    knob->setValue(b, ViewSpec::current(), 2);
    if (knob->getDimension() == 4) {
        recordForUndoGroup(knob);
        knob->setValue(a, ViewSpec::current(), 3);
    }
    change.end();
}

void
ColorParam::set(double r,
                double g,
                double b,
                double a,
                double frame)
{
    KnobColorPtr knob = knobOrRaise( _colorKnob.lock() );
    if (!knob) {
        return;
    }
    const KnobChanges_RAII changes( knob->getHolder() );
    KnobDimensionsChange_RAII change(knob); // one change of the parameter
    recordForUndoGroup(knob);
    knob->setValueAtTime(frame, r, ViewSpec::current(), 0);
    recordForUndoGroup(knob);
    knob->setValueAtTime(frame, g, ViewSpec::current(), 1);
    int dims = knob->getDimension();
    recordForUndoGroup(knob);
    knob->setValueAtTime(frame, b, ViewSpec::current(), 2);
    if (dims == 4) {
        recordForUndoGroup(knob);
        knob->setValueAtTime(frame, a, ViewSpec::current(), 3);
    }
    change.end();
}

double
ColorParam::getValue(int dimension) const
{
    KnobColorPtr knob = knobOrRaise( _colorKnob.lock() );
    if (!knob) {
        return 0.;
    }
    return knob->getValue(dimension);
}

void
ColorParam::setValue(double value,
                     int dimension)
{
    KnobColorPtr knob = knobOrRaise( _colorKnob.lock() );
    if (!knob) {
        return;
    }
    recordForUndoGroup(knob);
    knob->setValue(value, ViewSpec::current(), dimension);
}

double
ColorParam::getValueAtTime(double time,
                           int dimension) const
{
    KnobColorPtr knob = knobOrRaise( _colorKnob.lock() );
    if (!knob) {
        return 0.;
    }
    return knob->getValueAtTime(time, dimension);
}

void
ColorParam::setValueAtTime(double value,
                           double time,
                           int dimension)
{
    KnobColorPtr knob = knobOrRaise( _colorKnob.lock() );
    if (!knob) {
        return;
    }
    recordForUndoGroup(knob);
    knob->setValueAtTime(time, value, ViewSpec::current(), dimension);
}

void
ColorParam::setDefaultValue(double value,
                            int dimension)
{
    KnobColorPtr knob = knobOrRaise( _colorKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return;
    }
    recordSetByProjectScript(knob, AppInstance::eKnobSetByScriptDefault);
    knob->setDefaultValueWithoutApplying(value, dimension);
}

double
ColorParam::getDefaultValue(int dimension) const
{
    return defaultValueOf<double>(knobOrRaise( _colorKnob.lock() ), dimension);
}

void
ColorParam::restoreDefaultValue(int dimension)
{
    KnobColorPtr knob = knobOrRaise( _colorKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return;
    }
    recordForUndoGroup(knob);
    knob->resetToDefaultValueWithoutSecretNessAndEnabledNess(dimension);
}

void
ColorParam::setMinimum(double minimum,
                       int dimension)
{
    KnobColorPtr knob = knobOrRaise( _colorKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return;
    }
    knob->setMinimum(minimum, dimension);
}

double
ColorParam::getMinimum(int dimension) const
{
    KnobColorPtr knob = knobOrRaise( _colorKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return 0.;
    }
    return knob->getMinimum(dimension);
}

void
ColorParam::setMaximum(double maximum,
                       int dimension)
{
    KnobColorPtr knob = knobOrRaise( _colorKnob.lock() );
    if ( !hasDimension(knob, dimension) || !knob->isUserKnob() ) {
        return;
    }
    knob->setMaximum(maximum, dimension);
}

double
ColorParam::getMaximum(int dimension) const
{
    KnobColorPtr knob = knobOrRaise( _colorKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return 0.;
    }
    return knob->getMaximum(dimension);
}

void
ColorParam::setDisplayMinimum(double minimum,
                              int dimension)
{
    KnobColorPtr knob = knobOrRaise( _colorKnob.lock() );
    if ( !hasDimension(knob, dimension) || !knob->isUserKnob() ) {
        return;
    }
    knob->setDisplayMinimum(minimum, dimension);
}

double
ColorParam::getDisplayMinimum(int dimension) const
{
    KnobColorPtr knob = knobOrRaise( _colorKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return 0.;
    }
    return knob->getDisplayMinimum(dimension);
}

void
ColorParam::setDisplayMaximum(double maximum,
                              int dimension)
{
    KnobColorPtr knob = knobOrRaise( _colorKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return;
    }
    knob->setDisplayMaximum(maximum, dimension);
}

double
ColorParam::getDisplayMaximum(int dimension) const
{
    KnobColorPtr knob = knobOrRaise( _colorKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return 0.;
    }
    return knob->getDisplayMaximum(dimension);
}

void
ColorParam::setDefaultInterpolation(KeyframeTypeEnum interpolation)
{
    setDefaultInterpolationOrRaise(knobOrRaise( _colorKnob.lock() ), interpolation, "ColorParam.setDefaultInterpolation()");
}

KeyframeTypeEnum
ColorParam::getDefaultInterpolation() const
{
    return defaultInterpolationOf( knobOrRaise( _colorKnob.lock() ) );
}

double
ColorParam::addAsDependencyOf(int fromExprDimension,
                              Param* param,
                              int thisDimension)
{
    _addAsDependencyOf(fromExprDimension, param, thisDimension);

    KnobColorPtr knob = knobOrRaise( _colorKnob.lock() );
    if (!knob) {
        return 0.;
    }
    return knob->getValue();
}

//////////////// ChoiceParam

// A StrChoice param (OFX 1.5) has an option ID as its value, which a plug-in may move to another index in a new
// version: function, which returns the index, is deprecated for it (it is the API of Natron 2.5, so it stays), with a
// FutureWarning, which Python shows once per calling line by default, in PyPlugs and callbacks too (a
// DeprecationWarning is only shown in __main__: the Script Editor, a script run by NatronRenderer). Expressions keep
// reading the index without one.
static void
warnIndexOfStrChoice(const KnobChoicePtr& knob,
                     const char* function)
{
    // (C++ callers, e.g. the tests, don't hold the GIL)
    if ( !knob || (knob->getOptionRestoration() != KnobChoice::eOptionRestorationExactIDOrDefault) ||
         KnobHelper::isEvaluatingExpression() || !PyGILState_Check() ) {
        return;
    }
    const std::string message = std::string("ChoiceParam.") + function + "() returns the index of the option of the StrChoice "
                                            "parameter " + knob->getName() + ", which may change when the plug-in changes its options: "
                                            "use getValueID() or getValueIDAtTime(), which return the option ID";
    // an error if the warnings are errors (python -W error): the calling Python code gets it
    ignore_result( PyErr_WarnEx(PyExc_FutureWarning, message.c_str(), 1) );
}

ChoiceParam::ChoiceParam(const KnobChoicePtr& knob)
    : AnimatedParam( std::dynamic_pointer_cast<KnobI>(knob) )
    , _choiceKnob(knob)
{
}

ChoiceParam::~ChoiceParam()
{
}

int
ChoiceParam::get() const
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if (!knob) {
        return 0;
    }
    warnIndexOfStrChoice(knob, "get");
    return knob->getValue(0);
}

int
ChoiceParam::get(double frame) const
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if (!knob) {
        return 0;
    }
    warnIndexOfStrChoice(knob, "get");
    return knob->getValueAtTime(frame, 0);
}

// A script chose the option index of knob (-1: none), which may not have changed its value: tell the node (a mask
// channel of a project of Natron 2.5, Node::onMaskChannelChosenByScript())
static void
notifyChosenByScript(const KnobChoicePtr& knob,
                     int index)
{
    const EffectInstance* effect = dynamic_cast<const EffectInstance*>( knob->getHolder() );
    const NodePtr node = effect ? effect->getNode() : NodePtr();

    if (node) {
        node->onMaskChannelChosenByScript(knob, index);
    }
}

void
ChoiceParam::set(int x)
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if (!knob) {
        return;
    }
    recordForUndoGroup(knob);
    knob->setValue(x, ViewSpec::current(), 0);
    notifyChosenByScript(knob, x);
}

void
ChoiceParam::set(int x,
                 double frame)
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if (!knob) {
        return;
    }
    recordForUndoGroup(knob);
    knob->setValueAtTime(frame, x, ViewSpec::current(), 0);
    notifyChosenByScript(knob, x);
}

void
ChoiceParam::set(const QString& label,
                 int dimension)
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if (!knob) {
        return;
    }
    std::string choiceID = label.toStdString();
    // the parameters of a Roto shape (Bezier.getCompositingOperatorParam()) have no holder
    KnobHolder* holder = knob->getHolder();
    AppInstancePtr app = holder ? holder->getApp() : AppInstancePtr();
    if (app && app->isCreatingPythonGroup()) {
        // Before Natron 2.2.3, all dynamic choice parameters for multiplane had a string parameter.
        // The string parameter had the same name as the choice parameter plus "Choice" appended.
        // If we found such a parameter, retrieve the string from it.
        filterKnobChoiceOptionCompat(std::string(), -1, -1, -1, -1, -1, knob->getName(), &choiceID);
    }
    recordForUndoGroup(knob);
    if ( app && app->isCreatingPythonGroup() && (knob->getOptionRestoration() == KnobChoice::eOptionRestorationExactIDOrDefault) &&
         !choiceID.empty() && ( knob->getEntryID_mt_safe( knob->matchOption_mt_safe(choiceID) ) != choiceID ) ) {
        // A PyPlug or a Python project of Natron 2.2 or older set the label of the option, not its enum: the only
        // option with that label, before an enum that differs from it by letter case only, as the .ntp loader does
        // (Node::loadKnob(), KnobChoice::uniqueLabelIndex_mt_safe())
        const int index = knob->uniqueLabelIndex_mt_safe(choiceID);
        if (index >= 0) {
            knob->setValue(index, ViewSpec::current(), dimension);
            notifyChosenByScript(knob, index);

            return;
        }
    }
    KnobHelper::ValueChangedReturnCodeEnum s = knob->setValueFromID(choiceID, dimension);

    Q_UNUSED(s);
    notifyChosenByScript( knob, knob->matchOption_mt_safe(choiceID) );
    // (the active entry is the one of the first dimension)
    if ( app && app->isCreatingPythonGroup() && (dimension == 0) &&
         ( (knob->getOptionRestoration() == KnobChoice::eOptionRestorationMatch) ||
           // a menu without option IDs, which the plug-in may build later (e.g. from its inputs): fixed until then
           (knob->getOptionRestoration() == KnobChoice::eOptionRestorationSavedIndex) ) &&
         ( KnobChoice::choiceMatch(choiceID, knob->getEntries_mt_safe(), 0) < 0 ) ) {
        // A PyPlug or a Python project file: the option may not exist yet, e.g. a layer of an input that is
        // connected later. Keep it, as the .ntp loader does (KnobChoice::choiceRestoration()), with the default
        // value meanwhile if the value is not an option: it is selected when the options are refreshed
        // (KnobChoice::findAndSetOldChoice()); a menu without option IDs whose options stay those of the describe
        // keeps the option at its index (#3038). The options of a StrChoice param are fixed by the plug-in: an
        // option that it removed leaves the value unchanged. A PyPlug or a toolset, whose nodes get other inputs in each
        // project (and one of Natron 2.5, which carries no version when written by hand), gets what Natron 2.5
        // rendered, as a project of Natron 2.5 does (Node::loadKnob()): the option is not appended, which would fail
        // the render of a layer that the input lacks, and the value stays; the option found later is selected. So
        // does a script that loadPythonScript() runs, as in Natron 2.5. A Python project, a file of Natron 2.6,
        // appends it, as its .ntp load does.
        const bool natron25Restore = app->isCreatingPyPlug() || !app->getProject()->isRunningPythonProjectScript();
        if (natron25Restore) {
            knob->setKeepsValueOfMissingOption(true);
        }
        knob->setMissingOptionFromScript(ChoiceOption(choiceID), !natron25Restore);
    }
    if ( (knob->getOptionRestoration() == KnobChoice::eOptionRestorationExactIDOrDefault) && !knob->hasOption_mt_safe(choiceID) ) {
        // a StrChoice param matches its enums (KnobChoice::matchOption_mt_safe()): say that an enum that it doesn't have changed nothing
        warnUnknownOption( knob, QString::fromUtf8( choiceID.c_str() ) );
    }
}

int
ChoiceParam::getValue(int dimension) const
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if (!knob) {
        return 0;
    }
    warnIndexOfStrChoice(knob, "getValue");
    return knob->getValue(dimension);
}

void
ChoiceParam::setValue(int value,
                      int dimension)
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if (!knob) {
        return;
    }
    recordForUndoGroup(knob);
    knob->setValue(value, ViewSpec::current(), dimension);
    notifyChosenByScript(knob, value);
}

int
ChoiceParam::optionIndex(const KnobChoicePtr& knob,
                         const QString& option)
{
    const std::string s = option.toStdString();
    // the option as set() and the .ntp loader match it; for a StrChoice param (the option ID, exactly or by letter
    // case), else the label (which may change in another version of the plug-in), exactly, if only one option has it,
    // as set() and the .ntp loader find a label (KnobChoice::uniqueLabelIndex_mt_safe())
    const int index = knob->matchOption_mt_safe(s);
    if ( (index >= 0) || (knob->getOptionRestoration() != KnobChoice::eOptionRestorationExactIDOrDefault) ) {
        return index;
    }

    return knob->uniqueLabelIndex_mt_safe(s);
}

void
ChoiceParam::warnUnknownOption(const KnobChoicePtr& knob,
                               const QString& option)
{
    // naming the value (not the active entry, which may be an option that the plug-in removed, #2072)
    const int value = knob->getValue();
    const std::vector<ChoiceOption> entries = knob->getEntries_mt_safe(); // (one read: getEntry() throws)
    const ChoiceOption used = ( (value >= 0) && ( value < (int)entries.size() ) ) ? entries[value] : ChoiceOption();

    knob->warnMissingOption(option.toStdString(), KnobChoice::eMissingOptionUnchanged, used);
}

void
ChoiceParam::setValue(const QString& option)
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if (!knob) {
        return;
    }
    if (knob->getOptionRestoration() != KnobChoice::eOptionRestorationExactIDOrDefault) {
        set(option);

        return;
    }
    const int index = optionIndex(knob, option);
    if (index < 0) {
        warnUnknownOption(knob, option);

        return;
    }
    recordForUndoGroup(knob);
    knob->setValue(index, ViewSpec::current(), 0);
    notifyChosenByScript(knob, index);
}

int
ChoiceParam::getValueAtTime(double time,
                            int dimension) const
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if (!knob) {
        return 0;
    }
    warnIndexOfStrChoice(knob, "getValueAtTime");
    return knob->getValueAtTime(time, dimension);
}

void
ChoiceParam::setValueAtTime(const QString& option,
                            double time,
                            int dimension)
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return;
    }
    const int index = optionIndex(knob, option);
    if (index < 0) {
        // the parameters of a Roto shape (Bezier.getCompositingOperatorParam()) have no holder
        KnobHolder* holder = knob->getHolder();
        AppInstancePtr app = holder ? holder->getApp() : AppInstancePtr();
        // the menus whose keyframes the export writes by ID
        const bool knownOptions = knob->hasKnownOptions();
        // a label that several options have is not a removed option: refused, as setValue() refuses it (no keyframe
        // that would keep the label as its option ID)
        const std::string optionString = option.toStdString();
        const std::vector<ChoiceOption> entries = knob->getEntries_mt_safe();
        const bool isLabel = std::any_of( entries.begin(), entries.end(), [&optionString](const ChoiceOption& o) {
            return o.label == optionString;
        } );
        if ( app && knownOptions && !isLabel && ( app->isCreatingPythonGroup() || app->getProject()->keepsKeysOfNonAnimatingKnobs() ) ) {
            // A PyPlug or a Python project file, with an option that the plug-in removed from a menu whose options it
            // doesn't change (a StrChoice param, a menu with option IDs and fixed options, whose keyframes the export
            // writes by ID): the keyframe gets the default and keeps the option, as in a .ntp project whose saved
            // index is not an option (KnobChoice::restoreKeyframeOptions(); a script gives no saved index, and Natron's
            // export writes a keyframe of a menu with fixed options whose option is missing by its index)
            recordForUndoGroup(knob);
            knob->setKeyframeOfMissingOption(time, dimension, optionString);

            return;
        }
        warnUnknownOption(knob, option);

        return;
    }
    recordForUndoGroup(knob);
    knob->setValueAtTime(time, index, ViewSpec::current(), dimension);
    notifyChosenByScript(knob, index);
}

QString
ChoiceParam::getValueID(int dimension) const
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return QString();
    }

    return QString::fromUtf8( knob->getEntryID_mt_safe( knob->getValue(dimension) ).c_str() );
}

QString
ChoiceParam::getValueIDAtTime(double time,
                              int dimension) const
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return QString();
    }

    return QString::fromUtf8( knob->getEntryID_mt_safe( knob->getValueAtTime(time, dimension) ).c_str() );
}

void
ChoiceParam::setValueAtTime(int value,
                            double time,
                            int dimension)
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if (!knob) {
        return;
    }
    recordForUndoGroup(knob);
    knob->setValueAtTime(time, value, ViewSpec::current(), dimension);
    // A PyPlug or a Python project file, on a node whose input is not connected yet (a script connects the nodes
    // after it sets their values): the index is that of the options for the connected inputs, which a layer menu
    // doesn't have yet, so the keyframe keeps it when they come, as in Natron 2.5, not the option at it now.
    KnobHolder* holder = knob->getHolder();
    AppInstancePtr app = holder ? holder->getApp() : AppInstancePtr();
    if ( app && ( app->isCreatingPythonGroup() || app->getProject()->keepsKeysOfNonAnimatingKnobs() ) &&
         (knob->getOptionRestoration() != KnobChoice::eOptionRestorationIndex) && knob->hasUnconnectedInput() ) {
        knob->keepKeyframeIndex(dimension, time);
    }
    notifyChosenByScript(knob, value);
}

void
ChoiceParam::setDefaultValue(int value,
                             int dimension)
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return;
    }
    recordSetByProjectScript(knob, AppInstance::eKnobSetByScriptDefault);
    knob->setDefaultValueWithoutApplying(value, dimension);
}

void
ChoiceParam::setDefaultValue(const QString& value)
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if (!knob) {
        return;
    }
    // An option that the menu doesn't have (e.g. a colorspace of another OCIO config, in a Python project): the
    // default is unchanged, as ChoiceParam.set() keeps the value. The C++ exception must not go through the Python
    // interpreter, which would stop the script (the whole project, while a Python project loads).
    try {
        recordSetByProjectScript(knob, AppInstance::eKnobSetByScriptDefault);
        knob->setDefaultValueFromIDWithoutApplying( value.toStdString() );
    } catch (const std::runtime_error&) {
        KnobHolder* holder = knob->getHolder();
        AppInstancePtr app = holder ? holder->getApp() : AppInstancePtr();
        std::string name = knob->getName();
        EffectInstance* effect = dynamic_cast<EffectInstance*>(holder);
        if ( effect && effect->getNode() ) {
            name = effect->getNode()->getFullyQualifiedName() + '.' + name;
        }
        const std::string message = QString::fromUtf8("setDefaultValue(): %1 has no option %2, its default is unchanged")
                                    .arg( QString::fromUtf8( name.c_str() ), value ).toStdString();
        if (app) {
            app->appendPlainTextToScriptEditor(message);
        } else {
            std::cerr << message << std::endl;
        }
    }
}

int
ChoiceParam::getDefaultValue(int dimension) const
{
    return defaultValueOf<int>(knobOrRaise( _choiceKnob.lock() ), dimension);
}

void
ChoiceParam::restoreDefaultValue(int dimension)
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if ( !hasDimension(knob, dimension) ) {
        return;
    }
    recordForUndoGroup(knob);
    knob->resetToDefaultValueWithoutSecretNessAndEnabledNess(dimension);
}

void
ChoiceParam::addOption(const QString& option,
                       const QString& help)
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );

    if ( !knob || !knob->isUserKnob() ) {
        return;
    }

    ChoiceOption opt(option.toStdString(), "", help.toStdString());
    knob->appendChoice(opt);
}

void
ChoiceParam::setOptions(const std::list<std::pair<QString, QString> >& options)
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );

    if ( !knob || !knob->isUserKnob() ) {
        return;
    }

    std::vector<ChoiceOption> entries;
    for (std::list<std::pair<QString, QString> >::const_iterator it = options.begin(); it != options.end(); ++it) {
        entries.push_back( ChoiceOption(it->first.toStdString(), "", it->second.toStdString()));
    }
    knob->populateChoices(entries);
}

QString
ChoiceParam::getOption(int index) const
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if (!knob) {
        return QString();
    }
    std::vector<ChoiceOption> entries = knob->getEntries_mt_safe();

    if ( (index < 0) || ( index >= (int)entries.size() ) ) {
        return QString();
    }

    return QString::fromUtf8( entries[index].id.c_str() );
}

int
ChoiceParam::getNumOptions() const
{
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if (!knob) {
        return 0;
    }
    return knob->getNumEntries();
}

QStringList
ChoiceParam::getOptions() const
{
    QStringList ret;
    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if (!knob) {
        return ret;
    }
    std::vector<ChoiceOption> entries = knob->getEntries_mt_safe();

    for (std::size_t i = 0; i < entries.size(); ++i) {
        ret.push_back( QString::fromUtf8( entries[i].id.c_str() ) );
    }

    return ret;
}

int
ChoiceParam::addAsDependencyOf(int fromExprDimension,
                               Param* param,
                               int thisDimension)
{
    _addAsDependencyOf(fromExprDimension, param, thisDimension);

    KnobChoicePtr knob = knobOrRaise( _choiceKnob.lock() );
    if (!knob) {
        return 0;
    }
    return knob->getValue();
}

////////////////BooleanParam


BooleanParam::BooleanParam(const KnobBoolPtr& knob)
    : AnimatedParam( std::dynamic_pointer_cast<KnobI>(knob) )
    , _boolKnob(knob)
{
}

BooleanParam::~BooleanParam()
{
}

bool
BooleanParam::get() const
{
    KnobBoolPtr knob = knobOrRaise( _boolKnob.lock() );
    if (!knob) {
        return false;
    }

    return knob->getValue(0);
}

bool
BooleanParam::get(double frame) const
{
    KnobBoolPtr knob = knobOrRaise( _boolKnob.lock() );
    if (!knob) {
        return false;
    }

    return knob->getValueAtTime(frame, 0);
}

void
BooleanParam::set(bool x)
{
    KnobBoolPtr knob = knobOrRaise( _boolKnob.lock() );
    if (!knob) {
        return;
    }

    recordForUndoGroup(knob);
    knob->setValue(x, ViewSpec::current(), 0);
}

void
BooleanParam::set(bool x,
                  double frame)
{
    KnobBoolPtr knob = knobOrRaise( _boolKnob.lock() );
    if (!knob) {
        return;
    }

    recordForUndoGroup(knob);
    knob->setValueAtTime(frame, x, ViewSpec::current(), 0);
}

bool
BooleanParam::getValue() const
{
    KnobBoolPtr knob = knobOrRaise( _boolKnob.lock() );
    if (!knob) {
        return false;
    }

    return knob->getValue(0);
}

void
BooleanParam::setValue(bool value)
{
    KnobBoolPtr knob = knobOrRaise( _boolKnob.lock() );
    if (!knob) {
        return;
    }

    recordForUndoGroup(knob);
    knob->setValue(value, ViewSpec::current(), 0);
}

bool
BooleanParam::getValueAtTime(double time) const
{
    KnobBoolPtr knob = knobOrRaise( _boolKnob.lock() );
    if (!knob) {
        return false;
    }

    return knob->getValueAtTime(time, 0);
}

void
BooleanParam::setValueAtTime(bool value,
                             double time)
{
    KnobBoolPtr knob = knobOrRaise( _boolKnob.lock() );
    if (!knob) {
        return;
    }

    recordForUndoGroup(knob);
    knob->setValueAtTime(time, value, ViewSpec::current(), 0);
}

void
BooleanParam::setDefaultValue(bool value)
{
    KnobBoolPtr knob = knobOrRaise( _boolKnob.lock() );
    if (!knob) {
        return;
    }

    recordSetByProjectScript(knob, AppInstance::eKnobSetByScriptDefault);
    knob->setDefaultValueWithoutApplying(value, 0);
}

bool
BooleanParam::getDefaultValue() const
{
    KnobBoolPtr knob = knobOrRaise( _boolKnob.lock() );
    if (!knob) {
        return false;
    }

    return knob->getDefaultValues_mt_safe()[0];
}

void
BooleanParam::restoreDefaultValue()
{
    KnobBoolPtr knob = knobOrRaise( _boolKnob.lock() );
    if (!knob) {
        return;
    }

    recordForUndoGroup(knob);
    knob->resetToDefaultValueWithoutSecretNessAndEnabledNess(0);
}

bool
BooleanParam::addAsDependencyOf(int fromExprDimension,
                                Param* param,
                                int thisDimension)
{
    _addAsDependencyOf(fromExprDimension, param, thisDimension);

    KnobBoolPtr knob = knobOrRaise( _boolKnob.lock() );
    if (!knob) {
        return false;
    }

    return knob->getValue();
}

////////////// StringParamBase


StringParamBase::StringParamBase(const KnobStringBasePtr& knob)
    : AnimatedParam( std::dynamic_pointer_cast<KnobI>(knob) )
    , _stringKnob(knob)
{
}

StringParamBase::~StringParamBase()
{
}

QString
StringParamBase::get() const
{
    KnobStringBasePtr knob = knobOrRaise( _stringKnob.lock() );
    if (!knob) {
        return QString();
    }

    return QString::fromUtf8( knob->getValue(0).c_str() );
}

QString
StringParamBase::get(double frame) const
{
    KnobStringBasePtr knob = knobOrRaise( _stringKnob.lock() );
    if (!knob) {
        return QString();
    }

    return QString::fromUtf8( knob->getValueAtTime(frame, 0).c_str() );
}

// A file parameter refuses a path that uses [Project] before the project is saved, when [Project] has no value
// (#1539): it raises ValueError and returns false. Not while Natron itself runs Python to create nodes: the script of a
// PyPlug (also pasted or duplicated) or of a project being loaded sets the values it was saved with.
static bool
checkProjectPathIsSet(const KnobStringBasePtr& knob,
                      const QString& value)
{
    if ( !std::dynamic_pointer_cast<KnobFile>(knob) && !std::dynamic_pointer_cast<KnobOutputFile>(knob) ) {
        return true;
    }
    KnobHolder* holder = knob->getHolder();
    AppInstancePtr app = holder ? holder->getApp() : AppInstancePtr();
    const std::string path = value.toStdString();
    if ( !app || app->isCreatingPythonGroup() || app->getProject()->isLoadingProject() ||
         !app->getProject()->usesUnsetProjectPath(path) ) {
        return true;
    }
    PyErr_SetString( PyExc_ValueError, Project::unsetProjectPathMessage(path).toStdString().c_str() );

    return false;
}

// A table parameter (the project's paths, views and layers, a multi-path parameter) refuses a value that is not a
// table, which its readers can't decode, and so does a string parameter whose KnobString::getValueError() says that the
// value is wrong (a GPU API order): it raises ValueError and returns false (#3136). The script of a PyPlug being
// created, and a project being loaded, set the value they have, as Natron 2.5 did, with a warning: a .ntp load
// (isLoadingProject()), and the script of a project saved as Python, which may write such a value back and would no
// longer open (it runs as a Python group, isCreatingPythonGroup(), see AppInstance::runPythonProjectScript()). Then
// the checks of checkProjectPathIsSet().
static bool
checkValueFromScript(const KnobStringBasePtr& knob,
                     const QString& value)
{
    KnobTable* table = dynamic_cast<KnobTable*>( knob.get() );
    KnobPath* path = dynamic_cast<KnobPath*>(table);
    KnobString* isString = dynamic_cast<KnobString*>( knob.get() );
    if ( ( table && ( !path || path->isMultiPath() ) ) || isString ) {
        std::list<std::vector<std::string> > rows;
        try {
            if (isString) {
                const std::string error = isString->getValueError( value.toStdString() );
                if ( !error.empty() ) {
                    throw std::invalid_argument(knob->getName() + ": " + error);
                }
            } else {
                table->decodeFromKnobTableFormat(value.toStdString(), &rows);
            }
        } catch (const std::exception& e) {
            KnobHolder* holder = knob->getHolder();
            AppInstancePtr app = holder ? holder->getApp() : AppInstancePtr();
            if ( !app || ( !app->isCreatingPythonGroup() && !app->getProject()->isLoadingProject() ) ) {
                PyErr_SetString( PyExc_ValueError, e.what() );

                return false;
            }
            std::string name = knob->getName();
            EffectInstance* effect = dynamic_cast<EffectInstance*>(holder);
            if ( effect && effect->getNode() ) {
                name = effect->getNode()->getFullyQualifiedName() + '.' + name;
            }
            app->appendPlainTextToScriptEditor( QString::fromUtf8("Warning: %1: %2; the value is set as the script has it")
                                                .arg( QString::fromUtf8( name.c_str() ), QString::fromUtf8( e.what() ) ).toStdString() );
        }
    }

    return checkProjectPathIsSet(knob, value);
}

// Sets the value of knob. A text that the Python API sets, as a callback (KnobString::isCallbackNameOnly()), runs as in
// Natron 2.5, unless the script of a file that Natron 2.6 or later saved is running (a PyPlug that it exported, a
// Python project). The stricter rule is set before the text changes and the looser one only after, so that no thread
// that reads the callback ever sees a text with a looser rule than its own.
static void
setValueFromScript(const KnobStringBasePtr& knob,
                   const std::string& value)
{
    KnobString* isString = dynamic_cast<KnobString*>( knob.get() );
    KnobHolder* holder = isString ? isString->getHolder() : 0;
    AppInstancePtr app = holder ? holder->getApp() : AppInstancePtr();
    const bool nameOnly = app && app->isRunningScriptOfNatron26File();

    if (isString && nameOnly) {
        isString->setCallbackNameOnly(true);
    }
    knob->setValue(value, ViewSpec::current(), 0);
    if (isString && !nameOnly) {
        isString->setCallbackNameOnly(false);
    }
}

void
StringParamBase::set(const QString& x)
{
    KnobStringBasePtr knob = knobOrRaise( _stringKnob.lock() );
    if (!knob) {
        return;
    }

    if ( !checkValueFromScript(knob, x) ) {
        return;
    }
    recordForUndoGroup(knob);
    setValueFromScript( knob, x.toStdString() );
}

void
StringParamBase::set(const QString& x,
                     double frame)
{
    KnobStringBasePtr knob = knobOrRaise( _stringKnob.lock() );
    if (!knob) {
        return;
    }

    if ( !checkValueFromScript(knob, x) ) {
        return;
    }
    recordForUndoGroup(knob);
    knob->setValueAtTime(frame, x.toStdString(), ViewSpec::current(), 0);
}

QString
StringParamBase::getValue() const
{
    KnobStringBasePtr knob = knobOrRaise( _stringKnob.lock() );
    if (!knob) {
        return QString();
    }

    return QString::fromUtf8( knob->getValue(0).c_str() );
}

void
StringParamBase::setValue(const QString& value)
{
    KnobStringBasePtr knob = knobOrRaise( _stringKnob.lock() );
    if (!knob) {
        return;
    }

    if ( !checkValueFromScript(knob, value) ) {
        return;
    }
    recordForUndoGroup(knob);
    setValueFromScript( knob, value.toStdString() );
}

QString
StringParamBase::getValueAtTime(double time) const
{
    KnobStringBasePtr knob = knobOrRaise( _stringKnob.lock() );
    if (!knob) {
        return QString();
    }

    return QString::fromUtf8( knob->getValueAtTime(time, 0).c_str() );
}

void
StringParamBase::setValueAtTime(const QString& value,
                                double time)
{
    KnobStringBasePtr knob = knobOrRaise( _stringKnob.lock() );
    if (!knob) {
        return;
    }

    if ( !checkValueFromScript(knob, value) ) {
        return;
    }
    recordForUndoGroup(knob);
    knob->setValueAtTime(time, value.toStdString(), ViewSpec::current(), 0);
}

void
StringParamBase::setDefaultValue(const QString& value)
{
    KnobStringBasePtr knob = knobOrRaise( _stringKnob.lock() );
    if (!knob) {
        return;
    }
    if ( !checkValueFromScript(knob, value) ) {
        return;
    }

    recordSetByProjectScript(knob, AppInstance::eKnobSetByScriptDefault);
    knob->setDefaultValueWithoutApplying(value.toStdString(), 0);
}

QString
StringParamBase::getDefaultValue() const
{
    KnobStringBasePtr knob = knobOrRaise( _stringKnob.lock() );
    if (!knob) {
        return QString();
    }

    return QString::fromUtf8( knob->getDefaultValues_mt_safe()[0].c_str() );
}

void
StringParamBase::restoreDefaultValue()
{
    KnobStringBasePtr knob = knobOrRaise( _stringKnob.lock() );
    if (!knob) {
        return;
    }

    recordForUndoGroup(knob);
    return knob->resetToDefaultValueWithoutSecretNessAndEnabledNess(0);
}

QString
StringParamBase::addAsDependencyOf(int fromExprDimension,
                                   Param* param,
                                   int thisDimension)
{
    _addAsDependencyOf(fromExprDimension, param, thisDimension);

    KnobStringBasePtr knob = knobOrRaise( _stringKnob.lock() );
    if (!knob) {
        return QString();
    }

    return QString::fromUtf8( knob->getValue().c_str() );
}

////////////////////StringParam

StringParam::StringParam(const KnobStringPtr& knob)
    : StringParamBase( std::dynamic_pointer_cast<KnobStringBase>(knob) )
    , _sKnob(knob)
{
}

StringParam::~StringParam()
{
}

void
StringParam::setType(StringParam::TypeEnum type)
{
    KnobStringPtr knob = knobOrRaise( _sKnob.lock() );

    if ( !knob || !knob->isUserKnob() ) {
        return;
    }
    switch (type) {
    case eStringTypeLabel:
        knob->setAsLabel();
        break;
    case eStringTypeMultiLine:
        knob->setAsMultiLine();
        break;
    case eStringTypeRichTextMultiLine:
        knob->setAsMultiLine();
        knob->setUsesRichText(true);
        break;
    case eStringTypeCustom:
        knob->setAsCustom();
        break;
    case eStringTypeDefault:
    default:
        break;
    }
}

/////////////////////FileParam

FileParam::FileParam(const KnobFilePtr& knob)
    : StringParamBase( std::dynamic_pointer_cast<KnobStringBase>(knob) )
    , _sKnob(knob)
{
}

FileParam::~FileParam()
{
}

void
FileParam::setSequenceEnabled(bool enabled)
{
    KnobFilePtr k = knobOrRaise( _sKnob.lock() );

    if ( !k || !k->isUserKnob() ) {
        return;
    }
    if (enabled) {
        k->setAsInputImage();
    }
}

void
FileParam::openFile()
{
    KnobFilePtr k = knobOrRaise( _sKnob.lock() );

    if (k) {
        k->open_file();
    }
}

void
FileParam::reloadFile()
{
    KnobFilePtr k = knobOrRaise( _sKnob.lock() );

    if (k) {
        k->reloadFile();
    }
}

/////////////////////OutputFileParam

OutputFileParam::OutputFileParam(const KnobOutputFilePtr& knob)
    : StringParamBase( std::dynamic_pointer_cast<KnobStringBase>(knob) )
    , _sKnob(knob)
{
}

OutputFileParam::~OutputFileParam()
{
}

void
OutputFileParam::setSequenceEnabled(bool enabled)
{
    KnobOutputFilePtr knob = knobOrRaise( _sKnob.lock() );

    if ( !knob || !knob->isUserKnob() ) {
        return;
    }
    if (enabled) {
        knob->setAsOutputImageFile();
    } else {
        knob->turnOffSequences();
    }
}

void
OutputFileParam::openFile()
{
    KnobOutputFilePtr knob = knobOrRaise( _sKnob.lock() );

    if ( !knob || !knob->isUserKnob() ) {
        return;
    }
    knob->open_file();
}

////////////////////PathParam

PathParam::PathParam(const KnobPathPtr& knob)
    : StringParamBase( std::dynamic_pointer_cast<KnobStringBase>(knob) )
    , _sKnob(knob)
{
}

PathParam::~PathParam()
{
}

void
PathParam::setAsMultiPathTable()
{
    KnobPathPtr knob = knobOrRaise( _sKnob.lock() );

    if ( !knob || !knob->isUserKnob() ) {
        return;
    }
    knob->setMultiPath(true);
}

void
PathParam::setTable(const std::list<std::vector<std::string> >& table)
{
    KnobPathPtr k = knobOrRaise( _sKnob.lock() );
    if (!k) {
        return;
    }
    if (!k->isMultiPath()) {
        return;
    }
    try {
        recordForUndoGroup(k);
        k->setTable(table);
    } catch (...) {

    }
}

void
PathParam::getTable(std::list<std::vector<std::string> >* table) const
{
    KnobPathPtr k = knobOrRaise( _sKnob.lock() );
    if (!k) {
        return;
    }
    if (!k->isMultiPath()) {
        return;
    }
    try {
        k->getTable(table);
    } catch (const std::exception& /*e*/) {
        return;
    }
}


////////////////////ButtonParam

ButtonParam::ButtonParam(const KnobButtonPtr& knob)
    : Param(knob)
    , _buttonKnob( std::dynamic_pointer_cast<KnobButton>(knob) )
{
}

ButtonParam::~ButtonParam()
{
}

void
ButtonParam::trigger()
{
    KnobButtonPtr knob = knobOrRaise( _buttonKnob.lock() );
    if (!knob) {
        return;
    }
    knob->trigger();
}

////////////////////SeparatorParam

SeparatorParam::SeparatorParam(const KnobSeparatorPtr& knob)
    : Param(knob)
    , _separatorKnob( std::dynamic_pointer_cast<KnobSeparator>(knob) )
{
}

SeparatorParam::~SeparatorParam()
{
}

///////////////////BytesParam

BytesParam::BytesParam(const KnobBytesPtr& knob)
    : Param(knob)
    , _bytesKnob(knob)
{
}

BytesParam::~BytesParam()
{
}

std::string
BytesParam::getValue() const
{
    KnobBytesPtr knob = knobOrRaise( _bytesKnob.lock() );
    if (!knob) {
        return std::string();
    }

    return knob->getValue(0);
}

void
BytesParam::setValue(const std::string& value)
{
    KnobBytesPtr knob = knobOrRaise( _bytesKnob.lock() );
    if ( !knob || ( value.size() > KnobBytes::maxLength() ) ) {
        return;
    }

    recordForUndoGroup(knob);
    knob->setValue(value, ViewSpec::current(), 0);
}

std::string
BytesParam::getDefaultValue() const
{
    KnobBytesPtr knob = knobOrRaise( _bytesKnob.lock() );
    if (!knob) {
        return std::string();
    }

    return knob->getDefaultValue(0);
}

void
BytesParam::restoreDefaultValue()
{
    KnobBytesPtr knob = knobOrRaise( _bytesKnob.lock() );
    if (!knob) {
        return;
    }

    recordForUndoGroup(knob);
    knob->resetToDefaultValueWithoutSecretNessAndEnabledNess(0);
}

std::size_t
BytesParam::getMaxLength() const
{
    return KnobBytes::maxLength();
}

///////////////////GroupParam

GroupParam::GroupParam(const KnobGroupPtr& knob)
    : Param(knob)
    , _groupKnob( std::dynamic_pointer_cast<KnobGroup>(knob) )
{
}

GroupParam::~GroupParam()
{
}

void
GroupParam::addParam(const Param* param)
{
    if (!param) {
        return;
    }
    KnobIPtr knob = knobOrRaise( param->getInternalKnob() );

    if ( !knob || !knob->isUserKnob() ) {
        return;
    }
    KnobGroupPtr group = knobOrRaise( _groupKnob.lock() );
    if (!group) {
        return;
    }
    group->addKnob(knob);
}

void
GroupParam::setAsTab()
{
    KnobGroupPtr group = knobOrRaise( _groupKnob.lock() );
    if ( !group || !group->isUserKnob() ) {
        return;
    }
    group->setAsTab();
}

void
GroupParam::setOpened(bool opened)
{
    KnobGroupPtr group = knobOrRaise( _groupKnob.lock() );
    if (!group) {
        return;
    }
    recordForUndoGroup(group);
    group->setValue(opened, ViewSpec::current(), 0);
}

bool
GroupParam::getIsOpened() const
{
    KnobGroupPtr group = knobOrRaise( _groupKnob.lock() );
    if (!group) {
        return false;
    }
    return group->getValue();
}

//////////////////////PageParam

PageParam::PageParam(const KnobPagePtr& knob)
    : Param(knob)
    , _pageKnob( std::dynamic_pointer_cast<KnobPage>(knob) )
{
}

PageParam::~PageParam()
{
}

void
PageParam::addParam(const Param* param)
{
    if (!param) {
        return;
    }
    KnobIPtr knob = knobOrRaise( param->getInternalKnob() );

    if ( !knob || !knob->isUserKnob() ) {
        return;
    }
    KnobPagePtr pageKnob = knobOrRaise( _pageKnob.lock() );

    if ( !pageKnob ) {
        return;
    }
    pageKnob->addKnob( knob );
}

////////////////////ParametricParam
ParametricParam::ParametricParam(const KnobParametricPtr& knob)
    : Param( std::dynamic_pointer_cast<KnobI>(knob) )
    , _parametricKnob(knob)
{
}

ParametricParam::~ParametricParam()
{
}

void
ParametricParam::setCurveColor(int dimension,
                               double r,
                               double g,
                               double b)
{
    // KnobParametric::setCurveColor() tells the GUI: main thread only (#2523)
    if ( raiseIfNotMainThread("ParametricParam.setCurveColor()") ) {
        return;
    }
    KnobParametricPtr param = knobOrRaise( _parametricKnob.lock() );
    if ( !hasDimension(param, dimension) ) {
        return;
    }
    param->setCurveColor(dimension, r, g, b);
}

void
ParametricParam::getCurveColor(int dimension,
                               ColorTuple& ret) const
{
    ret.r = ret.g = ret.b = 0.;
    ret.a = 1.;
    KnobParametricPtr param = knobOrRaise( _parametricKnob.lock() );
    if ( !hasDimension(param, dimension) ) {
        return;
    }
    param->getCurveColor(dimension, &ret.r, &ret.g, &ret.b);
}

StatusEnum
ParametricParam::addControlPoint(int dimension,
                                 double key,
                                 double value,
                                 KeyframeTypeEnum interpolation)
{
    KnobParametricPtr param = knobOrRaise( _parametricKnob.lock() );
    if ( !hasDimension(param, dimension) ) {
        return eStatusFailed;
    }
    recordForUndoGroup(param);
    return param->addControlPoint(eValueChangedReasonNatronInternalEdited, dimension, key, value, interpolation);
}

StatusEnum
ParametricParam::addControlPoint(int dimension,
                                 double key,
                                 double value,
                                 double leftDerivative,
                                 double rightDerivative,
                                 KeyframeTypeEnum interpolation)
{
    KnobParametricPtr param = knobOrRaise( _parametricKnob.lock() );
    if ( !hasDimension(param, dimension) ) {
        return eStatusFailed;
    }
    recordForUndoGroup(param);
    return param->addControlPoint(eValueChangedReasonNatronInternalEdited, dimension, key, value, leftDerivative, rightDerivative, interpolation);
}

double
ParametricParam::getValue(int dimension,
                          double parametricPosition) const
{
    KnobParametricPtr param = knobOrRaise( _parametricKnob.lock() );
    if ( !hasDimension(param, dimension) ) {
        return 0.;
    }
    double ret;
    StatusEnum stat = param->getValue(dimension, parametricPosition, &ret);

    if (stat == eStatusFailed) {
        ret =  0.;
    }

    return ret;
}

int
ParametricParam::getNControlPoints(int dimension) const
{
    KnobParametricPtr param = knobOrRaise( _parametricKnob.lock() );
    if ( !hasDimension(param, dimension) ) {
        return 0;
    }
    int ret;
    StatusEnum stat = param->getNControlPoints(dimension, &ret);

    if (stat == eStatusFailed) {
        ret = 0;
    }

    return ret;
}

StatusEnum
ParametricParam::getNthControlPoint(int dimension,
                                    int nthCtl,
                                    double *key,
                                    double *value,
                                    double *leftDerivative,
                                    double *rightDerivative) const
{
    // 0 if it fails (the binding returns them)
    *key = *value = *leftDerivative = *rightDerivative = 0.;
    KnobParametricPtr param = knobOrRaise( _parametricKnob.lock() );
    if ( !hasDimension(param, dimension) ) {
        return eStatusFailed;
    }
    return param->getNthControlPoint(dimension, nthCtl, key, value, leftDerivative, rightDerivative);
}

StatusEnum
ParametricParam::setNthControlPoint(int dimension,
                                    int nthCtl,
                                    double key,
                                    double value,
                                    double leftDerivative,
                                    double rightDerivative)
{
    KnobParametricPtr param = knobOrRaise( _parametricKnob.lock() );
    if ( !hasDimension(param, dimension) ) {
        return eStatusFailed;
    }
    recordForUndoGroup(param);
    return param->setNthControlPoint(eValueChangedReasonNatronInternalEdited, dimension, nthCtl, key, value, leftDerivative, rightDerivative);
}

StatusEnum
ParametricParam::setNthControlPointInterpolation(int dimension,
                                                 int nThCtl,
                                                 KeyframeTypeEnum interpolation)
{
    KnobParametricPtr param = knobOrRaise( _parametricKnob.lock() );
    if ( !hasDimension(param, dimension) ) {
        return eStatusFailed;
    }
    return param->setNthControlPointInterpolation(eValueChangedReasonNatronInternalEdited, dimension, nThCtl, interpolation);
}

StatusEnum
ParametricParam::deleteControlPoint(int dimension,
                                    int nthCtl)
{
    KnobParametricPtr param = knobOrRaise( _parametricKnob.lock() );
    if ( !hasDimension(param, dimension) ) {
        return eStatusFailed;
    }
    recordForUndoGroup(param);
    return param->deleteControlPoint(eValueChangedReasonNatronInternalEdited, dimension, nthCtl);
}

StatusEnum
ParametricParam::deleteAllControlPoints(int dimension)
{
    KnobParametricPtr param = knobOrRaise( _parametricKnob.lock() );
    if ( !hasDimension(param, dimension) ) {
        return eStatusFailed;
    }
    recordForUndoGroup(param);
    return param->deleteAllControlPoints(eValueChangedReasonNatronInternalEdited, dimension);
}

void
ParametricParam::setDefaultCurvesFromCurrentCurves()
{
    KnobParametricPtr param = knobOrRaise( _parametricKnob.lock() );
    if (!param) {
        return;
    }
    param->setDefaultCurvesFromCurves();
}

NATRON_PYTHON_NAMESPACE_EXIT
NATRON_NAMESPACE_EXIT

