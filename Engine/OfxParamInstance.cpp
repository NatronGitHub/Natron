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

#include "OfxParamInstance.h"

#include <algorithm> // stable_sort
#include <array>
#include <iostream>
#include <cassert>
#include <cfloat>
#include <stdexcept>
#include <utility> // move

//ofx extension
#include <nuke/fnPublicOfxExtensions.h>
#include <ofxParametricParam.h>
#include <ofxNatron.h>
#include <ofxhUtilities.h> // OFX::IsNaN

#include <QDebug>
#include <QtCore/QCoreApplication>
#include <QtCore/QThread>

#include "Global/GlobalDefines.h"
#include "Global/MathUtils.h"
#include "Engine/AppManager.h"
#include "Engine/Knob.h"
#include "Engine/KnobFactory.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/OfxClipInstance.h"
#include "Engine/OfxImageEffectInstance.h"
#include "Engine/ViewerInstance.h"
#include "Engine/Curve.h"
#include "Engine/OfxOverlayInteract.h"
#include "Engine/Format.h"
#include "Engine/Project.h"
#include "Engine/AppInstance.h"
#include "Engine/ReadNode.h"
#include "Engine/Node.h"
#include "Engine/TLSHolder.h"
#include "Engine/ViewIdx.h"
#include "Engine/WriteNode.h"

NATRON_NAMESPACE_ENTER

// The value a string-valued or bytes parameter returns to the plug-in (paramGetValue, OfxParameterSuiteV1) points
// into the per-thread string stored: replace it only when the value changed, so that the pointer a plug-in got from
// an earlier read stays valid when it reads the parameter again (#2183, as #2030 did for kNatronOfxExtraCreatedPlanes).
// It is per thread, so another thread never replaces it under a plug-in that reads it.
static const std::string&
storeReturnedString(std::string& stored,
                    std::string&& value)
{
    if (stored != value) {
        stored.swap(value);
    }

    return stored;
}

struct OfxKeyFrames_compare
{
    bool operator() (double lhs,
                     double rhs) const
    {
        if (std::abs(rhs - lhs) < NATRON_CURVE_X_SPACING_EPSILON) {
            return false;
        }

        return lhs < rhs;
    }
};

typedef std::set<double, OfxKeyFrames_compare> OfxKeyFramesSet;

// A parameter may own only some consecutive dimensions of its knob: the position and the size of a Natron
// rectangle (kNatronOfxParamPropTypeRectangle) are the dimensions 0-1 and 2-3 of one knob, the rows of a
// 3x3 matrix (kNatronOfxParamPropDoubleTypeMatrix3x3) the dimensions 0-2, 3-5 and 6-8. Its range and display
// range set only its own dimensions, from first, and leave the others' alone (#2077).
template <typename T>
static void
setKnobRange(Knob<T>& knob,
             int first,
             const std::vector<T>& mins,
             const std::vector<T>& maxs)
{
    assert( mins.size() == maxs.size() && first + (int)mins.size() <= knob.getDimension() );
    for (std::size_t i = 0; i < mins.size(); ++i) {
        knob.setMinimum(mins[i], first + (int)i);
        knob.setMaximum(maxs[i], first + (int)i);
    }
}

template <typename T>
static void
setKnobDisplayRange(Knob<T>& knob,
                    int first,
                    const std::vector<T>& mins,
                    const std::vector<T>& maxs)
{
    assert( mins.size() == maxs.size() && first + (int)mins.size() <= knob.getDimension() );
    for (std::size_t i = 0; i < mins.size(); ++i) {
        knob.setDisplayMinimum(mins[i], first + (int)i);
        knob.setDisplayMaximum(maxs[i], first + (int)i);
    }
}

// kOfxParamInterpType ("Sets the default interpolation type of a Integer or Double parameter", ofxParam.h of upstream
// OpenFX main; not in OFX 1.5.1; Natron's fork extends it to every dimension, and to the colour params): the
// interpolation of the keyframes added to the parameter, for every dimension. The property is optional: when the
// plug-in leaves it unset, or sets a value that isn't one of the three, the keyframes get Natron's default (Smooth,
// Constant on an integer param), with no warning, and the instance's property, which the plug-in can only read, says
// so. HostSupport gives the descriptor the property with the value Linear, its documented default, so only a value
// that the plug-in set counts (isSetByPlugin()): a plug-in that doesn't know the property keeps the keyframes it had.
static void
setKnobDefaultKeyFrameInterpolation(KnobI& knob,
                                    OFX::Host::Property::Set& properties)
{
    OFX::Host::Property::String* prop = properties.fetchStringProperty(kOfxParamInterpType);
    if (!prop) {
        return;
    }
    const std::string value = ( prop->isSetByPlugin() && (prop->getDimension() > 0) ) ? prop->getValue(0) : std::string();
    if (value == kOfxParamInterpTypeConstantStep) {
        knob.setDefaultKeyFrameInterpolation(eKeyframeTypeConstant);
    } else if (value == kOfxParamInterpTypeLinear) {
        knob.setDefaultKeyFrameInterpolation(eKeyframeTypeLinear);
    } else if (value == kOfxParamInterpTypeSmooth) {
        knob.setDefaultKeyFrameInterpolation(eKeyframeTypeSmooth);
    } else {
        // what Natron gives the new keyframes
        const bool isConstant = (knob.getBaseKeyFrameInterpolation() == eKeyframeTypeConstant);
        prop->setValue(isConstant ? kOfxParamInterpTypeConstantStep : kOfxParamInterpTypeSmooth, 0);
    }
}

// kOfxParamPropIncrement and kOfxParamPropDigits of a double parameter: "instance (read/write)" (ofxParam.h), one value
// for all its dimensions (dimension 1, Descriptor::addNumericParamProps() in ofxhParam.cpp), which goes to the
// parameter's own dimensions of the knob, from first, in the constructors and when the plug-in sets it. A value that
// isn't valid ("any greater than 0", ofxParam.h) leaves the knob unchanged.
static void
setKnobIncrement(KnobDouble& knob,
                 int first,
                 int count,
                 const OFX::Host::Property::Set& properties)
{
    const double incr = properties.getDoubleProperty(kOfxParamPropIncrement);

    if (incr > 0) {
        for (int i = 0; i < count; ++i) {
            knob.setIncrement(incr, first + i);
        }
    }
}

static void
setKnobDigits(KnobDouble& knob,
              int first,
              int count,
              const OFX::Host::Property::Set& properties)
{
    const int digits = properties.getIntProperty(kOfxParamPropDigits);

    if (digits > 0) {
        for (int i = 0; i < count; ++i) {
            knob.setDecimals(digits, first + i);
        }
    }
}

// The knob that holds the value of a dimension: the master of a linked (slaved) dimension, recursively.
static KnobIPtr
getValueKnob(const KnobIPtr& knob,
             int* dimension)
{
    KnobIPtr k = knob;

    for (;;) {
        std::pair<int, KnobIPtr> master = k->getMaster(*dimension);
        if (!master.second) {
            return k;
        }
        k = master.second;
        *dimension = master.first;
    }
}

// The curve of the keys that the plug-in sees on dimension of knob (its own curve, not its master's). A plug-in that
// sets a value while its node renders reads it back at once on the main thread (getValue() reads the GUI value there,
// with the sets queued until the render ends), and so its keys: the curve with the keys queued during the render
// (Knob<T>::getCurveWithQueuedKeys()). A render thread reads the curve that the render reads.
static CurvePtr
getPluginCurve(const KnobIPtr& knob,
               int dimension)
{
    if ( qApp && ( QThread::currentThread() == qApp->thread() ) ) {
        return knob->getCurveWithQueuedKeys(dimension);
    }

    return knob->getCurve(ViewIdx(0), dimension, true /*byPassMaster*/);
}

// The keys of a parameter, as the plug-in sees them (paramGetNumKeys, paramGetKeyTime, paramGetKeyIndex,
// paramDeleteKey): those of the dimensions [startDim, endDim) of the knob (-1: all of them). "Returns the number of
// keyframes in the parameter" (paramGetNumKeys, ofxParam.h): the keys of a parameter are the times of the keys of
// any of its dimensions, as paramSetValueAtTime() sets all of them at once; a linked dimension has the keys of its
// master (KnobHelper::getCurve()).
//
// Some plug-ins (any of our GeneratorPlugin derivatives, and many others that test getNumKeys() == 0) use
// getNumKeys to figure out if the knob is animated. If a dimension has an expression, it may be using e.g a
// random based function and does not necessarily have a fixed number of keyframes. In that case, if no dimension
// has a key, we return 2 fake keyframes (at 0 and 1) so the plug-in thinks there's an animation. If we don't do
// this, a simple constant node with a random() as expression of the color knob will make the node return true in
// the isIdentity action of the GeneratorPlugin (in openfx-supportext) hence the color will not vary over time.
// When a dimension has keys, the parameter reports them and no fake key, so that a plug-in that sets a value at each
// key time of a parameter with keys (CornerPin's Copy From/To) doesn't add keys at 0 and 1; a parameter with only an
// expression still gets them, and such a plug-in makes them real keys. The plug-ins that need to know whether a
// parameter animates, keys and expressions included, read kOfxParamPropIsAnimating.
static void
getOfxKeyFrames(KnobI* knob,
                OfxKeyFramesSet &keyframes,
                int startDim = -1,
                int endDim = -1)
{
    if (startDim == -1) {
        startDim = 0;
    }
    if (endDim == -1) {
        endDim = knob->getDimension();
    }
    assert(startDim < endDim && startDim >= 0);
    if ( !knob->canAnimate() ) {
        return;
    }
    OfxKeyFramesSet keys;
    bool hasExpression = false;
    for (int i = startDim; i < endDim; ++i) {
        // the expression of a linked dimension is that of its master, as in OfxParamToKnob::isAnimatingForOfx()
        int dim = i;
        const KnobIPtr valueKnob = getValueKnob(knob->shared_from_this(), &dim);
        if ( !valueKnob->getExpression(dim).empty() ) {
            hasExpression = true;
        }
        // the keys of the knob that holds the value (the master of a linked dimension, as KnobHelper::getCurve())
        const CurvePtr curve = getPluginCurve(valueKnob, dim);
        if (curve) {
            KeyFrameSet dimKeys = curve->getKeyFrames_mt_safe();
            for (KeyFrameSet::iterator it = dimKeys.begin(); it != dimKeys.end(); ++it) {
                keys.insert( it->getTime() );
            }
        }
    }
    if ( keys.empty() && hasExpression ) {
        keys.insert(0);
        keys.insert(1);
    }
    keyframes.insert( keys.begin(), keys.end() );
}

///anonymous namespace to handle keyframes communication support for Ofx plugins
/// in a generalized manner
namespace OfxKeyFrame {
static
OfxStatus
getNumKeys(KnobI* knob,
           unsigned int &nKeys,
           int startDim = -1,
           int endDim = -1)
{
    OfxKeyFramesSet keyframes;

    getOfxKeyFrames(knob, keyframes, startDim, endDim);
    nKeys = (unsigned int)keyframes.size();

    return kOfxStatOK;
}

static
OfxStatus
getKeyTime(const KnobIPtr& knob,
           int nth,
           OfxTime & time,
           int startDim = -1,
           int endDim = -1)
{
    if (nth < 0) {
        return kOfxStatErrBadIndex;
    }
    OfxKeyFramesSet keyframes;
    getOfxKeyFrames(knob.get(), keyframes, startDim, endDim);
    if ( nth >= (int)keyframes.size() ) {
        return kOfxStatErrBadIndex;
    }
    OfxKeyFramesSet::iterator it = keyframes.begin();
    std::advance(it, nth);
    time = *it;

    return kOfxStatOK;
}

static
OfxStatus
getKeyIndex(const KnobIPtr& knob,
            OfxTime time,
            int direction,
            int & index,
            int startDim = -1,
            int endDim = -1)
{
    // "index: pointer to an integer which in which the index is returned set to -1 if no key was found"
    // (ofxParam.h, paramGetKeyIndex)
    index = -1;

    OfxKeyFramesSet keyframes;
    getOfxKeyFrames(knob.get(), keyframes, startDim, endDim);
    // A key within NATRON_CURVE_X_SPACING_EPSILON of time is the key "at the indicated time (some small
    // delta)": it is neither before nor after time.
    int i = 0;
    for (OfxKeyFramesSet::iterator it = keyframes.begin(); it != keyframes.end(); ++it, ++i) {
        if (direction == 0) {
            // search for key at indicated time
            if (std::abs(*it - time) < NATRON_CURVE_X_SPACING_EPSILON) {
                index = i;

                return kOfxStatOK;
            }
        } else if (direction < 0) {
            // search for the previous key before the indicated time: the last key before time. The keys
            // are sorted, so stop at the first key that is not before time.
            if (*it <= time - NATRON_CURVE_X_SPACING_EPSILON) {
                index = i;
            } else {
                break;
            }
        } else {
            // search for the next key after the indicated time: the first key after time
            if (*it >= time + NATRON_CURVE_X_SPACING_EPSILON) {
                index = i;

                return kOfxStatOK;
            }
        }
    }

    return (index == -1) ? kOfxStatFailed : kOfxStatOK;
} // getKeyIndex

static
OfxStatus
deleteKey(const KnobIPtr& knob,
          OfxTime time,
          int startDim = -1,
          int endDim = -1)
{
    if (startDim == -1) {
        startDim = 0;
    }
    if (endDim == -1) {
        endDim = knob->getDimension();
    }
    assert(startDim < endDim && startDim >= 0);
    // "kOfxStatErrBadIndex - no key at the given time" (ofxParam.h, paramDeleteKey)
    int index;
    if (getKeyIndex(knob, time, 0, index, startDim, endDim) != kOfxStatOK) {
        return kOfxStatErrBadIndex;
    }
    // The key of the parameter is the keys of its dimensions at that time (getOfxKeyFrames()): delete the key of each
    // dimension that has one, at its own time (the key found is within NATRON_CURVE_X_SPACING_EPSILON of time, and
    // the deletion looks for an exact time). A dimension with no key there is left alone: its deletion would report a
    // change, and fail with a GUI. A linked dimension has the keys of its master, which stay: the value of a linked
    // dimension can't be changed (OfxParamToKnob::isAutoKeyingForOfx()). The fake keys of an expression are no keys.
    for (int i = startDim; i < endDim; ++i) {
        const CurvePtr curve = getPluginCurve(knob, i);
        if ( !curve || knob->isSlave(i) ) {
            continue;
        }
        const KeyFrameSet keys = curve->getKeyFrames_mt_safe();
        for (KeyFrameSet::const_iterator it = keys.begin(); it != keys.end(); ++it) {
            if (std::abs(it->getTime() - time) < NATRON_CURVE_X_SPACING_EPSILON) {
                // reported to the plug-in as kOfxChangePluginEdited, as paramCopy()
                knob->deleteValueAtTimeFromPlugin(it->getTime(), ViewSpec::all(), i);
                break;
            }
        }
    }

    return kOfxStatOK;
}

static
OfxStatus
deleteAllKeys(const KnobIPtr& knob,
              int startDim = -1,
              int endDim = -1)
{
    if (startDim == -1) {
        startDim = 0;
    }
    if (endDim == -1) {
        endDim = knob->getDimension();
    }
    assert(startDim < endDim && startDim >= 0);
    for (int i = startDim; i < endDim; ++i) {
        knob->removeAnimationFromPlugin(ViewSpec::all(), i);
    }

    return kOfxStatOK;
}

// paramCopy(): copy the value of fromParam to toParam, including its animation, offset by dstOffset, and
// only the keyframes in frameRange if it is not NULL. The parameters are the dimensions
// [fromStartDim, fromStartDim + nDims) of the knob from and [toStartDim, toStartDim + nDims) of the knob
// to (see the rectangle parameters of OfxDouble2DInstance and the matrix rows of OfxDouble3DInstance); nDims = -1
// means all the dimensions.
static
OfxStatus
copyFrom(const OFX::Host::Param::Instance & fromParam,
         const OFX::Host::Param::Instance & toParam,
         const KnobIPtr & from,
         const KnobIPtr & to,
         OfxTime dstOffset,
         const OfxRangeD* frameRange,
         int fromStartDim = 0,
         int toStartDim = 0,
         int nDims = -1)
{
    // the parameters must have the same type
    if ( !from || !to || ( fromParam.getType() != toParam.getType() ) || ( from->typeName() != to->typeName() ) ) {
        return kOfxStatErrBadHandle;
    }
    // "To choose all animation in paramFrom set frameRange to [0, 0]"
    if ( frameRange && (frameRange->min == 0.) && (frameRange->max == 0.) ) {
        frameRange = NULL;
    }
    const bool allDims = (nDims < 0);
    if (allDims) {
        nDims = std::min( from->getDimension(), to->getDimension() );
    }
    // The two halves of a rectangle are one knob, which KnobI::clone() can't copy onto itself: copy from a snapshot.
    // The snapshot has no holder, so no expression (KnobHelper::setExpressionInternal()): the copied dimensions keep
    // their own expressions.
    const KnobIPtr source = (from == to) ? createKnobCopy(from) : from;
    if (!source) {
        return kOfxStatFailed;
    }
    KnobChanges_RAII changes( to->getHolder() );
    if (allDims) {
        to->clone(source, dstOffset, frameRange);
    } else {
        for (int i = 0; i < nDims; ++i) {
            to->clone(source, dstOffset, frameRange, toStartDim + i, fromStartDim + i);
        }
    }
    // "This copies the value of paramFrom to paramTo, including any animation it may have" (paramCopy, ofxParam.h): a
    // paramTo that doesn't animate gets the value without the keyframes (#2341)
    to->dropKeyFramesIfNotAnimating();
    // one kOfxActionInstanceChanged for the copy, with all the copied values (not one per dimension, the first ones
    // with the others not reported yet)
    std::set<int> dimensions;
    for (int i = 0; i < nDims; ++i) {
        dimensions.insert(toStartDim + i);
    }
    to->evaluateValueChanges(dimensions, to->getCurrentTime(), ViewIdx(0), eValueChangedReasonPluginEdited);
    changes.end();

    return kOfxStatOK;
}
} // namespace OfxKeyFrame

PropertyModified_RAII::PropertyModified_RAII(OfxParamToKnob* h)
    : _h(h)
{
    h->setDynamicPropertyModified(true);
}

PropertyModified_RAII::~PropertyModified_RAII()
{
    _h->setDynamicPropertyModified(false);
}

EffectInstancePtr
OfxParamToKnob::getKnobHolder() const
{
    EffectInstancePtr effect = _effect.lock();

    if (!effect) {
        return EffectInstancePtr();
    }

    NodePtr node = effect->getNode();
    assert(node);
    std::string pluginID = node->getPluginID();
    /*
       For readers and writers
     */
    bool wasProjectCreatedWithLowerCaseIDs = node->getApp()->wasProjectCreatedWithLowerCaseIDs();
    if ( ReadNode::isBundledReader(pluginID, wasProjectCreatedWithLowerCaseIDs) ||
         WriteNode::isBundledWriter(pluginID, wasProjectCreatedWithLowerCaseIDs) ) {
        EffectInstancePtr iocontainer = node->getIOContainerEffect();

        return iocontainer;
    }

    return effect;
}

void
OfxParamToKnob::connectDynamicProperties()
{
    KnobIPtr knob = getKnob();

    if (!knob) {
        return;
    }
    KnobSignalSlotHandler* handler = knob->getSignalSlotHandler().get();
    if (!handler) {
        return;
    }
    QObject::connect( handler, SIGNAL(labelChanged()), this, SLOT(onLabelChanged()) );
    QObject::connect( handler, SIGNAL(evaluateOnChangeChanged(bool)), this, SLOT(onEvaluateOnChangeChanged(bool)) );
    QObject::connect( handler, SIGNAL(secretChanged()), this, SLOT(onSecretChanged()) );
    QObject::connect( handler, SIGNAL(enabledChanged()), this, SLOT(onEnabledChanged()) );
    QObject::connect( handler, SIGNAL(displayMinMaxChanged(double,double,int)), this, SLOT(onDisplayMinMaxChanged(double,double,int)) );
    QObject::connect( handler, SIGNAL(minMaxChanged(double,double,int)), this, SLOT(onMinMaxChanged(double,double,int)) );
    QObject::connect( handler, SIGNAL(helpChanged()), this, SLOT(onHintTooltipChanged()) );
    QObject::connect( handler, SIGNAL(inViewerContextLabelChanged()), this, SLOT(onInViewportLabelChanged()) );
    QObject::connect( handler, SIGNAL(viewerContextSecretChanged()), this, SLOT(onInViewportSecretChanged()) );
}

void
OfxParamToKnob::connectAnimationProperties()
{
    OFX::Host::Param::Instance* param = getOfxParam();

    assert(param);
    // only the parameters that hold a value have these properties: setGetHook() ignores the others
    param->getProperties().setGetHook(kOfxParamPropIsAnimating, &_animationPropertiesHook);
    param->getProperties().setGetHook(kOfxParamPropIsAutoKeying, &_animationPropertiesHook);
}

void
OfxParamToKnob::getKnobDimensions(int* first,
                                  int* count) const
{
    KnobIPtr knob = getKnob();

    *first = 0;
    *count = knob ? knob->getDimension() : 0;
}

bool
OfxParamToKnob::toOfxDimension(int* dimension) const
{
    int first, count;

    getKnobDimensions(&first, &count);
    if ( (*dimension < first) || (*dimension >= first + count) ) {
        return false;
    }
    *dimension -= first;

    return true;
}

bool
OfxParamToKnob::isAnimatingForOfx() const
{
    KnobIPtr knob = getKnob();

    if (!knob) {
        return false;
    }
    int first, count;
    getKnobDimensions(&first, &count);
    for (int i = first; i < first + count; ++i) {
        int dim = i;
        KnobIPtr k = getValueKnob(knob, &dim);
        if ( !k->getExpression(dim).empty() || k->isAnimated( dim, ViewSpec::current() ) ) {
            return true;
        }
    }

    return false;
}

bool
OfxParamToKnob::isAutoKeyingForOfx() const
{
    KnobIPtr knob = getKnob();

    if ( !knob || !knob->isAnimationEnabled() ) {
        return false;
    }
    int first, count;
    getKnobDimensions(&first, &count);
    // see Knob<T>::setValue(): a value change of a dimension animated by keyframes sets a keyframe
    for (int i = first; i < first + count; ++i) {
        if ( !knob->isSlave(i) && knob->getExpression(i).empty() && knob->isAnimated( i, ViewSpec::current() ) ) {
            return true;
        }
    }

    return false;
}

int
OfxParamToKnob::AnimationPropertiesHook::getIntProperty(const std::string &name,
                                                        int /*index*/) const OFX_EXCEPTION_SPEC
{
    if (name == kOfxParamPropIsAnimating) {
        return _param->isAnimatingForOfx() ? 1 : 0;
    }
    if (name == kOfxParamPropIsAutoKeying) {
        return _param->isAutoKeyingForOfx() ? 1 : 0;
    }

    return 0;
}

void
OfxParamToKnob::AnimationPropertiesHook::getIntPropertyN(const std::string &name,
                                                         int *values,
                                                         int count) const OFX_EXCEPTION_SPEC
{
    for (int i = 0; i < count; ++i) {
        values[i] = getIntProperty(name, i);
    }
}

int
OfxParamToKnob::AnimationPropertiesHook::getDimension(const std::string & /*name*/) const OFX_EXCEPTION_SPEC
{
    return 1;
}

void
OfxParamToKnob::onChoiceMenuReset()
{
    onChoiceMenuPopulated();
}

static void
setStringPropertyN(const std::vector<std::string>& entries,
                   OFX::Host::Param::Instance* param,
                   const std::string& property)
{
    try {
        OFX::Host::Property::String *prop = param->getProperties().fetchStringProperty(property);
        if (prop) {
            prop->reset();
            for (std::size_t i = 0; i < entries.size(); ++i) {
                prop->setValue(entries[i], i);
            }
        }
    } catch (...) {
    }
}

// The options of the knob are the first options of param, and fewer (the load removed the missing option that it had
// appended, KnobChoice::removeMissingOptionAppendedAtLoad()): the properties lose the options after them. False,
// changing nothing, otherwise, and if an option differs (its ID, label or tooltip, as choiceOptionFromProperties()
// reads them): the host set other options, which onChoiceMenuPopulated() writes; or if a property can't be cut.
static bool
truncateChoiceOptionProperties(OFX::Host::Param::Instance* param,
                               const std::vector<ChoiceOption>& entries)
{
    OFX::Host::Property::Set& properties = param->getProperties();
    const std::vector<ChoiceOption> options = choiceOptionsFromProperties(properties);
    if ( entries.size() >= options.size() ) {
        return false;
    }
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if ( (entries[i].id != options[i].id) || (entries[i].label != options[i].label) ||
             (entries[i].tooltip != options[i].tooltip) ) {
            return false;
        }
    }
    // the options last: the host's hook sees them change after their enums and tooltips (and HostSupport then cuts
    // kOfxParamPropChoiceOrder)
    for (const char * name : { kOfxParamPropChoiceEnum, kOfxParamPropChoiceLabelOption, kOfxParamPropChoiceOption }) {
        try {
            OFX::Host::Property::String* prop = properties.fetchStringProperty(name);
            if ( !prop || ( prop->getDimension() <= (int)entries.size() ) ) {
                continue;
            }
            const std::vector<std::string> values( prop->getValues().begin(), prop->getValues().begin() + entries.size() );
            std::vector<const char*> pointers( values.size() );
            for (std::size_t i = 0; i < values.size(); ++i) {
                pointers[i] = values[i].c_str();
            }
            if ( pointers.empty() ) {
                prop->reset();
            } else {
                prop->setValueN( pointers.data(), (int)pointers.size() );
            }
        } catch (...) {
            // a property that can't be cut: the caller rewrites them all
            return false;
        }
    }

    return true;
}

void
OfxParamToKnob::onChoiceMenuPopulated()
{
    DYNAMIC_PROPERTY_CHECK();

    OFX::Host::Param::Instance* param = getOfxParam();
    assert(param);
    KnobIPtr knob = getKnob();
    if (!knob) {
        return;
    }
    KnobChoice* isChoice = dynamic_cast<KnobChoice*>(knob.get());
    if (!isChoice) {
        return;
    }
    std::vector<ChoiceOption> entries = isChoice->getEntries_mt_safe();
    if ( isChoice->appendsMissingOptionAtLoad() && truncateChoiceOptionProperties(param, entries) ) {
        return;
    }

    std::vector<std::string> ids(entries.size());
    std::vector<std::string> tooltips(entries.size());
    std::vector<std::string> labels(entries.size());

    for (std::size_t i = 0; i < entries.size(); ++i) {
        ids[i] = entries[i].id;
        tooltips[i] = entries[i].tooltip;
        labels[i] = entries[i].label;
    }
    setStringPropertyN(ids, param, kOfxParamPropChoiceOption);
    setStringPropertyN(tooltips, param, kOfxParamPropChoiceLabelOption);
}

void
OfxParamToKnob::onChoiceMenuEntryAppended()
{
    DYNAMIC_PROPERTY_CHECK();

    OFX::Host::Param::Instance* param = getOfxParam();
    assert(param);
    int nProps = param->getProperties().getDimension(kOfxParamPropChoiceOption);

    KnobIPtr knob = getKnob();
    if (!knob) {
        return;
    }

    KnobChoice* isChoice = dynamic_cast<KnobChoice*>(knob.get());
    assert(isChoice);
    std::vector<ChoiceOption> entries = isChoice->getEntries_mt_safe();

    // the enums of the options too, if the plug-in gave one per option: they stay parallel to the options, and a
    // plug-in that reads the enum of the value (the Support library's ChoiceParam::getEnum()) reads that of the new
    // option (KnobChoice::choiceRestoration(), which appends a missing option). A menu that keeps its missing option
    // gets the enum of the appended option even if it was described without options (kNatronOfxParamPropChoiceKeepsMissingOption:
    // the host appends to kOfxParamPropChoiceOption and kOfxParamPropChoiceEnum)
    const int nEnums = param->getProperties().getDimension(kOfxParamPropChoiceEnum);
    const bool enums = (nEnums == nProps) && ( (nProps > 0) || isChoice->appendsMissingOptionAtLoad() );
    // the tooltips, if the options have them: the plug-in may set none (the options of a menu to which the host adds
    // options have them, which the host sets)
    const bool tooltips = (param->getProperties().getDimension(kOfxParamPropChoiceLabelOption) == nProps);
    // Add the difference since last append
    for (std::size_t i = (std::size_t)nProps; i < entries.size(); ++i) {
        if (enums) {
            param->getProperties().setStringProperty(kOfxParamPropChoiceEnum, entries[i].id, i);
        }
        if (tooltips) {
            param->getProperties().setStringProperty(kOfxParamPropChoiceLabelOption, entries[i].tooltip, i);
        }
        param->getProperties().setStringProperty(kOfxParamPropChoiceOption, entries[i].id, i);
    }
    if ( isChoice->appendsMissingOptionAtLoad() && (nProps > 0) && ( entries.size() > (std::size_t)nProps ) ) {
        // kNatronOfxParamPropChoiceKeepsMissingOption: the option that the host appends comes after all the others in
        // kOfxParamPropChoiceOrder, which HostSupport extended with its index (ChoiceOrderHook), less than the order of
        // an option if the plug-in set one
        OFX::Host::Property::Set& properties = param->getProperties();
        if ( properties.getDimension(kOfxParamPropChoiceOrder) == (int)entries.size() ) {
            int last = properties.getIntProperty(kOfxParamPropChoiceOrder, 0);
            for (int i = 1; i < nProps; ++i) {
                last = std::max( last, properties.getIntProperty(kOfxParamPropChoiceOrder, i) );
            }
            for (std::size_t i = (std::size_t)nProps; i < entries.size(); ++i) {
                properties.setIntProperty( kOfxParamPropChoiceOrder, ++last, (int)i );
            }
        }
    }
}

void
OfxParamToKnob::onEvaluateOnChangeChanged(bool evaluate)
{
    DYNAMIC_PROPERTY_CHECK();

    OFX::Host::Param::Instance* param = getOfxParam();
    assert(param);
    param->getProperties().setIntProperty(kOfxParamPropEvaluateOnChange, (int)evaluate);
}

void
OfxParamToKnob::onSecretChanged()
{
    DYNAMIC_PROPERTY_CHECK();

    OFX::Host::Param::Instance* param = getOfxParam();
    assert(param);
    KnobIPtr knob = getKnob();
    if (!knob) {
        return;
    }
    param->getProperties().setIntProperty( kOfxParamPropSecret, (int)knob->getIsSecret() );
}

void
OfxParamToKnob::onHintTooltipChanged()
{
    DYNAMIC_PROPERTY_CHECK();

    OFX::Host::Param::Instance* param = getOfxParam();
    assert(param);
    KnobIPtr knob = getKnob();
    if (!knob) {
        return;
    }
    param->getProperties().setStringProperty( kOfxParamPropHint, knob->getHintToolTip() );
}

void
OfxParamToKnob::onEnabledChanged()
{
    DYNAMIC_PROPERTY_CHECK();

    OFX::Host::Param::Instance* param = getOfxParam();
    assert(param);
    KnobIPtr knob = getKnob();
    if (!knob) {
        return;
    }
    param->getProperties().setIntProperty( kOfxParamPropEnabled, (int)knob->isEnabled(0) );
}

void
OfxParamToKnob::onLabelChanged()
{
    DYNAMIC_PROPERTY_CHECK();

    OFX::Host::Param::Instance* param = getOfxParam();
    assert(param);
    KnobIPtr knob = getKnob();
    if (!knob) {
        return;
    }
    param->getProperties().setStringProperty( kOfxPropLabel, knob->getLabel() );
}

void
OfxParamToKnob::onInViewportSecretChanged()
{
    DYNAMIC_PROPERTY_CHECK();

    OFX::Host::Param::Instance* param = getOfxParam();
    assert(param);
    KnobIPtr knob = getKnob();
    if (!knob) {
        return;
    }
    param->getProperties().setIntProperty( kNatronOfxParamPropInViewerContextSecret, (int)knob->getInViewerContextSecret() );
}

void
OfxParamToKnob::onInViewportLabelChanged()
{
    DYNAMIC_PROPERTY_CHECK();

    OFX::Host::Param::Instance* param = getOfxParam();
    assert(param);
    KnobIPtr knob = getKnob();
    if (!knob) {
        return;
    }
    param->getProperties().setStringProperty( kNatronOfxParamPropInViewerContextLabel, knob->getInViewerContextLabel() );
}

void
OfxParamToKnob::onDisplayMinMaxChanged(double min,
                                       double max,
                                       int index)
{
    DYNAMIC_PROPERTY_CHECK();

    if ( !toOfxDimension(&index) ) {
        return;
    }
    OFX::Host::Param::Instance* param = getOfxParam();
    assert(param);
    if ( hasDoubleMinMaxProps() ) {
        param->getProperties().setDoubleProperty(kOfxParamPropDisplayMin, min, index);
        param->getProperties().setDoubleProperty(kOfxParamPropDisplayMax, max, index);
    } else {
        param->getProperties().setIntProperty(kOfxParamPropDisplayMin, (int)min, index);
        param->getProperties().setIntProperty(kOfxParamPropDisplayMax, (int)max, index);
    }
}

void
OfxParamToKnob::onMinMaxChanged(double min,
                                double max,
                                int index)
{
    DYNAMIC_PROPERTY_CHECK();

    if ( !toOfxDimension(&index) ) {
        return;
    }
    OFX::Host::Param::Instance* param = getOfxParam();
    assert(param);
    if ( hasDoubleMinMaxProps() ) {
        param->getProperties().setDoubleProperty(kOfxParamPropMin, min, index);
        param->getProperties().setDoubleProperty(kOfxParamPropMax, max, index);
    } else {
        param->getProperties().setIntProperty(kOfxParamPropMin, (int)min, index);
        param->getProperties().setIntProperty(kOfxParamPropMax, (int)max, index);
    }
}

////////////////////////// OfxPushButtonInstance /////////////////////////////////////////////////

OfxPushButtonInstance::OfxPushButtonInstance(const OfxEffectInstancePtr& node,
                                             OFX::Host::Param::Descriptor & descriptor)
    : OfxParamToKnob(node)
    , OFX::Host::Param::PushbuttonInstance( descriptor, node->effectInstance() )
{
    _knob = checkIfKnobExistsWithNameOrCreate<KnobButton>(descriptor.getName(), this, 1);
}

// callback which should set enabled state as appropriate
void
OfxPushButtonInstance::setEnabled()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobButtonPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEnabledByPlugin( getEnabled() );
    knob->setStateSetByPlugin();
}

void
OfxPushButtonInstance::setHint()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobButtonPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setHintToolTip(getHint());
}


// callback which should set secret state as appropriate
void
OfxPushButtonInstance::setSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobButtonPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setSecret( getSecret() );
    knob->setStateSetByPlugin();
}

void
OfxPushButtonInstance::setInViewportSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobButtonPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
}

void
OfxPushButtonInstance::setInViewportLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobButtonPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextLabel(QString::fromUtf8(getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str()));

}

void
OfxPushButtonInstance::setLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobButtonPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setLabel( getParamLabel(this) );
}

void
OfxPushButtonInstance::setEvaluateOnChange()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobButtonPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEvaluateOnChange( getEvaluateOnChange() );
}

KnobIPtr
OfxPushButtonInstance::getKnob() const
{
    return _knob.lock();
}

////////////////////////// OfxIntegerInstance /////////////////////////////////////////////////


OfxIntegerInstance::OfxIntegerInstance(const OfxEffectInstancePtr& node,
                                       OFX::Host::Param::Descriptor & descriptor)
    : OfxParamToKnob(node)
    , OFX::Host::Param::IntegerInstance( descriptor, node->effectInstance() )
{
    const OFX::Host::Property::Set &properties = getProperties();
    KnobIntPtr k = checkIfKnobExistsWithNameOrCreate<KnobInt>(descriptor.getName(), this, 1);

    _knob = k;

    setKnobDefaultKeyFrameInterpolation(*k, getProperties());
    setRange();
    setDisplayRange();

    int def = properties.getIntProperty(kOfxParamPropDefault);
    k->setIncrement(1); // kOfxParamPropIncrement only exists for Double
    k->blockValueChanges();
    k->setDefaultValue(def, 0);
    k->unblockValueChanges();
    std::string dimensionName = properties.getStringProperty(kOfxParamPropDimensionLabel, 0);
    k->setDimensionName(0, dimensionName);
}

OfxStatus
OfxIntegerInstance::get(int & v)
{
    KnobIntPtr knob = _knob.lock();

    v = knob->getValue();

    return kOfxStatOK;
}

OfxStatus
OfxIntegerInstance::get(OfxTime time,
                        int & v)
{
    KnobIntPtr knob = _knob.lock();

    v = knob->getValueAtTime(time);

    return kOfxStatOK;
}

OfxStatus
OfxIntegerInstance::set(int v)
{
    KnobIntPtr knob = _knob.lock();

    knob->setValueFromPlugin(v, ViewSpec::current(), 0);

    return kOfxStatOK;
}

OfxStatus
OfxIntegerInstance::set(OfxTime time,
                        int v)
{
    KnobIntPtr knob = _knob.lock();

    knob->setValueAtTimeFromPlugin(time, v, ViewSpec::current(), 0);

    return kOfxStatOK;
}

// callback which should set enabled state as appropriate
void
OfxIntegerInstance::setEnabled()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEnabledByPlugin( getEnabled() );
    knob->setStateSetByPlugin();
}

// callback which should set secret state as appropriate
void
OfxIntegerInstance::setSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setSecret( getSecret() );
    knob->setStateSetByPlugin();
}


void
OfxIntegerInstance::setInViewportSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
}

void
OfxIntegerInstance::setInViewportLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextLabel(QString::fromUtf8(getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str()));

}

void
OfxIntegerInstance::setHint()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setHintToolTip(getHint());
}

void
OfxIntegerInstance::setDefault()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setDefaultValueWithoutApplying(_properties.getIntProperty(kOfxParamPropDefault, 0), 0);
}

void
OfxIntegerInstance::setLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setLabel( getParamLabel(this) );
}

void
OfxIntegerInstance::setEvaluateOnChange()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEvaluateOnChange( getEvaluateOnChange() );
}

KnobIPtr
OfxIntegerInstance::getKnob() const
{
    return _knob.lock();
}

OfxStatus
OfxIntegerInstance::getNumKeys(unsigned int &nKeys) const
{
    return OfxKeyFrame::getNumKeys(_knob.lock().get(), nKeys);
}

OfxStatus
OfxIntegerInstance::getKeyTime(int nth,
                               OfxTime & time) const
{
    return OfxKeyFrame::getKeyTime(_knob.lock(), nth, time);
}

OfxStatus
OfxIntegerInstance::getKeyIndex(OfxTime time,
                                int direction,
                                int & index) const
{
    return OfxKeyFrame::getKeyIndex(_knob.lock(), time, direction, index);
}

OfxStatus
OfxIntegerInstance::deleteKey(OfxTime time)
{
    return OfxKeyFrame::deleteKey(_knob.lock(), time);
}

OfxStatus
OfxIntegerInstance::deleteAllKeys()
{
    return OfxKeyFrame::deleteAllKeys( _knob.lock() );
}

OfxStatus
OfxIntegerInstance::copyFrom(const OFX::Host::Param::Instance &instance,
                             OfxTime offset,
                             const OfxRangeD* range)
{
    const OfxParamToKnob & other = dynamic_cast<const OfxParamToKnob &>(instance);

    return OfxKeyFrame::copyFrom(instance, *this, other.getKnob(), getKnob(), offset, range);
}

void
OfxIntegerInstance::setDisplayRange()
{
    DYNAMIC_PROPERTY_CHECK();
    int displayMin = getProperties().getIntProperty(kOfxParamPropDisplayMin);
    int displayMax = getProperties().getIntProperty(kOfxParamPropDisplayMax);

    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setDisplayMinimum(displayMin);
    knob->setDisplayMaximum(displayMax);
}

void
OfxIntegerInstance::setRange()
{
    DYNAMIC_PROPERTY_CHECK();
    int mini = getProperties().getIntProperty(kOfxParamPropMin);
    int maxi = getProperties().getIntProperty(kOfxParamPropMax);

    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setMinimum(mini);
    knob->setMaximum(maxi);
}

////////////////////////// OfxDoubleInstance /////////////////////////////////////////////////


OfxDoubleInstance::OfxDoubleInstance(const OfxEffectInstancePtr& node,
                                     OFX::Host::Param::Descriptor & descriptor)
    : OfxParamToKnob(node)
    , OFX::Host::Param::DoubleInstance( descriptor, node->effectInstance() )

{
    const OFX::Host::Property::Set &properties = getProperties();
    const std::string & coordSystem = getDefaultCoordinateSystem();
    KnobDoublePtr dblKnob = checkIfKnobExistsWithNameOrCreate<KnobDouble>(descriptor.getName(), this, 1);

    _knob = dblKnob;

    setKnobDefaultKeyFrameInterpolation(*dblKnob, getProperties());
    setRange();
    setDisplayRange();

    const std::string & doubleType = getDoubleType();
    if ( (doubleType == kOfxParamDoubleTypeNormalisedX) ||
         ( doubleType == kOfxParamDoubleTypeNormalisedXAbsolute) ) {
        dblKnob->setValueIsNormalized(0, eValueIsNormalizedX);
    } else if ( (doubleType == kOfxParamDoubleTypeNormalisedY) ||
                ( doubleType == kOfxParamDoubleTypeNormalisedYAbsolute) ) {
        dblKnob->setValueIsNormalized(0, eValueIsNormalizedY);
    }

    double def = properties.getDoubleProperty(kOfxParamPropDefault);

    setKnobIncrement(*dblKnob, 0, 1, properties);
    setKnobDigits(*dblKnob, 0, 1, properties);

    // The defaults should be stored as is, not premultiplied by the project size.
    // The fact that the default value is normalized should be stored in Knob or KnobDouble.

    // see http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxParamPropDefaultCoordinateSystem
    // and http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#APIChanges_1_2_SpatialParameters
    if ( (doubleType == kOfxParamDoubleTypeNormalisedX) ||
         ( doubleType == kOfxParamDoubleTypeNormalisedXAbsolute) ) {
        dblKnob->setValueIsNormalized(0, eValueIsNormalizedX);
    } else if ( (doubleType == kOfxParamDoubleTypeNormalisedY) ||
                ( doubleType == kOfxParamDoubleTypeNormalisedYAbsolute) ) {
        dblKnob->setValueIsNormalized(0, eValueIsNormalizedY);
    }
    // a normalised default of a 1D size or position in Y is a fraction of the height, not of the width (#3037)
    const bool defaultIsFractionOfHeight = (coordSystem == kOfxParamCoordinatesNormalised) &&
                                           ( (doubleType == kOfxParamDoubleTypeY) || (doubleType == kOfxParamDoubleTypeYAbsolute) );
    if (defaultIsFractionOfHeight) {
        dblKnob->setDefaultValueAxis(0, eValueIsNormalizedY);
    }
    dblKnob->setDefaultValuesAreNormalized(coordSystem == kOfxParamCoordinatesNormalised ||
                                           doubleType == kOfxParamDoubleTypeNormalisedX ||
                                           doubleType == kOfxParamDoubleTypeNormalisedXAbsolute ||
                                           doubleType ==  kOfxParamDoubleTypeNormalisedY ||
                                           doubleType ==  kOfxParamDoubleTypeNormalisedYAbsolute ||
                                           doubleType ==  kOfxParamDoubleTypeNormalisedXY ||
                                           doubleType ==  kOfxParamDoubleTypeNormalisedXYAbsolute);
    dblKnob->blockValueChanges();
    dblKnob->setDefaultValue(def, 0);
    const AppInstancePtr app = node->getApp();
    if ( defaultIsFractionOfHeight && app && app->getProject()->isLoadingProjectOlderThan26() ) {
        // Natron 2.5 scaled it by the width: a project that it saved, which doesn't save the values left at their
        // defaults, keeps that value (and the next save writes it, as it is no longer the default)
        Format f;
        app->getProject()->getProjectDefaultFormat(&f);
        ignore_result( dblKnob->setValue(def * f.toCanonicalFormat().width(), ViewSpec::all(), 0, eValueChangedReasonNatronInternalEdited, NULL) );
    }
    dblKnob->unblockValueChanges();
    std::string dimensionName = properties.getStringProperty(kOfxParamPropDimensionLabel, 0);
    dblKnob->setDimensionName(0, dimensionName);
}

OfxStatus
OfxDoubleInstance::get(double & v)
{
    KnobDoublePtr knob = _knob.lock();

    v = knob->getValue();

    return kOfxStatOK;
}

OfxStatus
OfxDoubleInstance::get(OfxTime time,
                       double & v)
{
    KnobDoublePtr knob = _knob.lock();

    v = knob->getValueAtTime(time);

    return kOfxStatOK;
}

OfxStatus
OfxDoubleInstance::set(double v)
{
    KnobDoublePtr knob = _knob.lock();

    knob->setValueFromPlugin(v, ViewSpec::current(), 0);

    return kOfxStatOK;
}

OfxStatus
OfxDoubleInstance::set(OfxTime time,
                       double v)
{
    KnobDoublePtr knob = _knob.lock();

    knob->setValueAtTimeFromPlugin(time, v, ViewSpec::current(), 0);

    return kOfxStatOK;
}

OfxStatus
OfxDoubleInstance::derive(OfxTime time,
                          double & v)
{
    KnobDoublePtr knob = _knob.lock();

    v = knob->getDerivativeAtTime( time, ViewSpec::current() );

    return kOfxStatOK;
}

OfxStatus
OfxDoubleInstance::integrate(OfxTime time1,
                             OfxTime time2,
                             double & v)
{
    KnobDoublePtr knob = _knob.lock();

    v = knob->getIntegrateFromTimeToTime( time1, time2, ViewSpec::current() );

    return kOfxStatOK;
}

// callback which should set enabled state as appropriate
void
OfxDoubleInstance::setEnabled()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEnabledByPlugin( getEnabled() );
    knob->setStateSetByPlugin();
}

void
OfxDoubleInstance::setHint()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setHintToolTip(getHint());
}

void
OfxDoubleInstance::setDefault()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setDefaultValueWithoutApplying(_properties.getDoubleProperty(kOfxParamPropDefault, 0), 0);
}

// callback which should set secret state as appropriate
void
OfxDoubleInstance::setSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setSecret( getSecret() );
    knob->setStateSetByPlugin();
}


void
OfxDoubleInstance::setInViewportSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
}

void
OfxDoubleInstance::setInViewportLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextLabel(QString::fromUtf8(getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str()));

}

void
OfxDoubleInstance::setLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setLabel( getParamLabel(this) );
}

void
OfxDoubleInstance::setEvaluateOnChange()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEvaluateOnChange( getEvaluateOnChange() );
}

void
OfxDoubleInstance::setDisplayRange()
{
    DYNAMIC_PROPERTY_CHECK();
    double displayMin = getProperties().getDoubleProperty(kOfxParamPropDisplayMin);
    double displayMax = getProperties().getDoubleProperty(kOfxParamPropDisplayMax);

    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setDisplayMinimum(displayMin);
    knob->setDisplayMaximum(displayMax);
}

void
OfxDoubleInstance::setRange()
{
    DYNAMIC_PROPERTY_CHECK();
    double mini = getProperties().getDoubleProperty(kOfxParamPropMin);
    double maxi = getProperties().getDoubleProperty(kOfxParamPropMax);

    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setMinimum(mini);
    knob->setMaximum(maxi);
}

void
OfxDoubleInstance::setIncrement()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    setKnobIncrement(*knob, 0, 1, getProperties());
}

void
OfxDoubleInstance::setDigits()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    setKnobDigits(*knob, 0, 1, getProperties());
}

KnobIPtr
OfxDoubleInstance::getKnob() const
{
    return _knob.lock();
}

bool
OfxDoubleInstance::isAnimated() const
{
    KnobDoublePtr knob = _knob.lock();

    return knob->isAnimated( 0, ViewSpec::current() );
}

OfxStatus
OfxDoubleInstance::getNumKeys(unsigned int &nKeys) const
{
    return OfxKeyFrame::getNumKeys(_knob.lock().get(), nKeys);
}

OfxStatus
OfxDoubleInstance::getKeyTime(int nth,
                              OfxTime & time) const
{
    return OfxKeyFrame::getKeyTime(_knob.lock(), nth, time);
}

OfxStatus
OfxDoubleInstance::getKeyIndex(OfxTime time,
                               int direction,
                               int & index) const
{
    return OfxKeyFrame::getKeyIndex(_knob.lock(), time, direction, index);
}

OfxStatus
OfxDoubleInstance::deleteKey(OfxTime time)
{
    return OfxKeyFrame::deleteKey(_knob.lock(), time);
}

OfxStatus
OfxDoubleInstance::deleteAllKeys()
{
    return OfxKeyFrame::deleteAllKeys( _knob.lock() );
}

OfxStatus
OfxDoubleInstance::copyFrom(const OFX::Host::Param::Instance &instance,
                            OfxTime offset,
                            const OfxRangeD* range)
{
    const OfxParamToKnob & other = dynamic_cast<const OfxParamToKnob &>(instance);

    return OfxKeyFrame::copyFrom(instance, *this, other.getKnob(), getKnob(), offset, range);
}

////////////////////////// OfxBooleanInstance /////////////////////////////////////////////////

OfxBooleanInstance::OfxBooleanInstance(const OfxEffectInstancePtr& node,
                                       OFX::Host::Param::Descriptor & descriptor)
    : OfxParamToKnob(node)
    , OFX::Host::Param::BooleanInstance( descriptor, node->effectInstance() )
{
    const OFX::Host::Property::Set &properties = getProperties();
    KnobBoolPtr b = checkIfKnobExistsWithNameOrCreate<KnobBool>(descriptor.getName(), this, 1);

    _knob = b;
    int def = properties.getIntProperty(kOfxParamPropDefault);
    b->blockValueChanges();
    b->setDefaultValue( (bool)def, 0 );
    b->unblockValueChanges();
}

OfxStatus
OfxBooleanInstance::get(bool & b)
{
    KnobBoolPtr knob = _knob.lock();

    b = knob->getValue();

    return kOfxStatOK;
}

OfxStatus
OfxBooleanInstance::get(OfxTime time,
                        bool & b)
{
    assert( KnobBool::canAnimateStatic() );
    KnobBoolPtr knob = _knob.lock();
    b = knob->getValueAtTime(time);

    return kOfxStatOK;
}

OfxStatus
OfxBooleanInstance::set(bool b)
{
    KnobBoolPtr knob = _knob.lock();

    knob->setValueFromPlugin(b, ViewSpec::current(), 0);

    return kOfxStatOK;
}

OfxStatus
OfxBooleanInstance::set(OfxTime time,
                        bool b)
{
    assert( KnobBool::canAnimateStatic() );
    KnobBoolPtr knob = _knob.lock();
    knob->setValueAtTimeFromPlugin(time, b, ViewSpec::current(), 0);

    return kOfxStatOK;
}

// callback which should set enabled state as appropriate
void
OfxBooleanInstance::setEnabled()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobBoolPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEnabledByPlugin( getEnabled() );
    knob->setStateSetByPlugin();
}

// callback which should set secret state as appropriate
void
OfxBooleanInstance::setSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobBoolPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setSecret( getSecret() );
    knob->setStateSetByPlugin();
}


void
OfxBooleanInstance::setInViewportSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobBoolPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
}

void
OfxBooleanInstance::setInViewportLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobBoolPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextLabel(QString::fromUtf8(getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str()));

}

void
OfxBooleanInstance::setHint()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobBoolPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setHintToolTip(getHint());
}

void
OfxBooleanInstance::setDefault()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobBoolPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setDefaultValueWithoutApplying(_properties.getIntProperty(kOfxParamPropDefault, 0), 0);
}

void
OfxBooleanInstance::setLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobBoolPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setLabel( getParamLabel(this) );
}

void
OfxBooleanInstance::setEvaluateOnChange()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobBoolPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEvaluateOnChange( getEvaluateOnChange() );
}

KnobIPtr
OfxBooleanInstance::getKnob() const
{
    return _knob.lock();
}

OfxStatus
OfxBooleanInstance::getNumKeys(unsigned int &nKeys) const
{
    return OfxKeyFrame::getNumKeys(_knob.lock().get(), nKeys);
}

OfxStatus
OfxBooleanInstance::getKeyTime(int nth,
                               OfxTime & time) const
{
    return OfxKeyFrame::getKeyTime(_knob.lock(), nth, time);
}

OfxStatus
OfxBooleanInstance::getKeyIndex(OfxTime time,
                                int direction,
                                int & index) const
{
    return OfxKeyFrame::getKeyIndex(_knob.lock(), time, direction, index);
}

OfxStatus
OfxBooleanInstance::deleteKey(OfxTime time)
{
    return OfxKeyFrame::deleteKey(_knob.lock(), time);
}

OfxStatus
OfxBooleanInstance::deleteAllKeys()
{
    return OfxKeyFrame::deleteAllKeys( _knob.lock() );
}

OfxStatus
OfxBooleanInstance::copyFrom(const OFX::Host::Param::Instance &instance,
                             OfxTime offset,
                             const OfxRangeD* range)
{
    const OfxParamToKnob & other = dynamic_cast<const OfxParamToKnob &>(instance);

    return OfxKeyFrame::copyFrom(instance, *this, other.getKnob(), getKnob(), offset, range);
}

////////////////////////// OfxChoiceInstance /////////////////////////////////////////////////

// The option i of a Choice param: the label is kOfxParamPropChoiceOption, the ID kOfxParamPropChoiceEnum
// (an extension for Choice params; the value of StrChoice params) or else the label, the tooltip
// kOfxParamPropChoiceLabelOption (an extension).
static ChoiceOption
choiceOptionFromProperties(const OFX::Host::Property::Set& properties,
                           int i)
{
    ChoiceOption option;

    option.label = properties.getStringProperty(kOfxParamPropChoiceOption, i);
    if ( i < properties.getDimension(kOfxParamPropChoiceEnum) ) {
        option.id = properties.getStringProperty(kOfxParamPropChoiceEnum, i);
    }
    if ( option.id.empty() ) {
        option.id = option.label;
    }
    if ( i < properties.getDimension(kOfxParamPropChoiceLabelOption) ) {
        option.tooltip = properties.getStringProperty(kOfxParamPropChoiceLabelOption, i);
    }

    return option;
}

// declared in OfxParamInstance.h
std::vector<ChoiceOption>
choiceOptionsFromProperties(const OFX::Host::Property::Set& properties)
{
    std::vector<ChoiceOption> options( properties.getDimension(kOfxParamPropChoiceOption) );

    for (std::size_t i = 0; i < options.size(); ++i) {
        options[i] = choiceOptionFromProperties(properties, (int)i);
    }

    return options;
}

// kOfxParamPropChoiceOrder (OFX 1.5): "the host should sort the options and the order list together, and
// display the options in increasing order". The indices of the options in their display order, or an
// empty vector (the natural order) if the property doesn't have one value per option. Options with the
// same value (undefined behaviour) keep their natural order. HostSupport gives the property OFX 1.5.1's
// default ("Zero-based ordinal list of same length as OfxParamPropChoiceOption") and keeps it as long as
// the options: an order that sorts to 0..n-1 is the natural order (KnobChoice::populateChoices()).
// declared in OfxParamInstance.h
std::vector<int>
choiceDisplayOrderFromProperties(const OFX::Host::Property::Set& properties)
{
    const int nOptions = properties.getDimension(kOfxParamPropChoiceOption);

    if ( (nOptions == 0) || ( properties.getDimension(kOfxParamPropChoiceOrder) != nOptions ) ) {
        return std::vector<int>();
    }
    std::vector<int> sortKeys(nOptions);
    properties.getIntPropertyN(kOfxParamPropChoiceOrder, sortKeys.data(), nOptions);
    std::vector<int> order(nOptions);
    for (int i = 0; i < nOptions; ++i) {
        order[i] = i;
    }
    std::stable_sort( order.begin(), order.end(), [&sortKeys](int a, int b) {
        return sortKeys[a] < sortKeys[b];
    } );

    return order;
}

// How a loaded project restores a Choice param (#1876): by its saved option ID if the plug-in gives option IDs
// (kOfxParamPropChoiceEnum, a Natron extension, which the Support library sets for every option, to the label if
// the plug-in gives no ID), and by the saved index if it gives none and its options are fixed
// (KnobChoice::hasFixedOptions()), as OFX asks ("the host should only store the index", ofxParameter.rst). A menu
// whose options the plug-in sets on the instance, or to which the host adds options
// (kNatronOfxParamPropChoiceHostCanAddOptions), is known by the text of its options: it keeps the match, and its
// saved option is found again when the options are set. So is a menu whose plug-in keeps a missing option
// (kNatronOfxParamPropChoiceKeepsMissingOption), which sets its options on the instance, even if it described none
// (the Support library's menus of layers, such as CopyOFX's Layer Copy Layer): the load appends its saved option
// (KnobChoice::appendMissingOptionAtLoad_locked()).
static KnobChoice::OptionRestorationEnum
choiceOptionRestoration(const OFX::Host::Property::Set& properties,
                        bool fixedOptions)
{
    const bool hasIDs = properties.getDimension(kOfxParamPropChoiceEnum) > 0;
    const bool keepsMissingOption = properties.getIntProperty(kNatronOfxParamPropChoiceKeepsMissingOption) != 0;

    return (hasIDs || !fixedOptions || keepsMissingOption) ? KnobChoice::eOptionRestorationMatch :
           KnobChoice::eOptionRestorationSavedIndex;
}

// whether the options of knob are fixed, and how a loaded project restores it, which depends on it
static void
setChoiceFixedOptions(KnobChoice* knob,
                      const OFX::Host::Property::Set& properties,
                      bool fixedOptions)
{
    knob->setFixedOptions(fixedOptions);
    knob->setOptionRestoration( choiceOptionRestoration(properties, fixedOptions) );
}

OfxChoiceInstance::OfxChoiceInstance(const OfxEffectInstancePtr& node,
                                     OFX::Host::Param::Descriptor & descriptor)
    : OfxParamToKnob(node)
    , OFX::Host::Param::ChoiceInstance( descriptor, node->effectInstance() )
{
    const OFX::Host::Property::Set &properties = getProperties();
    KnobChoicePtr choice = checkIfKnobExistsWithNameOrCreate<KnobChoice>(descriptor.getName(), this, 1);

    _knob = choice;

    // the plug-in may change the display order of the options of an instance (setDisplayOrder())
    properties.addNotifyHook(kOfxParamPropChoiceOrder, this);
    choice->populateChoices( choiceOptionsFromProperties(properties), choiceDisplayOrderFromProperties(properties) );

    int def = properties.getIntProperty(kOfxParamPropDefault);
    choice->blockValueChanges();
    choice->setDefaultValue(def, 0);
    choice->unblockValueChanges();
    bool cascading = properties.getIntProperty(kNatronOfxParamPropChoiceCascading) != 0;
    choice->setCascading(cascading);

    bool canAddOptions = (int)properties.getIntProperty(kNatronOfxParamPropChoiceHostCanAddOptions);
    if (canAddOptions) {
        choice->setHostCanAddOptions(true);
    }
    // the options of the descriptor: fixed until the plug-in sets others on the instance (setOption())
    setChoiceFixedOptions(choice.get(), properties, !canAddOptions);
    // the plug-in keeps a selected option that its new options lack (a layer menu): a load gives it the saved option
    // that the options it described lack
    choice->setAppendsMissingOptionAtLoad(properties.getIntProperty(kNatronOfxParamPropChoiceKeepsMissingOption) != 0);
    QObject::connect( choice.get(), SIGNAL(populated()), this, SLOT(onChoiceMenuPopulated()) );
    QObject::connect( choice.get(), SIGNAL(entryAppended()), this, SLOT(onChoiceMenuEntryAppended()) );
    QObject::connect( choice.get(), SIGNAL(entriesReset()), this, SLOT(onChoiceMenuReset()) );
}

OfxStatus
OfxChoiceInstance::get(int & v)
{
    KnobChoicePtr knob = _knob.lock();

    v = knob->getValue();

    return kOfxStatOK;
}

OfxStatus
OfxChoiceInstance::get(OfxTime time,
                       int & v)
{
    assert( KnobChoice::canAnimateStatic() );
    KnobChoicePtr knob = _knob.lock();
    v = knob->getValueAtTime(time);

    return kOfxStatOK;
}

OfxStatus
OfxChoiceInstance::set(int v)
{
    KnobChoicePtr knob = _knob.lock();

    if (!knob) {
        return kOfxStatFailed;
    }
    int nEntries = knob->getNumEntries();
    if ( (0 <= v) && ( v < nEntries ) ) {
        knob->setValueFromPlugin(v, ViewSpec::current(), 0);

        return kOfxStatOK;
    } else {
        return kOfxStatErrBadIndex;
    }
}

OfxStatus
OfxChoiceInstance::set(OfxTime time,
                       int v)
{
    KnobChoicePtr knob = _knob.lock();

    if (!knob) {
        return kOfxStatFailed;
    }
     int nEntries = knob->getNumEntries();
    if ( (0 <= v) && ( v < nEntries ) ) {
        knob->setValueAtTimeFromPlugin(time, v, ViewSpec::current(), 0);

        return kOfxStatOK;
    } else {
        return kOfxStatErrBadIndex;
    }
}

void
OfxChoiceInstance::setHint()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setHintToolTip(getHint());
}


void
OfxChoiceInstance::setDefault()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setDefaultValueWithoutApplying(_properties.getIntProperty(kOfxParamPropDefault, 0), 0);
}

// callback which should set enabled state as appropriate
void
OfxChoiceInstance::setEnabled()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEnabledByPlugin( getEnabled() );
    knob->setStateSetByPlugin();
}

// callback which should set secret state as appropriate
void
OfxChoiceInstance::setSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setSecret( getSecret() );
    knob->setStateSetByPlugin();
}


void
OfxChoiceInstance::setInViewportSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
}

void
OfxChoiceInstance::setInViewportLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextLabel(QString::fromUtf8(getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str()));

}

void
OfxChoiceInstance::setLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setLabel( getParamLabel(this) );
}

void
OfxChoiceInstance::setEvaluateOnChange()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEvaluateOnChange( getEvaluateOnChange() );
}

void
OfxChoiceInstance::setOption(int num)
{
    DYNAMIC_PROPERTY_CHECK();

    /*
     This function can serve 3 type of behaviours depending on num:
     - 0: meaning resetOptions
     - num == nDim - 1: meaning appendOption
     - num == nDim: meaning setOptions
     */
    int dim = getProperties().getDimension(kOfxParamPropChoiceOption);
    KnobChoicePtr knob = _knob.lock();
    // The plug-in sets other options on the instance (a reset doesn't record who made it; Natron also writes the
    // options back to the property when the knob is populated, onChoiceMenuPopulated(), which is not the plug-in's):
    // its options are not fixed. A project loaded before the instance was created restored the menu by its saved
    // index, among the options of the descriptor: the new options find the saved option instead.
    const OFX::Host::Property::String* options = getProperties().fetchStringProperty(kOfxParamPropChoiceOption);
    if ( (dim == 0) || ( options && options->isSetByPlugin() ) ) {
        knob->restoreSavedOption();
        setChoiceFixedOptions(knob.get(), getProperties(), false);
    } else {
        // the options may have IDs now, or none
        setChoiceFixedOptions( knob.get(), getProperties(), knob->hasFixedOptions() );
    }
    if (dim == 0) {
        knob->resetChoices();
        return;
    }

    assert(num == dim - 1 || num == dim);

    if ( num == (dim - 1) ) {
        // HostSupport then gives the new option its index as kOfxParamPropChoiceOrder (notify())
        knob->appendChoice( choiceOptionFromProperties(getProperties(), num) );
    } else if (num == dim) {
        assert(getProperties().getDimension(kOfxParamPropChoiceLabelOption) == 0 || getProperties().getDimension(kOfxParamPropChoiceLabelOption) == dim);
        assert(getProperties().getDimension(kOfxParamPropChoiceEnum) == 0 || getProperties().getDimension(kOfxParamPropChoiceEnum) == dim);
        knob->populateChoices( choiceOptionsFromProperties( getProperties() ), choiceDisplayOrderFromProperties( getProperties() ) );
    }
}

void
OfxChoiceInstance::notify(const std::string &name,
                          bool single,
                          int num) OFX_EXCEPTION_SPEC
{
    OFX::Host::Param::ChoiceInstance::notify(name, single, num);
    if (name == kOfxParamPropChoiceOrder) {
        setDisplayOrder();
    }
}

void
OfxChoiceInstance::setDisplayOrder()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setDisplayOrder( choiceDisplayOrderFromProperties( getProperties() ) );
}

KnobIPtr
OfxChoiceInstance::getKnob() const
{
    return _knob.lock();
}

OfxStatus
OfxChoiceInstance::getNumKeys(unsigned int &nKeys) const
{
    return OfxKeyFrame::getNumKeys(_knob.lock().get(), nKeys);
}

OfxStatus
OfxChoiceInstance::getKeyTime(int nth,
                              OfxTime & time) const
{
    return OfxKeyFrame::getKeyTime(_knob.lock(), nth, time);
}

OfxStatus
OfxChoiceInstance::getKeyIndex(OfxTime time,
                               int direction,
                               int & index) const
{
    return OfxKeyFrame::getKeyIndex(_knob.lock(), time, direction, index);
}

OfxStatus
OfxChoiceInstance::deleteKey(OfxTime time)
{
    return OfxKeyFrame::deleteKey(_knob.lock(), time);
}

OfxStatus
OfxChoiceInstance::deleteAllKeys()
{
    return OfxKeyFrame::deleteAllKeys( _knob.lock() );
}

OfxStatus
OfxChoiceInstance::copyFrom(const OFX::Host::Param::Instance &instance,
                            OfxTime offset,
                            const OfxRangeD* range)
{
    const OfxParamToKnob & other = dynamic_cast<const OfxParamToKnob &>(instance);

    return OfxKeyFrame::copyFrom(instance, *this, other.getKnob(), getKnob(), offset, range);
}

////////////////////////// OfxStrChoiceInstance /////////////////////////////////////////////////

struct OfxStrChoiceInstancePrivate
{
    KnobChoiceWPtr knob;
    // the value returned by getV(), per thread (render threads read the param at the same time)
    std::shared_ptr<TLSHolder<OfxParamToKnob::OfxParamTLSData> > tlsData;

    OfxStrChoiceInstancePrivate()
        : knob()
        , tlsData( new TLSHolder<OfxParamToKnob::OfxParamTLSData>() )
    {
    }
};

OfxStrChoiceInstance::OfxStrChoiceInstance(const OfxEffectInstancePtr& node,
                                           OFX::Host::Param::Descriptor & descriptor)
    : OfxParamToKnob(node)
    , OFX::Host::Param::StrChoiceInstance( descriptor, node->effectInstance() )
    , _imp( new OfxStrChoiceInstancePrivate() )
{
    const OFX::Host::Property::Set &properties = getProperties();
    KnobChoicePtr choice = checkIfKnobExistsWithNameOrCreate<KnobChoice>(descriptor.getName(), this, 1);

    _imp->knob = choice;
    // "The host stores the string value rather than the index of the option, and when loading a project, finds
    // and selects the option with the corresponding enum"
    choice->setOptionRestoration(KnobChoice::eOptionRestorationExactIDOrDefault);
    properties.addNotifyHook(kOfxParamPropChoiceOrder, this);
    choice->populateChoices( choiceOptionsFromProperties(properties), choiceDisplayOrderFromProperties(properties) );
    choice->blockValueChanges();
    choice->setDefaultValue(defaultOptionIndex(), 0);
    choice->unblockValueChanges();
    // as a Choice param: a menu whose options are slash-separated paths (a Natron extension), and the tooltips of the
    // options (kOfxParamPropChoiceLabelOption, choiceOptionFromProperties()), which HostSupport declares on StrChoice
    // params
    choice->setCascading( properties.getIntProperty(kNatronOfxParamPropChoiceCascading) != 0 );
    // Unlike OfxChoiceInstance, the slots that copy the entries of the knob back to the options
    // (onChoiceMenuPopulated()...) are not connected: they are for the options that Natron adds to Choice
    // params (kNatronOfxParamPropChoiceHostCanAddOptions), and StrChoice params have none.
}

OfxStrChoiceInstance::~OfxStrChoiceInstance()
{
}

int
OfxStrChoiceInstance::optionIndex(const std::string& value) const
{
    KnobChoicePtr knob = _imp->knob.lock();
    if (!knob) {
        return -1;
    }
    const std::vector<ChoiceOption> entries = knob->getEntries_mt_safe();
    for (std::size_t i = 0; i < entries.size(); ++i) {
        if (entries[i].id == value) {
            return (int)i;
        }
    }

    return -1;
}

int
OfxStrChoiceInstance::defaultOptionIndex(const std::vector<ChoiceOption>& options) const
{
    // "The default value of a StrChoice param must be one of the specified enums, or the behavior is undefined.
    // If no default value is set by the plugin, the host should use the first defined option (index 0)."
    const std::string defaultEnum = getDefaultEnum();
    for (std::size_t i = 0; i < options.size(); ++i) {
        if (options[i].id == defaultEnum) {
            return (int)i;
        }
    }

    return 0;
}

int
OfxStrChoiceInstance::defaultOptionIndex() const
{
    KnobChoicePtr knob = _imp->knob.lock();

    return knob ? defaultOptionIndex( knob->getEntries_mt_safe() ) : 0;
}

OfxStatus
OfxStrChoiceInstance::get(std::string & v)
{
    KnobChoicePtr knob = _imp->knob.lock();
    if (!knob) {
        return kOfxStatFailed;
    }
    v = knob->getEntryID_mt_safe( knob->getValue() );

    return kOfxStatOK;
}

OfxStatus
OfxStrChoiceInstance::get(OfxTime time,
                          std::string & v)
{
    KnobChoicePtr knob = _imp->knob.lock();
    if (!knob) {
        return kOfxStatFailed;
    }
    v = knob->getEntryID_mt_safe( knob->getValueAtTime(time) );

    return kOfxStatOK;
}

OfxStatus
OfxStrChoiceInstance::set(const char* v)
{
    KnobChoicePtr knob = _imp->knob.lock();
    if (!knob) {
        return kOfxStatFailed;
    }
    const int index = v ? optionIndex(v) : -1;
    if (index < 0) {
        return kOfxStatErrValue;
    }
    knob->setValueFromPlugin(index, ViewSpec::current(), 0);

    return kOfxStatOK;
}

OfxStatus
OfxStrChoiceInstance::set(OfxTime time,
                          const char* v)
{
    KnobChoicePtr knob = _imp->knob.lock();
    if (!knob) {
        return kOfxStatFailed;
    }
    const int index = v ? optionIndex(v) : -1;
    if (index < 0) {
        return kOfxStatErrValue;
    }
    // (the value at all times if the param doesn't animate)
    knob->setValueAtTimeFromPlugin(time, index, ViewSpec::current(), 0);

    return kOfxStatOK;
}

OfxStatus
OfxStrChoiceInstance::getV(va_list arg)
{
    const char **value = va_arg(arg, const char **);
    std::string str;
    OfxStatus stat = get(str);

    *value = storeReturnedString( _imp->tlsData->getOrCreateTLSData()->str, std::move(str) ).c_str();

    return stat;
}

OfxStatus
OfxStrChoiceInstance::getV(OfxTime time,
                           va_list arg)
{
    if ( OFX::IsNaN(time) ) {
        return kOfxStatErrValue; // as StrChoiceInstance::getV()
    }
    const char **value = va_arg(arg, const char **);
    std::string str;
    OfxStatus stat = get(time, str);

    *value = storeReturnedString( _imp->tlsData->getOrCreateTLSData()->str, std::move(str) ).c_str();

    return stat;
}

void
OfxStrChoiceInstance::setEnabled()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _imp->knob.lock();
    if (!knob) {
        return;
    }
    knob->setEnabledByPlugin( getEnabled() );
    knob->setStateSetByPlugin();
}

void
OfxStrChoiceInstance::setLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _imp->knob.lock();
    if (!knob) {
        return;
    }
    knob->setLabel( getParamLabel(this) );
}

void
OfxStrChoiceInstance::setSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _imp->knob.lock();
    if (!knob) {
        return;
    }
    knob->setSecret( getSecret() );
    knob->setStateSetByPlugin();
}

void
OfxStrChoiceInstance::setHint()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _imp->knob.lock();
    if (!knob) {
        return;
    }
    knob->setHintToolTip( getHint() );
}

void
OfxStrChoiceInstance::setDefault()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _imp->knob.lock();
    if (!knob) {
        return;
    }
    knob->setDefaultValueWithoutApplying(defaultOptionIndex(), 0);
}

void
OfxStrChoiceInstance::setOption(int /*num*/)
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _imp->knob.lock();
    if (!knob) {
        return;
    }
    const OFX::Host::Property::Set &properties = getProperties();
    const int dim = properties.getDimension(kOfxParamPropChoiceOption);
    if (dim == 0) {
        knob->resetChoices();
    } else if ( dim == properties.getDimension(kOfxParamPropChoiceEnum) ) {
        // StrChoiceInstance::notify() calls this when the options or the enums change. "The Option and Enum
        // arrays must be of the same length": wait for the other one when the plug-in sets one, then rebuild
        // the entries. The default first (an index in the new options): populateChoices() selects the same
        // enum again, or the default if the plug-in removed it.
        const std::vector<ChoiceOption> options = choiceOptionsFromProperties(properties);
        knob->setDefaultValueWithoutApplying(defaultOptionIndex(options), 0);
        knob->populateChoices( options, choiceDisplayOrderFromProperties(properties) );
    }
}

void
OfxStrChoiceInstance::setEvaluateOnChange()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _imp->knob.lock();
    if (!knob) {
        return;
    }
    knob->setEvaluateOnChange( getEvaluateOnChange() );
}

void
OfxStrChoiceInstance::setInViewportSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _imp->knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
}

void
OfxStrChoiceInstance::setInViewportLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _imp->knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextLabel( QString::fromUtf8( getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str() ) );
}

void
OfxStrChoiceInstance::notify(const std::string &name,
                             bool single,
                             int num) OFX_EXCEPTION_SPEC
{
    OFX::Host::Param::StrChoiceInstance::notify(name, single, num);
    if (name == kOfxParamPropChoiceOrder) {
        setDisplayOrder();
    }
}

void
OfxStrChoiceInstance::setDisplayOrder()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _imp->knob.lock();
    if (!knob) {
        return;
    }
    knob->setDisplayOrder( choiceDisplayOrderFromProperties( getProperties() ) );
}

// paramCopy: "This copies the value of paramFrom to paramTo, including any animation it may have" (ofxParam.h). The
// value is the enum, not the option index: the two params may have different options. The keyframes are copied as
// Choice keyframes are (OfxKeyFrame::copyFrom()), then each one gets the index of its enum in this param.
OfxStatus
OfxStrChoiceInstance::copyFrom(const OFX::Host::Param::Instance &instance,
                               OfxTime offset,
                               const OfxRangeD* range)
{
    const OfxStrChoiceInstance* other = dynamic_cast<const OfxStrChoiceInstance*>(&instance);
    if (!other) {
        return kOfxStatErrBadHandle;
    }
    KnobChoicePtr otherKnob = other->_imp->knob.lock();
    KnobChoicePtr knob = _imp->knob.lock();
    if (!otherKnob || !knob) {
        return kOfxStatErrBadHandle;
    }
    if ( !otherKnob->isAnimated(0) ) {
        return set( otherKnob->getEntryID_mt_safe( otherKnob->getValue() ).c_str() );
    }
    // "To choose all animation in paramFrom set frameRange to [0, 0]"
    const bool allKeys = !range || ( (range->min == 0.) && (range->max == 0.) );
    // The options of the copied keyframes, at their times in this param (KnobChoice::pasteKeyframeOptions()): a keyframe
    // whose enum is missing in the other param (it has the default meanwhile) keeps it here too, and gets it if this
    // param has it. Each keyframe must have an option of this param: its kept enum, or the enum of its value.
    const KnobChoice::KeyframeOptions otherOptions = otherKnob->copyKeyframeOptions(0);
    KnobChoice::KeyframeOptions options;
    int firstIndex = -1; // the index here of the first copied keyframe
    for (KnobChoice::KeyframeOptions::const_iterator it = otherOptions.begin(); it != otherOptions.end(); ++it) {
        if ( !allKeys && ( (it->first < range->min) || (it->first > range->max) ) ) {
            continue;
        }
        int index = optionIndex(it->second.id);
        if ( (index < 0) && it->second.missing ) {
            // the option that it has meanwhile
            index = optionIndex( otherKnob->getEntryID_mt_safe( (int)otherKnob->getValueAtTime(it->first, 0, ViewIdx(0), false, true) ) );
        }
        if (index < 0) {
            return kOfxStatErrValue;
        }
        if ( options.empty() ) {
            firstIndex = index;
        }
        options[it->first + offset] = it->second;
    }
    if ( !knob->isAnimationEnabled() ) {
        // as OfxKeyFrame::copyFrom(): a param that doesn't animate gets the value of the first keyframe (#2341)
        if ( options.empty() ) {
            return set( otherKnob->getEntryID_mt_safe( otherKnob->getValue() ).c_str() );
        }
        knob->setValueFromPlugin(firstIndex, ViewSpec::current(), 0);

        return kOfxStatOK;
    }
    // The plug-in gets one change, with the final keyframes and value: each endChanges() calls instanceChanged, nested
    // or not, so the steps are silent and the change comes at the end. OfxKeyFrame::copyFrom() copies the indices of the
    // other param, which are those of its options: the keyframes then get their options here
    KnobChanges_RAII changes( knob->getHolder() );
    knob->blockValueChanges();
    const OfxStatus stat = OfxKeyFrame::copyFrom(instance, *this, otherKnob, knob, offset, range);
    if (stat == kOfxStatOK) {
        // the value under the keyframes, by its option ID, as set() does for a param that doesn't animate
        const int index = optionIndex( otherKnob->getEntryID_mt_safe( otherKnob->getValue() ) );
        if (index >= 0) {
            knob->setValue(index, ViewSpec::all(), 0, eValueChangedReasonPluginEdited, NULL);
        }
        knob->pasteKeyframeOptions(options, 0);
    }
    knob->unblockValueChanges();
    if (stat == kOfxStatOK) {
        knob->evaluateValueChange(0, knob->getCurrentTime(), ViewIdx(0), eValueChangedReasonPluginEdited);
    }
    changes.end();

    return stat;
}

OfxStatus
OfxStrChoiceInstance::getNumKeys(unsigned int &nKeys) const
{
    return OfxKeyFrame::getNumKeys(_imp->knob.lock().get(), nKeys);
}

OfxStatus
OfxStrChoiceInstance::getKeyTime(int nth,
                                 OfxTime & time) const
{
    return OfxKeyFrame::getKeyTime(_imp->knob.lock(), nth, time);
}

OfxStatus
OfxStrChoiceInstance::getKeyIndex(OfxTime time,
                                  int direction,
                                  int & index) const
{
    return OfxKeyFrame::getKeyIndex(_imp->knob.lock(), time, direction, index);
}

OfxStatus
OfxStrChoiceInstance::deleteKey(OfxTime time)
{
    return OfxKeyFrame::deleteKey(_imp->knob.lock(), time);
}

OfxStatus
OfxStrChoiceInstance::deleteAllKeys()
{
    return OfxKeyFrame::deleteAllKeys( _imp->knob.lock() );
}

KnobIPtr
OfxStrChoiceInstance::getKnob() const
{
    return _imp->knob.lock();
}

////////////////////////// OfxRGBAInstance /////////////////////////////////////////////////

OfxRGBAInstance::OfxRGBAInstance(const OfxEffectInstancePtr& node,
                                 OFX::Host::Param::Descriptor & descriptor)
    : OfxParamToKnob(node)
    , OFX::Host::Param::RGBAInstance( descriptor, node->effectInstance() )
{
    const OFX::Host::Property::Set &properties = getProperties();
    KnobColorPtr knob = checkIfKnobExistsWithNameOrCreate<KnobColor>(descriptor.getName(), this, 4);

    _knob = knob;

    setKnobDefaultKeyFrameInterpolation(*knob, getProperties());
    setRange();
    setDisplayRange();

    const int dims = 4;
    std::vector<double> def(dims);

    properties.getDoublePropertyN(kOfxParamPropDefault, &def[0], dims);
    knob->blockValueChanges();
    for (int i = 0; i < dims; ++i) {
        knob->setDefaultValue(def[i], i);
    }
    knob->unblockValueChanges();

    // kOfxParamPropIncrement and kOfxParamPropDigits only have one dimension,
    // @see Descriptor::addNumericParamProps() in ofxhParam.cpp
    // @see gDoubleParamProps in ofxsPropertyValidation.cpp
    for (int i = 0; i < dims; ++i) {
        std::string dimensionName = properties.getStringProperty(kOfxParamPropDimensionLabel, i);
        knob->setDimensionName(i, dimensionName);
    }
}

OfxStatus
OfxRGBAInstance::get(double & r,
                     double & g,
                     double & b,
                     double & a)
{
    KnobColorPtr color = _knob.lock();

    // all the dimensions, none half set by another thread
    color->readDimensionsAsOne([&]() {
        r = color->getValue(0);
        g = color->getValue(1);
        b = color->getValue(2);
        a = color->getValue(3);
    });

    return kOfxStatOK;
}

OfxStatus
OfxRGBAInstance::get(OfxTime time,
                     double &r,
                     double & g,
                     double & b,
                     double & a)
{
    KnobColorPtr color = _knob.lock();

    // all the dimensions, none half set by another thread
    color->readDimensionsAsOne([&]() {
        r = color->getValueAtTime( time, 0, ViewSpec::current() );
        g = color->getValueAtTime( time, 1, ViewSpec::current() );
        b = color->getValueAtTime( time, 2, ViewSpec::current() );
        a = color->getValueAtTime( time, 3, ViewSpec::current() );
    });

    return kOfxStatOK;
}

OfxStatus
OfxRGBAInstance::set(double r,
                     double g,
                     double b,
                     double a)
{
    KnobColorPtr color = _knob.lock();

    color->setValues(r, g, b, a, ViewSpec::current(), eValueChangedReasonPluginEdited);

    return kOfxStatOK;
}

OfxStatus
OfxRGBAInstance::set(OfxTime time,
                     double r,
                     double g,
                     double b,
                     double a)
{
    KnobColorPtr color = _knob.lock();

    color->setValuesAtTime(time, r, g, b, a, ViewSpec::current(), eValueChangedReasonPluginEdited);

    return kOfxStatOK;
}

OfxStatus
OfxRGBAInstance::derive(OfxTime time,
                        double &r,
                        double & g,
                        double & b,
                        double & a)
{
    KnobColorPtr color = _knob.lock();

    color->readDimensionsAsOne([&]() {
        r = color->getDerivativeAtTime(time, ViewSpec::current(), 0);
        g = color->getDerivativeAtTime(time, ViewSpec::current(), 1);
        b = color->getDerivativeAtTime(time, ViewSpec::current(), 2);
        a = color->getDerivativeAtTime(time, ViewSpec::current(), 3);
    });

    return kOfxStatOK;
}

OfxStatus
OfxRGBAInstance::integrate(OfxTime time1,
                           OfxTime time2,
                           double &r,
                           double & g,
                           double & b,
                           double & a)
{
    KnobColorPtr color = _knob.lock();

    color->readDimensionsAsOne([&]() {
        r = color->getIntegrateFromTimeToTime(time1, time2, ViewSpec::current(), 0);
        g = color->getIntegrateFromTimeToTime(time1, time2, ViewSpec::current(), 1);
        b = color->getIntegrateFromTimeToTime(time1, time2, ViewSpec::current(), 2);
        a = color->getIntegrateFromTimeToTime(time1, time2, ViewSpec::current(), 3);
    });

    return kOfxStatOK;
}

// callback which should set enabled state as appropriate
void
OfxRGBAInstance::setEnabled()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEnabledByPlugin( getEnabled() );
    knob->setStateSetByPlugin();
}

// callback which should set secret state as appropriate
void
OfxRGBAInstance::setSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setSecret( getSecret() );
    knob->setStateSetByPlugin();
}


void
OfxRGBAInstance::setInViewportSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
}

void
OfxRGBAInstance::setInViewportLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextLabel(QString::fromUtf8(getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str()));

}

void
OfxRGBAInstance::setLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setLabel( getParamLabel(this) );
}

void
OfxRGBAInstance::setHint()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setHintToolTip(getHint());
}

void
OfxRGBAInstance::setDefault()
{
    DYNAMIC_PROPERTY_CHECK();
    double def[4];
    _properties.getDoublePropertyN(kOfxParamPropDefault, def, 4);
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setDefaultValuesWithoutApplying(def[0], def[1], def[2], def[3]);
}

void
OfxRGBAInstance::setEvaluateOnChange()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEvaluateOnChange( getEvaluateOnChange() );
}

void
OfxRGBAInstance::setDisplayRange()
{
    DYNAMIC_PROPERTY_CHECK();
    std::vector<double> displayMins(4);
    std::vector<double> displayMaxs(4);
    _properties.getDoublePropertyN(kOfxParamPropDisplayMin, &displayMins[0], displayMins.size());
    _properties.getDoublePropertyN(kOfxParamPropDisplayMax, &displayMaxs[0], displayMaxs.size());
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setDisplayMinimumsAndMaximums(displayMins, displayMaxs);
}

void
OfxRGBAInstance::setRange()
{
    DYNAMIC_PROPERTY_CHECK();
    std::vector<double> mins(4);
    std::vector<double> maxs(4);
    _properties.getDoublePropertyN(kOfxParamPropMin, &mins[0], mins.size());
    _properties.getDoublePropertyN(kOfxParamPropMax, &maxs[0], maxs.size());
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setMinimumsAndMaximums(mins, maxs);
}

KnobIPtr
OfxRGBAInstance::getKnob() const
{
    return _knob.lock();
}

bool
OfxRGBAInstance::isAnimated(int dimension) const
{
    KnobColorPtr color = _knob.lock();

    return color->isAnimated( dimension, ViewSpec::current() );
}

bool
OfxRGBAInstance::isAnimated() const
{
    KnobColorPtr color = _knob.lock();

    return color->isAnimated( 0, ViewSpec::current() ) || color->isAnimated( 1, ViewSpec::current() ) || color->isAnimated( 2, ViewSpec::current() ) || color->isAnimated( 3, ViewSpec::current() );
}

OfxStatus
OfxRGBAInstance::getNumKeys(unsigned int &nKeys) const
{
    return OfxKeyFrame::getNumKeys(_knob.lock().get(), nKeys);
}

OfxStatus
OfxRGBAInstance::getKeyTime(int nth,
                            OfxTime & time) const
{
    return OfxKeyFrame::getKeyTime(_knob.lock(), nth, time);
}

OfxStatus
OfxRGBAInstance::getKeyIndex(OfxTime time,
                             int direction,
                             int & index) const
{
    return OfxKeyFrame::getKeyIndex(_knob.lock(), time, direction, index);
}

OfxStatus
OfxRGBAInstance::deleteKey(OfxTime time)
{
    return OfxKeyFrame::deleteKey(_knob.lock(), time);
}

OfxStatus
OfxRGBAInstance::deleteAllKeys()
{
    return OfxKeyFrame::deleteAllKeys( _knob.lock() );
}

OfxStatus
OfxRGBAInstance::copyFrom(const OFX::Host::Param::Instance &instance,
                          OfxTime offset,
                          const OfxRangeD* range)
{
    const OfxParamToKnob & other = dynamic_cast<const OfxParamToKnob &>(instance);

    return OfxKeyFrame::copyFrom(instance, *this, other.getKnob(), getKnob(), offset, range);
}

////////////////////////// OfxRGBInstance /////////////////////////////////////////////////

OfxRGBInstance::OfxRGBInstance(const OfxEffectInstancePtr& node,
                               OFX::Host::Param::Descriptor & descriptor)
    : OfxParamToKnob(node)
    , OFX::Host::Param::RGBInstance( descriptor, node->effectInstance() )
{
    const OFX::Host::Property::Set &properties = getProperties();
    KnobColorPtr knob  = checkIfKnobExistsWithNameOrCreate<KnobColor>(descriptor.getName(), this, 3);

    _knob = knob;

    setKnobDefaultKeyFrameInterpolation(*knob, getProperties());
    setRange();
    setDisplayRange();

    const int dims = 3;
    std::vector<double> def(dims);
    properties.getDoublePropertyN(kOfxParamPropDefault, &def[0], dims);
    knob->blockValueChanges();
    for (int i = 0; i < dims; ++i) {
        knob->setDefaultValue(def[i], i);
    }
    knob->unblockValueChanges();

    // kOfxParamPropIncrement and kOfxParamPropDigits only have one dimension,
    // @see Descriptor::addNumericParamProps() in ofxhParam.cpp
    // @see gDoubleParamProps in ofxsPropertyValidation.cpp
    for (int i = 0; i < dims; ++i) {
        std::string dimensionName = properties.getStringProperty(kOfxParamPropDimensionLabel, i);
        knob->setDimensionName(i, dimensionName);
    }
}

OfxStatus
OfxRGBInstance::get(double & r,
                    double & g,
                    double & b)
{
    KnobColorPtr color = _knob.lock();

    // all the dimensions, none half set by another thread
    color->readDimensionsAsOne([&]() {
        r = color->getValue(0);
        g = color->getValue(1);
        b = color->getValue(2);
    });

    return kOfxStatOK;
}

OfxStatus
OfxRGBInstance::get(OfxTime time,
                    double & r,
                    double & g,
                    double & b)
{
    KnobColorPtr color = _knob.lock();

    // all the dimensions, none half set by another thread
    color->readDimensionsAsOne([&]() {
        r = color->getValueAtTime(time, 0);
        g = color->getValueAtTime(time, 1);
        b = color->getValueAtTime(time, 2);
    });

    return kOfxStatOK;
}

OfxStatus
OfxRGBInstance::set(double r,
                    double g,
                    double b)
{
    KnobColorPtr color = _knob.lock();

    color->setValues(r, g, b, ViewSpec::current(),  eValueChangedReasonPluginEdited);

    return kOfxStatOK;
}

OfxStatus
OfxRGBInstance::set(OfxTime time,
                    double r,
                    double g,
                    double b)
{
    KnobColorPtr color = _knob.lock();

    color->setValuesAtTime(time, r, g, b, ViewSpec::current(), eValueChangedReasonPluginEdited);

    return kOfxStatOK;
}

OfxStatus
OfxRGBInstance::derive(OfxTime time,
                       double & r,
                       double & g,
                       double & b)
{
    KnobColorPtr color = _knob.lock();

    color->readDimensionsAsOne([&]() {
        r = color->getDerivativeAtTime(time, ViewSpec::current(), 0);
        g = color->getDerivativeAtTime(time, ViewSpec::current(), 1);
        b = color->getDerivativeAtTime(time, ViewSpec::current(), 2);
    });

    return kOfxStatOK;
}

OfxStatus
OfxRGBInstance::integrate(OfxTime time1,
                          OfxTime time2,
                          double &r,
                          double & g,
                          double & b)
{
    KnobColorPtr color = _knob.lock();

    color->readDimensionsAsOne([&]() {
        r = color->getIntegrateFromTimeToTime(time1, time2, ViewSpec::current(), 0);
        g = color->getIntegrateFromTimeToTime(time1, time2, ViewSpec::current(), 1);
        b = color->getIntegrateFromTimeToTime(time1, time2, ViewSpec::current(), 2);
    });

    return kOfxStatOK;
}

void
OfxRGBInstance::setHint()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setHintToolTip(getHint());
}

void
OfxRGBInstance::setDefault()
{
    DYNAMIC_PROPERTY_CHECK();
    double def[3];
    _properties.getDoublePropertyN(kOfxParamPropDefault, def, 3);
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setDefaultValuesWithoutApplying(def[0], def[1], def[2]);
}

// callback which should set enabled state as appropriate
void
OfxRGBInstance::setEnabled()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEnabledByPlugin( getEnabled() );
    knob->setStateSetByPlugin();
}

// callback which should set secret state as appropriate
void
OfxRGBInstance::setSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setSecret( getSecret() );
    knob->setStateSetByPlugin();
}


void
OfxRGBInstance::setInViewportSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
}

void
OfxRGBInstance::setInViewportLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextLabel(QString::fromUtf8(getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str()));

}

void
OfxRGBInstance::setLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setLabel( getParamLabel(this) );
}

void
OfxRGBInstance::setEvaluateOnChange()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEvaluateOnChange( getEvaluateOnChange() );
}

void
OfxRGBInstance::setDisplayRange()
{
    DYNAMIC_PROPERTY_CHECK();
    std::vector<double> displayMins(3);
    std::vector<double> displayMaxs(3);
    _properties.getDoublePropertyN(kOfxParamPropDisplayMin, &displayMins[0], displayMins.size());
    _properties.getDoublePropertyN(kOfxParamPropDisplayMax, &displayMaxs[0], displayMaxs.size());
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setDisplayMinimumsAndMaximums(displayMins, displayMaxs);
}

void
OfxRGBInstance::setRange()
{
    DYNAMIC_PROPERTY_CHECK();
    std::vector<double> mins(3);
    std::vector<double> maxs(3);
    _properties.getDoublePropertyN(kOfxParamPropMin, &mins[0], mins.size());
    _properties.getDoublePropertyN(kOfxParamPropMax, &maxs[0], maxs.size());
    KnobColorPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setMinimumsAndMaximums(mins, maxs);
}

KnobIPtr
OfxRGBInstance::getKnob() const
{
    return _knob.lock();
}

bool
OfxRGBInstance::isAnimated(int dimension) const
{
    KnobColorPtr color = _knob.lock();

    return color->isAnimated( dimension, ViewSpec::current() );
}

bool
OfxRGBInstance::isAnimated() const
{
    KnobColorPtr color = _knob.lock();

    return color->isAnimated( 0, ViewSpec::current() ) || color->isAnimated( 1, ViewSpec::current() ) || color->isAnimated( 2, ViewSpec::current() );
}

OfxStatus
OfxRGBInstance::getNumKeys(unsigned int &nKeys) const
{
    return OfxKeyFrame::getNumKeys(_knob.lock().get(), nKeys);
}

OfxStatus
OfxRGBInstance::getKeyTime(int nth,
                           OfxTime & time) const
{
    return OfxKeyFrame::getKeyTime(_knob.lock(), nth, time);
}

OfxStatus
OfxRGBInstance::getKeyIndex(OfxTime time,
                            int direction,
                            int & index) const
{
    return OfxKeyFrame::getKeyIndex(_knob.lock(), time, direction, index);
}

OfxStatus
OfxRGBInstance::deleteKey(OfxTime time)
{
    return OfxKeyFrame::deleteKey(_knob.lock(), time);
}

OfxStatus
OfxRGBInstance::deleteAllKeys()
{
    return OfxKeyFrame::deleteAllKeys( _knob.lock() );
}

OfxStatus
OfxRGBInstance::copyFrom(const OFX::Host::Param::Instance &instance,
                         OfxTime offset,
                         const OfxRangeD* range)
{
    const OfxParamToKnob & other = dynamic_cast<const OfxParamToKnob &>(instance);

    return OfxKeyFrame::copyFrom(instance, *this, other.getKnob(), getKnob(), offset, range);
}

////////////////////////// OfxDouble2DInstance /////////////////////////////////////////////////

OfxDouble2DInstance::OfxDouble2DInstance(const OfxEffectInstancePtr& node,
                                         OFX::Host::Param::Descriptor & descriptor)
    : OfxParamToKnob(node)
    , OFX::Host::Param::Double2DInstance( descriptor, node->effectInstance() )
{
    const OFX::Host::Property::Set &properties = getProperties();
    const std::string & coordSystem = getDefaultCoordinateSystem();
    const int ofxDims = 2;
    int knobDims = 2;

    _startIndex = 0;

    int isRectangleType = properties.getIntProperty(kNatronOfxParamPropTypeRectangle);
    std::string paramName = descriptor.getName();
    if (isRectangleType == 1) {
        std::size_t found = paramName.find("_position");
        assert(found != std::string::npos);
        paramName = paramName.substr(0, found);
        knobDims = 4;
    } else if (isRectangleType == 2) {
        std::size_t found = paramName.find("_size");
        assert(found != std::string::npos);
        paramName = paramName.substr(0, found);
        knobDims = 4;
        _startIndex = 2;
    }

    KnobDoublePtr dblKnob = node->getKnobByNameAndType<KnobDouble>(paramName);
    if (!dblKnob) {
        dblKnob = checkIfKnobExistsWithNameOrCreate<KnobDouble>(paramName, this, knobDims);
    }
    _knob = dblKnob;
    setKnobDefaultKeyFrameInterpolation(*dblKnob, getProperties());
    setRange();
    setDisplayRange();

    const std::string & doubleType = getDoubleType();
    // disable slider if the type is an absolute position
    if ( (doubleType == kOfxParamDoubleTypeXYAbsolute) ||
         ( doubleType == kOfxParamDoubleTypeNormalisedXYAbsolute) ||
         ( isRectangleType > 0) ) {
        dblKnob->disableSlider();
    }
    // only auto-merge dimensions and show a single slider if this is a scale or a size
    dblKnob->setCanAutoFoldDimensions( (doubleType == kOfxParamDoubleTypeScale) ||
                           (doubleType == kOfxParamDoubleTypeXY) ||
                           (doubleType == kOfxParamDoubleTypeNormalisedXY) );

    if (isRectangleType > 0) {
        dblKnob->setAsRectangle();
    }
    std::vector<double> def(ofxDims);

    setKnobIncrement(*dblKnob, _startIndex, ofxDims, properties);
    setKnobDigits(*dblKnob, _startIndex, ofxDims, properties);
    for (int i = 0; i < ofxDims; ++i) {
        def[i] = properties.getDoubleProperty(kOfxParamPropDefault, i);

        std::string dimensionName = properties.getStringProperty(kOfxParamPropDimensionLabel, i);
        dblKnob->setDimensionName(i + _startIndex, dimensionName);
    }

    // Only create native overlays if there is no interact or kOfxParamPropUseHostOverlayHandle is set
    // see https://github.com/MrKepzie/Natron/issues/932
    // only create automatic overlay for kOfxParamDoubleTypeXYAbsolute and kOfxParamDoubleTypeNormalisedXYAbsolute
    if ( ( !node->effectInstance()->getOverlayInteractMainEntry() && !isRectangleType &&
           ( ( getDoubleType() == kOfxParamDoubleTypeXYAbsolute) ||
             ( getDoubleType() == kOfxParamDoubleTypeNormalisedXYAbsolute) ) ) ||
         ( properties.getIntProperty(kOfxParamPropUseHostOverlayHandle) == 1) ) {
        dblKnob->setHasHostOverlayHandle(true);
    }

    dblKnob->setSpatial(doubleType == kOfxParamDoubleTypeNormalisedXY ||
                        doubleType == kOfxParamDoubleTypeNormalisedXYAbsolute ||
                        doubleType == kOfxParamDoubleTypeXY ||
                        doubleType == kOfxParamDoubleTypeXYAbsolute);
    if ( (doubleType == kOfxParamDoubleTypeNormalisedXY) ||
         ( doubleType == kOfxParamDoubleTypeNormalisedXYAbsolute) ) {
        dblKnob->setValueIsNormalized(0 + _startIndex, eValueIsNormalizedX);
        dblKnob->setValueIsNormalized(1 + _startIndex, eValueIsNormalizedY);
    }
    dblKnob->setDefaultValuesAreNormalized(coordSystem == kOfxParamCoordinatesNormalised ||
                                           doubleType == kOfxParamDoubleTypeNormalisedXY ||
                                           doubleType == kOfxParamDoubleTypeNormalisedXYAbsolute);
    dblKnob->blockValueChanges();
    for (int i = 0; i < ofxDims; ++i) {
        dblKnob->setDefaultValue(def[i], i + _startIndex);
    }
    dblKnob->unblockValueChanges();
}

OfxStatus
OfxDouble2DInstance::get(double & x1,
                         double & x2)
{
    KnobDoublePtr dblKnob = _knob.lock();

    // all the dimensions, none half set by another thread
    dblKnob->readDimensionsAsOne([&]() {
        x1 = dblKnob->getValue(_startIndex);
        x2 = dblKnob->getValue(_startIndex + 1);
    });

    return kOfxStatOK;
}

OfxStatus
OfxDouble2DInstance::get(OfxTime time,
                         double & x1,
                         double & x2)
{
    KnobDoublePtr dblKnob = _knob.lock();

    // all the dimensions, none half set by another thread
    dblKnob->readDimensionsAsOne([&]() {
        x1 = dblKnob->getValueAtTime(time, _startIndex);
        x2 = dblKnob->getValueAtTime(time, _startIndex + 1);
    });

    return kOfxStatOK;
}

OfxStatus
OfxDouble2DInstance::set(double x1,
                         double x2)
{
    KnobDoublePtr knob = _knob.lock();

    knob->setValues(x1, x2, ViewSpec::current(), eValueChangedReasonPluginEdited, _startIndex);

    return kOfxStatOK;
}

OfxStatus
OfxDouble2DInstance::set(OfxTime time,
                         double x1,
                         double x2)
{
    KnobDoublePtr knob = _knob.lock();

    knob->setValuesAtTime(time, x1, x2, ViewSpec::current(), eValueChangedReasonPluginEdited, _startIndex);

    return kOfxStatOK;
}

OfxStatus
OfxDouble2DInstance::derive(OfxTime time,
                            double &x1,
                            double & x2)
{
    KnobDoublePtr knob = _knob.lock();

    knob->readDimensionsAsOne([&]() {
        x1 = knob->getDerivativeAtTime(time, ViewSpec::current(), _startIndex);
        x2 = knob->getDerivativeAtTime(time, ViewSpec::current(), 1 + _startIndex);
    });

    return kOfxStatOK;
}

OfxStatus
OfxDouble2DInstance::integrate(OfxTime time1,
                               OfxTime time2,
                               double &x1,
                               double & x2)
{
    KnobDoublePtr knob = _knob.lock();

    knob->readDimensionsAsOne([&]() {
        x1 = knob->getIntegrateFromTimeToTime(time1, time2, ViewSpec::current(), _startIndex);
        x2 = knob->getIntegrateFromTimeToTime(time1, time2, ViewSpec::current(), 1 + _startIndex);
    });

    return kOfxStatOK;
}

void
OfxDouble2DInstance::setHint()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setHintToolTip(getHint());
}

void
OfxDouble2DInstance::setDefault()
{
    DYNAMIC_PROPERTY_CHECK();
    double def[2];
    _properties.getDoublePropertyN(kOfxParamPropDefault, def, 2);
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    // a rectangle's position and size share a knob: its own dimensions (setDefaultValuesWithoutApplying() sets the
    // first ones)
    for (int i = 0; i < 2; ++i) {
        knob->setDefaultValueWithoutApplying(def[i], _startIndex + i);
    }
}

// callback which should set enabled state as appropriate
void
OfxDouble2DInstance::setEnabled()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEnabledByPlugin( getEnabled() );
    knob->setStateSetByPlugin();
}

// callback which should set secret state as appropriate
void
OfxDouble2DInstance::setSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setSecret( getSecret() );
    knob->setStateSetByPlugin();
}


void
OfxDouble2DInstance::setInViewportSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
}

void
OfxDouble2DInstance::setInViewportLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextLabel(QString::fromUtf8(getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str()));

}

void
OfxDouble2DInstance::setLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setLabel( getParamLabel(this) );
}

void
OfxDouble2DInstance::setEvaluateOnChange()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEvaluateOnChange( getEvaluateOnChange() );
}

void
OfxDouble2DInstance::setDisplayRange()
{
    DYNAMIC_PROPERTY_CHECK();
    std::vector<double> displayMins(2);
    std::vector<double> displayMaxs(2);
    _properties.getDoublePropertyN(kOfxParamPropDisplayMin, &displayMins[0], displayMins.size());
    _properties.getDoublePropertyN(kOfxParamPropDisplayMax, &displayMaxs[0], displayMaxs.size());
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    setKnobDisplayRange(*knob, _startIndex, displayMins, displayMaxs);
}

void
OfxDouble2DInstance::setRange()
{
    DYNAMIC_PROPERTY_CHECK();
    std::vector<double> mins(2);
    std::vector<double> maxs(2);
    _properties.getDoublePropertyN(kOfxParamPropMin, &mins[0], mins.size());
    _properties.getDoublePropertyN(kOfxParamPropMax, &maxs[0], maxs.size());
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    setKnobRange(*knob, _startIndex, mins, maxs);
}

void
OfxDouble2DInstance::setIncrement()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    setKnobIncrement(*knob, _startIndex, 2, getProperties());
}

void
OfxDouble2DInstance::setDigits()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    setKnobDigits(*knob, _startIndex, 2, getProperties());
}

KnobIPtr
OfxDouble2DInstance::getKnob() const
{
    return _knob.lock();
}

bool
OfxDouble2DInstance::isAnimated() const
{
    KnobDoublePtr dblKnob = _knob.lock();

    return dblKnob->isAnimated( 0 + _startIndex, ViewSpec::current() ) || dblKnob->isAnimated( 1 + _startIndex, ViewSpec::current() );
}

OfxStatus
OfxDouble2DInstance::getNumKeys(unsigned int &nKeys) const
{
    return OfxKeyFrame::getNumKeys(_knob.lock().get(), nKeys, _startIndex, _startIndex + 2);
}

OfxStatus
OfxDouble2DInstance::getKeyTime(int nth,
                                OfxTime & time) const
{
    return OfxKeyFrame::getKeyTime(_knob.lock(), nth, time, _startIndex, _startIndex + 2);
}

OfxStatus
OfxDouble2DInstance::getKeyIndex(OfxTime time,
                                 int direction,
                                 int & index) const
{
    return OfxKeyFrame::getKeyIndex(_knob.lock(), time, direction, index, _startIndex, _startIndex + 2);
}

OfxStatus
OfxDouble2DInstance::deleteKey(OfxTime time)
{
    return OfxKeyFrame::deleteKey(_knob.lock(), time, _startIndex, _startIndex + 2);
}

OfxStatus
OfxDouble2DInstance::deleteAllKeys()
{
    return OfxKeyFrame::deleteAllKeys(_knob.lock(), _startIndex, _startIndex + 2);
}

OfxStatus
OfxDouble2DInstance::copyFrom(const OFX::Host::Param::Instance &instance,
                              OfxTime offset,
                              const OfxRangeD* range)
{
    const OfxDouble2DInstance* other = dynamic_cast<const OfxDouble2DInstance*>(&instance);

    if (!other) {
        return kOfxStatErrBadHandle;
    }

    // the knob of a rectangle parameter (kNatronOfxParamPropTypeRectangle) holds its position and its size
    return OfxKeyFrame::copyFrom(instance, *this, other->getKnob(), getKnob(), offset, range, other->_startIndex, _startIndex, 2);
}

////////////////////////// OfxInteger2DInstance /////////////////////////////////////////////////

OfxInteger2DInstance::OfxInteger2DInstance(const OfxEffectInstancePtr& node,
                                           OFX::Host::Param::Descriptor & descriptor)
    : OfxParamToKnob(node)
    , OFX::Host::Param::Integer2DInstance( descriptor, node->effectInstance() )

{
    const OFX::Host::Property::Set &properties = getProperties();
    const int ofxDims = 2;
    int knobDims = 2;

    _startIndex = 0;
    int isRectangleType = properties.getIntProperty(kNatronOfxParamPropTypeRectangle);
    std::string paramName = descriptor.getName();
    if (isRectangleType == 1) {
        std::size_t found = paramName.find("_position");
        assert(found != std::string::npos);
        paramName = paramName.substr(0, found);
        knobDims = 4;
    } else if (isRectangleType == 2) {
        std::size_t found = paramName.find("_size");
        assert(found != std::string::npos);
        paramName = paramName.substr(0, found);
        knobDims = 4;
        _startIndex = 2;
    }


    KnobIntPtr iKnob = node->getKnobByNameAndType<KnobInt>(paramName);
    if (!iKnob) {
        iKnob = checkIfKnobExistsWithNameOrCreate<KnobInt>(paramName, this, knobDims);
    }
    _knob = iKnob;
    setKnobDefaultKeyFrameInterpolation(*iKnob, getProperties());
    setRange();
    setDisplayRange();

    if (isRectangleType) {
        iKnob->setAsRectangle();
    }

    std::array<int, 2> increment;
    std::array<int, 2> def;

    properties.getIntPropertyN(kOfxParamPropDefault, def.data(), ofxDims);
    for (int i = 0; i < ofxDims; ++i) {
        increment[i] = 1; // kOfxParamPropIncrement only exists for Double
        std::string dimensionName = properties.getStringProperty(kOfxParamPropDimensionLabel, i);
        iKnob->setDimensionName(i + _startIndex, dimensionName);
        iKnob->setIncrement(increment[i], _startIndex + i);
    }

    iKnob->blockValueChanges();
    iKnob->setDefaultValue(def[0], 0 + _startIndex);
    iKnob->setDefaultValue(def[1], 1 + _startIndex);
    iKnob->unblockValueChanges();
}

OfxStatus
OfxInteger2DInstance::get(int & x1,
                          int & x2)
{
    KnobIntPtr iKnob = _knob.lock();

    // all the dimensions, none half set by another thread
    iKnob->readDimensionsAsOne([&]() {
        x1 = iKnob->getValue(_startIndex);
        x2 = iKnob->getValue(_startIndex + 1);
    });

    return kOfxStatOK;
}

OfxStatus
OfxInteger2DInstance::get(OfxTime time,
                          int & x1,
                          int & x2)
{
    KnobIntPtr iKnob = _knob.lock();

    // all the dimensions, none half set by another thread
    iKnob->readDimensionsAsOne([&]() {
        x1 = iKnob->getValueAtTime(time, _startIndex);
        x2 = iKnob->getValueAtTime(time, _startIndex + 1);
    });

    return kOfxStatOK;
}

OfxStatus
OfxInteger2DInstance::set(int x1,
                          int x2)
{
    KnobIntPtr knob = _knob.lock();

    knob->setValues(x1, x2, ViewSpec::current(), eValueChangedReasonPluginEdited, _startIndex);

    return kOfxStatOK;
}

OfxStatus
OfxInteger2DInstance::set(OfxTime time,
                          int x1,
                          int x2)
{
    KnobIntPtr knob = _knob.lock();

    knob->setValuesAtTime(time, x1, x2, ViewSpec::current(), eValueChangedReasonPluginEdited, _startIndex);

    return kOfxStatOK;
}

// callback which should set enabled state as appropriate
void
OfxInteger2DInstance::setEnabled()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEnabledByPlugin( getEnabled() );
    knob->setStateSetByPlugin();
}

// callback which should set secret state as appropriate
void
OfxInteger2DInstance::setSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setSecret( getSecret() );
    knob->setStateSetByPlugin();
}


void
OfxInteger2DInstance::setInViewportSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
}

void
OfxInteger2DInstance::setInViewportLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextLabel(QString::fromUtf8(getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str()));

}

void
OfxInteger2DInstance::setLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setLabel( getParamLabel(this) );
}

void
OfxInteger2DInstance::setDisplayRange()
{
    DYNAMIC_PROPERTY_CHECK();
    std::vector<int> displayMins(2);
    std::vector<int> displayMaxs(2);
    getProperties().getIntPropertyN(kOfxParamPropDisplayMin, &displayMins[0], displayMins.size());
    getProperties().getIntPropertyN(kOfxParamPropDisplayMax, &displayMaxs[0], displayMaxs.size());
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    setKnobDisplayRange(*knob, _startIndex, displayMins, displayMaxs);
}

void
OfxInteger2DInstance::setRange()
{
    DYNAMIC_PROPERTY_CHECK();

    std::vector<int> mins(2);
    std::vector<int> maxs(2);
    _properties.getIntPropertyN(kOfxParamPropMin, &mins[0], mins.size());
    _properties.getIntPropertyN(kOfxParamPropMax, &maxs[0], maxs.size());
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    setKnobRange(*knob, _startIndex, mins, maxs);
}

void
OfxInteger2DInstance::setHint()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setHintToolTip(getHint());
}

void
OfxInteger2DInstance::setDefault()
{
    DYNAMIC_PROPERTY_CHECK();
    int def[2];
    _properties.getIntPropertyN(kOfxParamPropDefault, def, 2);
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    // a rectangle's position and size share a knob: its own dimensions (setDefaultValuesWithoutApplying() sets the
    // first ones)
    for (int i = 0; i < 2; ++i) {
        knob->setDefaultValueWithoutApplying(def[i], _startIndex + i);
    }
}

void
OfxInteger2DInstance::setEvaluateOnChange()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEvaluateOnChange( getEvaluateOnChange() );
}

KnobIPtr
OfxInteger2DInstance::getKnob() const
{
    return _knob.lock();
}

OfxStatus
OfxInteger2DInstance::getNumKeys(unsigned int &nKeys) const
{
    return OfxKeyFrame::getNumKeys(_knob.lock().get(), nKeys, _startIndex, 2 + _startIndex);
}

OfxStatus
OfxInteger2DInstance::getKeyTime(int nth,
                                 OfxTime & time) const
{
    return OfxKeyFrame::getKeyTime(_knob.lock(), nth, time, _startIndex, 2 + _startIndex);
}

OfxStatus
OfxInteger2DInstance::getKeyIndex(OfxTime time,
                                  int direction,
                                  int & index) const
{
    return OfxKeyFrame::getKeyIndex(_knob.lock(), time, direction, index, _startIndex, 2 + _startIndex);
}

OfxStatus
OfxInteger2DInstance::deleteKey(OfxTime time)
{
    return OfxKeyFrame::deleteKey(_knob.lock(), time, _startIndex, 2 + _startIndex);
}

OfxStatus
OfxInteger2DInstance::deleteAllKeys()
{
    return OfxKeyFrame::deleteAllKeys(_knob.lock(), _startIndex, 2 + _startIndex);
}

OfxStatus
OfxInteger2DInstance::copyFrom(const OFX::Host::Param::Instance &instance,
                               OfxTime offset,
                               const OfxRangeD* range)
{
    const OfxInteger2DInstance* other = dynamic_cast<const OfxInteger2DInstance*>(&instance);

    if (!other) {
        return kOfxStatErrBadHandle;
    }

    // as OfxDouble2DInstance::copyFrom(): the knob of a rectangle holds its position and its size
    return OfxKeyFrame::copyFrom(instance, *this, other->getKnob(), getKnob(), offset, range, other->_startIndex, _startIndex, 2);
}

////////////////////////// OfxDouble3DInstance /////////////////////////////////////////////////

OfxDouble3DInstance::OfxDouble3DInstance(const OfxEffectInstancePtr& node,
                                         OFX::Host::Param::Descriptor & descriptor)
    : OfxParamToKnob(node)
    , OFX::Host::Param::Double3DInstance( descriptor, node->effectInstance() )
{
    const int ofxDims = 3;
    const OFX::Host::Property::Set &properties = getProperties();
    int knobDims = 3;
    int isMatrixType = properties.getIntProperty(kNatronOfxParamPropDoubleTypeMatrix3x3);
    std::string paramName = descriptor.getName();

    _startIndex = 0;
    if (isMatrixType == 1) {
        std::size_t found = paramName.find("_row1");
        assert(found != std::string::npos);
        paramName = paramName.substr(0, found);
        knobDims = 9;
    } else if (isMatrixType == 2) {
        std::size_t found = paramName.find("_row2");
        assert(found != std::string::npos);
        paramName = paramName.substr(0, found);
        knobDims = 9;
        _startIndex = 3;
    } else if (isMatrixType == 3) {
        std::size_t found = paramName.find("_row3");
        assert(found != std::string::npos);
        paramName = paramName.substr(0, found);
        knobDims = 9;
        _startIndex = 6;
    }


    KnobDoublePtr knob = node->getKnobByNameAndType<KnobDouble>(paramName);
    if (!knob) {
        knob = checkIfKnobExistsWithNameOrCreate<KnobDouble>(paramName, this, knobDims);
    }
    _knob = knob;
    setKnobDefaultKeyFrameInterpolation(*knob, getProperties());
    setRange();
    setDisplayRange();

    const std::string & doubleType = getDoubleType();
    // only auto-merge dimensions and show a single slider if this is a scale
    knob->setCanAutoFoldDimensions(doubleType == kOfxParamDoubleTypeScale);

    std::vector<double> def(ofxDims);

    setKnobIncrement(*knob, _startIndex, ofxDims, properties);
    setKnobDigits(*knob, _startIndex, ofxDims, properties);
    for (int i = 0; i < ofxDims; ++i) {
        def[i] = properties.getDoubleProperty(kOfxParamPropDefault, i);
        std::string dimensionName = properties.getStringProperty(kOfxParamPropDimensionLabel, i);
        knob->setDimensionName(_startIndex + i, dimensionName);
    }

    knob->blockValueChanges();
    for (int i = 0; i <  ofxDims; ++i) {
        knob->setDefaultValue(def[i], _startIndex + i);
    }
    knob->unblockValueChanges();
}

OfxStatus
OfxDouble3DInstance::get(double & x1,
                         double & x2,
                         double & x3)
{
    KnobDoublePtr knob = _knob.lock();

    // all the dimensions, none half set by another thread
    knob->readDimensionsAsOne([&]() {
        x1 = knob->getValue(0 + _startIndex);
        x2 = knob->getValue(1 + _startIndex);
        x3 = knob->getValue(2 + _startIndex);
    });

    return kOfxStatOK;
}

OfxStatus
OfxDouble3DInstance::get(OfxTime time,
                         double & x1,
                         double & x2,
                         double & x3)
{
    KnobDoublePtr knob = _knob.lock();

    // all the dimensions, none half set by another thread
    knob->readDimensionsAsOne([&]() {
        x1 = knob->getValueAtTime(time, 0 + _startIndex);
        x2 = knob->getValueAtTime(time, 1 + _startIndex);
        x3 = knob->getValueAtTime(time, 2 + _startIndex);
    });

    return kOfxStatOK;
}

OfxStatus
OfxDouble3DInstance::set(double x1,
                         double x2,
                         double x3)
{
    KnobDoublePtr knob = _knob.lock();

    knob->setValues(x1, x2, x3, ViewSpec::current(), eValueChangedReasonPluginEdited, _startIndex);

    return kOfxStatOK;
}

OfxStatus
OfxDouble3DInstance::set(OfxTime time,
                         double x1,
                         double x2,
                         double x3)
{
    KnobDoublePtr knob = _knob.lock();

    knob->setValuesAtTime(time, x1, x2, x3, ViewSpec::current(), eValueChangedReasonPluginEdited, _startIndex);

    return kOfxStatOK;
}

OfxStatus
OfxDouble3DInstance::derive(OfxTime time,
                            double & x1,
                            double & x2,
                            double & x3)
{
    KnobDoublePtr knob = _knob.lock();

    knob->readDimensionsAsOne([&]() {
        x1 = knob->getDerivativeAtTime(time, ViewSpec::current(), 0 + _startIndex);
        x2 = knob->getDerivativeAtTime(time, ViewSpec::current(), 1 + _startIndex);
        x3 = knob->getDerivativeAtTime(time, ViewSpec::current(), 2 + _startIndex);
    });

    return kOfxStatOK;
}

OfxStatus
OfxDouble3DInstance::integrate(OfxTime time1,
                               OfxTime time2,
                               double &x1,
                               double & x2,
                               double & x3)
{
    KnobDoublePtr knob = _knob.lock();

    knob->readDimensionsAsOne([&]() {
        x1 = knob->getIntegrateFromTimeToTime(time1, time2, ViewSpec::current(), 0 + _startIndex);
        x2 = knob->getIntegrateFromTimeToTime(time1, time2, ViewSpec::current(), 1 + _startIndex);
        x3 = knob->getIntegrateFromTimeToTime(time1, time2, ViewSpec::current(), 2 + _startIndex);
    });

    return kOfxStatOK;
}

void
OfxDouble3DInstance::setHint()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setHintToolTip(getHint());
}

void
OfxDouble3DInstance::setDefault()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    // the rows of a 3x3 matrix share a knob: the row's own dimensions (setDefaultValuesWithoutApplying() sets the
    // first ones)
    for (int i = 0; i < 3; ++i) {
        knob->setDefaultValueWithoutApplying(_properties.getDoubleProperty(kOfxParamPropDefault, i), _startIndex + i);
    }
}

// callback which should set enabled state as appropriate
void
OfxDouble3DInstance::setEnabled()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEnabledByPlugin( getEnabled() );
    knob->setStateSetByPlugin();
}

// callback which should set secret state as appropriate
void
OfxDouble3DInstance::setSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setSecret( getSecret() );
    knob->setStateSetByPlugin();
}


void
OfxDouble3DInstance::setInViewportSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
}

void
OfxDouble3DInstance::setInViewportLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextLabel(QString::fromUtf8(getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str()));

}

void
OfxDouble3DInstance::setLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setLabel( getParamLabel(this) );
}

void
OfxDouble3DInstance::setDisplayRange()
{
    DYNAMIC_PROPERTY_CHECK();
    std::vector<double> displayMins(3);
    std::vector<double> displayMaxs(3);
    _properties.getDoublePropertyN(kOfxParamPropDisplayMin, &displayMins[0], displayMins.size());
    _properties.getDoublePropertyN(kOfxParamPropDisplayMax, &displayMaxs[0], displayMaxs.size());
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    setKnobDisplayRange(*knob, _startIndex, displayMins, displayMaxs);
}

void
OfxDouble3DInstance::setRange()
{
    DYNAMIC_PROPERTY_CHECK();
    std::vector<double> mins(3);
    std::vector<double> maxs(3);
    _properties.getDoublePropertyN(kOfxParamPropMin, &mins[0], mins.size());
    _properties.getDoublePropertyN(kOfxParamPropMax, &maxs[0], maxs.size());
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    setKnobRange(*knob, _startIndex, mins, maxs);
}

void
OfxDouble3DInstance::setIncrement()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    setKnobIncrement(*knob, _startIndex, 3, getProperties());
}

void
OfxDouble3DInstance::setDigits()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    setKnobDigits(*knob, _startIndex, 3, getProperties());
}

void
OfxDouble3DInstance::setEvaluateOnChange()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobDoublePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEvaluateOnChange( getEvaluateOnChange() );
}

KnobIPtr
OfxDouble3DInstance::getKnob() const
{
    return _knob.lock();
}

bool
OfxDouble3DInstance::isAnimated(int dimension) const
{
    KnobDoublePtr knob = _knob.lock();

    return knob->isAnimated( dimension + _startIndex, ViewSpec::current() );
}

bool
OfxDouble3DInstance::isAnimated() const
{
    KnobDoublePtr knob = _knob.lock();

    return knob->isAnimated( 0 + _startIndex, ViewSpec::current() ) || knob->isAnimated( 1 + _startIndex, ViewSpec::current() ) || knob->isAnimated( 2 + _startIndex, ViewSpec::current() );
}

OfxStatus
OfxDouble3DInstance::getNumKeys(unsigned int &nKeys) const
{
    return OfxKeyFrame::getNumKeys(_knob.lock().get(), nKeys, _startIndex, 3 + _startIndex);
}

OfxStatus
OfxDouble3DInstance::getKeyTime(int nth,
                                OfxTime & time) const
{
    return OfxKeyFrame::getKeyTime(_knob.lock(), nth, time, _startIndex, 3 + _startIndex);
}

OfxStatus
OfxDouble3DInstance::getKeyIndex(OfxTime time,
                                 int direction,
                                 int & index) const
{
    return OfxKeyFrame::getKeyIndex(_knob.lock(), time, direction, index, _startIndex, 3 + _startIndex);
}

OfxStatus
OfxDouble3DInstance::deleteKey(OfxTime time)
{
    return OfxKeyFrame::deleteKey(_knob.lock(), time, _startIndex, 3 + _startIndex);
}

OfxStatus
OfxDouble3DInstance::deleteAllKeys()
{
    return OfxKeyFrame::deleteAllKeys(_knob.lock(), _startIndex, 3 + _startIndex);
}

OfxStatus
OfxDouble3DInstance::copyFrom(const OFX::Host::Param::Instance &instance,
                              OfxTime offset,
                              const OfxRangeD* range)
{
    const OfxDouble3DInstance* other = dynamic_cast<const OfxDouble3DInstance*>(&instance);

    if (!other) {
        return kOfxStatErrBadHandle;
    }

    // the knob of a 3x3 matrix parameter (kNatronOfxParamPropDoubleTypeMatrix3x3) holds its three rows
    return OfxKeyFrame::copyFrom(instance, *this, other->getKnob(), getKnob(), offset, range, other->_startIndex, _startIndex, 3);
}

////////////////////////// OfxInteger3DInstance /////////////////////////////////////////////////

OfxInteger3DInstance::OfxInteger3DInstance(const OfxEffectInstancePtr&node,
                                           OFX::Host::Param::Descriptor & descriptor)
    : OfxParamToKnob(node)
    , OFX::Host::Param::Integer3DInstance( descriptor, node->effectInstance() )
{
    const int dims = 3;
    const OFX::Host::Property::Set &properties = getProperties();
    KnobIntPtr knob = checkIfKnobExistsWithNameOrCreate<KnobInt>(descriptor.getName(), this, dims);

    _knob = knob;

    setKnobDefaultKeyFrameInterpolation(*knob, getProperties());
    setRange();
    setDisplayRange();

    std::vector<int> increment(dims);
    std::vector<int> def(dims);

    for (int i = 0; i < dims; ++i) {
        int incr = properties.getIntProperty(kOfxParamPropIncrement, i);
        increment[i] = incr != 0 ?  incr : 1;
        def[i] = properties.getIntProperty(kOfxParamPropDefault, i);

        std::string dimensionName = properties.getStringProperty(kOfxParamPropDimensionLabel, i);
        knob->setDimensionName(i, dimensionName);
    }

    knob->setIncrement(increment);
    knob->blockValueChanges();
    knob->setDefaultValue(def[0], 0);
    knob->setDefaultValue(def[1], 1);
    knob->setDefaultValue(def[2], 2);
    knob->unblockValueChanges();
}

OfxStatus
OfxInteger3DInstance::get(int & x1,
                          int & x2,
                          int & x3)
{
    KnobIntPtr knob = _knob.lock();

    // all the dimensions, none half set by another thread
    knob->readDimensionsAsOne([&]() {
        x1 = knob->getValue(0);
        x2 = knob->getValue(1);
        x3 = knob->getValue(2);
    });

    return kOfxStatOK;
}

OfxStatus
OfxInteger3DInstance::get(OfxTime time,
                          int & x1,
                          int & x2,
                          int & x3)
{
    KnobIntPtr knob = _knob.lock();

    // all the dimensions, none half set by another thread
    knob->readDimensionsAsOne([&]() {
        x1 = knob->getValueAtTime(time, 0);
        x2 = knob->getValueAtTime(time, 1);
        x3 = knob->getValueAtTime(time, 2);
    });

    return kOfxStatOK;
}

OfxStatus
OfxInteger3DInstance::set(int x1,
                          int x2,
                          int x3)
{
    KnobIntPtr knob = _knob.lock();

    knob->setValues(x1, x2, x3, ViewSpec::current(), eValueChangedReasonPluginEdited);

    return kOfxStatOK;
}

OfxStatus
OfxInteger3DInstance::set(OfxTime time,
                          int x1,
                          int x2,
                          int x3)
{
    KnobIntPtr knob = _knob.lock();

    knob->setValuesAtTime(time, x1, x2, x3, ViewSpec::current(), eValueChangedReasonPluginEdited);

    return kOfxStatOK;
}

void
OfxInteger3DInstance::setHint()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setHintToolTip(getHint());
}

void
OfxInteger3DInstance::setDefault()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setDefaultValuesWithoutApplying(_properties.getIntProperty(kOfxParamPropDefault, 0), _properties.getIntProperty(kOfxParamPropDefault, 1), _properties.getIntProperty(kOfxParamPropDefault, 2));
}

// callback which should set enabled state as appropriate
void
OfxInteger3DInstance::setEnabled()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEnabledByPlugin( getEnabled() );
    knob->setStateSetByPlugin();
}

// callback which should set secret state as appropriate
void
OfxInteger3DInstance::setSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setSecret( getSecret() );
    knob->setStateSetByPlugin();
}


void
OfxInteger3DInstance::setInViewportSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
}

void
OfxInteger3DInstance::setInViewportLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextLabel(QString::fromUtf8(getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str()));

}

void
OfxInteger3DInstance::setLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setLabel( getParamLabel(this) );
}

void
OfxInteger3DInstance::setDisplayRange()
{
    DYNAMIC_PROPERTY_CHECK();
    std::vector<int> displayMins(3);
    std::vector<int> displayMaxs(3);
    getProperties().getIntPropertyN(kOfxParamPropDisplayMin, &displayMins[0], displayMins.size());
    getProperties().getIntPropertyN(kOfxParamPropDisplayMax, &displayMaxs[0], displayMaxs.size());
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setDisplayMinimumsAndMaximums(displayMins, displayMaxs);
}

void
OfxInteger3DInstance::setRange()
{
    DYNAMIC_PROPERTY_CHECK();
    std::vector<int> mins(3);
    std::vector<int> maxs(3);
    _properties.getIntPropertyN(kOfxParamPropMin, &mins[0], mins.size());
    _properties.getIntPropertyN(kOfxParamPropMax, &maxs[0], maxs.size());
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setMinimumsAndMaximums(mins, maxs);
}

void
OfxInteger3DInstance::setEvaluateOnChange()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobIntPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEvaluateOnChange( getEvaluateOnChange() );
}

KnobIPtr
OfxInteger3DInstance::getKnob() const
{
    return _knob.lock();
}

OfxStatus
OfxInteger3DInstance::getNumKeys(unsigned int &nKeys) const
{
    return OfxKeyFrame::getNumKeys(_knob.lock().get(), nKeys);
}

OfxStatus
OfxInteger3DInstance::getKeyTime(int nth,
                                 OfxTime & time) const
{
    return OfxKeyFrame::getKeyTime(_knob.lock(), nth, time);
}

OfxStatus
OfxInteger3DInstance::getKeyIndex(OfxTime time,
                                  int direction,
                                  int & index) const
{
    return OfxKeyFrame::getKeyIndex(_knob.lock(), time, direction, index);
}

OfxStatus
OfxInteger3DInstance::deleteKey(OfxTime time)
{
    return OfxKeyFrame::deleteKey(_knob.lock(), time);
}

OfxStatus
OfxInteger3DInstance::deleteAllKeys()
{
    return OfxKeyFrame::deleteAllKeys( _knob.lock() );
}

OfxStatus
OfxInteger3DInstance::copyFrom(const OFX::Host::Param::Instance &instance,
                               OfxTime offset,
                               const OfxRangeD* range)
{
    const OfxParamToKnob & other = dynamic_cast<const OfxParamToKnob &>(instance);

    return OfxKeyFrame::copyFrom(instance, *this, other.getKnob(), getKnob(), offset, range);
}

////////////////////////// OfxViewParamInstance /////////////////////////////////////////////////

// the options of the menus of a view param: the views of the project
static std::vector<ChoiceOption>
viewOptions(const std::vector<std::string>& views)
{
    std::vector<ChoiceOption> options( views.size() );

    for (std::size_t i = 0; i < views.size(); ++i) {
        options[i].id = views[i];
    }

    return options;
}

// the views of the project of the knob's holder (the main view only if there is no project)
static std::vector<std::string>
projectViews(const KnobHolder* holder)
{
    AppInstancePtr app = holder ? holder->getApp() : AppInstancePtr();
    ProjectPtr project = app ? app->getProject() : ProjectPtr();

    if (!project) {
        return std::vector<std::string>( 1, std::string("Main") );
    }

    return project->getProjectViewNames();
}

void
OfxParamToKnob::onProjectViewsChanged()
{
    KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( getKnob() );

    if ( !knob || (knob->getOptionRestoration() != KnobChoice::eOptionRestorationIndex) ) {
        return;
    }
    const std::vector<ChoiceOption> oldOptions = knob->getEntries_mt_safe();
    std::vector<std::string> oldViews( oldOptions.size() );
    for (std::size_t i = 0; i < oldOptions.size(); ++i) {
        oldViews[i] = oldOptions[i].id;
    }
    const std::vector<std::string> views = projectViews( knob->getHolder() );
    const int nDims = knob->getDimension();
    // the knob that holds the values: the param of a group that this one is an alias of (a param picked or
    // exported to a group, KnobHelper::createDuplicateOnHolder()), which has the same dimensions and gets the
    // options of this one (KnobChoice::handleSignalSlotsForAliasLink())
    KnobChoicePtr values = std::dynamic_pointer_cast<KnobChoice>( knob->getAliasMaster() );
    if ( !values || ( values->getDimension() != nDims ) ) {
        values = knob;
    }
    // the new index of the view chosen in each dimension, -1 if it doesn't change
    std::vector<int> newIndex(nDims, -1);
    // the keyframes of an animated dimension follow their views as the value does: the time and the new index of
    // each keyframe whose index changes
    std::vector<std::vector<std::pair<double, int> > > newKeyIndex(nDims);
    std::vector<std::string> removed(nDims);
    _removedViews.resize(nDims);
    _removedKeyframeViews.resize(nDims);
    for (int i = 0; i < nDims; ++i) {
        // a dimension driven by an expression or another param keeps its indices
        if ( !values->getExpression(i).empty() || values->isSlave(i) ) {
            _removedViews[i].clear();
            _removedKeyframeViews[i].clear();
            continue;
        }
        if ( values->isAnimated(i) ) {
            _removedViews[i].clear();
            const CurvePtr curve = values->getCurve(ViewIdx(0), i, true);
            const KeyFrameSet keys = curve ? curve->getKeyFrames_mt_safe() : KeyFrameSet();
            // the memories of the keyframes that are still there
            std::map<double, RemovedViewChoices> memories;
            for (KeyFrameSet::const_iterator it = keys.begin(); it != keys.end(); ++it) {
                const double time = it->getTime();
                RemovedViewChoices& memory = memories[time];
                const std::map<double, RemovedViewChoices>::iterator kept = _removedKeyframeViews[i].find(time);
                if ( kept != _removedKeyframeViews[i].end() ) {
                    memory = kept->second;
                }
                const int index = (int)it->getValue();
                std::string keyRemoved;
                const int newKey = remapChosenView(index, oldViews, views, &memory, &keyRemoved);
                if ( (newKey >= 0) && (newKey != index) ) {
                    newKeyIndex[i].push_back( std::make_pair(time, newKey) );
                }
                if ( removed[i].empty() ) {
                    removed[i] = keyRemoved;
                }
            }
            _removedKeyframeViews[i].swap(memories);
            continue;
        }
        _removedKeyframeViews[i].clear();
        newIndex[i] = remapChosenView(values->getValue(i), oldViews, views, &_removedViews[i], &removed[i]);
    }
    knob->populateChoices( viewOptions(views) );
    // one change of the holder for all the values and keyframes: one instance-changed action and one render
    const KnobChanges_RAII changes( values->getHolder() );
    for (int i = 0; i < nDims; ++i) {
        if ( (newIndex[i] >= 0) && ( newIndex[i] != values->getValue(i) ) ) {
            values->setValue(newIndex[i], ViewSpec::all(), i, eValueChangedReasonNatronInternalEdited, NULL);
        }
        for (std::size_t k = 0; k < newKeyIndex[i].size(); ++k) {
            KeyFrame key;
            values->setValueAtTime(newKeyIndex[i][k].first, newKeyIndex[i][k].second, ViewSpec::all(), i,
                                   eValueChangedReasonNatronInternalEdited, &key);
        }
        if ( !removed[i].empty() && !views.empty() ) {
            knob->warnMissingOption(removed[i], KnobChoice::eMissingOptionUsingMainView, ChoiceOption(views[0]));
        }
    }
}

template <class OFXPARAM>
OfxViewParamInstance<OFXPARAM>::OfxViewParamInstance(const OfxEffectInstancePtr& node,
                                                     OFX::Host::Param::Descriptor & descriptor,
                                                     int dimension)
    : OfxParamToKnob(node)
    , OFXPARAM( descriptor, node->effectInstance() )
{
    const OFX::Host::Property::Set &properties = this->getProperties();
    KnobChoicePtr knob = checkIfKnobExistsWithNameOrCreate<KnobChoice>(descriptor.getName(), this, dimension);

    _knob = knob;
    knob->setOptionRestoration(KnobChoice::eOptionRestorationIndex);
    knob->populateChoices( viewOptions( projectViews( knob->getHolder() ) ) );
    knob->blockValueChanges();
    for (int i = 0; i < dimension; ++i) {
        knob->setDefaultValue(properties.getIntProperty(kOfxParamPropDefault, i), i);
        knob->setDimensionName( i, properties.getStringProperty(kOfxParamPropDimensionLabel, i) );
    }
    knob->unblockValueChanges();

    EffectInstancePtr holder = getKnobHolder();
    AppInstancePtr app = holder ? holder->getApp() : AppInstancePtr();
    if ( app && app->getProject() ) {
        QObject::connect( app->getProject().get(), SIGNAL(projectViewsChanged()), this, SLOT(onProjectViewsChanged()) );
    }
}

template <class OFXPARAM>
OfxStatus
OfxViewParamInstance<OFXPARAM>::getViews(const OfxTime* time,
                                         int* views,
                                         int count)
{
    KnobChoicePtr knob = _knob.lock();

    if (!knob) {
        return kOfxStatErrBadHandle;
    }
    for (int i = 0; i < count; ++i) {
        const int index = time ? knob->getValueAtTime(*time, i) : knob->getValue(i);
        views[i] = knob->optionIndexOrFirst(index);
    }

    return kOfxStatOK;
}

template <class OFXPARAM>
OfxStatus
OfxViewParamInstance<OFXPARAM>::setViews(const OfxTime* time,
                                         const int* views,
                                         int count)
{
    KnobChoicePtr knob = _knob.lock();

    if (!knob) {
        return kOfxStatErrBadHandle;
    }
    if (count == 2) {
        // a single change (as OfxInteger2DInstance::set())
        if (time) {
            knob->setValuesAtTime(*time, views[0], views[1], ViewSpec::current(), eValueChangedReasonPluginEdited);
        } else {
            knob->setValues(views[0], views[1], ViewSpec::current(), eValueChangedReasonPluginEdited);
        }
    } else if (time) {
        knob->setValueAtTimeFromPlugin(*time, views[0], ViewSpec::current(), 0);
    } else {
        knob->setValueFromPlugin(views[0], ViewSpec::current(), 0);
    }

    return kOfxStatOK;
}

template <class OFXPARAM>
void
OfxViewParamInstance<OFXPARAM>::setEnabled()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEnabledByPlugin( this->getEnabled() );
}

template <class OFXPARAM>
void
OfxViewParamInstance<OFXPARAM>::setLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setLabel( getParamLabel(this) );
}

template <class OFXPARAM>
void
OfxViewParamInstance<OFXPARAM>::setSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setSecret( this->getSecret() );
}

template <class OFXPARAM>
void
OfxViewParamInstance<OFXPARAM>::setHint()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setHintToolTip( this->getHint() );
}

template <class OFXPARAM>
void
OfxViewParamInstance<OFXPARAM>::setDefault()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    for (int i = 0; i < knob->getDimension(); ++i) {
        knob->setDefaultValueWithoutApplying(this->getProperties().getIntProperty(kOfxParamPropDefault, i), i);
    }
}

template <class OFXPARAM>
void
OfxViewParamInstance<OFXPARAM>::setEvaluateOnChange()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEvaluateOnChange( this->getEvaluateOnChange() );
}

template <class OFXPARAM>
void
OfxViewParamInstance<OFXPARAM>::setInViewportSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextSecret( this->getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
}

template <class OFXPARAM>
void
OfxViewParamInstance<OFXPARAM>::setInViewportLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextLabel( QString::fromUtf8( this->getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str() ) );
}

template <class OFXPARAM>
OfxStatus
OfxViewParamInstance<OFXPARAM>::getNumKeys(unsigned int &nKeys) const
{
    return OfxKeyFrame::getNumKeys(_knob.lock().get(), nKeys);
}

template <class OFXPARAM>
OfxStatus
OfxViewParamInstance<OFXPARAM>::getKeyTime(int nth,
                                           OfxTime & time) const
{
    return OfxKeyFrame::getKeyTime(_knob.lock(), nth, time);
}

template <class OFXPARAM>
OfxStatus
OfxViewParamInstance<OFXPARAM>::getKeyIndex(OfxTime time,
                                            int direction,
                                            int & index) const
{
    return OfxKeyFrame::getKeyIndex(_knob.lock(), time, direction, index);
}

template <class OFXPARAM>
OfxStatus
OfxViewParamInstance<OFXPARAM>::deleteKey(OfxTime time)
{
    return OfxKeyFrame::deleteKey(_knob.lock(), time);
}

template <class OFXPARAM>
OfxStatus
OfxViewParamInstance<OFXPARAM>::deleteAllKeys()
{
    return OfxKeyFrame::deleteAllKeys( _knob.lock() );
}

template <class OFXPARAM>
OfxStatus
OfxViewParamInstance<OFXPARAM>::copyFrom(const OFX::Host::Param::Instance &instance,
                                         OfxTime offset,
                                         const OfxRangeD* range)
{
    const OfxParamToKnob & other = dynamic_cast<const OfxParamToKnob &>(instance);

    return OfxKeyFrame::copyFrom(instance, *this, other.getKnob(), getKnob(), offset, range);
}

template <class OFXPARAM>
KnobIPtr
OfxViewParamInstance<OFXPARAM>::getKnob() const
{
    return _knob.lock();
}

template class OfxViewParamInstance<OFX::Host::Param::IntegerInstance>;
template class OfxViewParamInstance<OFX::Host::Param::Integer2DInstance>;

OfxViewChooserInstance::OfxViewChooserInstance(const OfxEffectInstancePtr& node,
                                               OFX::Host::Param::Descriptor & descriptor)
    : OfxViewParamInstance<OFX::Host::Param::IntegerInstance>(node, descriptor, 1)
{
}

OfxStatus
OfxViewChooserInstance::get(int & v)
{
    return getViews(NULL, &v, 1);
}

OfxStatus
OfxViewChooserInstance::get(OfxTime time,
                            int & v)
{
    return getViews(&time, &v, 1);
}

OfxStatus
OfxViewChooserInstance::set(int v)
{
    return setViews(NULL, &v, 1);
}

OfxStatus
OfxViewChooserInstance::set(OfxTime time,
                            int v)
{
    return setViews(&time, &v, 1);
}

OfxViewPairInstance::OfxViewPairInstance(const OfxEffectInstancePtr& node,
                                         OFX::Host::Param::Descriptor & descriptor)
    : OfxViewParamInstance<OFX::Host::Param::Integer2DInstance>(node, descriptor, 2)
{
}

OfxStatus
OfxViewPairInstance::get(int & v1,
                         int & v2)
{
    int v[2];
    OfxStatus stat = getViews(NULL, v, 2);

    v1 = v[0];
    v2 = v[1];

    return stat;
}

OfxStatus
OfxViewPairInstance::get(OfxTime time,
                         int & v1,
                         int & v2)
{
    int v[2];
    OfxStatus stat = getViews(&time, v, 2);

    v1 = v[0];
    v2 = v[1];

    return stat;
}

OfxStatus
OfxViewPairInstance::set(int v1,
                         int v2)
{
    const int v[2] = { v1, v2 };

    return setViews(NULL, v, 2);
}

OfxStatus
OfxViewPairInstance::set(OfxTime time,
                         int v1,
                         int v2)
{
    const int v[2] = { v1, v2 };

    return setViews(&time, v, 2);
}

////////////////////////// OfxGroupInstance /////////////////////////////////////////////////

OfxGroupInstance::OfxGroupInstance(const OfxEffectInstancePtr& node,
                                   OFX::Host::Param::Descriptor & descriptor)
    : OfxParamToKnob(node)
    , OFX::Host::Param::GroupInstance( descriptor, node->effectInstance() )
    , _groupKnob()
{
    const OFX::Host::Property::Set &properties = getProperties();
    int isTab = properties.getIntProperty(kFnOfxParamPropGroupIsTab);
    KnobGroupPtr group = checkIfKnobExistsWithNameOrCreate<KnobGroup>(descriptor.getName(), this, 1);

    _groupKnob = group;
    int opened = properties.getIntProperty(kOfxParamPropGroupOpen);
    if (isTab) {
        group->setAsTab();
    }

    group->blockValueChanges();
    group->setDefaultValue(opened, 0);
    group->unblockValueChanges();
}

void
OfxGroupInstance::addKnob(KnobIPtr k)
{
    _groupKnob.lock()->addKnob(k);
}

KnobIPtr
OfxGroupInstance::getKnob() const
{
    return _groupKnob.lock();
}

void
OfxGroupInstance::setHint()
{
    DYNAMIC_PROPERTY_CHECK();
    _groupKnob.lock()->setHintToolTip(getHint());
}

void
OfxGroupInstance::setEnabled()
{
    DYNAMIC_PROPERTY_CHECK();
    _groupKnob.lock()->setEnabledByPlugin( getEnabled() );
    _groupKnob.lock()->setStateSetByPlugin();
}

// callback which should set secret state as appropriate
void
OfxGroupInstance::setSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    _groupKnob.lock()->setSecret( getSecret() );
    _groupKnob.lock()->setStateSetByPlugin();
}


void
OfxGroupInstance::setInViewportSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    _groupKnob.lock()->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
}

void
OfxGroupInstance::setInViewportLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    _groupKnob.lock()->setInViewerContextLabel(QString::fromUtf8(getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str()));

}

void
OfxGroupInstance::setLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    _groupKnob.lock()->setLabel( getParamLabel(this) );
}

void
OfxGroupInstance::setOpen()
{
    DYNAMIC_PROPERTY_CHECK();
    int opened = getProperties().getIntProperty(kOfxParamPropGroupOpen);
    _groupKnob.lock()->setValue((bool)opened);
}

////////////////////////// OfxPageInstance /////////////////////////////////////////////////


OfxPageInstance::OfxPageInstance(const OfxEffectInstancePtr& node,
                                 OFX::Host::Param::Descriptor & descriptor)
    : OfxParamToKnob(node)
    , OFX::Host::Param::PageInstance( descriptor, node->effectInstance() )
    , _pageKnob()
{
    EffectInstancePtr holder = getKnobHolder();

    assert(holder);

    _pageKnob = checkIfKnobExistsWithNameOrCreate<KnobPage>(descriptor.getName(), this, 1);
}

// callback which should set enabled state as appropriate
void
OfxPageInstance::setEnabled()
{
    DYNAMIC_PROPERTY_CHECK();
    _pageKnob.lock()->setEnabledByPlugin( getEnabled() );
}

// callback which should set secret state as appropriate
void
OfxPageInstance::setSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    // a secret page is hidden, as any other secret param; its enabled state is the plug-in's kOfxParamPropEnabled
    _pageKnob.lock()->setSecret( getSecret() );
}


void
OfxPageInstance::setInViewportSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    _pageKnob.lock()->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
}

void
OfxPageInstance::setInViewportLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    _pageKnob.lock()->setInViewerContextLabel(QString::fromUtf8(getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str()));

}

void
OfxPageInstance::setHint()
{
    DYNAMIC_PROPERTY_CHECK();
    _pageKnob.lock()->setHintToolTip(getHint());
}

void
OfxPageInstance::setLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    _pageKnob.lock()->setLabel( getParamLabel(this) );
}

KnobIPtr
OfxPageInstance::getKnob() const
{
    return _pageKnob.lock();
}

////////////////////////// OfxStringInstance /////////////////////////////////////////////////

struct OfxStringInstancePrivate
{
    KnobFileWPtr fileKnob;
    KnobOutputFileWPtr outputFileKnob;
    KnobStringWPtr stringKnob;
    KnobPathWPtr pathKnob;
    std::shared_ptr<TLSHolder<OfxParamToKnob::OfxParamTLSData> > tlsData;

    OfxStringInstancePrivate()
        : fileKnob()
        , outputFileKnob()
        , stringKnob()
        , pathKnob()
        , tlsData( new TLSHolder<OfxParamToKnob::OfxParamTLSData>() )
    {
    }
};

OfxStringInstance::OfxStringInstance(const OfxEffectInstancePtr& node,
                                     OFX::Host::Param::Descriptor & descriptor)
    : OfxParamToKnob(node)
    , OFX::Host::Param::StringInstance( descriptor, node->effectInstance() )
    , _imp( new OfxStringInstancePrivate() )
{
    const OFX::Host::Property::Set &properties = getProperties();
    std::string mode = properties.getStringProperty(kOfxParamPropStringMode);
    bool richText = mode == kOfxParamStringIsRichTextFormat;

    if (mode == kOfxParamStringIsFilePath) {
        int fileIsImage = ( ( node->isReader() ||
                              node->isWriter() ) &&
                            (getScriptName() == kOfxImageEffectFileParamName ||
                             getScriptName() == kOfxImageEffectProxyParamName) );
        int fileIsOutput = !properties.getIntProperty(kOfxParamPropStringFilePathExists);
        int filePathSupportsImageSequences = getCanAnimate();


        if (!fileIsOutput) {
            _imp->fileKnob = checkIfKnobExistsWithNameOrCreate<KnobFile>(descriptor.getName(), this, 1);
            if (fileIsImage) {
                _imp->fileKnob.lock()->setAsInputImage();
            }
            if (!filePathSupportsImageSequences) {
                _imp->fileKnob.lock()->setAnimationEnabled(false);
            }
        } else {
            _imp->outputFileKnob = checkIfKnobExistsWithNameOrCreate<KnobOutputFile>(descriptor.getName(), this, 1);
            if (fileIsImage) {
                _imp->outputFileKnob.lock()->setAsOutputImageFile();
            } else {
                _imp->outputFileKnob.lock()->turnOffSequences();
            }
            if (!filePathSupportsImageSequences) {
                _imp->outputFileKnob.lock()->setAnimationEnabled(false);
            }
        }
    } else if (mode == kOfxParamStringIsDirectoryPath) {
        _imp->pathKnob = checkIfKnobExistsWithNameOrCreate<KnobPath>(descriptor.getName(), this, 1);
        _imp->pathKnob.lock()->setMultiPath(false);
    } else if ( (mode == kOfxParamStringIsSingleLine) || (mode == kOfxParamStringIsLabel) || (mode == kOfxParamStringIsMultiLine) || richText ) {
        _imp->stringKnob = checkIfKnobExistsWithNameOrCreate<KnobString>(descriptor.getName(), this, 1);
        if (mode == kOfxParamStringIsLabel) {
            _imp->stringKnob.lock()->setAllDimensionsEnabled(false);
            _imp->stringKnob.lock()->setAsLabel();
        }
        if ( (mode == kOfxParamStringIsMultiLine) || richText ) {
            ///only QTextArea support rich text anyway
            _imp->stringKnob.lock()->setUsesRichText(richText);
            _imp->stringKnob.lock()->setAsMultiLine();
        }
    }
    // The declared default, also an empty one, is the knob's initial default: the first default that a knob gets,
    // through setDefaultValue() or setDefaultValueWithoutApplying(), becomes its initial default (the defaultValueSet
    // flag of Knob<T>), with which hasDefaultValueChanged() compares. Without it, a default set later (restored by a
    // project or preset load, set by a script's setDefaultValue() or by the plug-in's setDefault()) would become the
    // initial default, and Python projects would not write it (#2010).
    std::string defaultVal = properties.getStringProperty(kOfxParamPropDefault);
    KnobStringBasePtr knob = std::dynamic_pointer_cast<KnobStringBase>( getKnob() );
    if (knob) {
        if ( !_imp->stringKnob.lock() && !defaultVal.empty() ) {
            // a file or directory path
            projectEnvVar_setProxy(defaultVal);
        }
        knob->blockValueChanges();
        knob->setDefaultValue(defaultVal, 0);
        knob->unblockValueChanges();
    }
}

OfxStringInstance::~OfxStringInstance()
{
}

void
OfxStringInstance::projectEnvVar_getProxy(std::string& str) const
{
    KnobIPtr knob = getKnob();
    if (!knob) {
        return;
    }
    KnobHolder* holder = knob->getHolder();
    if (!holder) {
        return;
    }
    AppInstancePtr app = holder->getApp();
    if (!app) {
        return;
    }
    ProjectPtr proj = app->getProject();
    if (!proj) {
        return;
    }
    proj->canonicalizePath(str);
}

void
OfxStringInstance::projectEnvVar_setProxy(std::string& str) const
{
    getKnob()->getHolder()->getApp()->getProject()->simplifyPath(str);
}

OfxStatus
OfxStringInstance::get(std::string &str)
{
    KnobFilePtr fileKnob = _imp->fileKnob.lock();
    KnobOutputFilePtr outputFileKnob = _imp->outputFileKnob.lock();
    KnobStringPtr strknob = _imp->stringKnob.lock();
    KnobPathPtr pathKnob = _imp->pathKnob.lock();

    if (fileKnob) {
        str = fileKnob->getFileName( fileKnob->getCurrentTime(), fileKnob->getCurrentView() );
        projectEnvVar_getProxy(str);
    } else if (outputFileKnob) {
        str = outputFileKnob->generateFileNameAtTime( outputFileKnob->getCurrentTime(), outputFileKnob->getCurrentView() ).toStdString();
        projectEnvVar_getProxy(str);
    } else if (strknob) {
        str = strknob->getValue();
    } else if (pathKnob) {
        str = pathKnob->getValue();
        projectEnvVar_getProxy(str);
    }

    return kOfxStatOK;
}

OfxStatus
OfxStringInstance::get(OfxTime time,
                       std::string & str)
{
    KnobFilePtr fileKnob = _imp->fileKnob.lock();
    KnobOutputFilePtr outputFileKnob = _imp->outputFileKnob.lock();
    KnobStringPtr strknob = _imp->stringKnob.lock();
    KnobPathPtr pathKnob = _imp->pathKnob.lock();

    if (fileKnob) {
        str = fileKnob->getFileName( std::floor(time + 0.5), fileKnob->getCurrentView() );
        projectEnvVar_getProxy(str);
    } else if (outputFileKnob) {
        str = outputFileKnob->generateFileNameAtTime( std::floor(time + 0.5), outputFileKnob->getCurrentView() ).toStdString();
        projectEnvVar_getProxy(str);
    } else if (strknob) {
        str = strknob->getValueAtTime( std::floor(time + 0.5) );
    } else if (pathKnob) {
        str = pathKnob->getValueAtTime( std::floor(time + 0.5) );
        projectEnvVar_getProxy(str);
    }


    return kOfxStatOK;
}

OfxStatus
OfxStringInstance::set(const char* str)
{
    if (!str) {
        // a NULL string is not a value (std::string(NULL) is undefined behaviour); as OfxStrChoiceInstance::set()
        return kOfxStatErrValue;
    }
    KnobFilePtr fileKnob = _imp->fileKnob.lock();
    KnobOutputFilePtr outputFileKnob = _imp->outputFileKnob.lock();
    KnobStringPtr strknob = _imp->stringKnob.lock();
    KnobPathPtr pathKnob = _imp->pathKnob.lock();

    if (fileKnob) {
        std::string s(str);
        projectEnvVar_setProxy(s);
        fileKnob->setValueFromPlugin(s, ViewSpec::current(), 0);
    }
    if (outputFileKnob) {
        std::string s(str);
        projectEnvVar_setProxy(s);
        outputFileKnob->setValueFromPlugin(s, ViewSpec::current(), 0);
    }
    if (strknob) {
        strknob->setValueFromPlugin(str, ViewSpec::current(), 0);
    }
    if (pathKnob) {
        std::string s(str);
        projectEnvVar_setProxy(s);
        pathKnob->setValueFromPlugin(s, ViewSpec::current(), 0);
    }

    return kOfxStatOK;
}

OfxStatus
OfxStringInstance::set(OfxTime time,
                       const char* str)
{
    if (!str) {
        // a NULL string is not a value (std::string(NULL) is undefined behaviour); as OfxStrChoiceInstance::set()
        return kOfxStatErrValue;
    }
    assert( KnobString::canAnimateStatic() );

    KnobFilePtr fileKnob = _imp->fileKnob.lock();
    KnobOutputFilePtr outputFileKnob = _imp->outputFileKnob.lock();
    KnobStringPtr strknob = _imp->stringKnob.lock();
    KnobPathPtr pathKnob = _imp->pathKnob.lock();


    if (fileKnob) {
        std::string s(str);
        projectEnvVar_setProxy(s);
        fileKnob->setValueAtTimeFromPlugin(time, s, ViewSpec::current(), 0);
    }
    if (outputFileKnob) {
        std::string s(str);
        projectEnvVar_setProxy(s);
        outputFileKnob->setValueAtTimeFromPlugin(time, s, ViewSpec::current(), 0);
    }
    if (strknob) {
        strknob->setValueAtTimeFromPlugin(time, str, ViewSpec::current(), 0);
    }
    if (pathKnob) {
        std::string s(str);
        projectEnvVar_setProxy(s);
        pathKnob->setValueAtTimeFromPlugin(time, s, ViewSpec::current(), 0);
    }

    return kOfxStatOK;
}

OfxStatus
OfxStringInstance::getV(va_list arg)
{
    const char **value = va_arg(arg, const char **);
    std::string str;
    OfxStatus stat = get(str);

    *value = storeReturnedString( _imp->tlsData->getOrCreateTLSData()->str, std::move(str) ).c_str();

    return stat;
}

OfxStatus
OfxStringInstance::getV(OfxTime time,
                        va_list arg)
{
    const char **value = va_arg(arg, const char **);
    std::string str;
    OfxStatus stat = get(time, str);

    *value = storeReturnedString( _imp->tlsData->getOrCreateTLSData()->str, std::move(str) ).c_str();

    return stat;
}

KnobIPtr
OfxStringInstance::getKnob() const
{
    if ( _imp->fileKnob.lock() ) {
        return _imp->fileKnob.lock();
    }
    if ( _imp->outputFileKnob.lock() ) {
        return _imp->outputFileKnob.lock();
    }
    if ( _imp->stringKnob.lock() ) {
        return _imp->stringKnob.lock();
    }
    if ( _imp->pathKnob.lock() ) {
        return _imp->pathKnob.lock();
    }

    return KnobIPtr();
}

// callback which should set enabled state as appropriate
void
OfxStringInstance::setEnabled()
{
    DYNAMIC_PROPERTY_CHECK();
    if ( _imp->fileKnob.lock() ) {
        _imp->fileKnob.lock()->setEnabledByPlugin( getEnabled() );
        _imp->fileKnob.lock()->setStateSetByPlugin();
    }
    if ( _imp->outputFileKnob.lock() ) {
        _imp->outputFileKnob.lock()->setEnabledByPlugin( getEnabled() );
        _imp->outputFileKnob.lock()->setStateSetByPlugin();
    }
    if ( _imp->stringKnob.lock() ) {
        _imp->stringKnob.lock()->setEnabledByPlugin( getEnabled() );
        _imp->stringKnob.lock()->setStateSetByPlugin();
    }
    if ( _imp->pathKnob.lock() ) {
        _imp->pathKnob.lock()->setEnabledByPlugin( getEnabled() );
        _imp->pathKnob.lock()->setStateSetByPlugin();
    }
}

void
OfxStringInstance::setHint()
{
    DYNAMIC_PROPERTY_CHECK();
    if ( _imp->fileKnob.lock() ) {
        _imp->fileKnob.lock()->setHintToolTip(getHint());
    }
    if ( _imp->outputFileKnob.lock() ) {
        _imp->outputFileKnob.lock()->setHintToolTip(getHint());
    }
    if ( _imp->stringKnob.lock() ) {
        _imp->stringKnob.lock()->setHintToolTip(getHint());
    }
    if ( _imp->pathKnob.lock() ) {
        _imp->pathKnob.lock()->setHintToolTip(getHint());
    }
}

void
OfxStringInstance::setDefault()
{
    DYNAMIC_PROPERTY_CHECK();
    const std::string& v = _properties.getStringProperty(kOfxParamPropDefault, 0);
    if ( _imp->fileKnob.lock() ) {
        _imp->fileKnob.lock()->setDefaultValueWithoutApplying(v, 0);
    }
    if ( _imp->outputFileKnob.lock() ) {
        _imp->outputFileKnob.lock()->setDefaultValueWithoutApplying(v, 0);
    }
    if ( _imp->stringKnob.lock() ) {
        _imp->stringKnob.lock()->setDefaultValueWithoutApplying(v, 0);
    }
    if ( _imp->pathKnob.lock() ) {
        _imp->pathKnob.lock()->setDefaultValueWithoutApplying(v, 0);
    }
}

void
OfxStringInstance::setLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    if ( _imp->fileKnob.lock() ) {
        _imp->fileKnob.lock()->setLabel( getParamLabel(this) );
    }
    if ( _imp->outputFileKnob.lock() ) {
        _imp->outputFileKnob.lock()->setLabel( getParamLabel(this) );
    }
    if ( _imp->stringKnob.lock() ) {
        _imp->stringKnob.lock()->setLabel( getParamLabel(this) );
    }
    if ( _imp->pathKnob.lock() ) {
        _imp->pathKnob.lock()->setLabel( getParamLabel(this) );
    }
}

// callback which should set secret state as appropriate
void
OfxStringInstance::setSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    if ( _imp->fileKnob.lock() ) {
        _imp->fileKnob.lock()->setSecret( getSecret() );
        _imp->fileKnob.lock()->setStateSetByPlugin();
    }
    if ( _imp->outputFileKnob.lock() ) {
        _imp->outputFileKnob.lock()->setSecret( getSecret() );
        _imp->outputFileKnob.lock()->setStateSetByPlugin();
    }
    if ( _imp->stringKnob.lock() ) {
        _imp->stringKnob.lock()->setSecret( getSecret() );
        _imp->stringKnob.lock()->setStateSetByPlugin();
    }
    if ( _imp->pathKnob.lock() ) {
        _imp->pathKnob.lock()->setSecret( getSecret() );
        _imp->pathKnob.lock()->setStateSetByPlugin();
    }
}


void
OfxStringInstance::setInViewportSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    if ( _imp->fileKnob.lock() ) {
        _imp->fileKnob.lock()->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
    }
    if ( _imp->outputFileKnob.lock() ) {
        _imp->outputFileKnob.lock()->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
    }
    if ( _imp->stringKnob.lock() ) {
        _imp->stringKnob.lock()->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
    }
    if ( _imp->pathKnob.lock() ) {
        _imp->pathKnob.lock()->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
    }
}

void
OfxStringInstance::setInViewportLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    if ( _imp->fileKnob.lock() ) {
        _imp->fileKnob.lock()->setInViewerContextLabel(QString::fromUtf8(getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str()));
    }
    if ( _imp->outputFileKnob.lock() ) {
        _imp->outputFileKnob.lock()->setInViewerContextLabel(QString::fromUtf8(getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str()));
    }
    if ( _imp->stringKnob.lock() ) {
        _imp->stringKnob.lock()->setInViewerContextLabel(QString::fromUtf8(getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str()));
    }
    if ( _imp->pathKnob.lock() ) {
        _imp->pathKnob.lock()->setInViewerContextLabel(QString::fromUtf8(getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str()));
    }

}

void
OfxStringInstance::setEvaluateOnChange()
{
    DYNAMIC_PROPERTY_CHECK();
    if ( _imp->fileKnob.lock() ) {
        _imp->fileKnob.lock()->setEvaluateOnChange( getEvaluateOnChange() );
    }
    if ( _imp->outputFileKnob.lock() ) {
        _imp->outputFileKnob.lock()->setEvaluateOnChange( getEvaluateOnChange() );
    }
    if ( _imp->stringKnob.lock() ) {
        _imp->stringKnob.lock()->setEvaluateOnChange( getEvaluateOnChange() );
    }
    if ( _imp->pathKnob.lock() ) {
        _imp->pathKnob.lock()->setEvaluateOnChange( getEvaluateOnChange() );
    }
}

OfxStatus
OfxStringInstance::getNumKeys(unsigned int &nKeys) const
{
    KnobIPtr knob;

    if ( _imp->stringKnob.lock() ) {
        knob = std::dynamic_pointer_cast<KnobI>( _imp->stringKnob.lock() );
    } else if ( _imp->fileKnob.lock() ) {
        knob = std::dynamic_pointer_cast<KnobI>( _imp->fileKnob.lock() );
    } else {
        return nKeys = 0;
    }

    return OfxKeyFrame::getNumKeys(knob.get(), nKeys);
}

OfxStatus
OfxStringInstance::getKeyTime(int nth,
                              OfxTime & time) const
{
    KnobIPtr knob;

    if ( _imp->stringKnob.lock() ) {
        knob = std::dynamic_pointer_cast<KnobI>( _imp->stringKnob.lock() );
    } else if ( _imp->fileKnob.lock() ) {
        knob = std::dynamic_pointer_cast<KnobI>( _imp->fileKnob.lock() );
    } else {
        return kOfxStatErrBadIndex;
    }

    return OfxKeyFrame::getKeyTime(knob, nth, time);
}

OfxStatus
OfxStringInstance::getKeyIndex(OfxTime time,
                               int direction,
                               int & index) const
{
    KnobIPtr knob;

    if ( _imp->stringKnob.lock() ) {
        knob = std::dynamic_pointer_cast<KnobI>( _imp->stringKnob.lock() );
    } else if ( _imp->fileKnob.lock() ) {
        knob = std::dynamic_pointer_cast<KnobI>( _imp->fileKnob.lock() );
    } else {
        return kOfxStatFailed;
    }

    return OfxKeyFrame::getKeyIndex(knob, time, direction, index);
}

OfxStatus
OfxStringInstance::deleteKey(OfxTime time)
{
    KnobIPtr knob;

    if ( _imp->stringKnob.lock() ) {
        knob = std::dynamic_pointer_cast<KnobI>( _imp->stringKnob.lock() );
    } else if ( _imp->fileKnob.lock() ) {
        knob = std::dynamic_pointer_cast<KnobI>( _imp->fileKnob.lock() );
    } else {
        return kOfxStatErrBadIndex;
    }

    return OfxKeyFrame::deleteKey(knob, time);
}

OfxStatus
OfxStringInstance::deleteAllKeys()
{
    KnobIPtr knob;

    if ( _imp->stringKnob.lock() ) {
        knob = std::dynamic_pointer_cast<KnobI>( _imp->stringKnob.lock() );
    } else if ( _imp->fileKnob.lock() ) {
        knob = std::dynamic_pointer_cast<KnobI>( _imp->fileKnob.lock() );
    } else {
        return kOfxStatOK;
    }

    return OfxKeyFrame::deleteAllKeys(knob);
}

OfxStatus
OfxStringInstance::copyFrom(const OFX::Host::Param::Instance &instance,
                            OfxTime offset,
                            const OfxRangeD* range)
{
    const OfxParamToKnob & other = dynamic_cast<const OfxParamToKnob &>(instance);

    return OfxKeyFrame::copyFrom(instance, *this, other.getKnob(), getKnob(), offset, range);
}

////////////////////////// OfxCustomInstance /////////////////////////////////////////////////


/*
   http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxParamTypeCustom

   Custom parameters contain null terminated char * C strings, and may animate. They are designed to provide plugins with a way of storing data that is too complicated or impossible to store in a set of ordinary parameters.

   If a custom parameter animates, it must set its kOfxParamPropCustomInterpCallbackV1 property, which points to a OfxCustomParamInterpFuncV1 function. This function is used to interpolate keyframes in custom params.

   Custom parameters have no interface by default. However,

 * if they animate, the host's animation sheet/editor should present a keyframe/curve representation to allow positioning of keys and control of interpolation. The 'normal' (ie: paged or hierarchical) interface should not show any gui.
 * if the custom param sets its kOfxParamPropInteractV1 property, this should be used by the host in any normal (ie: paged or hierarchical) interface for the parameter.

   Custom parameters are mandatory, as they are simply ASCII C strings. However, animation of custom parameters an support for an in editor interact is optional.
 */

struct OfxCustomInstancePrivate
{
    KnobStringWPtr knob;
    OfxCustomInstance::customParamInterpolationV1Entry_t customParamInterpolationV1Entry;
    std::shared_ptr<TLSHolder<OfxParamToKnob::OfxParamTLSData> > tlsData;

    OfxCustomInstancePrivate()
        : knob()
        , customParamInterpolationV1Entry(0)
        , tlsData( new TLSHolder<OfxParamToKnob::OfxParamTLSData>() )
    {
    }
};

OfxCustomInstance::OfxCustomInstance(const OfxEffectInstancePtr& node,
                                     OFX::Host::Param::Descriptor & descriptor)
    : OfxParamToKnob(node)
    , OFX::Host::Param::CustomInstance( descriptor, node->effectInstance() )
    , _imp( new OfxCustomInstancePrivate() )
{
    const OFX::Host::Property::Set &properties = getProperties();
    KnobStringPtr knob = checkIfKnobExistsWithNameOrCreate<KnobString>(descriptor.getName(), this, 1);

    _imp->knob = knob;

    knob->setAsCustom();
    knob->blockValueChanges();
    knob->setDefaultValue(properties.getStringProperty(kOfxParamPropDefault), 0);
    knob->unblockValueChanges();
    GCC_DIAG_PEDANTIC_OFF
    _imp->customParamInterpolationV1Entry = (customParamInterpolationV1Entry_t)properties.getPointerProperty(kOfxParamPropCustomInterpCallbackV1);
    GCC_DIAG_PEDANTIC_ON

    if (_imp->customParamInterpolationV1Entry) {
        // The first argument of the callback is "the plugin instance that this parameter occurs in" (OfxParamSetHandle),
        // as the plug-in gets it from getParamSet(), not the parameter.
        knob->setCustomInterpolation( _imp->customParamInterpolationV1Entry, (void*)node->effectInstance()->getParamSetHandle() );
    }
}

OfxCustomInstance::~OfxCustomInstance()
{
}

OfxStatus
OfxCustomInstance::get(std::string &str)
{
    KnobStringPtr knob = _imp->knob.lock();

    str = knob->getValue();

    return kOfxStatOK;
}

OfxStatus
OfxCustomInstance::get(OfxTime time,
                       std::string & str)
{
    assert( KnobString::canAnimateStatic() );
    // it should call _customParamInterpolationV1Entry
    KnobStringPtr knob = _imp->knob.lock();
    str = knob->getValueAtTime(time);

    return kOfxStatOK;
}

OfxStatus
OfxCustomInstance::set(const char* str)
{
    if (!str) {
        // a NULL string is not a value (std::string(NULL) is undefined behaviour); as OfxStrChoiceInstance::set()
        return kOfxStatErrValue;
    }
    KnobStringPtr knob = _imp->knob.lock();

    knob->setValueFromPlugin(str, ViewSpec::current(), 0);

    return kOfxStatOK;
}

OfxStatus
OfxCustomInstance::set(OfxTime time,
                       const char* str)
{
    if (!str) {
        // a NULL string is not a value (std::string(NULL) is undefined behaviour); as OfxStrChoiceInstance::set()
        return kOfxStatErrValue;
    }
    assert( KnobString::canAnimateStatic() );
    KnobStringPtr knob = _imp->knob.lock();
    knob->setValueAtTimeFromPlugin(time, str, ViewSpec::current(), 0);

    return kOfxStatOK;
}

OfxStatus
OfxCustomInstance::getV(va_list arg)
{
    const char **value = va_arg(arg, const char **);
    std::string str;
    OfxStatus stat = get(str);

    *value = storeReturnedString( _imp->tlsData->getOrCreateTLSData()->str, std::move(str) ).c_str();

    return stat;
}

OfxStatus
OfxCustomInstance::getV(OfxTime time,
                        va_list arg)
{
    const char **value = va_arg(arg, const char **);
    std::string str;
    OfxStatus stat = get(time, str);

    *value = storeReturnedString( _imp->tlsData->getOrCreateTLSData()->str, std::move(str) ).c_str();

    return stat;
}

KnobIPtr
OfxCustomInstance::getKnob() const
{
    return _imp->knob.lock();
}

// callback which should set enabled state as appropriate
void
OfxCustomInstance::setEnabled()
{
    // a custom parameter without an interact has no interface: it stays disabled (see setSecret())
    if ( hasInteract(*this) ) {
        DYNAMIC_PROPERTY_CHECK();
        _imp->knob.lock()->setEnabledByPlugin( getEnabled() );
    }
}

void
OfxCustomInstance::setHint()
{
    DYNAMIC_PROPERTY_CHECK();
    _imp->knob.lock()->setHintToolTip(getHint());
}


void
OfxCustomInstance::setDefault()
{
    DYNAMIC_PROPERTY_CHECK();
    _imp->knob.lock()->setDefaultValueWithoutApplying(_properties.getStringProperty(kOfxParamPropDefault, 0), 0);
}

// callback which should set secret state as appropriate
void
OfxCustomInstance::setSecret()
{
    // "Custom parameters have no interface by default. However, ... if the custom param sets its
    // kOfxParamPropInteractV1 property, this should be used by the host in any normal (ie: paged or hierarchical)
    // interface for the parameter" (OFX 1.5.1, ofxParameter.rst). A custom parameter without an interact stays
    // secret, as in other OFX hosts: it may hold a very long string, which would take time to draw.
    if ( hasInteract(*this) ) {
        DYNAMIC_PROPERTY_CHECK();
        _imp->knob.lock()->setSecret( getSecret() );
    }
}

bool
OfxCustomInstance::hasInteract(const OFX::Host::Param::Base& param)
{
    return param.getProperties().getPointerProperty(kOfxParamPropInteractV1) != NULL;
}


void
OfxCustomInstance::setInViewportSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    _imp->knob.lock()->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
}

void
OfxCustomInstance::setInViewportLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    _imp->knob.lock()->setInViewerContextLabel(QString::fromUtf8(getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str()));

}

void
OfxCustomInstance::setLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    _imp->knob.lock()->setLabel( getParamLabel(this) );
}

void
OfxCustomInstance::setEvaluateOnChange()
{
    DYNAMIC_PROPERTY_CHECK();
    _imp->knob.lock()->setEvaluateOnChange( getEvaluateOnChange() );
}

OfxStatus
OfxCustomInstance::getNumKeys(unsigned int &nKeys) const
{
    return OfxKeyFrame::getNumKeys(_imp->knob.lock().get(), nKeys);
}

OfxStatus
OfxCustomInstance::getKeyTime(int nth,
                              OfxTime & time) const
{
    return OfxKeyFrame::getKeyTime(_imp->knob.lock(), nth, time);
}

OfxStatus
OfxCustomInstance::getKeyIndex(OfxTime time,
                               int direction,
                               int & index) const
{
    return OfxKeyFrame::getKeyIndex(_imp->knob.lock(), time, direction, index);
}

OfxStatus
OfxCustomInstance::deleteKey(OfxTime time)
{
    return OfxKeyFrame::deleteKey(_imp->knob.lock(), time);
}

OfxStatus
OfxCustomInstance::deleteAllKeys()
{
    return OfxKeyFrame::deleteAllKeys( _imp->knob.lock() );
}

OfxStatus
OfxCustomInstance::copyFrom(const OFX::Host::Param::Instance &instance,
                            OfxTime offset,
                            const OfxRangeD* range)
{
    const OfxParamToKnob & other = dynamic_cast<const OfxParamToKnob &>(instance);

    return OfxKeyFrame::copyFrom(instance, *this, other.getKnob(), getKnob(), offset, range);
}

////////////////////////// OfxBytesInstance /////////////////////////////////////////////////

/*
   OFX 1.5 Bytes parameters (kOfxParamTypeBytes, ofxParam.h): "a Plug-in defined opaque data parameter".
   Their value is an OfxBytes { data, length }: paramGetValue gives the plug-in a pointer to host-owned data,
   valid until the next call on the param (in the same thread: render threads may read it at the same time),
   and paramSetValue copies the plug-in's data (a NULL OfxBytes or a zero length gives an empty value).
   The default (kOfxParamPropDefault) is a pointer to an OfxBytes, or NULL.

   The data is held by a KnobBytes (raw bytes), which has its own serialization in the project.
 */

struct OfxBytesInstancePrivate
{
    KnobBytesWPtr knob;
    std::shared_ptr<TLSHolder<OfxParamToKnob::OfxParamTLSData> > tlsData;

    OfxBytesInstancePrivate()
        : knob()
        , tlsData( new TLSHolder<OfxParamToKnob::OfxParamTLSData>() )
    {
    }
};

OfxBytesInstance::OfxBytesInstance(const OfxEffectInstancePtr& node,
                                   OFX::Host::Param::Descriptor & descriptor)
    : OfxParamToKnob(node)
    , OFX::Host::Param::BytesInstance( descriptor, node->effectInstance() )
    , _imp( new OfxBytesInstancePrivate() )
{
    KnobBytesPtr knob = checkIfKnobExistsWithNameOrCreate<KnobBytes>(descriptor.getName(), this, 1);

    _imp->knob = knob;

    knob->blockValueChanges();
    // BytesInstance copied the default when it was created
    const std::vector<unsigned char>& def = getDefault();
    std::string defValue;
    if ( def.size() > KnobBytes::maxLength() ) {
        std::cerr << getName() << ": Warning: the default value of this Bytes parameter (" << def.size()
                  << " bytes) is larger than " << KnobBytes::maxLength() << " bytes, ignoring it" << std::endl;
    } else {
        defValue.assign( def.begin(), def.end() );
    }
    knob->setDefaultValue(defValue, 0);
    knob->unblockValueChanges();
}

OfxBytesInstance::~OfxBytesInstance()
{
}

OfxStatus
OfxBytesInstance::get(std::vector<unsigned char> &data)
{
    const std::string value = _imp->knob.lock()->getValue();

    data.assign( value.begin(), value.end() );

    return kOfxStatOK;
}

OfxStatus
OfxBytesInstance::get(OfxTime time,
                      std::vector<unsigned char> &data)
{
    const std::string value = _imp->knob.lock()->getValueAtTime(time);

    data.assign( value.begin(), value.end() );

    return kOfxStatOK;
}

OfxStatus
OfxBytesInstance::set(const unsigned char *data,
                      size_t length)
{
    if ( length > KnobBytes::maxLength() ) {
        return kOfxStatErrMemory;
    }
    KnobBytesPtr knob = _imp->knob.lock();

    knob->setValueFromPlugin( (data && length > 0) ? std::string( (const char*)data, length ) : std::string(), ViewSpec::current(), 0 );

    return kOfxStatOK;
}

OfxStatus
OfxBytesInstance::set(OfxTime /*time*/,
                      const unsigned char *data,
                      size_t length)
{
    // Bytes params don't animate (see newParam()): paramSetValueAtTime sets the value
    return set(data, length);
}

// The data returned to the plug-in is per thread: render threads may read the param at the same time. (It
// overrides HostSupport's BytesInstance::getV, per thread too since NatronGitHub/openfx#422, to read the knob's
// value.)
OfxStatus
OfxBytesInstance::getAtTime(bool atTime,
                            OfxTime time,
                            va_list arg)
{
    if ( atTime && OFX::IsNaN(time) ) {
        return kOfxStatErrValue;
    }
    OfxBytes *value = va_arg(arg, OfxBytes *);
    if (!value) {
        return kOfxStatErrValue;
    }
    KnobBytesPtr knob = _imp->knob.lock();
    std::string bytes = atTime ? knob->getValueAtTime(time) : knob->getValue();
    const std::string& data = storeReturnedString( _imp->tlsData->getOrCreateTLSData()->bytes, std::move(bytes) );
    value->data = data.empty() ? NULL : (const unsigned char*)data.data();
    value->length = data.size();

    return kOfxStatOK;
}

OfxStatus
OfxBytesInstance::getV(va_list arg)
{
    return getAtTime(false, 0., arg);
}

OfxStatus
OfxBytesInstance::getV(OfxTime time,
                       va_list arg)
{
    return getAtTime(true, time, arg);
}

KnobIPtr
OfxBytesInstance::getKnob() const
{
    return _imp->knob.lock();
}

void
OfxBytesInstance::setHint()
{
    DYNAMIC_PROPERTY_CHECK();
    _imp->knob.lock()->setHintToolTip( getHint() );
}

void
OfxBytesInstance::setDefault()
{
    DYNAMIC_PROPERTY_CHECK();
    // BytesInstance::notify() copied the new default (kOfxParamPropDefault points to the copy) before
    // calling setDefault()
    const std::vector<unsigned char>& def = getDefault();
    if ( def.size() > KnobBytes::maxLength() ) {
        std::cerr << getName() << ": Warning: the default value of this Bytes parameter (" << def.size()
                  << " bytes) is larger than " << KnobBytes::maxLength() << " bytes, ignoring it" << std::endl;

        return;
    }
    _imp->knob.lock()->setDefaultValueWithoutApplying(std::string( def.begin(), def.end() ), 0);
}

void
OfxBytesInstance::setLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    _imp->knob.lock()->setLabel( getParamLabel(this) );
}

void
OfxBytesInstance::setEvaluateOnChange()
{
    DYNAMIC_PROPERTY_CHECK();
    _imp->knob.lock()->setEvaluateOnChange( getEvaluateOnChange() );
}

OfxStatus
OfxBytesInstance::copyFrom(const OFX::Host::Param::Instance &instance,
                           OfxTime offset,
                           const OfxRangeD* range)
{
    const OfxParamToKnob & other = dynamic_cast<const OfxParamToKnob &>(instance);

    return OfxKeyFrame::copyFrom(instance, *this, other.getKnob(), getKnob(), offset, range);
}

////////////////////////// OfxParametricInstance /////////////////////////////////////////////////

OfxParametricInstance::OfxParametricInstance(const OfxEffectInstancePtr& node,
                                             OFX::Host::Param::Descriptor & descriptor)
    : OfxParamToKnob(node)
    , OFX::Host::ParametricParam::ParametricInstance( descriptor, node->effectInstance() )
{
    const OFX::Host::Property::Set &properties = getProperties();
    int parametricDimension = properties.getIntProperty(kOfxParamPropParametricDimension);
    KnobParametricPtr knob = checkIfKnobExistsWithNameOrCreate<KnobParametric>(descriptor.getName(), this, parametricDimension);
    _knob = knob;
    setRange();
    setDisplayRange();


    bool isPeriodic = (bool)properties.getIntProperty(kNatronOfxParamPropParametricIsPeriodic);
    knob->setPeriodic(isPeriodic);

    setLabel(); //set label on all curves

    // "If not set, the host should generally draw these in white" (ofxParametricParam.h): the curves whose colour
    // the plug-in did not set are white (they were black).
    std::vector<double> color(3 * parametricDimension, 1.);
    const int colorCount = (std::min)( properties.getDimension(kOfxParamPropParametricUIColour), 3 * parametricDimension );
    if (colorCount > 0) {
        properties.getDoublePropertyN(kOfxParamPropParametricUIColour, &color[0], colorCount);
    }

    
    for (int i = 0; i < parametricDimension; ++i) {
        knob->setCurveColor(i, color[i * 3], color[i * 3 + 1], color[i * 3 + 2]);
    }

    double range[2] = {0., 1.};
    getProperties().getDoublePropertyN(kOfxParamPropParametricRange, range, 2);
    if(range[1] > range[0]) {
        knob->setParametricRange(range[0], range[1]);
    }
    for (int i = 0; i < parametricDimension; ++i) {
        const std::string & curveName = getProperties().getStringProperty(kOfxParamPropDimensionLabel, i);
        knob->setDimensionName(i, curveName);
    }
}

OfxPluginEntryPoint*
OfxParametricInstance::getCustomOverlayInteractEntryPoint(const OFX::Host::Param::Instance* param) const
{
    Q_UNUSED(param);
    GCC_DIAG_PEDANTIC_OFF
    return (OfxPluginEntryPoint*)getProperties().getPointerProperty(kOfxParamPropParametricInteractBackground);
    GCC_DIAG_PEDANTIC_ON
}

void
OfxParametricInstance::onCurvesDefaultInitialized()
{
    KnobParametricPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setDefaultCurvesFromCurves();
}

OfxParametricInstance::~OfxParametricInstance()
{
}

KnobIPtr
OfxParametricInstance::getKnob() const
{
    return _knob.lock();
}

// callback which should set enabled state as appropriate
void
OfxParametricInstance::setEnabled()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobParametricPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEnabledByPlugin( getEnabled() );
    knob->setStateSetByPlugin();
}

// callback which should set secret state as appropriate
void
OfxParametricInstance::setSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobParametricPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setSecret( getSecret() );
    knob->setStateSetByPlugin();
}


void
OfxParametricInstance::setInViewportSecret()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobParametricPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextSecret( getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret) );
}

void
OfxParametricInstance::setInViewportLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobParametricPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setInViewerContextLabel(QString::fromUtf8(getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel).c_str()));

}

void
OfxParametricInstance::setHint()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobParametricPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setHintToolTip(getHint());
}


void
OfxParametricInstance::setEvaluateOnChange()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobParametricPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setEvaluateOnChange( getEvaluateOnChange() );
}

/// callback which should update label
void
OfxParametricInstance::setLabel()
{
    DYNAMIC_PROPERTY_CHECK();
    KnobParametricPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    knob->setLabel( getParamLabel(this) );
}

void
OfxParametricInstance::setDisplayRange()
{
    DYNAMIC_PROPERTY_CHECK();
    // the display range is the Y display range in the parametric param
    // (as opposed to kOfxParamPropParametricRange, which is read-only on the instance and has no hook)

    KnobParametricPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    int dims = knob->getDimension();
    std::vector<double> displayMins(dims);
    std::vector<double> displayMaxs(dims);
    _properties.getDoublePropertyN(kOfxParamPropDisplayMin, &displayMins[0], displayMins.size());
    _properties.getDoublePropertyN(kOfxParamPropDisplayMax, &displayMaxs[0], displayMaxs.size());
    knob->setDisplayMinimumsAndMaximums(displayMins, displayMaxs);
}

void
OfxParametricInstance::setRange()
{
    DYNAMIC_PROPERTY_CHECK();
    // the range is the Y range in the parametric param
    // (as opposed to kOfxParamPropParametricRange, which is read-only on the instance and has no hook)

    KnobParametricPtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    int dims = knob->getDimension();
    std::vector<double> mins(dims);
    std::vector<double> maxs(dims);
    _properties.getDoublePropertyN(kOfxParamPropMin, &mins[0], mins.size());
    _properties.getDoublePropertyN(kOfxParamPropMax, &maxs[0], maxs.size());
    knob->setMinimumsAndMaximums(mins, maxs);
}


// The parametric suite returns "kOfxStatErrBadIndex - the curve index was invalid" (and "the curve index
// or the control point index was invalid" for the functions that take a control point index,
// ofxParametricParam.h). nthCtl < 0 means no control point index.
static bool
isParametricIndexValid(const KnobParametricPtr& knob,
                       int curveIndex,
                       int nthCtl = -1)
{
    if ( (curveIndex < 0) || ( curveIndex >= knob->getDimension() ) ) {
        return false;
    }
    if (nthCtl >= 0) {
        int n = 0;
        if ( (knob->getNControlPoints(curveIndex, &n) != eStatusOK) || (nthCtl >= n) ) {
            return false;
        }
    }

    return true;
}

OfxStatus
OfxParametricInstance::getValue(int curveIndex,
                                OfxTime /*time*/,
                                double parametricPosition,
                                double *returnValue)
{
    KnobParametricPtr knob = _knob.lock();
    if (!knob) {
        return kOfxStatFailed;
    }
    if ( !isParametricIndexValid(knob, curveIndex) ) {
        return kOfxStatErrBadIndex;
    }
    StatusEnum stat = knob->getValue(curveIndex, parametricPosition, returnValue);

    if (stat == eStatusOK) {
        return kOfxStatOK;
    } else {
        return kOfxStatFailed;
    }
}

OfxStatus
OfxParametricInstance::getNControlPoints(int curveIndex,
                                         double /*time*/,
                                         int *returnValue)
{
    KnobParametricPtr knob = _knob.lock();
    if (!knob) {
        return kOfxStatFailed;
    }
    if ( !isParametricIndexValid(knob, curveIndex) ) {
        return kOfxStatErrBadIndex;
    }
    StatusEnum stat = knob->getNControlPoints(curveIndex, returnValue);

    if (stat == eStatusOK) {
        return kOfxStatOK;
    } else {
        return kOfxStatFailed;
    }
}

OfxStatus
OfxParametricInstance::getNthControlPoint(int curveIndex,
                                          double /*time*/,
                                          int nthCtl,
                                          double *key,
                                          double *value)
{
    KnobParametricPtr knob = _knob.lock();
    if (!knob) {
        return kOfxStatFailed;
    }
    if ( (nthCtl < 0) || !isParametricIndexValid(knob, curveIndex, nthCtl) ) {
        return kOfxStatErrBadIndex;
    }
    StatusEnum stat = knob->getNthControlPoint(curveIndex, nthCtl, key, value);

    if (stat == eStatusOK) {
        return kOfxStatOK;
    } else {
        return kOfxStatFailed;
    }
}

// overridden from OFX::Host::ParametricParam::ParametricInstance::setNthControlPoint
OfxStatus
OfxParametricInstance::setNthControlPoint(int curveIndex,
                                          double /*time*/,
                                          int nthCtl,
                                          double key,
                                          double value,
                                          bool /*addAnimationKey*/)
{
    KnobParametricPtr knob = _knob.lock();
    if (!knob) {
        return kOfxStatFailed;
    }
    if ( (nthCtl < 0) || !isParametricIndexValid(knob, curveIndex, nthCtl) ) {
        return kOfxStatErrBadIndex;
    }
    StatusEnum stat = knob->setNthControlPoint(eValueChangedReasonPluginEdited, curveIndex, nthCtl, key, value);

    if (stat == eStatusOK) {
        return kOfxStatOK;
    } else {
        return kOfxStatFailed;
    }
}

// overridden from OFX::Host::ParametricParam::ParametricInstance::addControlPoint
OfxStatus
OfxParametricInstance::addControlPoint(int curveIndex,
                                       double time,
                                       double key,
                                       double value,
                                       bool /* addAnimationKey*/)
{
    if ( !MathUtils::isFinite(time) || // reject NaN and infinity (works with -ffast-math)
         !MathUtils::isFinite(key) ||
         !MathUtils::isFinite(value) ) {
        return kOfxStatFailed;
    }

    KnobParametricPtr knob = _knob.lock();
    if (!knob) {
        return kOfxStatFailed;
    }
    if ( !isParametricIndexValid(knob, curveIndex) ) {
        return kOfxStatErrBadIndex;
    }
    StatusEnum stat;
    EffectInstance* effect = dynamic_cast<EffectInstance*>( knob->getHolder() );
    KeyframeTypeEnum interpolation = eKeyframeTypeSmooth; // a reasonable default
    // The initial curve for some plugins may be better with a specific interpolation. Unfortunately, the kOfxParametricSuiteV1 doesn't offer different interpolation methods
#ifdef DEBUG
//#pragma message WARN("This is a hack, we should extend the parametric suite to add derivatives infos")
#endif
    if (effect) {
        if ( (effect->getPluginID() == PLUGINID_OFX_COLORCORRECT) || (effect->getPluginID() == PLUGINID_OFX_TIMEDISSOLVE) ) {
            interpolation = eKeyframeTypeHorizontal;
        } else if ( (effect->getPluginID() == PLUGINID_OFX_COLORLOOKUP) || (effect->getPluginID() == PLUGINID_OFX_RETIME) ) {
            interpolation = eKeyframeTypeCubic;
        }
    }
    stat = knob->addControlPoint(eValueChangedReasonPluginEdited, curveIndex, key, value, interpolation);

    if (stat == eStatusOK) {
        return kOfxStatOK;
    } else {
        return kOfxStatFailed;
    }
}

OfxStatus
OfxParametricInstance::deleteControlPoint(int curveIndex,
                                          int nthCtl)
{
    KnobParametricPtr knob = _knob.lock();
    if (!knob) {
        return kOfxStatFailed;
    }
    if ( (nthCtl < 0) || !isParametricIndexValid(knob, curveIndex, nthCtl) ) {
        return kOfxStatErrBadIndex;
    }
    StatusEnum stat = knob->deleteControlPoint(eValueChangedReasonPluginEdited, curveIndex, nthCtl);

    if (stat == eStatusOK) {
        return kOfxStatOK;
    } else {
        return kOfxStatFailed;
    }
}

OfxStatus
OfxParametricInstance::deleteAllControlPoints(int curveIndex)
{
    KnobParametricPtr knob = _knob.lock();
    if (!knob) {
        return kOfxStatFailed;
    }
    if ( !isParametricIndexValid(knob, curveIndex) ) {
        return kOfxStatErrBadIndex;
    }
    StatusEnum stat = knob->deleteAllControlPoints(eValueChangedReasonPluginEdited, curveIndex);

    if (stat == eStatusOK) {
        return kOfxStatOK;
    } else {
        return kOfxStatFailed;
    }
}

OfxStatus
OfxParametricInstance::copyFrom(const OFX::Host::Param::Instance &instance,
                                OfxTime offset,
                                const OfxRangeD* range)
{
    const OfxParamToKnob & other = dynamic_cast<const OfxParamToKnob &>(instance);

    return OfxKeyFrame::copyFrom(instance, *this, other.getKnob(), getKnob(), offset, range);
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_OfxParamInstance.cpp"
