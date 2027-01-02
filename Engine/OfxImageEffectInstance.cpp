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

#include "OfxImageEffectInstance.h"

#include <cassert>
#include <cstdarg>
#include <cmath> // std::abs, std::floor
#include <limits>
#include <memory>
#include <new> // std::bad_alloc
#include <string>
#include <map>
#include <iostream>
#include <set>
#include <sstream>
#include <locale>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex> // std::call_once, std::mutex
#include <stdexcept>
#include <cstring> // for std::memcpy, std::memset, std::strcmp
#include <iterator> // std::next
#include <unordered_map>
#include <unordered_set>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QCoreApplication>
#include <QDateTime>
#include <QDebug>
#include <QMutex>
#include <QThread>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

//ofx extension
#include <nuke/fnPublicOfxExtensions.h>
#include <nuke/fnOfxExtensions.h> // kFnOfxParamTypeViewChooser, kFnOfxParamTypeViewPair

//for parametric params properties
#include <ofxParametricParam.h>

#include <ofxInteract.h>
#include <ofxNatron.h>
#include <ofxhUtilities.h> // for StatStr
#include <ofxhPluginCache.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Format.h"
#include "Engine/Knob.h"
#include "Engine/KnobFactory.h"
#include "Engine/KnobTypes.h"
#include "Engine/MemoryInfo.h" // printAsRAM
#include "Engine/Node.h"
#include "Engine/NodeMetadata.h"
#include "Engine/OfxClipInstance.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/OfxHost.h"
#include "Engine/OfxMemory.h"
#include "Engine/OfxOverlayInteract.h"
#include "Engine/OfxParamInstance.h"
#include "Engine/Project.h"
#include "Engine/TimeLine.h"
#include "Engine/ViewIdx.h"
#include "Engine/ViewerInstance.h"
#include "Global/StrUtils.h"
#ifdef DEBUG
#include "Global/FloatingPointExceptions.h"
#endif

NATRON_NAMESPACE_ENTER


OfxImageEffectInstance::OfxImageEffectInstance(OFX::Host::ImageEffect::ImageEffectPlugin* plugin,
                                               OFX::Host::ImageEffect::Descriptor & desc,
                                               const std::string & context,
                                               bool interactive)
    : OFX::Host::ImageEffect::Instance(plugin, desc, context, interactive)
    , _ofxEffectInstance()
    , _mainThreadActionDepth(0)
    , _suspendState(eSuspendStateNone)
    , _actionsInFlightOnOtherThreads(0)
    , _pluginEditBlocks()
    , _pluginEditHolder()
    , _progressStarted(false)
{
    getProps().setGetHook(kNatronOfxExtraCreatedPlanes, this);
}

OfxImageEffectInstance::OfxImageEffectInstance(const OfxImageEffectInstance& other)
    : OFX::Host::ImageEffect::Instance(other)
    , _ofxEffectInstance()
    , _mainThreadActionDepth(0)
    , _suspendState(eSuspendStateNone)
    , _actionsInFlightOnOtherThreads(0)
    , _pluginEditBlocks()
    , _pluginEditHolder()
    , _progressStarted(false)
{
    // A render clone (OfxEffectInstance::createRenderClone()) is a new plug-in instance: HostSupport's copy
    // constructor gives it a NULL kOfxPropInstanceData and the get hooks of the properties that HostSupport computes
    // (project size, frame rate...), but not those of Natron's own properties. Without this one, a render clone,
    // which runs the renders that overlap one on the main instance, would report no extra planes (the project's
    // default planes and the node's user-created ones).
    getProps().setGetHook(kNatronOfxExtraCreatedPlanes, this);
}

OfxImageEffectInstance::~OfxImageEffectInstance()
{
    // kOfxActionDestroyInstance, the last action (OfxEffectInstance::~OfxEffectInstance()), ends the blocks that the
    // plug-in left open when it returns (MainThreadAction_RAII). Ending them here, on a holder that may be in the middle of
    // replacing its embedded reader/writer, could deadlock, and the instance is only destroyed during an action if
    // something else is wrong.
    assert( _pluginEditBlocks.empty() );
    if ( !_pluginEditBlocks.empty() ) {
        qDebug() << "OFX: an effect instance is destroyed with" << _pluginEditBlocks.size() << "edit blocks open";
    }
}

void
OfxImageEffectInstance::endPluginEditBlocks()
{
    // Ending a block calls endChanges(), which may call kOfxActionInstanceChanged, in which the plug-in may open a block
    // again: end those too, but don't loop forever on a plug-in that always does.
    for (int round = 0; !_pluginEditBlocks.empty() && round < 100; ++round) {
        std::vector<bool> blocks;
        blocks.swap(_pluginEditBlocks);
        EffectInstancePtr holder = _pluginEditHolder.lock();
        _pluginEditHolder.reset();
        if (!holder) {
            continue;
        }
        for (std::vector<bool>::const_iterator it = blocks.begin(); it != blocks.end(); ++it) {
            if (*it) {
                holder->setMultipleParamsEditLevel(KnobHolder::eMultipleParamsEditOff);
            }
        }
    }
    if ( !_pluginEditBlocks.empty() ) {
        qDebug() << "OFX: the plug-in keeps opening edit blocks while they are ended";
    }
}

OfxImageEffectInstance::ThreadIsActionCaller_RAII::ThreadIsActionCaller_RAII(OfxImageEffectInstance* effect)
    : _effect(effect)
{
    if (_effect) {
        appPTR->setThreadAsActionCaller(_effect, true);
    }
}

OfxImageEffectInstance::ThreadIsActionCaller_RAII::~ThreadIsActionCaller_RAII()
{
    if (_effect) {
        appPTR->setThreadAsActionCaller(_effect, false);
    }
}

OfxImageEffectInstance::MainThreadAction_RAII::MainThreadAction_RAII(OfxImageEffectInstance* effect)
    : _effect( ( effect && ( QThread::currentThread() == qApp->thread() ) ) ? effect : NULL )
{
    if (_effect) {
        ++_effect->_mainThreadActionDepth;
    }
}

OfxImageEffectInstance::MainThreadAction_RAII::~MainThreadAction_RAII()
{
    if (!_effect) {
        return;
    }
    // Maybe paramEditBegin() was called by the effect without a matching paramEditEnd(). Let us fix that.
    // See issue https://github.com/NatronGitHub/Natron/issues/708
    // Only on the main thread, where the plug-in edits its parameters (e.g. in an overlay action): paramEditBegin() on
    // another thread is ignored.
    // Only when the outermost action of this instance returns, counting its interact actions: an action that the plug-in
    // triggers inside its edit block, e.g. the kOfxActionInstanceChanged of the parameter changed by its first setValue()
    // in the block (also when the block is opened by a pen action of an overlay interact), must not end the block, or the
    // later changes of the block are not recorded for undo (see issue https://github.com/NatronGitHub/Natron/issues/1335).
    // Only the blocks that the plug-in opened: a block opened by Natron around the action (e.g. an overlay drag of a host
    // interact, during which a value change calls kOfxActionInstanceChanged) is ended by Natron (issue #1415).
    if (_effect->_mainThreadActionDepth == 1) {
        _effect->endPluginEditBlocks();
    }
    --_effect->_mainThreadActionDepth;
}

NATRON_NAMESPACE_ANONYMOUS_ENTER

// counts an action in flight while it exists (nothing if the counter is NULL)
class ActionInFlight_RAII
{
    std::atomic<int>* _count;

public:
    explicit ActionInFlight_RAII(std::atomic<int>* count)
        : _count(count)
    {
        if (_count) {
            ++*_count;
        }
    }

    ~ActionInFlight_RAII()
    {
        if (_count) {
            --*_count;
        }
    }
};

NATRON_NAMESPACE_ANONYMOUS_EXIT

OfxStatus
OfxImageEffectInstance::mainEntry(const char *action,
                                  const void *handle,
                                  OFX::Host::Property::Set *inArgs,
                                  OFX::Host::Property::Set *outArgs)
{
#ifdef DEBUG
    boost_adaptbx::floating_point::exception_trapping trap(0);
#endif
    // An action of another thread is counted before the suspension state is read, and the main thread
    // sets the state before it reads the count (OfxEffectInstance::suspendSingleInstance()): either the
    // main thread sees the action in flight, or the action sees the suspension.
    const bool onMainThread = ( QThread::currentThread() == qApp->thread() );
    ActionInFlight_RAII inFlight(onMainThread ? NULL : &_actionsInFlightOnOtherThreads);
    const int suspendState = _suspendState;
    if ( (suspendState == eSuspendStateSuspended) ||
         ( (suspendState == eSuspendStateSuspending) && !onMainThread ) ) {
        // the plug-in instance is being destroyed or was destroyed, or is being created again
        // (OfxEffectInstance::suspendSingleInstance(), resumeSingleInstance())
#ifdef DEBUG
        qDebug() << "OfxImageEffectInstance::mainEntry: action" << action << "not sent: the instance is suspended";
#endif

        return kOfxStatFailed;
    }
    ThreadIsActionCaller_RAII t(this);
    MainThreadAction_RAII mainThreadAction(this);

    OfxStatus retval = OFX::Host::ImageEffect::Instance::mainEntry(action, handle, inArgs, outArgs);

    return retval;
}

OfxStatus
OfxImageEffectInstance::createInstanceAction()
{
    ///Overridden because the call to setDefaultClipPreferences is done in Natron

#       ifdef OFX_DEBUG_ACTIONS
    std::cout << "OFX: " << (void*)this << "->" << kOfxActionCreateInstance << "()" << std::endl;
#       endif
    // now tell the plug-in to create instance
    OfxStatus st = mainEntry(kOfxActionCreateInstance, this->getHandle(), 0, 0);
#       ifdef OFX_DEBUG_ACTIONS
    std::cout << "OFX: " << (void*)this << "->" << kOfxActionCreateInstance << "()->" << OFX::StatStr(st) << std::endl;
#       endif

    // kOfxStatReplyDefault means "the action was ignored, but all was well anyway" (OFX spec):
    // the instance exists and must get kOfxActionDestroyInstance and kOfxActionInstanceChanged
    if ( (st == kOfxStatOK) || (st == kOfxStatReplyDefault) ) {
        _created = true;
    }

    return st;
}

const std::string &
OfxImageEffectInstance::getDefaultOutputFielding() const
{
    static const std::string v(kOfxImageFieldNone);

    return v;
}

/// make a clip
OFX::Host::ImageEffect::ClipInstance*
OfxImageEffectInstance::newClipInstance(OFX::Host::ImageEffect::Instance* plugin,
                                        OFX::Host::ImageEffect::ClipDescriptor* descriptor,
                                        int index)
{
    Q_UNUSED(plugin);

    return new OfxClipInstance(getOfxEffectInstance(), this, index, descriptor);
}

OfxStatus
OfxImageEffectInstance::setPersistentMessage(const char* type,
                                             const char* /*id*/,
                                             const char* format,
                                             va_list args)
{
    if (!type || !format) {
        // a message without a type or a format "could not be posted" (ofxMessage.h); never dereference NULL
        return kOfxStatFailed;
    }
    std::string message = StrUtils::vformat(format, args);
    OfxEffectInstancePtr effect = _ofxEffectInstance.lock();
    // "kOfxStatOK - if the message was successfully posted", "kOfxStatFailed - if the message could not be posted
    // for some reason" (ofxMessage.h, setPersistentMessage): the type "should be one of" kOfxMessageError,
    // kOfxMessageWarning and kOfxMessageMessage. kOfxMessageFatal is an error, as in vmessage(); another type is not
    // posted.
    if (!effect) {
        return kOfxStatFailed;
    }
    if ( (std::strcmp(type, kOfxMessageError) == 0) || (std::strcmp(type, kOfxMessageFatal) == 0) ) {
        effect->setPersistentMessage(eMessageTypeError, message);
    } else if (std::strcmp(type, kOfxMessageWarning) == 0) {
        effect->setPersistentMessage(eMessageTypeWarning, message);
    } else if (std::strcmp(type, kOfxMessageMessage) == 0) {
        effect->setPersistentMessage(eMessageTypeInfo, message);
    } else {
        return kOfxStatFailed;
    }

    return kOfxStatOK;
}

OfxStatus
OfxImageEffectInstance::clearPersistentMessage()
{
    OfxEffectInstancePtr effect = _ofxEffectInstance.lock();
    if (!effect) {
        return kOfxStatFailed;
    }
    const NodePtr node = effect->getNode();
    if (node) {
        node->clearMessageOfPlugin();
    }

    return kOfxStatOK;
}

OfxStatus
OfxImageEffectInstance::vmessage(const char* msgtype,
                                 const char* /*id*/,
                                 const char* format,
                                 va_list args)
{
    if (!msgtype || !format) {
        // "kOfxStatFailed - if the message could not be posted for some reason" (ofxMessage.h); never dereference NULL
        return kOfxStatFailed;
    }
    std::string message = StrUtils::vformat(format, args);
    std::string type(msgtype);
    OfxEffectInstancePtr effect = _ofxEffectInstance.lock();
    if (!effect) {
        return kOfxStatFailed;
    }
    if (type == kOfxMessageLog) {
        LogEntry::LogEntryColor c;
        if (effect->getNode()->getColor(&c.r, &c.g, &c.b)) {
            c.colorSet = true;
        }
        appPTR->writeToErrorLog_mt_safe(QString::fromUtf8( effect->getNode()->getLabel().c_str() ), QDateTime::currentDateTime(),
                                        QString::fromUtf8( message.c_str() ), false, c);
    } else if ( (type == kOfxMessageFatal) || (type == kOfxMessageError) ) {
        effect->message(eMessageTypeError, message);
    } else if (type == kOfxMessageWarning) {
        effect->message(eMessageTypeWarning, message);
    } else if (type == kOfxMessageMessage) {
        effect->message(eMessageTypeInfo, message);
    } else if (type == kOfxMessageQuestion) {
        // ofxMessage.h: kOfxStatReplyYes or kOfxStatReplyNo, the user's reply, or "some error code if an error
        // was encounterred". "It is an error to post a question message if the plugin is not in an
        // interactive session."
        switch ( effect->question(message) ) {
        case eStandardButtonYes:

            return kOfxStatReplyYes;
        case eStandardButtonNo:

            return kOfxStatReplyNo;
        default:

            return kOfxStatFailed;
        }
    } else {
        // not one of the kOfxMessage* types: "kOfxStatFailed - if the message could not be posted for
        // some reason" (ofxMessage.h)
        return kOfxStatFailed;
    }

    // "kOfxStatOK - if the message was successfully posted" (ofxMessage.h)
    return kOfxStatOK;
}

const std::vector<std::string>&
OfxImageEffectInstance::getUserCreatedPlanes() const
{
    OfxEffectInstancePtr effect = _ofxEffectInstance.lock();
    const std::vector<std::string>& planes = effect->getUserPlanes();
    return planes;
}

int
OfxImageEffectInstance::getDimension(const std::string &name) const OFX_EXCEPTION_SPEC
{
    OfxEffectInstancePtr effect = _ofxEffectInstance.lock();
    if (!effect) {
        return 0;
    }
    if (name != kNatronOfxExtraCreatedPlanes) {
        return OFX::Host::ImageEffect::Instance::getDimension(name);
    }
    try {
        const std::vector<std::string>& planes = effect->getUserPlanes();
        return (int)planes.size();
    } catch (...) {
        throw OFX::Host::Property::Exception(kOfxStatErrUnknown);
    }
}

// The size of the current project in canonical coordinates.
// The size of a project is a sub set of the kOfxImageEffectPropProjectExtent. For example a
// project may be a PAL SD project, but only be a letter-box within that. The project size is
// the size of this sub window.
void
OfxImageEffectInstance::getProjectSize(double & xSize,
                                       double & ySize) const
{
    Format f;

    _ofxEffectInstance.lock()->getApp()->getProject()->getProjectDefaultFormat(&f);
    RectI pixelF;
    pixelF.x1 = f.x1;
    pixelF.x2 = f.x2;
    pixelF.y1 = f.y1;
    pixelF.y2 = f.y2;
    const RectD canonicalF = pixelF.toCanonical_noClipping(0, f.getPixelAspectRatio());
    xSize = canonicalF.width();
    ySize = canonicalF.height();
}

// The offset of the current project in canonical coordinates.
// The offset is related to the kOfxImageEffectPropProjectSize and is the offset from the origin
// of the project 'subwindow'. For example for a PAL SD project that is in letterbox form, the
// project offset is the offset to the bottom left hand corner of the letter box. The project
// offset is in canonical coordinates.
void
OfxImageEffectInstance::getProjectOffset(double & xOffset,
                                         double & yOffset) const
{
    Format f;

    _ofxEffectInstance.lock()->getApp()->getProject()->getProjectDefaultFormat(&f);
    RectI pixelF;
    pixelF.x1 = f.x1;
    pixelF.x2 = f.x2;
    pixelF.y1 = f.y1;
    pixelF.y2 = f.y2;
    const RectD canonicalF = pixelF.toCanonical_noClipping(0, f.getPixelAspectRatio());
    xOffset = canonicalF.left();
    yOffset = canonicalF.bottom();
}

OfxRectD
OfxImageEffectInstance::calcDefaultRegionOfDefinition(OfxTime time,
                                                      OfxPointD renderScale,
                                                      int view) const
{
    OfxClipInstance::InputRoDFailureScope ignoreInputRoDFailures;

    return OFX::Host::ImageEffect::Instance::calcDefaultRegionOfDefinition(time, renderScale, view);
}

// The extent of the current project in canonical coordinates.
// The extent is the size of the 'output' for the current project. See ProjectCoordinateSystems
// for more information on the project extent. The extent is in canonical coordinates and only
// returns the top right position, as the extent is always rooted at 0,0. For example a PAL SD
// project would have an extent of 768, 576.
void
OfxImageEffectInstance::getProjectExtent(double & xSize,
                                         double & ySize) const
{
    Format f;

    _ofxEffectInstance.lock()->getApp()->getProject()->getProjectDefaultFormat(&f);
    RectI pixelF;
    pixelF.x1 = f.x1;
    pixelF.x2 = f.x2;
    pixelF.y1 = f.y1;
    pixelF.y2 = f.y2;
    const RectD canonicalF = pixelF.toCanonical_noClipping(0, f.getPixelAspectRatio());
    xSize = canonicalF.right();
    ySize = canonicalF.top();
}

// The pixel aspect ratio of the current project
double
OfxImageEffectInstance::getProjectPixelAspectRatio() const
{
    assert( _ofxEffectInstance.lock() );
    Format f;
    _ofxEffectInstance.lock()->getApp()->getProject()->getProjectDefaultFormat(&f);

    return f.getPixelAspectRatio();
}

// The duration of the effect
// This contains the duration of the plug-in effect, in frames.
double
OfxImageEffectInstance::getEffectDuration() const
{
    assert( getOfxEffectInstance() );
    NodePtr node = getOfxEffectInstance()->getNode();
    if (!node) {
        return 0;
    }
    int firstFrame, lastFrame;
    bool lifetimeEnabled = node->isLifetimeActivated(&firstFrame, &lastFrame);
    if (lifetimeEnabled) {
        return std::max(double(lastFrame - firstFrame) + 1., 1.);
    } else {
        // return the project duration if the effect has no lifetime
        double projFirstFrame, projLastFrame;
        node->getApp()->getProject()->getFrameRange(&projFirstFrame, &projLastFrame);

        return std::max(projLastFrame - projFirstFrame + 1., 1.);
    }
}

// For an instance, this is the frame rate of the project the effect is in.
double
OfxImageEffectInstance::getFrameRate() const
{
    assert( getOfxEffectInstance() && getOfxEffectInstance()->getApp() );

    return getOfxEffectInstance()->getApp()->getProjectFrameRate();
}

bool
OfxImageEffectInstance::isThumbnailRender() const
{
    OfxEffectInstancePtr effect = getOfxEffectInstance();

    return effect && effect->isThumbnailRenderThreadLocal();
}

std::string
OfxImageEffectInstance::getBehaviourWhenUnlicensed() const
{
    // the value that the action read once (OfxEffectInstance::isUnlicensedRenderContinuedInAction())
    const OfxEffectInstancePtr effect = getOfxEffectInstance();

    return (!effect || effect->isUnlicensedRenderContinuedInAction()) ? kOfxUnlicensedContinue : kOfxUnlicensedFail;
}

/// This is called whenever a param is changed by the plugin so that
/// the recursive instanceChangedAction will be fed the correct frame
double
OfxImageEffectInstance::getFrameRecursive() const
{
    assert( getOfxEffectInstance() );

    return getOfxEffectInstance()->getCurrentTime();
}

/// This is called whenever a param is changed by the plugin so that
/// the recursive instanceChangedAction will be fed the correct
/// renderScale
void
OfxImageEffectInstance::getRenderScaleRecursive(double &x,
                                                double &y) const
{
    assert( getOfxEffectInstance() );
    std::list<ViewerInstance*> attachedViewers = getOfxEffectInstance()->getNode()->getConnectedViewers();
    ///get the render scale of the 1st viewer
    if ( !attachedViewers.empty() ) {
        ViewerInstance* first = attachedViewers.front();
        const auto scale = RenderScale::fromMipmapLevel(first->getMipmapLevel()).toOfxPointD();
        x = scale.x;
        y = scale.y;
    } else {
        x = 1.;
        y = 1.;
    }
}

OfxStatus
OfxImageEffectInstance::getViewCount(int *nViews) const
{
    *nViews = getOfxEffectInstance()->getApp()->getProject()->getProjectViewsCount();

    return kOfxStatOK;
}

// overridden from OFX::Host::ImageEffect::Instance
OfxStatus
OfxImageEffectInstance::getViewName(int viewIndex,
                                    const char** name) const
{
    const std::vector<std::string>& views = getOfxEffectInstance()->getApp()->getProject()->getProjectViewNames();

    if ( (viewIndex >= 0) && ( viewIndex < (int)views.size() ) ) {
        *name = views[viewIndex].data();

        return kOfxStatOK;
    }
    static const std::string emptyViewName;
    *name = emptyViewName.data();
    return kOfxStatErrBadIndex;
}

const OFX::Host::Property::PropSpec*
OfxImageEffectInstance::getOfxParamOverlayInteractDescProps()
{
    ///These props are properties of the PARAMETER descriptor but the describe function of the INTERACT descriptor
    ///expects those properties to exist, so we add them to the INTERACT descriptor.
    static const OFX::Host::Property::PropSpec interactDescProps[] = {
        { kOfxParamPropInteractSize,        OFX::Host::Property::eInt,  2, true, "0" },
        { kOfxParamPropInteractSizeAspect,  OFX::Host::Property::eDouble,  1, false, "1" },
        { kOfxParamPropInteractMinimumSize, OFX::Host::Property::eDouble,  2, false, "10" },
        { kOfxParamPropInteractPreferedSize, OFX::Host::Property::eInt,     2, false, "10" },
        OFX::Host::Property::propSpecEnd
    };

    return interactDescProps;
}

// the parameter types that never animate in Natron (see newParam())
static bool
neverAnimates(const std::string& paramType)
{
    return paramType == kOfxParamTypeBytes;
}

void
OfxImageEffectInstance::warnIfAnimates(const std::string& paramName,
                                       const OFX::Host::Param::Descriptor& descriptor) const
{
    if ( !descriptor.getCanAnimate() || !neverAnimates( descriptor.getType() ) ) {
        return;
    }
    // once per plug-in and parameter: newParam() is called for each instance
    static QMutex warnedMutex;
    static std::set<std::string> warned;
    const std::string key = getOfxEffectInstance()->getPluginID() + '/' + paramName;
    bool warn;
    {
        QMutexLocker l(&warnedMutex);
        warn = warned.insert(key).second;
    }
    if (warn) {
        std::cerr << getOfxEffectInstance()->getPluginID() << ": Warning: the Bytes parameter " << paramName
                  << " sets kOfxParamPropAnimates to 1, but Natron doesn't animate Bytes parameters" << std::endl;
    }
}

// "The 'Transition' parameter cannot be labelled, positioned or controlled by the plug-in in anyway, it can only have
// it's value read, which will have a number returned between the value of 0 and 1. This number indicates how far
// through the transition the effect is, at 0 it should output all of 'SourceFrom', at 1 it should output all of
// 'SourceTo'" and "the host is completely responsible for any user interface for that parameter, either implicit [...]
// or explicit (with a curve)" (ofxImageEffectContexts.rst, the transition context and the parameters mandated in a
// context). Natron shows it as an ordinary parameter (animated with a curve if the plug-in lets it animate, the default),
// the first of the plug-in's parameters on the main page.
bool
OfxImageEffectInstance::isTransitionParam(const OFX::Host::Param::Instance& param) const
{
    return (getContext() == kOfxImageEffectContextTransition) && (param.getName() == kOfxImageEffectTransitionParamName) &&
           (param.getType() == kOfxParamTypeDouble);
}

void
OfxImageEffectInstance::setTransitionParamProperties(OFX::Host::Param::Instance& param)
{
    // the notify hooks of the parameter instance set its knob (OfxDoubleInstance::setLabel(), setRange()...)
    OFX::Host::Property::Set& props = param.getProperties();
    props.setStringProperty(kOfxPropLabel, kOfxImageEffectTransitionParamName);
    props.setStringProperty( kOfxParamPropHint,
                             QCoreApplication::translate("OfxImageEffectInstance",
                                                         "How far through the transition the effect is: "
                                                         "0 outputs SourceFrom, 1 outputs SourceTo.").toStdString() );
    props.setDoubleProperty(kOfxParamPropMin, 0.);
    props.setDoubleProperty(kOfxParamPropMax, 1.);
    props.setDoubleProperty(kOfxParamPropDisplayMin, 0.);
    props.setDoubleProperty(kOfxParamPropDisplayMax, 1.);
    props.setIntProperty(kOfxParamPropSecret, 0);
    props.setIntProperty(kOfxParamPropEnabled, 1);
    // in no group: addParamsToTheirParents() puts it before the plug-in's other parameters on the main page
    props.setStringProperty(kOfxParamPropParent, "");
}

// make a parameter instance
OFX::Host::Param::Instance *
OfxImageEffectInstance::newParam(const std::string &paramName,
                                 OFX::Host::Param::Descriptor &descriptor)
{
    // note: the order for parameter types is the same as in ofxParam.h
    OFX::Host::Param::Instance* instance = NULL;
    KnobIPtr knob;
    bool paramShouldBePersistent = true;
    bool secretByDefault = descriptor.getSecret();
    bool enabledByDefault = descriptor.getEnabled();

    std::string paramType = descriptor.getType();
    bool isToggableButton = false;
    if (paramType == kOfxParamTypeBoolean) {
        isToggableButton = (bool)descriptor.getProperties().getIntProperty(kNatronOfxBooleanParamPropIsToggableButton);
        if (isToggableButton) {
            paramType = kOfxParamTypePushButton;
        }
    }

    if (paramType == kOfxParamTypeInteger) {
        OfxIntegerInstance *ret = new OfxIntegerInstance(getOfxEffectInstance(), descriptor);
        knob = ret->getKnob();
        instance = ret;
    } else if (paramType == kOfxParamTypeDouble) {
        OfxDoubleInstance  *ret = new OfxDoubleInstance(getOfxEffectInstance(), descriptor);
        knob = ret->getKnob();
        instance = ret;
    } else if (paramType == kOfxParamTypeBoolean) {
        OfxBooleanInstance *ret = new OfxBooleanInstance(getOfxEffectInstance(), descriptor);
        knob = ret->getKnob();
        instance = ret;
    } else if (paramType == kOfxParamTypeChoice) {
        OfxChoiceInstance *ret = new OfxChoiceInstance(getOfxEffectInstance(), descriptor);
        knob = ret->getKnob();
        instance = ret;
    } else if (paramType == kOfxParamTypeStrChoice) {
        // OFX 1.5 (kOfxParamHostPropSupportsStrChoice): a menu whose value is the enum of the option. It
        // animates if the plug-in asks for it (kOfxParamHostPropSupportsStrChoiceAnimation).
        OfxStrChoiceInstance *ret = new OfxStrChoiceInstance(getOfxEffectInstance(), descriptor);
        knob = ret->getKnob();
        instance = ret;
    } else if (paramType == kOfxParamTypeRGBA) {
        OfxRGBAInstance *ret = new OfxRGBAInstance(getOfxEffectInstance(), descriptor);
        knob = ret->getKnob();
        instance = ret;
    } else if (paramType == kOfxParamTypeRGB) {
        OfxRGBInstance *ret = new OfxRGBInstance(getOfxEffectInstance(), descriptor);
        knob = ret->getKnob();
        instance = ret;
    } else if (paramType == kOfxParamTypeDouble2D) {
        OfxDouble2DInstance *ret = new OfxDouble2DInstance(getOfxEffectInstance(), descriptor);
        knob = ret->getKnob();
        instance = ret;
    } else if (paramType == kOfxParamTypeInteger2D) {
        OfxInteger2DInstance *ret = new OfxInteger2DInstance(getOfxEffectInstance(), descriptor);
        knob = ret->getKnob();
        instance = ret;
#ifdef OFX_EXTENSIONS_NUKE
    } else if (paramType == kFnOfxParamTypeViewChooser) {
        // a menu of the project's views, whose value is a view index (OfxHost::supportsNukeViewParams())
        OfxViewChooserInstance *ret = new OfxViewChooserInstance(getOfxEffectInstance(), descriptor);
        knob = ret->getKnob();
        instance = ret;
    } else if (paramType == kFnOfxParamTypeViewPair) {
        // two menus of the project's views
        OfxViewPairInstance *ret = new OfxViewPairInstance(getOfxEffectInstance(), descriptor);
        knob = ret->getKnob();
        instance = ret;
#endif
    } else if (paramType == kOfxParamTypeDouble3D) {
        OfxDouble3DInstance *ret = new OfxDouble3DInstance(getOfxEffectInstance(), descriptor);
        knob = ret->getKnob();
        instance = ret;
    } else if (paramType == kOfxParamTypeInteger3D) {
        OfxInteger3DInstance *ret = new OfxInteger3DInstance(getOfxEffectInstance(), descriptor);
        knob = ret->getKnob();
        instance = ret;
    } else if (paramType == kOfxParamTypeString) {
        OfxStringInstance *ret = new OfxStringInstance(getOfxEffectInstance(), descriptor);
        knob = ret->getKnob();
        instance = ret;
    } else if (paramType == kOfxParamTypeCustom) {
        /*
           http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#kOfxParamTypeCustom

           Custom parameters contain null terminated char * C strings, and may animate. They are designed to provide plugins with a way of storing data that is too complicated or impossible to store in a set of ordinary parameters.

           If a custom parameter animates, it must set its kOfxParamPropCustomInterpCallbackV1 property, which points to a OfxCustomParamInterpFuncV1 function. This function is used to interpolate keyframes in custom params.

           Custom parameters have no interface by default. However,

         * if they animate, the host's animation sheet/editor should present a keyframe/curve representation to allow positioning of keys and control of interpolation. The 'normal' (ie: paged or hierarchical) interface should not show any gui.
         * if the custom param sets its kOfxParamPropInteractV1 property, this should be used by the host in any normal (ie: paged or hierarchical) interface for the parameter.

           Custom parameters are mandatory, as they are simply ASCII C strings. However, animation of custom parameters an support for an in editor interact is optional.
         */
        // A custom parameter with an interact shows its interact (CustomParamInteract), with the plug-in's secret and
        // enabled states; the others have no interface (they may hold very long strings).
        if ( !OfxCustomInstance::hasInteract(descriptor) ) {
            secretByDefault = true;
            enabledByDefault = false;
        }
        OfxCustomInstance *ret = new OfxCustomInstance(getOfxEffectInstance(), descriptor);
        knob = ret->getKnob();
        instance = ret;
    } else if (paramType == kOfxParamTypeBytes) {
        // OFX 1.5: "a Plug-in defined opaque data parameter" (ofxParam.h). Like Custom parameters, it has
        // no user interface; it doesn't animate (forced below).
        secretByDefault = true;
        enabledByDefault = false;
        warnIfAnimates(paramName, descriptor);
        OfxBytesInstance *ret = new OfxBytesInstance(getOfxEffectInstance(), descriptor);
        knob = ret->getKnob();
        instance = ret;
    } else if (paramType == kOfxParamTypeGroup) {
        OfxGroupInstance *ret = new OfxGroupInstance(getOfxEffectInstance(), descriptor);
        knob = ret->getKnob();
        KnobGroup* isGroup = dynamic_cast<KnobGroup*>(knob.get());
        assert(isGroup);
        if (isGroup) {
            bool haveShortcut = (bool)descriptor.getProperties().getIntProperty(kNatronOfxParamPropInViewerContextCanHaveShortcut);
            isGroup->setInViewerContextCanHaveShortcut(haveShortcut);
            bool isInToolbar = (bool)descriptor.getProperties().getIntProperty(kNatronOfxParamPropInViewerContextIsInToolbar);
            if (isInToolbar) {
                isGroup->setAsToolButton(true);
            } else {
                bool isDialog = (bool)descriptor.getProperties().getIntProperty(kNatronOfxGroupParamPropIsDialog);
                if (isDialog) {
                    isGroup->setAsDialog(true);
                }
            }
        }
        instance = ret;
        paramShouldBePersistent = false;
    } else if (paramType == kOfxParamTypePage) {
        OfxPageInstance* ret = new OfxPageInstance(getOfxEffectInstance(), descriptor);
        knob = ret->getKnob();
#ifdef DEBUG_PAGE
        qDebug() << "Page " << descriptor.getName().c_str() << " has children:";
        int nChildren = ret->getProperties().getDimension(kOfxParamPropPageChild);
        for (int i = 0; i < nChildren; ++i) {
            qDebug() << "- " << ret->getProperties().getStringProperty(kOfxParamPropPageChild, i).c_str();
        }
#endif
        KnobPage* isPage = dynamic_cast<KnobPage*>(knob.get());
        assert(isPage);
        if (isPage) {
            bool isInToolbar = (bool)descriptor.getProperties().getIntProperty(kNatronOfxParamPropInViewerContextIsInToolbar);
            if (isInToolbar) {
                isPage->setAsToolBar(true);
            }
        }
        instance = ret;
        paramShouldBePersistent = false;
    } else if (paramType == kOfxParamTypePushButton) {
        OfxPushButtonInstance *ret = new OfxPushButtonInstance(getOfxEffectInstance(), descriptor);
        knob = ret->getKnob();
        if (isToggableButton) {
            KnobButton* isBtn = dynamic_cast<KnobButton*>(knob.get());
            assert(isBtn);
            if (isBtn) {
                isBtn->setCheckable(true);
                int def = descriptor.getProperties().getIntProperty(kOfxParamPropDefault);
                isBtn->setValue((bool)def);
            }
        }
        // "PushButton parameters, Boolean Parameters with property kNatronOfxBooleanParamPropIsToggableButton, and Group
        // parameters [...] can have shortcuts" (ofxNatron.h): not only the toggable ones
        knob->setInViewerContextCanHaveShortcut( (bool)descriptor.getProperties().getIntProperty(kNatronOfxParamPropInViewerContextCanHaveShortcut) );
        instance = ret;
        //paramShouldBePersistent = false;
    } else if (paramType == kOfxParamTypeParametric) {
        std::unique_ptr<OfxParametricInstance> ret( new OfxParametricInstance(getOfxEffectInstance(), descriptor) );
        OfxStatus stat = ret->defaultInitializeAllCurves(descriptor);

        if (stat == kOfxStatFailed) {
            throw std::runtime_error("The parameter failed to create curves from their default\n"
                                     "initialized by the plug-in.");
        }
        ret->onCurvesDefaultInitialized();

        knob = ret->getKnob();
        instance = ret.release();
    }

    assert(knob);
    if (!instance) {
        throw std::runtime_error( std::string("Parameter ") + paramName + " has unknown OFX type " + paramType );
    }
    // owned here until it is returned to HostSupport, so that it is deleted if anything below throws (#1609)
    std::unique_ptr<OFX::Host::Param::Instance> instanceOwner(instance);

    /**
     * For readers/writers embedded in a ReadNode or WriteNode, the holder will be the ReadNode and WriteNode
     * but to ensure that all functions such as getKnobByName actually work, we add them to the knob vector so that
     * interacting with the Reader or the container is actually the same.
     **/
    if ( knob->getHolder() != getOfxEffectInstance().get() ) {
        getOfxEffectInstance()->addKnob(knob);
    }

    OfxParamToKnob* ptk = dynamic_cast<OfxParamToKnob*>(instance);
    assert(ptk);
    if (!ptk) {
        throw std::logic_error( std::string("Parameter ") + paramName + " of type " + paramType + " is not an OfxParamToKnob" );
    }

    //knob->setName(paramName);
    // "the name of a parameter in [host] scripts", whose default is the parameter's name (kOfxParamPropScriptName,
    // ofxParam.h): Node::initializeKnobs() checks it once all the knobs exist
    if ( descriptor.getScriptName() != paramName ) {
        knob->setPythonName( descriptor.getScriptName() );
    }
    knob->setEvaluateOnChange( descriptor.getEvaluateOnChange() );

    bool persistent = descriptor.getIsPersistent();
    if (!paramShouldBePersistent) {
        persistent = false;
    }

    const std::string & iconFilePath = descriptor.getProperties().getStringProperty(kOfxPropIcon, 1);
    if ( !iconFilePath.empty() ) {
        knob->setIconLabel(iconFilePath);
    }

    bool isMarkdown = descriptor.getProperties().getIntProperty(kNatronOfxPropDescriptionIsMarkdown);
    knob->setHintIsMarkdown(isMarkdown);

    knob->setIsMetadataSlave( isClipPreferencesSlaveParam(paramName) );
    knob->setIsPersistent(persistent);
    // Bytes params are opaque data, which can't be interpolated: they never animate in Natron, even if the plug-in sets
    // kOfxParamPropAnimates (HostSupport's default is 0 for them)
    knob->setAnimationEnabled( descriptor.getCanAnimate() && !neverAnimates(paramType) );
    knob->setSecretByDefault(secretByDefault);
    knob->setDefaultAllDimensionsEnabled(enabledByDefault);
    knob->setHintToolTip( descriptor.getHint() );
    knob->setCanUndo( descriptor.getCanUndo() );
    knob->setSpacingBetweenItems( descriptor.getProperties().getIntProperty(kOfxParamPropLayoutPadWidth) );

    // kOfxParamPropIsAnimating and kOfxParamPropIsAutoKeying
    ptk->connectAnimationProperties();

    int layoutHint = descriptor.getProperties().getIntProperty(kOfxParamPropLayoutHint);
    if (layoutHint == kOfxParamPropLayoutHintNoNewLine) {
        knob->setAddNewLine(false);
    } else if (layoutHint == kOfxParamPropLayoutHintDivider) {
        knob->setAddSeparator(true);
    }


    knob->setInViewerContextItemSpacing( descriptor.getProperties().getIntProperty(kNatronOfxParamPropInViewerContextLayoutPadWidth) );

    int viewportLayoutHint = descriptor.getProperties().getIntProperty(kNatronOfxParamPropInViewerContextLayoutHint);
    if (viewportLayoutHint == kNatronOfxParamPropInViewerContextLayoutHintAddNewLine) {
        knob->setInViewerContextNewLineActivated(true);
    } else if (viewportLayoutHint == kNatronOfxParamPropInViewerContextLayoutHintNormalDivider) {
        knob->setInViewerContextAddSeparator(true);
    }

    bool viewportSecret = (bool)descriptor.getProperties().getIntProperty(kNatronOfxParamPropInViewerContextSecret);
    if (viewportSecret) {
        knob->setInViewerContextSecret(viewportSecret);
    }

    const std::string& viewportLabel = descriptor.getProperties().getStringProperty(kNatronOfxParamPropInViewerContextLabel);
    if (!viewportLabel.empty()) {
        knob->setInViewerContextLabel(QString::fromUtf8(viewportLabel.c_str()));
    }


    knob->setOfxParamHandle( (void*)instance->getHandle() );

    bool isInstanceSpecific = descriptor.getProperties().getIntProperty(kNatronOfxParamPropIsInstanceSpecific) != 0;
    if (isInstanceSpecific) {
        knob->setAsInstanceSpecific();
    }

    if ( isTransitionParam(*instance) ) {
        // before connectDynamicProperties(), so that the knob changes that the notify hooks make don't go back to the
        // properties
        setTransitionParamProperties(*instance);
    }

    ptk->connectDynamicProperties();

    return instanceOwner.release();
} // newParam

struct PageOrdered
{
    KnobPagePtr page;
    std::list<OfxParamToKnob*> paramsOrdered;
};

typedef std::shared_ptr<PageOrdered> PageOrderedPtr;
typedef std::list<PageOrderedPtr> PageOrderedPtrList;

void
OfxImageEffectInstance::addParamsToTheirParents()
{
    //All parameters in their order of declaration by the plug-in
    const std::list<OFX::Host::Param::Instance*> & params = getParamList();
    OfxEffectInstancePtr effect = getOfxEffectInstance();

    //Extract pages and their children and add knobs to groups
    PageOrderedPtrList finalPages;

    for (std::list<OFX::Host::Param::Instance*>::const_iterator it = params.begin(); it != params.end(); ++it) {
        OfxParamToKnob* isKnownKnob = dynamic_cast<OfxParamToKnob*>(*it);
        assert(isKnownKnob);
        if (!isKnownKnob) {
            continue;
        }
        KnobIPtr associatedKnob = isKnownKnob->getKnob();
        if (!associatedKnob) {
            continue;
        }
        OfxPageInstance* isPage = dynamic_cast<OfxPageInstance*>(*it);
        if (isPage) {
            const std::map<int, OFX::Host::Param::Instance*>& children = isPage->getChildren();
            PageOrderedPtr pageData = std::make_shared<PageOrdered>();
            pageData->page = std::dynamic_pointer_cast<KnobPage>(associatedKnob);
            assert(pageData->page);
            std::map<OfxParamToKnob*, int> childrenList;
            for (std::map<int, OFX::Host::Param::Instance*>::const_iterator it2 = children.begin(); it2 != children.end(); ++it2) {
                OfxParamToKnob* isParamToKnob = dynamic_cast<OfxParamToKnob*>(it2->second);
                assert(isParamToKnob);
                if (!isParamToKnob) {
                    continue;
                }
                pageData->paramsOrdered.push_back(isParamToKnob);
            }
            finalPages.push_back(pageData);
        } else {
            OFX::Host::Param::Instance* hasParent = (*it)->getParentInstance();
            if (hasParent) {
                OfxGroupInstance* parentIsGroup = dynamic_cast<OfxGroupInstance*>(hasParent);
                if (!parentIsGroup) {
                    std::cerr << getDescriptor().getPlugin()->getIdentifier() << ": Warning: attempting to set a parent which is not a group. (" << (*it)->getName() << ")" << std::endl;
                } else {
                    parentIsGroup->addKnob(associatedKnob);

                    ///Add a separator in the group if needed
                    if ( associatedKnob->isSeparatorActivated() ) {
                        std::string separatorName = (*it)->getName() + "_separator";
                        KnobHolder* knobHolder = associatedKnob->getHolder();
                        KnobSeparatorPtr sep = knobHolder->getKnobByNameAndType<KnobSeparator>(separatorName);
                        if (sep) {
                            sep->resetParent();
                        } else {
                            sep = AppManager::createKnob<KnobSeparator>( knobHolder, std::string() );
                            assert(sep);
                            sep->setName(separatorName);
                            /**
                             * For readers/writers embedded in a ReadNode or WriteNode, the holder will be the ReadNode and WriteNode
                             * but to ensure that all functions such as getKnobByName actually work, we add them to the knob vector so that
                             * interacting with the Reader or the container is actually the same.
                             **/
                            if ( knobHolder != getOfxEffectInstance().get() ) {
                                getOfxEffectInstance()->addKnob(sep);
                            }
                        }
                        parentIsGroup->addKnob(sep);
                    }
                }
            }
        }
    }

    //Extract the "Main" page, i.e: the first page declared, if no page were created, create one
    PageOrderedPtrList::iterator mainPage = finalPages.end();
    if ( !finalPages.empty() ) {
        mainPage = finalPages.begin();
    } else {
        KnobPagePtr page = AppManager::createKnob<KnobPage>( effect.get(), tr("Settings") );
        PageOrderedPtr pageData = std::make_shared<PageOrdered>();
        pageData->page = page;
        finalPages.push_back(pageData);
        mainPage = finalPages.begin();
    }
    assert( mainPage != finalPages.end() );
    if ( mainPage == finalPages.end() ) {
        throw std::logic_error( getDescriptor().getPlugin()->getIdentifier() + ": no main page for the parameters" );
    }
    // In this pass we check that all parameters belong to a page.
    // For parameters that do not belong to a page, we add them "on the fly" to the page

    std::list<OfxParamToKnob*> &mainPageParamsOrdered = (*mainPage)->paramsOrdered;
    std::list<OfxParamToKnob*>::iterator lastParamInsertedInMainPage = mainPageParamsOrdered.end();

    // The 'Transition' parameter of the transition context goes first among the parameters of the main page, whatever
    // page the plug-in put it in (see isTransitionParam()).
    OfxParamToKnob* transitionParam = 0;
    for (std::list<OFX::Host::Param::Instance*>::const_iterator it = params.begin(); it != params.end(); ++it) {
        if ( isTransitionParam(**it) ) {
            transitionParam = dynamic_cast<OfxParamToKnob*>(*it);
            break;
        }
    }
    if (transitionParam) {
        for (PageOrderedPtrList::iterator itPage = finalPages.begin(); itPage != finalPages.end(); ++itPage) {
            (*itPage)->paramsOrdered.remove(transitionParam);
        }
        mainPageParamsOrdered.push_front(transitionParam);
    }

    // Where each parameter of the main page is in its list (the first place, if it is there more than once), and the
    // parameters of the other pages: the parameters that no page has (those of a group, at least) are found in them
    // instead of by a pass over the pages, which took a pass over the main page for each of them, since each is added
    // to the main page's list.
    std::unordered_map<OfxParamToKnob*, std::list<OfxParamToKnob*>::iterator> inMainPageAt;
    for (std::list<OfxParamToKnob*>::iterator itParam = mainPageParamsOrdered.begin(); itParam != mainPageParamsOrdered.end(); ++itParam) {
        inMainPageAt.emplace(*itParam, itParam);
    }
    std::unordered_set<OfxParamToKnob*> inOtherPages;
    for (PageOrderedPtrList::iterator itPage = std::next(mainPage); itPage != finalPages.end(); ++itPage) {
        inOtherPages.insert( (*itPage)->paramsOrdered.begin(), (*itPage)->paramsOrdered.end() );
    }

    for (std::list<OFX::Host::Param::Instance*>::const_iterator it = params.begin(); it != params.end(); ++it) {
        OfxParamToKnob* isKnownKnob = dynamic_cast<OfxParamToKnob*>(*it);
        assert(isKnownKnob);
        if (!isKnownKnob) {
            continue;
        }

        KnobIPtr knob = isKnownKnob->getKnob();
        assert(knob);
        if (!knob) {
            continue;
        }

        KnobPage* isPage = dynamic_cast<KnobPage*>( knob.get() );
        if ( isPage || (isKnownKnob == transitionParam) ) {
            continue;
        }


        bool foundPage = false;
        std::unordered_map<OfxParamToKnob*, std::list<OfxParamToKnob*>::iterator>::const_iterator inMainPage = inMainPageAt.find(isKnownKnob);
        if ( inMainPage != inMainPageAt.end() ) {
            foundPage = true;
            lastParamInsertedInMainPage = inMainPage->second;
        } else if ( inOtherPages.count(isKnownKnob) ) {
            foundPage = true;
        }

        if (!foundPage) {
            //The parameter does not belong to a page, put it in the main page
            if ( lastParamInsertedInMainPage != mainPageParamsOrdered.end() ) {
                ++lastParamInsertedInMainPage;
            }
            lastParamInsertedInMainPage = mainPageParamsOrdered.insert(lastParamInsertedInMainPage, isKnownKnob);
            inMainPageAt.emplace(isKnownKnob, lastParamInsertedInMainPage);
        }
    } // for (std::list<OFX::Host::Param::Instance*>::const_iterator it = params.begin(); it != params.end(); ++it)


    // For all pages, append their knobs in order
    for (PageOrderedPtrList::iterator itPage = finalPages.begin(); itPage != finalPages.end(); ++itPage) {
        KnobPagePtr pageKnob = (*itPage)->page;

        for (std::list<OfxParamToKnob*>::iterator itParam = (*itPage)->paramsOrdered.begin(); itParam != (*itPage)->paramsOrdered.end(); ++itParam) {
            OfxParamToKnob* isKnownKnob = *itParam;
            assert(isKnownKnob);
            if (!isKnownKnob) {
                continue;
            }

            KnobIPtr child = isKnownKnob->getKnob();
            assert(child);
            if ( !child->getParentKnob() ) {
                pageKnob->addKnob(child);

                if ( child->isSeparatorActivated() ) {
                    std::string separatorName = child->getName() + "_separator";
                    KnobHolder* knobHolder = child->getHolder();
                    KnobSeparatorPtr sep = knobHolder->getKnobByNameAndType<KnobSeparator>(separatorName);
                    if (sep) {
                        sep->resetParent();
                    } else {
                        sep = AppManager::createKnob<KnobSeparator>( knobHolder, std::string() );
                        assert(sep);
                        sep->setName(separatorName);
                        /**
                         * For readers/writers embedded in a ReadNode or WriteNode, the holder will be the ReadNode and WriteNode
                         * but to ensure that all functions such as getKnobByName actually work, we add them to the knob vector so that
                         * interacting with the Reader or the container is actually the same.
                         **/
                        if ( knobHolder != getOfxEffectInstance().get() ) {
                            getOfxEffectInstance()->addKnob(sep);
                        }
                    }
                    pageKnob->addKnob(sep);
                }
            } // if (!knob->getParentKnob()) {
        }
    }


    // Add the parameters to the viewport in order
    int nDims = getProps().getDimension(kNatronOfxImageEffectPropInViewerContextParamsOrder);
    for (int i = 0; i < nDims; ++i) {
        const std::string& paramName = getProps().getStringProperty(kNatronOfxImageEffectPropInViewerContextParamsOrder, i);
        OFX::Host::Param::Instance* param = getParam(paramName);
        if (!param) {
            continue;
        }
        OfxParamToKnob* isKnownKnob = dynamic_cast<OfxParamToKnob*>(param);
        assert(isKnownKnob);
        if (isKnownKnob) {
            KnobIPtr knob = isKnownKnob->getKnob();
            assert(knob);
            effect->addKnobToViewerUI(knob);
        }

    }
} // OfxImageEffectInstance::addParamsToTheirParents

/** @brief Used to group any parameter changes for undo/redo purposes

   \arg paramSet   the parameter set in which this is happening
   \arg name       label to attach to any undo/redo string UTF8

   If a plugin calls paramSetValue/paramSetValueAtTime on one or more parameters, either from custom GUI interaction
   or some analysis of imagery etc.. this is used to indicate the start of a set of a parameter
   changes that should be considered part of a single undo/redo block.

   See also OfxParameterSuiteV1::paramEditEnd

   \return
   - ::kOfxStatOK       - all was OK
   - ::kOfxStatErrBadHandle  - if the instance handle was invalid

 */
EffectInstancePtr
OfxImageEffectInstance::getParamsEditHolder() const
{
    EffectInstancePtr effect = getOfxEffectInstance();

    // The knobs of a reader/writer embedded in a Read/Write node belong to that node (see
    // OfxParamToKnob::getKnobHolder()), which creates the undo commands of their changes: the
    // multiple edits of the plug-in must be grouped there. Cheaper than getKnobHolder(), since
    // mainEntry() calls this for every action: only these embedded nodes have an IO container.
    if (effect) {
        NodePtr node = effect->getNode();
        EffectInstancePtr ioContainer = node ? node->getIOContainerEffect() : EffectInstancePtr();
        if (ioContainer) {
            return ioContainer;
        }
    }

    return effect;
}

OfxStatus
OfxImageEffectInstance::editBegin(const std::string & name)
{
    // name: "label to attach to any undo/redo string"
    // The spec (ofxParam.h) allows edit blocks in kOfxActionInstanceChanged and in the interact actions. Natron only
    // supports undo blocks on the Qt main thread: a block opened on another thread is ignored, and could otherwise be
    // ended by the main thread while the action that opened it runs. Natron calls kOfxActionInstanceChanged on the main
    // thread (a value set on another thread is handled there, KnobHolder::endChanges()), except for the tracker's
    // pattern-matching mode, whose tracking threads call it for the track buttons (TrackMarkerPM::trackMarker(), through
    // EffectInstance::onKnobValueChanged_public(), which doesn't assert the main thread as KnobHolder's does; see
    // threading.rst).
    if ( QThread::currentThread() != qApp->thread() ) {
        static std::once_flag warned;
        std::call_once(warned, [] {
            qDebug() << "OFX: paramEditBegin() outside the Qt main thread is ignored: Natron only supports undo blocks on the main thread";
        });

        return kOfxStatOK;
    }
    // The edits are grouped in one undo command by the holder of the knobs (see getParamsEditHolder()).
    EffectInstancePtr effect = getParamsEditHolder();
    ///Don't push undo/redo actions while creating a group: the block is ignored, but counted, so that its paramEditEnd()
    ///doesn't end an enclosing block
    const bool open = effect && !effect->getApp()->isCreatingPythonGroup();
    if (open) {
        EffectInstancePtr holder = _pluginEditHolder.lock();
        if ( !_pluginEditBlocks.empty() && holder && (holder != effect) ) {
            // the holder changed: end the blocks on the previous one
            endPluginEditBlocks();
        }
        _pluginEditHolder = effect;
    }
    _pluginEditBlocks.push_back(open);
    if (open) {
        effect->setMultipleParamsEditLevel(KnobHolder::eMultipleParamsEditOnCreateNewCommand, name);
    }

    return kOfxStatOK;
}

/// Triggered when the plug-in calls OfxParameterSuiteV1::paramEditEnd
///
/// Client host code needs to implement this
OfxStatus
OfxImageEffectInstance::editEnd()
{
    // only a block that the plug-in opened on the main thread (see editBegin()): an unmatched paramEditEnd() must not end
    // a block of Natron
    if ( ( QThread::currentThread() != qApp->thread() ) || _pluginEditBlocks.empty() ) {
        return kOfxStatOK;
    }
    const bool open = _pluginEditBlocks.back();
    _pluginEditBlocks.pop_back();
    EffectInstancePtr holder = _pluginEditHolder.lock();
    if ( _pluginEditBlocks.empty() ) {
        _pluginEditHolder.reset();
    }
    if (open && holder) {
        holder->setMultipleParamsEditLevel(KnobHolder::eMultipleParamsEditOff);
    }

    return kOfxStatOK;
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// overridden for Progress::ProgressI

/// Start doing progress.
void
OfxImageEffectInstance::progressStart(const std::string & message,
                                      const std::string &messageid)
{
    OfxEffectInstancePtr effect = getOfxEffectInstance();

    _progressStarted = true;
    effect->getApp()->progressStart(effect->getNode(), message, messageid);
}

/// finish yer progress
void
OfxImageEffectInstance::progressEnd()
{
    OfxEffectInstancePtr effect = getOfxEffectInstance();

    _progressStarted = false;
    effect->getApp()->progressEnd( effect->getNode() );
}

/** @brief Indicate how much of the processing task has been completed and reports on any abort status.

   \arg \e effectInstance - the instance of the plugin this progress bar is
   associated with. It cannot be NULL.
   \arg \e progress - a number between 0.0 and 1.0 indicating what proportion of the current task has been processed.
   \returns false if you should abandon processing, true to continue
 */
bool
OfxImageEffectInstance::progressUpdate(double t)
{
    // "kOfxStatErrBadHandle - the progress handle was invalid" (ofxProgress.h): there is no progress task
    // to update (Natron's progress panel would return false, i.e. kOfxStatReplyNo, which tells the plug-in
    // to abort). The HostSupport progress suite returns the kOfxStatErrBadHandle of this exception
    // (NatronGitHub/openfx#201).
    if (!_progressStarted) {
        throw OFX::Host::Property::Exception(kOfxStatErrBadHandle);
    }
    OfxEffectInstancePtr effect = getOfxEffectInstance();

    return effect->getApp()->progressUpdate(effect->getNode(), t);
}

////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
// overridden for TimeLine::TimeLineI

/// get the current time on the timeline. This is not necessarily the same
/// time as being passed to an action (eg render)
double
OfxImageEffectInstance::timeLineGetTime()
{
    OfxEffectInstancePtr effect = getOfxEffectInstance();

    return effect->getApp()->getTimeLine()->currentFrame();
}

namespace {
// One gotoTime at a time, on any thread (see timeLineGotoTime())
std::atomic<bool> gGotoTimeInProgress(false);

class GotoTimeInProgress_RAII
{
public:
    GotoTimeInProgress_RAII()
    {
        bool expected = false;

        _claimed = gGotoTimeInProgress.compare_exchange_strong(expected, true);
    }

    ~GotoTimeInProgress_RAII()
    {
        if (_claimed) {
            gGotoTimeInProgress = false;
        }
    }

    GotoTimeInProgress_RAII(const GotoTimeInProgress_RAII&) = delete;
    GotoTimeInProgress_RAII& operator=(const GotoTimeInProgress_RAII&) = delete;

    bool claimed() const
    {
        return _claimed;
    }

private:
    bool _claimed;
};

// How long a thread other than the main thread waits for the main thread to start its gotoTime (see timeLineGotoTime())
const std::chrono::milliseconds kGotoTimeMainThreadStartTimeout(2000);

// A gotoTime of a thread other than the main thread, which the main thread runs
struct GotoTimeRequest
{
    enum class StateEnum
    {
        ePending, // not started by the main thread yet
        eRunning,
        eDone,
        eCancelled // the calling thread gave up before the main thread started it: the main thread doesn't run it
    };

    std::mutex mutex;
    std::condition_variable cond;
    StateEnum state = StateEnum::ePending;
    bool ok = false;
};

// Ends a GotoTimeRequest that the main thread started: on every path, it is done (ok if set) and its caller woken up
class GotoTimeRequestDone_RAII
{
public:
    explicit GotoTimeRequestDone_RAII(GotoTimeRequest* request)
        : _request(request)
    {
    }

    ~GotoTimeRequestDone_RAII()
    {
        {
            std::lock_guard<std::mutex> l(_request->mutex);
            _request->state = GotoTimeRequest::StateEnum::eDone;
            _request->ok = ok;
        }
        _request->cond.notify_all();
    }

    GotoTimeRequestDone_RAII(const GotoTimeRequestDone_RAII&) = delete;
    GotoTimeRequestDone_RAII& operator=(const GotoTimeRequestDone_RAII&) = delete;

    bool ok = false;

private:
    GotoTimeRequest* _request;
};

// Move the timeline, on the main thread. Its side effects run before this returns, in the slots of
// TimeLine::frameChanged: the parameters are refreshed at the new time, and the instance changed actions of the time
// change (kOfxChangeTime) are called. The renders of the viewers are only started.
void
gotoFrameOnMainThread(const OfxEffectInstancePtr& effect,
                      int frame)
{
    assert( QThread::currentThread() == qApp->thread() );
    // Calling seek will force a re-render of the frame T so we wipe the overlay redraw needed counter
    bool redrawNeeded = effect->checkIfOverlayRedrawNeeded();
    Q_UNUSED(redrawNeeded);

    effect->getApp()->getTimeLine()->seekFrame( frame, false, 0, eTimelineChangeReasonOtherSeek );
}
} // anonymous namespace

/// set the timeline to a specific time
// "This function moves the timeline to the indicated frame and returns. Any side effects of the timeline change are
// also triggered and completed before this returns (for example instance changed actions and renders if the output of
// the effect is being viewed)" (ofxTimeLine.h). Natron waits for the instance changed actions of the time change, not
// for the renders, which it starts when it needs them. When it returns, getTime gives the new time, and the parameters
// have their values at the new time. The instance changed actions run on the main thread ("main threads, where any
// action may be called; render threads, where only a subset of actions may be called", ofxThreadSafety.rst), so:
// - On the main thread, the timeline moves at once. A plug-in may call gotoTime in its instance changed action (e.g.
//   TrackerPM, while it tracks): the values it reads without a time then are those at the new time, also in the
//   refresh of its parameters that the seek does.
// - On another thread, the main thread moves the timeline, and gotoTime waits until it is done. A render thread, in an
//   action of this instance, must not wait for the main thread, which may wait for it ("a main thread should generally
//   issue an abort to any linked render thread when a parameter or other value affecting the effect (eg: time) has
//   been changed", ofxThreadSafety.rst; a render in NatronRenderer blocks the main thread), and neither must a thread
//   function of the multithread suite, whose caller waits for it, and may be the main thread: gotoTime returns
//   kOfxStatFailed ("the change failed for some host specific reason") there (in a thread function, on any thread,
//   so that the status doesn't depend on the number of CPUs). Any other thread (one of the plug-in's)
//   is outside the actions of this instance, so it holds none of their locks while it waits; if the main thread
//   doesn't start the change within kGotoTimeMainThreadStartTimeout, it is waiting for something else (maybe this
//   thread), and gotoTime gives up with kOfxStatFailed, before the timeline has moved.
// - It is not reentrant: a gotoTime called while another one is in progress (in an instance changed action that the
//   other one triggered, or on another thread) returns kOfxStatFailed, so it can't wait for itself.
void
OfxImageEffectInstance::timeLineGotoTime(double t)
{
    OfxEffectInstancePtr effect = getOfxEffectInstance();

    // Natron's timeline only has integer frames: go to the nearest one ((int)t would truncate, e.g.
    // 4.9999999 to 4). A time that has no frame is "an illegal value" (kOfxStatErrValue, ofxTimeLine.h):
    // HostSupport returns that for a NaN or infinite time (NatronGitHub/openfx#187, #201), and the
    // kOfxStatErrValue of this exception for a huge one.
    if ( !( std::abs(t) < (double)std::numeric_limits<int>::max() ) ) {
        throw OFX::Host::Property::Exception(kOfxStatErrValue);
    }
    const int frame = (int)std::floor(t + 0.5);

    // (HostSupport returns kOfxStatFailed for the status of this exception: only kOfxStatErrValue is passed through)
    GotoTimeInProgress_RAII inProgress;
    if ( !inProgress.claimed() ) {
        throw OFX::Host::Property::Exception(kOfxStatFailed);
    }

    // a thread function of the multithread suite, whose caller waits for it (on any thread: it runs on the calling
    // thread, maybe the main thread, when there is one CPU or one thread function)
    if ( appPTR->getOFXHost()->multiThreadIsSpawnedThread() ) {
        throw OFX::Host::Property::Exception(kOfxStatFailed);
    }

    if ( QThread::currentThread() == qApp->thread() ) {
        // the values read without a time in the rest of the calling action, and in the refresh of its parameters,
        // which the seek does
        effect->updateThreadLocalRenderTime(frame);
        // the knobs of a decoder or an encoder belong to its Read or Write node (OfxParamToKnob::getKnobHolder()),
        // whose knobChanged() calls the decoder's
        EffectInstancePtr containerEffect = effect->getNode()->getIOContainerEffect();
        if (containerEffect) {
            containerEffect->updateThreadLocalRenderTime(frame);
        }
        gotoFrameOnMainThread(effect, frame);

        return;
    }

    // a render thread (in an action of this instance)
    if (effect->getRecursionLevel() > 0) {
        throw OFX::Host::Property::Exception(kOfxStatFailed);
    }

    std::shared_ptr<GotoTimeRequest> request = std::make_shared<GotoTimeRequest>();
    OfxEffectInstanceWPtr weakEffect = effect;
    QMetaObject::invokeMethod(qApp, [request, weakEffect, frame]() {
        {
            std::lock_guard<std::mutex> l(request->mutex);
            if (request->state == GotoTimeRequest::StateEnum::eCancelled) {
                return;
            }
            request->state = GotoTimeRequest::StateEnum::eRunning;
        }
        // whatever happens below, the calling thread stops waiting (and releases gGotoTimeInProgress)
        GotoTimeRequestDone_RAII done(request.get());
        OfxEffectInstancePtr liveEffect = weakEffect.lock();
        if ( liveEffect && liveEffect->getApp() ) {
            // no exception may leave a queued call of the event loop
            try {
                gotoFrameOnMainThread(liveEffect, frame);
                done.ok = true;
            } catch (const std::exception& e) {
                qDebug() << "gotoTime:" << e.what();
            } catch (...) {
                qDebug() << "gotoTime: unknown exception";
            }
        }
    }, Qt::QueuedConnection);

    const GotoTimeRequest* const r = request.get();
    const auto started = [r]() {
        return r->state != GotoTimeRequest::StateEnum::ePending;
    };
    const auto done = [r]() {
        return r->state == GotoTimeRequest::StateEnum::eDone;
    };
    std::unique_lock<std::mutex> l(request->mutex);
    if ( !request->cond.wait_for(l, kGotoTimeMainThreadStartTimeout, started) ) {
        request->state = GotoTimeRequest::StateEnum::eCancelled;
        throw OFX::Host::Property::Exception(kOfxStatFailed);
    }
    request->cond.wait(l, done);
    if (!request->ok) {
        throw OFX::Host::Property::Exception(kOfxStatFailed);
    }
} // OfxImageEffectInstance::timeLineGotoTime

/// get the first and last times available on the effect's timeline
void
OfxImageEffectInstance::timeLineGetBounds(double &t1,
                                          double &t2)
{
    double first, last;

    _ofxEffectInstance.lock()->getApp()->getFrameRange(&first, &last);
    t1 = first;
    t2 = last;
}

// override this to make processing abort, return 1 to abort processing
int
OfxImageEffectInstance::abort()
{
    return (int)getOfxEffectInstance()->aborted();
}

OFX::Host::Memory::Instance*
OfxImageEffectInstance::newMemoryInstance(size_t nBytes)
{
    OfxEffectInstancePtr effect = getOfxEffectInstance();
    OfxMemory* ret = new OfxMemory(effect);
    bool allocated = ret->alloc(nBytes);

    // (test allocated first: after a failed allocation, PluginMemory::getPtr() must not be called)
    if ( !allocated || ( (nBytes != 0) && !ret->getPtr() ) ) {
        delete ret;
        // This is usually called from a render thread: log the error, never open a dialog.
        appPTR->writeToErrorLog_mt_safe( QString::fromUtf8( effect->getNode()->getLabel_mt_safe().c_str() ), QDateTime::currentDateTime(),
                                         tr("Failed to allocate memory (%1).").arg( printAsRAM(nBytes) ) );
        // Returning NULL would make HostSupport allocate the memory itself. Throwing bad_alloc makes
        // imageMemoryAlloc() return kOfxStatErrMemory and set *memoryHandle to NULL, as the spec says.
        throw std::bad_alloc();
    }

    return ret;
}

bool
OfxImageEffectInstance::areAllNonOptionalClipsConnected() const
{
    for (std::map<std::string, OFX::Host::ImageEffect::ClipInstance*>::const_iterator it = _clips.begin(); it != _clips.end(); ++it) {
        if ( !it->second->isOutput() && !it->second->isOptional() && !it->second->getConnected() ) {
            return false;
        }
    }

    return true;
}

namespace {
// the OpenFX components of input inputNb (-1: the output) in metadata
std::string
ofxComponentsOfMetadata(const NodeMetadata& metadata,
                        int inputNb)
{
    const std::string componentsType = metadata.getComponentsType(inputNb);
    const ImagePlaneDesc natronPlane = ImagePlaneDesc::mapNCompsToColorPlane( metadata.getNComps(inputNb) );

    if (componentsType == kNatronDisparityComponentsLabel) {
        return kFnOfxImageComponentStereoDisparity;
    }
    if (componentsType == kNatronMotionComponentsLabel) {
        return kFnOfxImageComponentMotionVectors;
    }

    return ImagePlaneDesc::mapPlaneToOFXComponentsTypeString(natronPlane);
}

// a double of the out-args of an action as the plug-in set it, a NaN included (0 for a missing property or index, as
// Set::getDoubleProperty()): Set::getDoubleProperty() throws for a NaN, which would fail the whole action after a part
// of its results was applied, whereas an invalid value is ignored with a warning
double
outArgDouble(const OFX::Host::Property::Set& outArgs,
             const std::string& name,
             int index = 0)
{
    try {
        const OFX::Host::Property::Double* prop = outArgs.fetchDoubleProperty(name, true);
        if (prop) {
            return prop->getValue(index);
        }
    } catch (const OFX::Host::Property::Exception&) {
    }

    return 0.;
}

} // anonymous namespace

void
OfxImageEffectInstance::setupClipPreferencesArgsFromMetadata(NodeMetadata& metadata,
                                                             OFX::Host::Property::Set &outArgs,
                                                             std::map<OfxClipInstance*, int>& clipsMapping)
{
    static const OFX::Host::Property::PropSpec clipPrefsStuffs [] =
    {
        { kOfxImageEffectPropFrameRate,          OFX::Host::Property::eDouble,  1, false,  "1" },
        { kOfxImageEffectPropPreMultiplication,  OFX::Host::Property::eString,  1, false,  "" },
        { kOfxImageClipPropFieldOrder,           OFX::Host::Property::eString,  1, false,  "" },
        { kOfxImageClipPropContinuousSamples,    OFX::Host::Property::eInt,     1, false,  "0" },
        { kOfxImageEffectFrameVarying,           OFX::Host::Property::eInt,     1, false,  "0" },
        { kOfxImageClipPropFormat,             OFX::Host::Property::eInt,     4, false,  "0" },
        OFX::Host::Property::propSpecEnd
    };

    outArgs.addProperties(clipPrefsStuffs);

    /// set the default for those


    //Set the output frame rate according to what input clips have. Several inputs with different frame rates should be
    //forbidden by the host.
    double outputFrameRate = metadata.getOutputFrameRate();
    outArgs.setDoubleProperty(kOfxImageEffectPropFrameRate, outputFrameRate);
    outArgs.setStringProperty( kOfxImageEffectPropPreMultiplication, OfxClipInstance::natronsPremultToOfxPremult( metadata.getOutputPremult() ) );
    outArgs.setStringProperty( kOfxImageClipPropFieldOrder, OfxClipInstance::natronsFieldingToOfxFielding( metadata.getOutputFielding() ) );
    outArgs.setIntProperty( kOfxImageClipPropContinuousSamples, metadata.getIsContinuous() );
    outArgs.setIntProperty( kOfxImageEffectFrameVarying, metadata.getIsFrameVarying() );

    const RectI& outputFormat = metadata.getOutputFormat();
    outArgs.setIntPropertyN( kOfxImageClipPropFormat, (const int*)&outputFormat.x1, 4);

    /// the plug-in may set the clip depths iff the host and the plug-in both support multiple clip depths
    const bool pluginMaySetDepths =
        OFX::Host::ImageEffect::gImageEffectHost->getProperties().getIntProperty(kOfxImageEffectPropSupportsMultipleClipDepths) != 0 &&
        supportsMultipleClipDepths();

    /// now add the clip gubbins to the out args
    for (std::map<std::string, OFX::Host::ImageEffect::ClipInstance*>::iterator it = _clips.begin();
         it != _clips.end();
         ++it) {
        OfxClipInstance *clip = dynamic_cast<OfxClipInstance*>(it->second);
        assert(clip);
        if (!clip) {
            continue;
        }

        int inputNb = clip->getInputNb();

        clipsMapping[clip] = inputNb;

        std::string componentParamName = "OfxImageClipPropComponents_" + it->first;
        std::string depthParamName     = "OfxImageClipPropDepth_" + it->first;
        std::string parParamName       = "OfxImageClipPropPAR_" + it->first;
        OFX::Host::Property::PropSpec specComp = {componentParamName.c_str(),  OFX::Host::Property::eString, 0, false,          ""}; // note the support for multi-planar clips
        outArgs.createProperty(specComp);

        outArgs.setStringProperty( componentParamName.c_str(), ofxComponentsOfMetadata(metadata, inputNb).c_str() ); // as it is variable dimension, there is no default value, so we have to set it explicitly

        const std::string& bitDepthStr = OfxClipInstance::natronsDepthToOfxDepth( metadata.getBitDepth(inputNb) );
        // The plug-in may only set the clip depths if both the host and the plug-in support multiple clip
        // depths (ofxClipPreferences.rst: "If both the plugin and host set this to 1, then the plugin can [...]
        // specify how the host is to map each clip, including the output clip. Note that this is the only
        // case where a plugin may set the output depth."), as in HostSupport, but not on the output and the
        // mandated inputs in the Paint, Retimer and Transition contexts ("a plugin cannot change any of the pixel
        // preferences of any of the clips", ofxImageEffectContexts.rst). Otherwise it is read-only: with the
        // ePluginReadOnlyWarn policy (OfxHost.cpp), a write is still accepted, with a warning.
        const bool pluginMaySetDepth = pluginMaySetDepths && !pluginMayNotSetPixelPreferences(*clip);
        OFX::Host::Property::PropSpec specDep = {depthParamName.c_str(),       OFX::Host::Property::eString, 1, !pluginMaySetDepth, bitDepthStr.c_str()};
        outArgs.createProperty(specDep);

        OFX::Host::Property::PropSpec specPAR = {parParamName.c_str(),         OFX::Host::Property::eDouble, 1, false,          "1"};
        outArgs.createProperty(specPAR);
        outArgs.setDoubleProperty( parParamName, metadata.getPixelAspectRatio(inputNb) );
    }
} // OfxImageEffectInstance::setupClipPreferencesArgsFromMetadata

StatusEnum
OfxImageEffectInstance::getClipPreferences_safe(NodeMetadata& defaultPrefs,
                                                bool* outputFormatSet)
{
    /// create the out args with the stuff that does not depend on individual clips
    OFX::Host::Property::Set outArgs;
    OfxEffectInstancePtr effect = _ofxEffectInstance.lock();
    std::map<OfxClipInstance*, int> clipInputs;

    if (outputFormatSet) {
        *outputFormatSet = false;
    }
    setupClipPreferencesArgsFromMetadata(defaultPrefs, outArgs, clipInputs);

    // For Readers, find out whether the plug-in sets the output format (i.e. it could decode the file):
    // pass an empty format, and use the default one if the plug-in left it empty.
    // A Reader without a decodable file must not auto-set the project format (#1294).
    const bool detectOutputFormat = effect && effect->isReader();
    if (detectOutputFormat) {
        const int emptyFormat[4] = {0, 0, 0, 0};
        outArgs.setIntPropertyN(kOfxImageClipPropFormat, emptyFormat, 4);
    }


#       ifdef OFX_DEBUG_ACTIONS
    std::cout << "OFX: " << (void*)this << "->" << kOfxImageEffectActionGetClipPreferences << "()" << std::endl;
#       endif
    OfxStatus st = mainEntry(kOfxImageEffectActionGetClipPreferences,
                             this->getHandle(),
                             0,
                             &outArgs);
#       ifdef OFX_DEBUG_ACTIONS
    std::cout << "OFX: " << (void*)this << "->" << kOfxImageEffectActionGetClipPreferences << "()->" << OFX::StatStr(st);
#       endif

#       ifdef OFX_DEBUG_ACTIONS
    std::cout << ": ";
#       endif

    if (st == kOfxStatReplyDefault) {
#       ifdef OFX_DEBUG_ACTIONS
        std::cout << "default" << std::endl;
#       endif

        return eStatusReplyDefault;
    }

    /// Only copy the meta-data if they actually changed
    if (st != kOfxStatOK) {
#       ifdef OFX_DEBUG_ACTIONS
        std::cout << "error" << std::endl;
#       endif

        /// ouch
        return eStatusFailed;
    } else {
        // The plug-in may have set invalid values (e.g. NaN), in which case reading the out-args
        // throws OFX::Host::Property::Exception, which is not a std::exception: treat it as a failure.
        try {
            // the requests ignored in the Paint, Retimer and Transition contexts, as HostSupport's getClipPreferences()
            // names them: " <property> <value>;"
            std::string ignored; // the pixel preferences of the Paint, Retimer and Transition contexts
            std::string ignoredComponents; // the components of the Filter and Generator contexts
            std::string invalidPARs; // the PARs that are not positive and finite, on any clip
            /// OK, go pump the components/depths back into the clips themselves
            for (std::map<std::string, OFX::Host::ImageEffect::ClipInstance*>::iterator it = _clips.begin();
                 it != _clips.end();
                 ++it) {
                OfxClipInstance *clip = dynamic_cast<OfxClipInstance*>(it->second);
                assert(clip);
                if (!clip) {
                    continue;
                }

                std::string componentParamName = "OfxImageClipPropComponents_" + it->first;
                std::string depthParamName = "OfxImageClipPropDepth_" + it->first;
                std::string parParamName = "OfxImageClipPropPAR_" + it->first;
                std::map<OfxClipInstance*, int>::iterator foundClip = clipInputs.find(clip);
                assert( foundClip != clipInputs.end() );
                if ( foundClip == clipInputs.end() ) {
                    continue;
                }
                int inputNb = foundClip->second;

#       ifdef OFX_DEBUG_ACTIONS
                std::cout << it->first << "->" << outArgs.getStringProperty(depthParamName) << "," << outArgs.getStringProperty(componentParamName) << "," << outArgDouble(outArgs, parParamName) << " ";
#       endif

                // A depth that the plug-in may not set (the property is read-only, see
                // setupClipPreferencesArgsFromMetadata()) keeps the host's value even if the plug-in wrote it (the
                // ePluginReadOnlyWarn policy accepts the write): "the host will transparently map all of an effect's
                // input and output clips to a single depth" (ofxClipPreferences.rst), the deepest of the inputs.
                // In the Paint, Retimer and Transition contexts, "a plugin cannot change any of the pixel preferences of
                // any of the clips" (ofxImageEffectContexts.rst), which are "the depth of a clip's pixels", "the
                // components of a clip's pixels" and "the pixel aspect ratio of a clip" (ofxClipPreferences.rst): the
                // output and the mandated inputs keep their defaults, with a warning. "Optional input clips do not have
                // any context specific restrictions on plugin set preferences" (ofxClipPreferences.rst).
                const bool fixedPixelPreferences = pluginMayNotSetPixelPreferences(*clip);
                const OFX::Host::Property::String* depthProp = outArgs.fetchStringProperty(depthParamName);
                if ( depthProp && !depthProp->getPluginReadOnly() ) {
                    defaultPrefs.setBitDepth( inputNb, OfxClipInstance::ofxDepthToNatronDepth( depthProp->getValue() ) );
                } else if ( depthProp && fixedPixelPreferences &&
                            ( depthProp->getValue() != OfxClipInstance::natronsDepthToOfxDepth( defaultPrefs.getBitDepth(inputNb) ) ) ) {
                    // written despite the read-only flag (the ePluginReadOnlyWarn policy)
                    ignored += " " + depthParamName + " " + depthProp->getValue() + ";";
                }
                std::string ofxComponentsType = outArgs.getStringProperty(componentParamName);
                // kOfxImageComponentNone is "implying a clip is unconnected, not valid for an image"
                // (ofxImageEffect.h): the output, or a connected input, keeps its default components if the
                // plug-in gives it None, e.g. the components it read on an unconnected input (#2302)
                bool keepDefaultComponents = (ofxComponentsType == kOfxImageComponentNone) &&
                                             ( clip->isOutput() || clip->getConnected() );
                if (!keepDefaultComponents) {
                    // HostSupport's rule: the clips of pluginMayNotSetPixelPreferences(), and the output and the
                    // mandated inputs in the Filter and Generator contexts ("In all contexts, except for the general
                    // context, mandated input clips cannot have their component types remapped, nor can the output",
                    // ofxClipPreferences.rst). The Reader, Writer and Tracker contexts are not OFX contexts: Natron
                    // treats them as General.
                    if ( pluginMayNotSetComponents(*clip) ) {
                        keepDefaultComponents = true;
                        if ( ofxComponentsType != ofxComponentsOfMetadata(defaultPrefs, inputNb) ) {
                            std::string& list = fixedPixelPreferences ? ignored : ignoredComponents;
                            list += " " + componentParamName + " " + ofxComponentsType + ";";
                        }
                    }
                }
                if (!keepDefaultComponents) {
                    ImagePlaneDesc plane, pairedPlane;
                    ImagePlaneDesc::mapOFXComponentsTypeStringToPlanes(ofxComponentsType, &plane, &pairedPlane);
                    defaultPrefs.setNComps( inputNb, plane.getNumComponents() );

                    if (plane.isColorPlane()) {
                        defaultPrefs.setComponentsType( inputNb, kNatronColorPlaneID);
                    } else if (plane.getChannelsLabel() == kNatronMotionComponentsLabel) {
                        defaultPrefs.setComponentsType( inputNb, kNatronMotionComponentsLabel);
                    } else if (plane.getChannelsLabel() == kNatronDisparityComponentsLabel) {
                        defaultPrefs.setComponentsType( inputNb, kNatronDisparityComponentsLabel);
                    } else {
                        defaultPrefs.setComponentsType( inputNb, ofxComponentsType);
                    }
                }

                // (Natron applies input PARs too, so its warning may name one; HostSupport never reads them)
                // The PAR "must be set to a positive non zero double value" (ofxImageEffect.h): otherwise the host's
                // value stays, on any clip, as HostSupport does for the output. (NodeMetadata::setPixelAspectRatio()
                // would replace it with 1, the PAR of an anamorphic input would be lost.)
                const double par = outArgDouble(outArgs, parParamName);
                if ( !(par > 0.) || OFX::IsInfinite(par) ) { // !(par > 0.) is also true for a NaN
                    std::ostringstream value;
                    value << par;
                    invalidPARs += " " + parParamName + " " + value.str() + ";";
                } else if (!fixedPixelPreferences) {
                    defaultPrefs.setPixelAspectRatio(inputNb, par);
                } else if ( par != defaultPrefs.getPixelAspectRatio(inputNb) ) {
                    std::ostringstream value;
                    value << par;
                    ignored += " " + parParamName + " " + value.str() + ";";
                }
            }
            // kOfxImageClipPropFieldOrder "must be one of" kOfxImageFieldNone, kOfxImageFieldLower or
            // kOfxImageFieldUpper (ofxImageEffect.h): another value (kOfxImageFieldBoth) keeps the default fielding
            const std::string fieldOrder = outArgs.getStringProperty(kOfxImageClipPropFieldOrder);
            const bool validFieldOrder = (fieldOrder == kOfxImageFieldNone) || (fieldOrder == kOfxImageFieldLower) ||
                                         (fieldOrder == kOfxImageFieldUpper);
            // the output frame rate "must be set to a positive non zero double value" (ofxImageEffect.h): otherwise the
            // default stays (a frame rate of 0, negative, infinite or NaN would reach the viewer and the writers)
            const double frameRate = outArgDouble(outArgs, kOfxImageEffectPropFrameRate);
            const bool validFrameRate = (frameRate > 0.) && !OFX::IsInfinite(frameRate); // false for a NaN too
            if ( !ignored.empty() || !ignoredComponents.empty() || !invalidPARs.empty() || !validFieldOrder || !validFrameRate ) {
                // once per action call, naming each clip and property (HostSupport's getClipPreferences(), which
                // Natron doesn't call, warns once per plug-in, context and set of ignored requests)
                std::string message = "OFX: warning: " + getDescriptor().getPlugin()->getIdentifier() + ": " kOfxImageEffectActionGetClipPreferences " in " +
                                      getContext() + ":";
                if ( !ignored.empty() ) {
                    message += " \"a plugin cannot change any of the pixel preferences of any of the clips\" (ofxImageEffectContexts.rst), ignored:" + ignored;
                }
                if ( !ignoredComponents.empty() ) {
                    message += " \"mandated input clips cannot have their component types remapped, nor can the output\" (ofxClipPreferences.rst), ignored:" + ignoredComponents;
                }
                if ( !invalidPARs.empty() ) {
                    message += " the pixel aspect ratio \"must be set to a positive non zero double value\" (ofxImageEffect.h), ignored:" + invalidPARs;
                }
                if (!validFieldOrder) {
                    message += " the field order \"must be one of\" " kOfxImageFieldNone ", " kOfxImageFieldLower " or " kOfxImageFieldUpper " (ofxImageEffect.h), ignored: " kOfxImageClipPropFieldOrder " " + fieldOrder + ";";
                }
                if (!validFrameRate) {
                    std::ostringstream value;
                    value << frameRate;
                    message += " the frame rate \"must be set to a positive non zero double value\" (ofxImageEffect.h), ignored: " kOfxImageEffectPropFrameRate " " + value.str() + ";";
                }
                LogEntry::LogEntryColor c;
                if ( effect && effect->getNode()->getColor(&c.r, &c.g, &c.b) ) {
                    c.colorSet = true;
                }
                appPTR->writeToErrorLog_mt_safe(QString::fromUtf8( effect ? effect->getNode()->getLabel().c_str() : "" ), QDateTime::currentDateTime(),
                                                QString::fromUtf8( message.c_str() ), false, c);
            }


            if (validFrameRate) {
                defaultPrefs.setOutputFrameRate(frameRate);
            }
            if (validFieldOrder) {
                defaultPrefs.setOutputFielding( OfxClipInstance::ofxFieldingToNatronFielding(fieldOrder) );
            }
            defaultPrefs.setOutputPremult( OfxClipInstance::ofxPremultToNatronPremult( outArgs.getStringProperty(kOfxImageEffectPropPreMultiplication) ) );
            defaultPrefs.setIsContinuous(outArgs.getIntProperty(kOfxImageClipPropContinuousSamples) != 0);
            defaultPrefs.setIsFrameVarying(outArgs.getIntProperty(kOfxImageEffectFrameVarying) != 0);
            int formatV[4];
            outArgs.getIntPropertyN(kOfxImageClipPropFormat, formatV, 4);
            RectI format;
            format.x1 = formatV[0];
            format.y1 = formatV[1];
            format.x2 = formatV[2];
            format.y2 = formatV[3];
            if (detectOutputFormat) {
                if ( format.isNull() ) {
                    // the plug-in did not set the output format: keep the default one
                    format = defaultPrefs.getOutputFormat();
                } else if (outputFormatSet) {
                    *outputFormatSet = true;
                }
            }
            defaultPrefs.setOutputFormat(format);
        } catch (const OFX::Host::Property::Exception &e) {
            qDebug() << "getClipPreferences: invalid property value returned by the plug-in, status" << e.getStatus();

            return eStatusFailed;
        }

#       ifdef OFX_DEBUG_ACTIONS
        std::cout << outArgDouble(outArgs, kOfxImageEffectPropFrameRate) << ","
                  << outArgs.getStringProperty(kOfxImageClipPropFieldOrder) << ","
                  << outArgs.getStringProperty(kOfxImageEffectPropPreMultiplication) << ","
                  << outArgs.getIntProperty(kOfxImageClipPropContinuousSamples) << ","
                  << outArgs.getIntProperty(kOfxImageEffectFrameVarying) << std::endl;
#       endif

        return eStatusOK;
    } //if (st == kOfxStatOK)
} // OfxImageEffectInstance::getClipPreferences_safe

bool
OfxImageEffectInstance::updatePreferences_safe(double frameRate,
                                               const std::string& fielding,
                                               const std::string& premult,
                                               bool continuous,
                                               bool frameVarying)
{
    bool changed = false;

    if (_outputFrameRate != frameRate) {
        _outputFrameRate = frameRate;
        changed = true;
    }
    if (_outputFielding != fielding) {
        _outputFielding = fielding;
        changed = true;
    }
    if (_outputPreMultiplication != premult) {
        _outputPreMultiplication = premult;
        changed = true;
    }
    if (_continuousSamples != continuous) {
        _continuousSamples = continuous;
        changed = true;
    }
    if (_frameVarying != frameVarying) {
        _frameVarying = frameVarying;
        changed = true;
    }

    return changed;
}

const
std::map<std::string, OFX::Host::ImageEffect::ClipInstance*>&
OfxImageEffectInstance::getClips() const
{
    return _clips;
}

bool
OfxImageEffectInstance::getInputsHoldingTransform(std::list<int>* inputs) const
{
    if (!inputs) {
        return false;
    }
    for (std::map<std::string, OFX::Host::ImageEffect::ClipInstance*>::const_iterator it = _clips.begin(); it != _clips.end(); ++it) {
        if ( it->second && it->second->canTransform() ) {
            ///Output clip should not have the property set.
            assert( !it->second->isOutput() );
            if ( it->second->isOutput() ) {
                return false;
            }


            OfxClipInstance* clip = dynamic_cast<OfxClipInstance*>(it->second);
            assert(clip);
            if (clip) {
                inputs->push_back( clip->getInputNb() );
            }
        }
    }

    return !inputs->empty();
}

#ifdef kOfxImageEffectPropInAnalysis // removed in OFX 1.4
bool
OfxImageEffectInstance::isInAnalysis() const
{
    return _properties.getIntProperty(kOfxImageEffectPropInAnalysis) == 1;
}

#endif

OfxImageEffectDescriptor::OfxImageEffectDescriptor(OFX::Host::Plugin *plug)
    : OFX::Host::ImageEffect::Descriptor(plug)
{
}

OfxImageEffectDescriptor::OfxImageEffectDescriptor(const std::string &bundlePath,
                                                   OFX::Host::Plugin *plug)
    : OFX::Host::ImageEffect::Descriptor(bundlePath, plug)
{
}

OfxImageEffectDescriptor::OfxImageEffectDescriptor(const OFX::Host::ImageEffect::Descriptor &rootContext,
                                                   OFX::Host::Plugin *plugin)
    : OFX::Host::ImageEffect::Descriptor(rootContext, plugin)
{
}

namespace {
// OFX 1.5.1 (ofxParam.h): kOfxParamPropHasHostOverlayHandle, on parameter descriptors, read only for the
// plug-in, "If set to 1, then the host is flagging that there is some sort of native user overlay interface
// handle available for the given parameter". Natron's native handle is a point, which it draws on its own
// only for the Double2D parameters of type kOfxParamDoubleTypeXYAbsolute or
// kOfxParamDoubleTypeNormalisedXYAbsolute (OfxDouble2DInstance's constructor). The plug-in sets the type
// after paramDefine(), so the value is updated whenever it sets kOfxParamPropDoubleType (#1932).
void
updateHasHostOverlayHandle(OFX::Host::Param::Descriptor& param)
{
    const std::string& type = param.getDoubleType();
    const bool hasHandle = (type == kOfxParamDoubleTypeXYAbsolute) || (type == kOfxParamDoubleTypeNormalisedXYAbsolute);

    param.getProperties().setIntProperty(kOfxParamPropHasHostOverlayHandle, hasHandle ? 1 : 0);
}

class HostOverlayHandleHook
    : public OFX::Host::Property::NotifyHook
{
public:
    explicit HostOverlayHandleHook(OFX::Host::Param::Descriptor& param)
        : _param(param)
    {
    }

    virtual void notify(const std::string& /*name*/,
                        bool /*singleValue*/,
                        int /*indexOrN*/) OFX_EXCEPTION_SPEC OVERRIDE FINAL
    {
        updateHasHostOverlayHandle(_param);
    }

private:
    OFX::Host::Param::Descriptor& _param;
};
} // anonymous namespace

OFX::Host::Param::Descriptor *
OfxImageEffectDescriptor::paramDefine(const char *paramType,
                                      const char *name)
{
    // HostSupport declares kOfxParamPropHasHostOverlayHandle (default 0) and
    // kOfxParamPropUseHostOverlayHandle on every parameter except groups and pages.
    OFX::Host::Param::Descriptor *ret = OFX::Host::Param::SetDescriptor::paramDefine(paramType, name);

    if (std::strcmp(paramType, kOfxParamTypeDouble2D) == 0) {
        // the type is still HostSupport's default here (kOfxParamDoubleTypePlain)
        updateHasHostOverlayHandle(*ret);
        _hostOverlayHandleHooks.push_back( std::make_unique<HostOverlayHandleHook>(*ret) );
        ret->getProperties().addNotifyHook( kOfxParamPropDoubleType, _hostOverlayHandleHooks.back().get() );
    }

    return ret;
}

void
OfxImageEffectInstance::paramChangedByPlugin(OFX::Host::Param::Instance */*param*/)
{
    /*
       Do nothing: this is handled by Natron internally already in OfxEffectInstance::knobChanged.
       The reason for that is that the plug-in instanceChanged action may be called from a render thread if
       e.g a plug-in decides to violate the spec and set a parameter value in the render action.
       To prevent that, Natron already checks the current thread and calls the instanceChanged action in the appropriate thread.
     */
}

namespace {
struct OfxCursorMapping
{
    const char* ofxCursor;
    CursorEnum cursor;
};

// OFX interact cursors (CSS names, NatronGitHub/openfx#4) that Natron can display
const OfxCursorMapping ofxCursors[] = {
    { kOfxInteractCursorDefault, eCursorDefault },
    { kOfxInteractCursorNone, eCursorBlank },
    { kOfxInteractCursorPointer, eCursorPointingHand },
    { kOfxInteractCursorCrosshair, eCursorCross },
    { kOfxInteractCursorText, eCursorIBeam },
    { kOfxInteractCursorWait, eCursorWait },
    { kOfxInteractCursorProgress, eCursorBusy },
    { kOfxInteractCursorNotAllowed, eCursorForbidden },
    { kOfxInteractCursorHelp, eCursorWhatsThis },
    { kOfxInteractCursorMove, eCursorSizeAll },
    { kOfxInteractCursorAllScroll, eCursorSizeAll },
    { kOfxInteractCursorGrab, eCursorOpenHand },
    { kOfxInteractCursorGrabbing, eCursorClosedHand },
    { kOfxInteractCursorColResize, eCursorSplitH },
    { kOfxInteractCursorRowResize, eCursorSplitV },
    { kOfxInteractCursorEWResize, eCursorSizeHor },
    { kOfxInteractCursorNSResize, eCursorSizeVer },
    { kOfxInteractCursorNESWResize, eCursorBDiag },
    { kOfxInteractCursorNWSEResize, eCursorFDiag },
    { NULL, eCursorDefault }
};
} // anonymous namespace

bool
OfxImageEffectInstance::ofxCursorToNatronCursor(const std::string &ofxCursor,
                                                CursorEnum* cursor)
{
    for (const OfxCursorMapping* m = ofxCursors; m->ofxCursor; ++m) {
        if (ofxCursor == m->ofxCursor) {
            *cursor = m->cursor;

            return true;
        }
    }

    return false;
}

void
OfxImageEffectInstance::getSupportedOfxCursors(std::vector<std::string>* cursors)
{
    for (const OfxCursorMapping* m = ofxCursors; m->ofxCursor; ++m) {
        cursors->push_back(m->ofxCursor);
    }
}

NATRON_NAMESPACE_EXIT
