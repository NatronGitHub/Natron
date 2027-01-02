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

#include "NodePrivate.h"

#include <limits>
#include <locale>
#include <algorithm> // min, max
#include <atomic>
#include <bitset>
#include <cassert>
#include <stdexcept>
#include <sstream> // stringstream
#include <unordered_set>
#include <iostream>
#include <set>
#include <utility> // move
#include <vector>

#include "Global/Macros.h"

#include <QDateTime>
#include <QDebug>
#include <QReadWriteLock>
#include <QCoreApplication>
#include <QWaitCondition>
#include <QTextStream>
#include <QFile>
#include <QRandomGenerator>

#include <ofxNatron.h>

#include "Global/FStreamsSupport.h"
#include "Global/PythonUtils.h"
#ifdef DEBUG
#include "Global/FloatingPointExceptions.h"
#endif
#include "Global/StrUtils.h"

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/GPURender.h"
#include "Engine/GPUContextPool.h"
#include "Engine/Backdrop.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/DiskCacheNode.h"
#include "Engine/Dot.h"
#include "Engine/EffectInstance.h"
#include "Engine/Format.h"
#include "Engine/FileSystemModel.h"
#include "Engine/GroupInput.h"
#include "Engine/GroupOutput.h"
#include "Engine/GenericSchedulerThreadWatcher.h"
#include "Engine/Hash64.h"
#include "Engine/Image.h"
#include "Engine/ImageParams.h"
#include "Engine/Knob.h"
#include "Engine/KnobTypes.h"
#include "Engine/KnobFile.h"
#include "Engine/LibraryBinary.h"
#include "Engine/Log.h"
#include "Engine/Lut.h"
#include "Engine/MemoryInfo.h" // printAsRAM
#include "Engine/Natron25OcioRoles.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeGuiI.h"
#include "Engine/NodeGuiSerialization.h"
#include "Engine/NodeSerialization.h"
#include "Engine/OfxClipInstance.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/ProjectSerialization.h"
#include "Engine/OfxHost.h"
#include "Engine/OneViewNode.h"
#include "Engine/OpenGLViewerI.h"
#include "Engine/PlaceholderNode.h"
#include "Engine/Plugin.h"
#include "Engine/PrecompNode.h"
#include "Engine/Project.h"
#include "Engine/ProjectLoadReport.h" // kOcioParamConfigFile, isOcioKnobName()
#include "Engine/PythonObjectRef.h"
#include "Engine/ReadNode.h"
#include "Engine/RotoLayer.h"
#include "Engine/RotoPaint.h"
#include "Engine/RotoStrokeItem.h"
#include "Engine/Settings.h"
#include "Engine/TimeLine.h"
#include "Engine/Timer.h"
#include "Engine/TrackMarker.h"
#include "Engine/TrackerContext.h"
#include "Engine/TLSHolder.h"
#include "Engine/UndoCommand.h"
#include "Engine/Utils.h" // convertFromPlainText
#include "Engine/ViewIdx.h"
#include "Engine/ViewerInstance.h"
#include "Engine/WriteNode.h"

#ifndef M_LN2
#define M_LN2       0.693147180559945309417232121458176568  /* loge(2)        */
#endif

///The flickering of edges/nodes in the nodegraph will be refreshed
///at most every...
#define NATRON_RENDER_GRAPHS_HINTS_REFRESH_RATE_SECONDS 1

NATRON_NAMESPACE_ENTER

// The default entry of a Mask Channel menu, None, Color.R, Color.G, Color.B, Color.A for an RGBA input: Color.A. Entry 0
// is None.
static const int kMaskChannelDefaultEntry = 4;
static const int kMaskChannelNoneEntry = 0;

using std::make_pair;
using std::cout; using std::endl;
using std::shared_ptr;


// protect local classes in anonymous namespace
NATRON_NAMESPACE_ANONYMOUS_ENTER

// Advance the knobs age after a change of the node's parameters. knobsAgeMutex must be locked for writing.
//
// The age is mixed into the node hash, which keys the RAM, disk and viewer caches. The disk and viewer caches
// persist across sessions, and the age is saved in the project. Simply incrementing the loaded age would reproduce,
// in a new session, ages (and hashes) that were already reached in an earlier session (for example one that was
// closed without saving), but with different parameter values: the persistent caches would then return images
// computed with those other values (#1124). The first change after a load thus jumps to a random 64-bit age, and the
// following changes increment it, so that hashes stay reproducible for the saved state of a project (its cached
// images remain usable after reopening it) but are unique to the session as soon as a parameter changes.
void
advanceKnobsAge(U64* age,
                bool* isUniqueToSession)
{
    if (*isUniqueToSession) {
        ++*age;
    } else {
        *age = QRandomGenerator::global()->generate64();
        *isUniqueToSession = true;
    }

    ///if the age of an effect somehow reaches the maximum age (will never happen)
    ///handle it by clearing the cache and resetting the age to 0.
    if ( *age == std::numeric_limits<U64>::max() ) {
        appPTR->clearAllCaches();
        *age = 0;
    }
}

NATRON_NAMESPACE_ANONYMOUS_EXIT



class RefreshingInputData_RAII
{
    Node::Implementation *_imp;

public:

    RefreshingInputData_RAII(Node::Implementation* imp)
        : _imp(imp)
    {
        ++_imp->isRefreshingInputRelatedData;
    }

    ~RefreshingInputData_RAII()
    {
        --_imp->isRefreshingInputRelatedData;
    }
};


/**
 *@brief Actually converting to ARGB... but it is called BGRA by
   the texture format GL_UNSIGNED_INT_8_8_8_8_REV
 **/
static unsigned int toBGRA(unsigned char r, unsigned char g, unsigned char b, unsigned char a) WARN_UNUSED_RETURN;
unsigned int
toBGRA(unsigned char r,
       unsigned char g,
       unsigned char b,
       unsigned char a)
{
    return (a << 24) | (r << 16) | (g << 8) | b;
}

Node::Node(const AppInstancePtr& app,
           const NodeCollectionPtr& group,
           Plugin* plugin)
    : QObject()
    , _imp( new Implementation(this, app, group, plugin) )
{
    QObject::connect( this, SIGNAL(pluginMemoryUsageChanged(qint64)), appPTR, SLOT(onNodeMemoryRegistered(qint64)) );
    QObject::connect( this, SIGNAL(mustDequeueActions()), this, SLOT(dequeueActions()) );
    QObject::connect( this, SIGNAL(mustComputeHashOnMainThread()), this, SLOT(doComputeHashOnMainThread()) );
    QObject::connect(this, SIGNAL(refreshIdentityStateRequested()), this, SLOT(onRefreshIdentityStateRequestReceived()), Qt::QueuedConnection);

    if (plugin && plugin->getPluginID().startsWith(QLatin1String("com.FXHOME.HitFilm"))) {
        _imp->requiresGLFinishBeforeRender = true;
    }
}

bool
Node::isGLFinishRequiredBeforeRender() const
{
    return _imp->requiresGLFinishBeforeRender;
}

bool
Node::isPartOfProject() const
{
    return _imp->isPartOfProject;
}

void
Node::createRotoContextConditionnally()
{
    assert(!_imp->rotoContext);
    assert(_imp->effect);
    ///Initialize the roto context if any
    if ( isRotoNode() || isRotoPaintingNode() ) {
        {
            const KnobChanges_RAII changes(_imp->effect.get(), true);
            _imp->rotoContext = RotoContext::create( shared_from_this() );
        }
        _imp->rotoContext->createBaseLayer();
    }
    if ( isRotoPaintingNode() ) {
        // The shapes of the Roto and RotoPaint nodes are rendered by internal nodes of openfx-misc (see
        // RotoDrawableItem::createNodes()): without them, no shape can be created. Fail here, as the Tracker
        // node does without its internal nodes, so that createNode() returns null (#1828). After the context
        // is created: the destruction of a Roto or RotoPaint node needs it.
        const char* const requiredIDs[] = { PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE, PLUGINID_OFX_CONSTANT };
        for (const char * id : requiredIDs) {
            try {
                Plugin* plugin = appPTR->getPluginBinary(QString::fromUtf8(id), -1, -1, false);
                Q_UNUSED(plugin);
            } catch (const std::invalid_argument&) { // not found
                throw std::runtime_error( tr("The %1 node requires the %2 plug-in of openfx-misc (Misc.ofx.bundle) to be installed")
                                          .arg( _imp->plugin->getPluginLabel() )
                                          .arg( QString::fromUtf8(id) ).toStdString() );
            }
        }
    }
}

void
Node::createTrackerContextConditionnally()
{
    assert(!_imp->trackContext);
    assert(_imp->effect);
    ///Initialize the tracker context if any
    if ( _imp->effect->isBuiltinTrackerNode() ) {
        _imp->trackContext = TrackerContext::create( shared_from_this() );
    }
}

const Plugin*
Node::getPlugin() const
{
    return _imp->plugin;
}

void
Node::switchInternalPlugin(Plugin* plugin)
{
    _imp->plugin = plugin;
}

void
Node::setPrecompNode(const PrecompNodePtr& precomp)
{
    //QMutexLocker k(&_imp->pluginsPropMutex);
    _imp->precomp = precomp;
}

PrecompNodePtr
Node::isPartOfPrecomp() const
{
    //QMutexLocker k(&_imp->pluginsPropMutex);
    return _imp->precomp.lock();
}



bool
Node::usesAlpha0ToConvertFromRGBToRGBA() const
{
    return _imp->useAlpha0ToConvertFromRGBToRGBA;
}

void
Node::setWhileCreatingPaintStroke(bool creating)
{
    QMutexLocker k(&_imp->lastStrokeMovementMutex);

    _imp->duringPaintStrokeCreation = creating;
}

bool
Node::isDuringPaintStrokeCreation() const
{
    QMutexLocker k(&_imp->lastStrokeMovementMutex);

    return _imp->duringPaintStrokeCreation;
}

void
Node::setRenderThreadSafety(RenderSafetyEnum safety)
{
    QMutexLocker k(&_imp->pluginsPropMutex);

    _imp->currentThreadSafety = safety;
}

RenderSafetyEnum
Node::applyMultiThreadingPreference(RenderSafetyEnum pluginSafety,
                                    bool multiThreadingEnabled)
{
    if ( !multiThreadingEnabled && (pluginSafety > eRenderSafetyInstanceSafe) ) {
        return eRenderSafetyInstanceSafe;
    }

    return pluginSafety;
}

RenderSafetyEnum
Node::getCurrentRenderThreadSafety() const
{
    RenderSafetyEnum safety;
    {
        QMutexLocker k(&_imp->pluginsPropMutex);
        safety = _imp->currentThreadSafety;
    }

    return applyMultiThreadingPreference( safety, isMultiThreadingSupportEnabledForPlugin() );
}

void
Node::revertToPluginThreadSafety()
{
    QMutexLocker k(&_imp->pluginsPropMutex);

    _imp->currentThreadSafety = _imp->pluginSafety;
}

void
Node::setCurrentOpenGLRenderSupport(PluginOpenGLRenderSupport support)
{
    QMutexLocker k(&_imp->pluginsPropMutex);

    _imp->currentSupportOpenGLRender = support;
}

PluginOpenGLRenderSupport
Node::getCurrentOpenGLRenderSupport() const
{
    // An OpenGL "needed" plug-in that may render on the CPU (it set kOfxImageEffectPropCPURenderSupported to "true"
    // itself: openfx HostSupport's ImageEffect::canRenderOnCPU(), OfxEffectInstance::canRenderOnCPU()) renders as an
    // OpenGL "true" one: with OpenGL when the checks below allow it, else on the CPU.
    bool neededWithCPU = false;
    if (_imp->plugin) {
        const PluginOpenGLRenderSupport pluginProp = _imp->plugin->getPluginOpenGLRenderSupport();
        if (pluginProp == ePluginOpenGLRenderSupportNeeded) {
            const EffectInstancePtr effect = getEffectInstance(); // (a render thread: see getEffectInstance())
            neededWithCPU = effect && effect->canRenderOnCPU();
        }
        if ( (pluginProp != ePluginOpenGLRenderSupportYes) && !neededWithCPU ) {
            // (a plug-in that needs OpenGL fails in renderRoI when the checks below don't allow it, with the reason)
            return pluginProp;
        }
        // not used in the GPU API order of the node
        if ( !getGPUApiOrder().allows(GPUApi::OpenGL) ) {
            return ePluginOpenGLRenderSupportNone;
        }
    }

    if ( hasOpenGLContextAttachFailed() ) {
        return ePluginOpenGLRenderSupportNone;
    }

    if (!getApp()->getProject()->isGPURenderingEnabledInProject()) {
        return ePluginOpenGLRenderSupportNone;
    }

    // Ok still turned on, check the value of the GPU support knob in the Node page
    if ( !isGPURenderingAllowedByNode() ) {
        return ePluginOpenGLRenderSupportNone;
    }

    // Descriptor returned that it supported OpenGL, let's see if it turned off/on in the instance the OpenGL rendering
    QMutexLocker k(&_imp->pluginsPropMutex);

    return ( neededWithCPU && (_imp->currentSupportOpenGLRender == ePluginOpenGLRenderSupportNeeded) ) ?
           ePluginOpenGLRenderSupportYes : _imp->currentSupportOpenGLRender;
}

bool
Node::isGPURenderingAllowedByNode() const
{
    // enableGPURendering: Enabled / Disabled / Disabled if background
    KnobChoicePtr gpuKnob = _imp->openglRenderingEnabledKnob.lock();
    if (gpuKnob) {
        const int index = gpuKnob->getValue();
        if ( (index == 1) || ( (index == 2) && getApp()->isBackground() ) ) {
            return false;
        }
    }

    return true;
}

std::string
Node::getGPUApiOrderList(GPUApiOrderLevel* level,
                         bool inherited) const
{
    GPUApiOrderLevel l = GPUApiOrderLevel::Node;
    std::string list;
    KnobStringPtr knob = inherited ? KnobStringPtr() : _imp->gpuApiOrderKnob.lock();
    if (knob) {
        list = knob->getValue();
    }
    const SettingsPtr settings = appPTR->getCurrentSettings();
    if (list.empty() && _imp->plugin) {
        l = GPUApiOrderLevel::Plugin;
        list = settings->getPluginGPUApiOrder( _imp->plugin->getPluginID().toStdString() );
    }
    if ( list.empty() ) {
        l = GPUApiOrderLevel::Preferences;
        list = settings->getGPUApiOrder();
    }
    if (level) {
        *level = l;
    }

    return list;
}

GPUApiOrder
Node::getGPUApiOrder() const
{
    const EffectInstancePtr effect = getEffectInstance(); // (a render thread: see getEffectInstance())

    return GPUApiList::order( getGPUApiOrderList(), !effect || effect->canRenderOnCPU() );
}

QString
Node::getGPUApisNotInOrderMessage() const
{
    const EffectInstancePtr effect = getEffectInstance();
    if ( !_imp->plugin || !effect || effect->canRenderOnCPU() ) {
        return QString();
    }
    GPUApiOrderLevel level;
    const GPUApiOrder order = GPUApiList::order(getGPUApiOrderList(&level), false);
    GPUApiSet missing = 0;
    for (GPUApi api : gpuApis()) {
        const bool supports = (api == GPUApi::OpenGL) ? (effect->supportsOpenGLRender() != ePluginOpenGLRenderSupportNone) :
                              ( (_imp->plugin->getGPUSupport(api) != GPUSupport::None) && (effect->supportsGPURender(api) != GPUSupport::None) );
        if ( supports && order.allows(api) ) {
            return QString();
        }
        if ( supports && appPTR->getCurrentSettings()->isGPUApiAvailable(api) ) {
            // (to add an API that this computer doesn't have would not help)
            missing |= gpuApiBit(api);
        }
    }
    if (!missing) {
        return QString();
    }
    const QString where = (level == GPUApiOrderLevel::Node) ? tr("the GPU API Order of the node") :
                          (level == GPUApiOrderLevel::Plugin) ? tr("the GPU API order of the plug-in (Preferences > Plug-ins)") :
                          tr("the GPU API Order of Preferences > GPU Rendering");

    return tr("%1 cannot render on the CPU, and %2 has no GPU API that it supports: add %3.")
           .arg( QString::fromUtf8( getLabel_mt_safe().c_str() ), where, QString::fromUtf8( gpuApiNames(missing).c_str() ) );
}

GPUApiLevels
Node::getGPUApiLevels(GPUApi api) const
{
    GPUApiLevels l;
    if (!_imp->plugin) {
        return l;
    }
    if (api == GPUApi::OpenGL) {
        // (getCurrentOpenGLRenderSupport() checks the project and the node)
        const PluginOpenGLRenderSupport s = getCurrentOpenGLRenderSupport();
        l.plugin = (s == ePluginOpenGLRenderSupportNeeded) ? GPUSupport::Needed : (s == ePluginOpenGLRenderSupportYes) ? GPUSupport::Yes : GPUSupport::None;
    } else if ( _imp->plugin->getGPUSupport(api) != GPUSupport::None ) {
        // the instance's support, which kOfxActionInstanceChanged may change
        const EffectInstancePtr effect = getEffectInstance(); // (a render thread: see getEffectInstance())
        l.plugin = effect ? effect->supportsGPURender(api) : GPUSupport::None;
    }
    l.preferences = appPTR->getCurrentSettings()->isGPURenderingEnabled(api);
    l.project = getApp() && getApp()->getProject()->isGPURenderingEnabledInProject();
    l.node = isGPURenderingAllowedByNode();

    return l;
}

bool
Node::isGPUOnlyInChain() const
{
    const EffectInstancePtr effect = getEffectInstance(); // (a render thread: see getEffectInstance())
    if ( !effect || !effect->isGPUOnlyInChain() || !effect->canRenderOnCPU() ) {
        return false;
    }
    GPUApiOrderLevel level;
    getGPUApiOrderList(&level);

    return level == GPUApiOrderLevel::Preferences;
}

bool
Node::setOpenGLContextAttachFailed()
{
    QMutexLocker k(&_imp->pluginsPropMutex);
    bool wasSet = _imp->openGLContextAttachFailed;

    _imp->openGLContextAttachFailed = true;

    return !wasSet;
}

bool
Node::hasOpenGLContextAttachFailed() const
{
    QMutexLocker k(&_imp->pluginsPropMutex);

    return _imp->openGLContextAttachFailed;
}

void
Node::setRenderedUnlicensed()
{
    _imp->renderedUnlicensed.store(true);
}

void
Node::resetRenderedUnlicensed()
{
    _imp->renderedUnlicensed.store(false);
}

bool
Node::hasRenderedUnlicensed() const
{
    return _imp->renderedUnlicensed.load();
}

QString
Node::getOpenGLRenderUnavailableMessage() const
{
    if (!_imp->plugin) {
        return QString();
    }
    if (_imp->plugin->getPluginOpenGLRenderSupport() != ePluginOpenGLRenderSupportNeeded) {
        // An instance needs OpenGL although its descriptor doesn't when it sets kOfxImageEffectPropCPURenderSupported
        // to "false" with OpenGL "true" (OfxHost::applyCPURenderSupport(), cached by refreshDynamicProperties())
        QMutexLocker k(&_imp->pluginsPropMutex);
        if (_imp->currentSupportOpenGLRender != ePluginOpenGLRenderSupportNeeded) {
            return QString();
        }
    }
    QString missingOpenGLError;
    if ( !appPTR->hasOpenGLForRequirements(eOpenGLRequirementsTypeRendering, &missingOpenGLError) ) {
        return tr("%1 needs OpenGL rendering, which is not available: %2")
               .arg( QString::fromUtf8( getLabel_mt_safe().c_str() ) ).arg(missingOpenGLError);
    }
    if ( !appPTR->getCurrentSettings()->isOpenGLRenderingEnabled() ) {
        return tr("%1 needs OpenGL rendering, which is disabled: see Preferences > GPU Rendering, or pass "
                  "`--opengl enabled` to %2.")
               .arg( QString::fromUtf8( getLabel_mt_safe().c_str() ) ).arg( QString::fromUtf8(NATRON_APPLICATION_NAME) );
    }
    const QString notInOrder = getGPUApisNotInOrderMessage();
    if ( notInOrder.isEmpty() && !getGPUApiOrder().allows(GPUApi::OpenGL) ) {
        // (the order has another API that the plug-in supports, but it can't render)
        return tr("%1 needs OpenGL rendering, which its GPU API order does not have.")
               .arg( QString::fromUtf8( getLabel_mt_safe().c_str() ) );
    }

    return notInOrder;
}

SequentialPreferenceEnum
Node::getCurrentSequentialRenderSupport() const
{
    EffectInstancePtr effect = getEffectInstance();
    // Not cached in refreshDynamicProperties(): an OFX plug-in may set kOfxImageEffectInstancePropSequentialRender on
    // its instance in any action, and OfxEffectInstance::getSequentialPreference() reads it.
    return effect ? effect->getSequentialPreference() : eSequentialPreferenceNotSequential;
}

void
Node::setCurrentSupportTiles(bool support)
{
    QMutexLocker k(&_imp->pluginsPropMutex);

    _imp->currentSupportTiles = support;
}

bool
Node::getCurrentSupportTiles() const
{
    QMutexLocker k(&_imp->pluginsPropMutex);

    return _imp->currentSupportTiles;
}

void
Node::setCurrentCanTransform(bool support)
{
    QMutexLocker k(&_imp->pluginsPropMutex);

    _imp->currentCanTransform = support;
}

bool
Node::getCurrentCanTransform() const
{
    QMutexLocker k(&_imp->pluginsPropMutex);

    return _imp->currentCanTransform;
}

void
Node::refreshDynamicProperties()
{
    PluginOpenGLRenderSupport pluginGLSupport = ePluginOpenGLRenderSupportNone;
    if (_imp->plugin) {
        pluginGLSupport = _imp->plugin->getPluginOpenGLRenderSupport();
        if (pluginGLSupport == ePluginOpenGLRenderSupportYes) {
            // Ok the plug-in supports OpenGL, figure out now if can be turned on/off by the instance (the GPU API order
            // is checked by getCurrentOpenGLRenderSupport(), as it may change)
            pluginGLSupport = _imp->effect->supportsOpenGLRender();
        }
    }


    {
        QMutexLocker k(&_imp->pluginsPropMutex);
        if (pluginGLSupport != _imp->currentSupportOpenGLRender) {
            // the instance changed its OpenGL render support: OpenGL may be tried again
            _imp->openGLContextAttachFailed = false;
        }
    }
    setCurrentOpenGLRenderSupport(pluginGLSupport);
    bool tilesSupported = _imp->effect->supportsTiles();
    bool multiResSupported = _imp->effect->supportsMultiResolution();
    bool canTransform = _imp->effect->getCanTransform();
    RenderSafetyEnum safety = _imp->effect->renderThreadSafety();
    setRenderThreadSafety(safety);
    setCurrentSupportTiles(multiResSupported && tilesSupported);
    setCurrentCanTransform(canTransform);
}

bool
Node::isRenderScaleSupportEnabledForPlugin() const
{
    return _imp->plugin ? _imp->plugin->isRenderScaleEnabled() : true;
}

bool
Node::isMultiThreadingSupportEnabledForPlugin() const
{
    return _imp->plugin ? _imp->plugin->isMultiThreadingEnabled() : true;
}

void
Node::prepareForNextPaintStrokeRender()
{
    {
        QMutexLocker k(&_imp->lastStrokeMovementMutex);
        _imp->strokeBitmapCleared = false;
    }
    EffectInstancePtr effect = getEffectInstance();
    if (effect) {
        effect->clearActionsCache();
    }
}

void
Node::setLastPaintStrokeDataNoRotopaint()
{
    {
        QMutexLocker k(&_imp->lastStrokeMovementMutex);
        _imp->strokeBitmapCleared = false;
        _imp->duringPaintStrokeCreation = true;
    }
    EffectInstancePtr effect = getEffectInstance();
    if (effect) {
        effect->setDuringPaintStrokeCreationThreadLocal(true);
    }
}

void
Node::invalidateLastPaintStrokeDataNoRotopaint()
{
    {
        QMutexLocker k(&_imp->lastStrokeMovementMutex);
        _imp->duringPaintStrokeCreation = false;
    }
}

RectD
Node::getPaintStrokeRoD_duringPainting() const
{
    return getApp()->getPaintStrokeWholeBbox();
}

void
Node::getPaintStrokeRoD(double time,
                        RectD* bbox) const
{
    EffectInstancePtr effect = getEffectInstance();
    bool duringPaintStroke = effect && effect->isDuringPaintStrokeCreationThreadLocal();
    QMutexLocker k(&_imp->lastStrokeMovementMutex);

    if (duringPaintStroke) {
        *bbox = getPaintStrokeRoD_duringPainting();
    } else {
        RotoDrawableItemPtr stroke = _imp->paintStroke.lock();
        if (!stroke) {
            throw std::logic_error("");
        }
        // an inverted shape covers the format of the node (RotoContext::getInvertedShapesRegion(), #2804)
        *bbox = stroke->getInverted(time) ? stroke->getContext()->getInvertedShapesRegion() : stroke->getBoundingBox(time);
    }
}

bool
Node::isLastPaintStrokeBitmapCleared() const
{
    QMutexLocker k(&_imp->lastStrokeMovementMutex);

    return _imp->strokeBitmapCleared;
}

void
Node::clearLastPaintStrokeRoD()
{
    QMutexLocker k(&_imp->lastStrokeMovementMutex);

    _imp->strokeBitmapCleared = true;
}

void
Node::getLastPaintStrokePoints(double time,
                               unsigned int mipmapLevel,
                               std::list<std::list<std::pair<Point, double> > >* strokes,
                               int* strokeIndex) const
{
    bool duringPaintStroke;
    {
        QMutexLocker k(&_imp->lastStrokeMovementMutex);
        duringPaintStroke = _imp->duringPaintStrokeCreation;
    }

    if (duringPaintStroke) {
        getApp()->getLastPaintStrokePoints(strokes, strokeIndex);
        //adapt to mipmaplevel if needed
        if (mipmapLevel == 0) {
            return;
        }
        int pot = 1 << mipmapLevel;
        for (std::list<std::list<std::pair<Point, double> > >::iterator it = strokes->begin(); it != strokes->end(); ++it) {
            for (std::list<std::pair<Point, double> >::iterator it2 = it->begin(); it2 != it->end(); ++it2) {
                std::pair<Point, double> &p = *it2;
                p.first.x /= pot;
                p.first.y /= pot;
            }
        }
    } else {
        RotoDrawableItemPtr item = _imp->paintStroke.lock();
        RotoStrokeItem* stroke = dynamic_cast<RotoStrokeItem*>( item.get() );
        assert(stroke);
        if (!stroke) {
            throw std::logic_error("");
        }
        stroke->evaluateStroke(mipmapLevel, time, strokes);
        *strokeIndex = 0;
    }
}

ImagePtr
Node::getOrRenderLastStrokeImage(unsigned int mipmapLevel,
                                 double par,
                                 const ImagePlaneDesc& components,
                                 ImageBitDepthEnum depth) const
{
    QMutexLocker k(&_imp->lastStrokeMovementMutex);
    std::list<RectI> restToRender;
    RotoDrawableItemPtr item = _imp->paintStroke.lock();
    RotoStrokeItemPtr stroke = std::dynamic_pointer_cast<RotoStrokeItem>(item);

    assert(stroke);
    if (!stroke) {
        throw std::logic_error("");
    }

    // qDebug() << getScriptName_mt_safe().c_str() << "Rendering stroke: " << _imp->lastStrokeMovementBbox.x1 << _imp->lastStrokeMovementBbox.y1 << _imp->lastStrokeMovementBbox.x2 << _imp->lastStrokeMovementBbox.y2;

    RectD lastStrokeBbox;
    std::list<std::pair<Point, double> > lastStrokePoints;
    double distNextIn = 0.;
    ImagePtr strokeImage;
    getApp()->getRenderStrokeData(&lastStrokeBbox, &lastStrokePoints, &distNextIn, &strokeImage);
    double distToNextOut = stroke->renderSingleStroke(lastStrokeBbox, lastStrokePoints, mipmapLevel, par, components, depth, distNextIn, &strokeImage);

    getApp()->updateStrokeImage(strokeImage, distToNextOut, true);

    return strokeImage;
}

void
Node::refreshAcceptedBitDepths()
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->effect->addSupportedBitDepth(&_imp->supportedDepths);
}

bool
Node::isNodeCreated() const
{
    return _imp->nodeCreated;
}

void
Node::setProcessChannelsValues(bool doR,
                               bool doG,
                               bool doB,
                               bool doA)
{
    KnobBoolPtr eR = _imp->enabledChan[0].lock();

    if (eR) {
        eR->setValue(doR);
    }
    KnobBoolPtr eG = _imp->enabledChan[1].lock();
    if (eG) {
        eG->setValue(doG);
    }
    KnobBoolPtr eB = _imp->enabledChan[2].lock();
    if (eB) {
        eB->setValue(doB);
    }
    KnobBoolPtr eA = _imp->enabledChan[3].lock();
    if (eA) {
        eA->setValue(doA);
    }
}

bool
Node::setStreamWarningInternal(StreamWarningEnum warning,
                               const QString& message)
{
    assert( QThread::currentThread() == qApp->thread() );
    std::map<Node::StreamWarningEnum, QString>::iterator found = _imp->streamWarnings.find(warning);
    if ( found == _imp->streamWarnings.end() ) {
        _imp->streamWarnings.insert( std::make_pair(warning, message) );

        return true;
    } else {
        if (found->second != message) {
            found->second = message;

            return true;
        }
    }

    return false;
}

void
Node::setStreamWarning(StreamWarningEnum warning,
                       const QString& message)
{
    if ( setStreamWarningInternal(warning, message) ) {
        Q_EMIT streamWarningsChanged();
    }
}

void
Node::setStreamWarnings(const std::map<StreamWarningEnum, QString>& warnings)
{
    bool changed = false;

    for (std::map<StreamWarningEnum, QString>::const_iterator it = warnings.begin(); it != warnings.end(); ++it) {
        changed |= setStreamWarningInternal(it->first, it->second);
    }
    if (changed) {
        Q_EMIT streamWarningsChanged();
    }
}

void
Node::clearStreamWarning(StreamWarningEnum warning)
{
    assert( QThread::currentThread() == qApp->thread() );
    std::map<Node::StreamWarningEnum, QString>::iterator found = _imp->streamWarnings.find(warning);
    if ( ( found == _imp->streamWarnings.end() ) || found->second.isEmpty() ) {
        return;
    }
    found->second.clear();
    Q_EMIT streamWarningsChanged();
}

void
Node::getStreamWarnings(std::map<StreamWarningEnum, QString>* warnings) const
{
    assert( QThread::currentThread() == qApp->thread() );
    *warnings = _imp->streamWarnings;
}

void
Node::declareRotoPythonField()
{
    if (getScriptName_mt_safe().empty()) {
        return;
    }
    assert(_imp->rotoContext);
    std::string appID = getApp()->getAppIDString();
    std::string nodeName = getFullyQualifiedName();
    std::string nodeFullName = appID + "." + nodeName;
    std::string err;
    std::string script = nodeFullName + ".roto = " + nodeFullName + ".getRotoContext()\n";
    if ( !appPTR->isBackground() ) {
        getApp()->printAutoDeclaredVariable(script);
    }
    bool ok = NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0);
    assert(ok);
    if (!ok) {
        throw std::runtime_error("Node::declareRotoPythonField(): interpretPythonScript(" + script + ") failed!");
    }
    _imp->rotoContext->declarePythonFields();
}

void
Node::declareTrackerPythonField()
{
    if (getScriptName_mt_safe().empty()) {
        return;
    }

    assert(_imp->trackContext);
    std::string appID = getApp()->getAppIDString();
    std::string nodeName = getFullyQualifiedName();
    std::string nodeFullName = appID + "." + nodeName;
    std::string err;
    std::string script = nodeFullName + ".tracker = " + nodeFullName + ".getTrackerContext()\n";
    if ( !appPTR->isBackground() ) {
        getApp()->printAutoDeclaredVariable(script);
    }
    bool ok = NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0);
    assert(ok);
    if (!ok) {
        throw std::runtime_error("Node::declareTrackerPythonField(): interpretPythonScript(" + script + ") failed!");
    }
    _imp->trackContext->declarePythonFields();
}

NodeCollectionPtr
Node::getGroup() const
{
    return _imp->group.lock();
}

void
Node::Implementation::appendChild(const NodePtr& child)
{
    QMutexLocker k(&childrenMutex);

    for (NodesWList::iterator it = children.begin(); it != children.end(); ++it) {
        if (it->lock() == child) {
            return;
        }
    }
    children.push_back(child);
}

void
Node::fetchParentMultiInstancePointer()
{
    NodesList nodes = _imp->group.lock()->getNodes();
    NodePtr thisShared = shared_from_this();

    for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( (*it)->getScriptName() == _imp->multiInstanceParentName ) {
            ///no need to store the boost pointer because the main instance lives the same time
            ///as the child
            _imp->multiInstanceParent = *it;
            (*it)->_imp->appendChild(thisShared);
            QObject::connect( it->get(), SIGNAL(inputChanged(int)), this, SLOT(onParentMultiInstanceInputChanged(int)) );
            break;
        }
    }
}

NodePtr
Node::getParentMultiInstance() const
{
    return _imp->multiInstanceParent.lock();
}

bool
Node::isMultiInstance() const
{
    return _imp->isMultiInstance;
}

///Accessed by the serialization thread, but mt safe since never changed
std::string
Node::getParentMultiInstanceName() const
{
    return _imp->multiInstanceParentName;
}

void
Node::getChildrenMultiInstance(NodesList* children) const
{
    QMutexLocker k(&_imp->childrenMutex);

    for (NodesWList::const_iterator it = _imp->children.begin(); it != _imp->children.end(); ++it) {
        children->push_back( it->lock() );
    }
}

U64
Node::getHashValue() const
{
    QReadLocker l(&_imp->knobsAgeMutex);

    return _imp->hash.value();
}

std::string
Node::getCacheID() const
{
    QMutexLocker k(&_imp->nameMutex);

    return _imp->cacheID;
}

/**
 * @brief Visits the nodes in the order of the recursion
 *     void visit(node) { if (node is in visited) return; add node to visited; for (n : visitNode(node)) visit(n); }
 * without its stack frame per node, which overflowed the stack on deep graphs (#1611). visitNode(node) does the work on
 * node and returns the nodes to visit next, in order. visited may be shared by several searches.
 **/
template <typename NodeT, typename VisitNode>
static void
visitNodesDepthFirst(NodeT* root,
                     std::unordered_set<const Node*>& visited,
                     VisitNode visitNode)
{
    std::vector<NodePtr> toVisit;
    const auto visit = [&visited, &visitNode, &toVisit](NodeT * node) {
        if ( visited.insert(node).second ) {
            const NodesList next = visitNode(node);
            toVisit.insert( toVisit.end(), next.rbegin(), next.rend() );
        }
    };

    visit(root);
    while ( !toVisit.empty() ) {
        const NodePtr node = std::move( toVisit.back() );
        toVisit.pop_back();
        visit( node.get() );
    }
}

// The nodes of nodes that still exist, in order
static NodesList
lockNodes(const NodesWList& nodes)
{
    NodesList locked;

    for (NodesWList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        NodePtr node = it->lock();
        if (node) {
            locked.push_back( std::move(node) );
        }
    }

    return locked;
}

// The Roto or RotoPaint node of the shape or stroke item (whose internal nodes this node is one of), or null: its
// RotoContext is gone while it is being destroyed, with its items, which disconnect and deactivate their internal
// nodes (#2615: the context was never destroyed before, since the Python attribute of its node leaked)
static NodePtr
getRotoNodeOfItem(const RotoDrawableItemPtr& item)
{
    const RotoContextPtr context = item ? item->getContext() : RotoContextPtr();

    return context ? context->getNode() : NodePtr();
}

bool
Node::computeHashInternal()
{
    if (!_imp->effect) {
        return false;
    }
    ///Always called in the main thread
    assert( QThread::currentThread() == qApp->thread() );
    if (!_imp->inputsInitialized) {
        qDebug() << "Node::computeHash(): inputs not initialized";
    }

    U64 oldHash, newHash;
    {
        QWriteLocker l(&_imp->knobsAgeMutex);

        oldHash = _imp->hash.value();

        ///reset the hash value
        _imp->hash.reset();

        ///append the effect's own age
        _imp->hash.append(_imp->knobsAge);

        ///append all inputs hash
        RotoDrawableItemPtr attachedStroke = _imp->paintStroke.lock();
        const NodePtr attachedStrokeContextNode = getRotoNodeOfItem(attachedStroke);
        {
            ViewerInstance* isViewer = dynamic_cast<ViewerInstance*>( _imp->effect.get() );

            if (isViewer) {
                int activeInput[2];
                isViewer->getActiveInputs(activeInput[0], activeInput[1]);

                for (int i = 0; i < 2; ++i) {
                    NodePtr input = getInput(activeInput[i]);
                    if (input) {
                        _imp->hash.append( input->getHashValue() );
                    }
                }
            } else {
                for (U32 i = 0; i < _imp->inputs.size(); ++i) {
                    NodePtr input = getInput(i);
                    if (input) {
                        //Since the rotopaint node is connected to the internal nodes of the tree, don't change their hash
                        if ( attachedStroke && (input == attachedStrokeContextNode) ) {
                            continue;
                        }
                        ///Add the index of the input to its hash.
                        ///Explanation: if we didn't add this, just switching inputs would produce a similar
                        ///hash.
                        _imp->hash.append(input->getHashValue() + i);
                    }
                }
            }
        }

        // We do not append the roto age any longer since now every tool in the RotoContext is backed-up by nodes which
        // have their own age. Instead each action in the Rotocontext is followed by a incrementNodesAge() call so that each
        // node respecitively have their hash correctly set.

        //        RotoContextPtr roto = attachedStroke ? attachedStroke->getContext() : getRotoContext();
        //        if (roto) {
        //            U64 rotoAge = roto->getAge();
        //            _imp->hash.append(rotoAge);
        //        }

        ///Also append the effect's label to distinguish 2 instances with the same parameters
        Hash64_appendQString( &_imp->hash, QString::fromUtf8( getScriptName().c_str() ) );

        ///Also append the project's creation time and cache ID tag in the hash because 2 projects opened concurrently
        ///could reproduce the same (especially simple graphs like Viewer-Reader), also in two processes
        const ProjectPtr project = getApp()->getProject();
        _imp->hash.append( project->getProjectCreationTime() );
        _imp->hash.append( project->getCacheIDTag() );

        // The conversion of alpha-only images to color changes the render (Project::getAlphaToColor()): the same
        // nodes in a project of Natron 2.5 and in a 2.6 project don't share cached images
        _imp->hash.append( static_cast<U64>( project->getAlphaToColor() ) );

        // A node whose plug-in is unavailable (isPluginUnavailable()) passes its input through. It has the knobs age
        // that the project saved, as the same node has where the plug-in renders: without this, the two would share
        // the cached images (the caches are restored from disk at start-up). The other nodes keep their hashes.
        if (_imp->pluginUnavailable) {
            _imp->hash.append( U64(0x556e617661696c61ULL) ); // "Unavaila"
        }

        _imp->hash.computeHash();

        newHash = _imp->hash.value();
    } // QWriteLocker l(&_imp->knobsAgeMutex);
    bool hashChanged = oldHash != newHash;

    if (hashChanged) {
        _imp->effect->onNodeHashChanged(newHash);
        if ( _imp->nodeCreated && !getApp()->getProject()->isProjectClosing() ) {
            /*
             * We changed the node hash. That means all cache entries for this node with a different hash
             * are impossible to re-create again. Just discard them all. This is done in a separate thread.
             */
            removeAllImagesFromCacheWithMatchingIDAndDifferentKey(newHash);
        }
    }

    return hashChanged;
} // Node::computeHashInternal

NodesList
Node::computeHashOfThisNode()
{
    bool hasChanged = computeHashInternal();
    if (!hasChanged) {
        //Nothing changed, no need to recurse on outputs
        return NodesList();
    }

    NodesList nodesToVisit;
    bool isRotoPaint = _imp->effect->isRotoPaintNode();

    ///call it on all the outputs
    NodesList outputs;
    getOutputsWithGroupRedirection(outputs);
    for (NodesList::iterator it = outputs.begin(); it != outputs.end(); ++it) {
        assert(*it);

        //Since the rotopaint node is connected to the internal nodes of the tree, don't change their hash
        RotoDrawableItemPtr attachedStroke = (*it)->getAttachedRotoItem();
        if ( isRotoPaint && (getRotoNodeOfItem(attachedStroke).get() == this) ) {
            continue;
        }
        nodesToVisit.push_back(*it);
    }


    ///If the node has a rotopaint tree, compute the hash of the nodes in the tree
    if (_imp->rotoContext) {
        NodesList allItems;
        _imp->rotoContext->getRotoPaintTreeNodes(&allItems);
        nodesToVisit.splice(nodesToVisit.end(), allItems);
    }

    return nodesToVisit;
} // Node::computeHashOfThisNode

void
Node::computeHashDownstream(std::unordered_set<const Node*>& marked)
{
    // The order of the visits changes the hashes, which are cache keys: keep it (see maintainers/cache.rst).
    visitNodesDepthFirst( this, marked, [](Node * node) {
        return node->computeHashOfThisNode();
    } );
} // Node::computeHashDownstream

void
Node::removeAllImagesFromCacheWithMatchingIDAndDifferentKey(U64 nodeHashKey)
{
    AppInstancePtr app = getApp();

    if (!app) {
        return;
    }
    ProjectPtr proj = app->getProject();

    // nor while a Python project makes its nodes, which then get the saved keys (setCacheKeys(), #2004)
    if ( proj->isProjectClosing() || proj->isLoadingProject() || proj->isRunningPythonProjectScript() ) {
        return;
    }
    appPTR->removeAllImagesFromCacheWithMatchingIDAndDifferentKey(this, nodeHashKey);
    appPTR->removeAllImagesFromDiskCacheWithMatchingIDAndDifferentKey(this, nodeHashKey);
    EffectInstancePtr effect = getEffectInstance();
    ViewerInstance* isViewer = dynamic_cast<ViewerInstance*>( effect.get() );
    if (isViewer) {
        //Also remove from viewer cache
        appPTR->removeAllTexturesFromCacheWithMatchingIDAndDifferentKey(this, nodeHashKey);
    }
}

bool
Node::removeAllImagesFromCache(bool blocking)
{
    AppInstancePtr app = getApp();

    if (!app) {
        return false;
    }
    ProjectPtr proj = app->getProject();

    if ( proj->isProjectClosing() || proj->isLoadingProject() ) {
        return false;
    }
    appPTR->removeAllCacheEntriesForHolder(this, blocking);

    return true;
}

void
Node::doComputeHashOnMainThread()
{
    assert( QThread::currentThread() == qApp->thread() );
    computeHash();
}

void
Node::computeHash()
{
    if ( QThread::currentThread() != qApp->thread() ) {
        Q_EMIT mustComputeHashOnMainThread();

        return;
    }
    std::unordered_set<const Node*> marked;
    computeHashDownstream(marked);
} // computeHash

void
Node::computeHashAfterInputChange()
{
    AppInstancePtr app = getApp();

    // While a node tree is created, not after each connection: the tree is not complete yet. Before #1847 the hashes
    // were not computed at all, so that a pasted node kept the hash it had before its inputs were connected: after a
    // disconnection, its hash was the same, and the images cached while it was connected were used.
    if ( app && app->computeHashAfterNodeTreeCreation( shared_from_this() ) ) {
        return;
    }
    computeHash();
    _imp->ifGroupForceHashChangeOfInputs();
}


void
Node::restoreSerializationLinks(const NodeSerialization & serialization,
                                const std::map<std::string, std::string>& oldNewScriptNames)
{
    NodesList allNodes;
    getApp()->getProject()->getActiveNodesExpandGroups(&allNodes);
    storeKnobsLinks(serialization, oldNewScriptNames);
    restoreKnobsLinks(allNodes, oldNewScriptNames, false);
}

namespace {
// Blocks, in its scope, the value changes (KnobI::blockValueChanges()) of the menus that the plug-in declared among
// knobs: their handlers, the instance changed action of the plug-in among them, are not called. A load
// (Node::loadKnob()) restores a menu with a forced change, even if its value doesn't change
// (KnobChoice::choiceRestoration(), so that its GUI shows the restored option): the functions that tell the plug-in of
// the values that a load changed (Node::notifyKnobChangesSince()) would otherwise tell it of every menu. The decoder
// (encoder) choice of a Read (Write) node keeps its handler, which replaces the decoder; a decoder replaced during the
// load has new knobs, which are not blocked, and their forced changes still tell the new decoder of its menus.
// A blocked menu misses the GUI refresh of a restoration that makes no change (a menu that lacks the saved option, a
// menu restored by its index: Knob::clone() doesn't refresh the GUI of a blocked knob): the destructor refreshes the
// GUI of every blocked menu. The load's clone of the menu (Knob::clone()) refreshes its listeners (links, expressions
// that read it) at the saved index; the restoration then sets the index of the saved option, a blocked change, which
// doesn't refresh them (KnobHolder::endChanges()): the destructor refreshes the listeners of each menu whose state
// changed. The metadata (clip preferences) that a blocked menu changes is refreshed after the load by what follows
// it: the preset command evaluates the node with a metadata refresh (LoadNodePresetsCommand:
// incrHashAndEvaluate(true, true)); a paste, a duplicate or a project load (loadSavedValuesOverScript()) computes the
// input-dependent data of the node trees once they are connected (Project::forceComputeInputDependentDataOnAllTrees()).
class BlockedPluginMenuChanges_RAII
{
public:
    explicit BlockedPluginMenuChanges_RAII(const KnobsVec& knobs)
    {
        // all recorded before any is blocked: nothing throws once a knob is blocked
        for (const KnobIPtr& knob : knobs) {
            if ( knob && knob->isDeclaredByPlugin() && dynamic_cast<const KnobChoice * >( knob.get() ) &&
                 (knob->getName() != kNatronReadNodeParamDecodingPluginChoice) &&
                 (knob->getName() != kNatronWriteNodeParamEncodingPluginChoice) ) {
                _knobs.push_back( std::make_pair( knob, knobStateString(knob) ) );
            }
        }
        for (const std::pair<KnobIPtr, std::string>& knob : _knobs) {
            knob.first->blockValueChanges();
        }
    }

    ~BlockedPluginMenuChanges_RAII()
    {
        for (const std::pair<KnobIPtr, std::string>& state : _knobs) {
            const KnobIPtr& knob = state.first;
            knob->unblockValueChanges();
            // (nothing thrown leaves the destructor, and the next knobs are unblocked)
            try {
                if ( const KnobSignalSlotHandlerPtr handler = knob->getSignalSlotHandler() ) {
                    handler->s_valueChanged(ViewSpec::all(), -1, eValueChangedReasonNatronInternalEdited);
                }
                if ( !knob->isListenersNotificationBlocked() && (knobStateString(knob) != state.second) ) {
                    knob->refreshListenersAfterValueChange(ViewSpec::all(), eValueChangedReasonNatronInternalEdited, -1);
                }
            } catch (const std::exception& e) {
                qDebug() << "Node: refreshing" << knob->getName().c_str() << "after a load failed:" << e.what();
            } catch (...) {
                qDebug() << "Node: refreshing" << knob->getName().c_str() << "after a load failed";
            }
        }
    }

    BlockedPluginMenuChanges_RAII(const BlockedPluginMenuChanges_RAII&) = delete;
    BlockedPluginMenuChanges_RAII& operator=(const BlockedPluginMenuChanges_RAII&) = delete;

private:
    std::vector<std::pair<KnobIPtr, std::string> > _knobs; // and their states before (knobStateString())
};

// The knobs of an instance that the plug-in has already created were loaded (a preset, the saved values over those of
// a script, the state before a preset), and the plug-in was told: a menu whose plug-in set no options since loses the
// missing option that the load appended, which no load end removes (KnobChoice::removeMissingOptionAppendedAtLoad(),
// Node::removeMissingOptionsNotKeptAfterLoad()). Returns the menus whose value changed; the caller tells the plug-in.
std::vector<KnobIPtr>
removeMissingOptionsAppendedAtLoad(const KnobsVec& knobs)
{
    std::vector<KnobIPtr> changed;
    for (const KnobIPtr& knob : knobs) {
        KnobChoice* isChoice = dynamic_cast<KnobChoice*>( knob.get() );
        if ( isChoice && isChoice->removeMissingOptionAppendedAtLoad() ) {
            changed.push_back(knob);
        }
    }

    return changed;
}
} // anonymous namespace

void
Node::loadPreset(const NodeSerialization & preset,
                 const std::function<void()>& afterLoad)
{
    // A Read (Write) node loads the preset onto its decoder (encoder), which is then told of the values that changed,
    // as of a user edit, as OpenFX says of presets (#2423)
    const KnobStates states = getKnobStates();
    {
        // (the plug-in is told below, of the values that changed)
        const BlockedPluginMenuChanges_RAII blocked( states.empty() ? KnobsVec() : getKnobs() );
        loadKnobs(preset, true);
    }
    // loadKnobs() may have created user knobs: rebuild the settings panel (#480)
    _imp->effect->recreateUserKnobs(true);
    if (afterLoad) {
        afterLoad();
    }
    // A preset is file data: a link that can't be restored (its master node isn't in the project, or a damaged
    // dimension) is skipped, as for a paste, instead of throwing out of the undo stack (#1612).
    restoreSerializationLinks(preset);
    notifyKnobChangesSince(states, &preset);
    removeMissingOptionsNotKeptAfterLoad();
}

namespace {
// The opposite of Node::restoreSublabel(): gives the sublabel of node, if the project doesn't save it, the text that the
// label shows, without telling the plug-in. For a saved label loaded over that of the script of a PyPlug: the node would
// keep the script's sublabel, and when the plug-in gave it that text later, nothing would change, and the label would
// keep its own.
void
setSublabelFromLabel(const Node& node)
{
    const KnobStringPtr label = std::dynamic_pointer_cast<KnobString>( node.getKnobByName(kUserLabelKnobName) );
    const KnobStringPtr sublabel = std::dynamic_pointer_cast<KnobString>( node.getKnobByName(kNatronOfxParamStringSublabelName) );

    if ( !label || !sublabel || sublabel->getIsPersistent() ) {
        return;
    }
    const std::string start(NATRON_CUSTOM_HTML_TAG_START);
    const std::string text = label->getValue();
    const std::size_t tag = text.find(start);
    const std::size_t end = (tag == std::string::npos) ? tag : text.find(NATRON_CUSTOM_HTML_TAG_END, tag);
    if (end == std::string::npos) {
        return;
    }
    std::string content = text.substr( tag + start.size(), end - tag - start.size() );
    // in parentheses, unless it is empty (Node::onEffectKnobValueChanged())
    if ( (content.size() >= 2) && (content.front() == '(') && (content.back() == ')') ) {
        content = content.substr(1, content.size() - 2);
    }
    sublabel->blockValueChanges();
    sublabel->setValue(content);
    sublabel->unblockValueChanges();
}
} // anonymous namespace

void
Node::loadSavedValuesOverScript(const NodeSerialization & serialization)
{
    const KnobStates states = getKnobStates();
    {
        // (the plug-in is told below, of the values that changed)
        const BlockedPluginMenuChanges_RAII blocked( states.empty() ? KnobsVec() : getKnobs() );
        loadKnobs( serialization, false, NodePtr(), serialization.isSavedByNatron26OrLater() );
    }
    // the cache ID that the project saved, as for the nodes that a load creates (initNodeScriptName()): the script
    // gave this node one from the names it had while it ran, which the PyPlug node had at its creation, not since
    // a rename (the images cached before the save are reused, and a load saved again gives the same file, #3111)
    adoptSavedCacheID( serialization.getCacheID() );
    notifyKnobChangesSince(states, &serialization, true);
    // (after it: it may replace the decoder (encoder) of a Read (Write) node)
    setSublabelFromLabel(*this);
    // in a project load or the creation of a node tree, the end of the load does it, once the inputs are connected
    // (forgetSavedChoiceOptions())
    const AppInstancePtr app = getApp();
    if ( app && !app->getProject()->isLoadingProject() && !app->isCreatingNodeTree() ) {
        removeMissingOptionsNotKeptAfterLoad();
    }
}

void
Node::loadStateBeforePreset(const NodeSerialization & before,
                            const std::function<void()>& afterLoad)
{
    // the decoder (encoder) of a Read (Write) node is told of the values that change, as loadPreset() does, also those
    // that dropping the preset's expressions and links changes (#2423)
    const KnobStates states = getKnobStates();
    // the alias links that the preset added, which the old state doesn't have (#2660): loadKnobs() keeps the aliases,
    // which the script of a PyPlug may have made, and removes the other links and the expressions
    std::unordered_set<std::string> withLinks;
    for (const KnobSerializationPtr& k : before.getKnobsValues()) {
        if ( k->hasLinksOrExpressions() ) {
            withLinks.insert( k->getName() );
        }
    }
    for (const KnobIPtr& knob : getKnobs()) {
        const KnobIPtr aliasMaster = knob->isUserKnob() ? KnobIPtr() : knob->getAliasMaster();
        if ( aliasMaster && !withLinks.count( knob->getName() ) ) {
            knob->setKnobAsAliasOfThis(aliasMaster, false);
        }
    }
    {
        // (the plug-in is told below, of the values that changed)
        const BlockedPluginMenuChanges_RAII blocked( states.empty() ? KnobsVec() : getKnobs() );
        loadKnobs(before, true, NodePtr(), true);
    }
    _imp->effect->recreateUserKnobs(true);
    if (afterLoad) {
        afterLoad();
    }
    // the expressions and links of the old state, as loadPreset() restores the preset's
    restoreSerializationLinks(before);
    notifyKnobChangesSince(states, &before);
    removeMissingOptionsNotKeptAfterLoad();
}

namespace {
// whether effect is a Read (Write) node, whose decoder (encoder) is told of the values loaded onto the node (#2423)
bool
isReadOrWriteNode(const EffectInstancePtr& effect)
{
    return dynamic_cast<const ReadNode*>( effect.get() ) || dynamic_cast<const WriteNode*>( effect.get() );
}

// the decoder (encoder) of a Read (Write) node, null if it has none yet (no file name) or for another node
NodePtr
embeddedPluginNode(const EffectInstancePtr& effect)
{
    if ( const ReadNode * isReader = dynamic_cast<const ReadNode * >( effect.get() ) ) {
        return isReader->getEmbeddedReader();
    }
    if ( const WriteNode * isWriter = dynamic_cast<const WriteNode * >( effect.get() ) ) {
        return isWriter->getEmbeddedWriter();
    }

    return NodePtr();
}

// the knobs of a Read (Write) node whose change may replace its decoder (encoder) and reset values of the decoder
// (ReadNode::knobChanged(), WriteNode::knobChanged()), in the order in which they are told: the file name resets the
// decoder choice to the default for the file (ReadNodePrivate::setDefaultPluginIDForFile()), then the choice
bool
isFileOrDecoderChoice(const std::string& name)
{
    return (name == kOfxImageEffectFileParamName) || (name == kNatronReadNodeParamDecodingPluginChoice) ||
           (name == kNatronWriteNodeParamEncodingPluginChoice);
}

// the knobs of a Read (Write) node that follow its decoder (encoder): its plug-in ID and version
bool
isDecoderIDOrVersion(const std::string& name)
{
    return (name == kNatronReadNodeParamDecodingPluginID) || (name == kNatronReadNodeParamDecodingPluginVersion) ||
           (name == kNatronWriteNodeParamEncodingPluginID) || (name == kNatronWriteNodeParamEncodingPluginVersion);
}
} // anonymous namespace

NodePtr
Node::getEmbeddedPluginNode() const
{
    return embeddedPluginNode( getEffectInstance() );
}

void
Node::recordKnobsSeenByCreateInstance()
{
    _imp->knobsSeenByCreateInstance.clear();
    const double time = getApp()->getTimeLine()->currentFrame();
    for (const KnobIPtr& knob : getKnobs()) {
        const KnobHelper* helper = dynamic_cast<const KnobHelper*>( knob.get() );
        if ( helper && helper->isDeclaredByPlugin() && knob->getIsPersistent() &&
             !dynamic_cast<KnobPage * >( knob.get() ) && !dynamic_cast<KnobGroup * >( knob.get() ) ) {
            _imp->knobsSeenByCreateInstance.push_back( std::make_pair( KnobIWPtr(knob), pluginVisibleValues(knob, time) ) );
        }
    }
}

void
Node::forgetKnobsSeenByCreateInstance()
{
    _imp->knobsSeenByCreateInstance.clear();
}

void
Node::notifyKnobsChangedSinceCreateInstance()
{
    assert( QThread::currentThread() == qApp->thread() );
    std::vector<std::pair<KnobIWPtr, std::string> > seen;
    seen.swap(_imp->knobsSeenByCreateInstance);
    const double time = getApp()->getTimeLine()->currentFrame();
    std::vector<KnobIPtr> knobs;
    for (const std::pair<KnobIWPtr, std::string>& state : seen) {
        const KnobIPtr knob = state.first.lock();
        if ( knob && ( getKnobByName( knob->getName() ) == knob ) && (pluginVisibleValues(knob, time) != state.second) ) {
            knobs.push_back(knob);
        }
    }
    if ( knobs.empty() ) {
        return;
    }
    notifyKnobsChangedByLoad(knobs, time);
}

void
Node::notifyKnobsChangedByLoad(const std::vector<KnobIPtr>& knobs,
                               double time)
{
    // As the clips of a loaded project (kProjectLoadChangeReason): kOfxChangePluginEdited, not kOfxChangeUserEdited,
    // on which plug-ins apply the side effects of a user edit (resetting other parameters, for instance)
    KnobsValuesChangedGroup_RAII group( _imp->effect.get() ); // ended also on exceptions
    group.setReason(eValueChangedReasonPluginEdited);
    const auto tell = [this, time](const KnobIPtr & knob) {
        _imp->effect->onKnobValueChanged_public(knob.get(), eValueChangedReasonPluginEdited, time, ViewSpec::all(), true);
    };
    // the configuration file and the names of an OpenColorIO node, told last: told of a new configuration, the
    // plug-in would replace the names that it doesn't have, which an .ntp load keeps
    // (notifyOcioKnobsSetByScript())
    const bool isOcio = bool( getKnobByName(kOcioParamConfigFile) );
    AppInstance::KnobsSetByScript ocioKnobs;
    for (const KnobIPtr& knob : knobs) {
        if ( isOcio && isOcioKnobName( knob->getName() ) ) {
            ocioKnobs[knob] = AppInstance::eKnobSetByScriptValue;
        } else {
            tell(knob);
        }
    }
    if ( !ocioKnobs.empty() ) {
        notifyOcioKnobsSetByScript(shared_from_this(), ocioKnobs, tell);
    }
}

namespace {
// What a load onto a Read (Write) node compares (Node::getKnobStates()): the values of the knob as its plug-in sees
// them (pluginVisibleValues()), and its expressions and links, not its shown and enabled states or its default, which
// the plug-in sets itself: told of a knob whose values didn't change, as a change of the user's, the plug-in would set
// other parameters from it (e.g. a Read that takes a color space told so for the user's choice, ocioInputSpaceSet)
std::string
knobLoadState(const KnobIPtr& knob,
              double time)
{
    std::string state = pluginVisibleValues(knob, time);
    for (int dim = 0; dim < knob->getDimension(); ++dim) {
        const std::pair<int, KnobIPtr> master = knob->getMaster(dim);
        state += 'e' + knob->getExpression(dim) + '|';
        if (master.second) {
            const EffectInstance* const masterEffect = dynamic_cast<const EffectInstance*>( master.second->getHolder() );
            const NodePtr masterNode = masterEffect ? masterEffect->getNode() : NodePtr();
            state += 'm' + ( masterNode ? masterNode->getFullyQualifiedName() + '.' : std::string() ) + master.second->getName() +
                     ':' + std::to_string(master.first);
        }
        state += '|';
    }

    return state;
}

template <typename T>
bool
setQueuedValuesOf(const KnobIPtr& knob)
{
    Knob<T>* const typed = dynamic_cast<Knob<T>*>( knob.get() );
    if (!typed) {
        return false;
    }
    if (typed->getQueuedValuesCount() > 0) {
        knob->dequeueValuesSet(true);
    }

    return true;
}

template <typename T>
bool
queueLoadedValuesOf(const KnobIPtr& knob)
{
    Knob<T>* const live = dynamic_cast<Knob<T>*>( knob.get() );
    if (!live) {
        return false;
    }
    KnobHolder* const holder = knob->getHolder();
    if ( holder->isSetValueCurrentlyPossible() && (live->getQueuedValuesCount() == 0) ) {
        return true; // (nothing queued: the load's values stay)
    }
    // the values that the load set (the internal ones: a load that finds them already set leaves the GUI values that a
    // queued set gave, Knob<T>::cloneValuesAndCheckIfChanged()), and for a menu the option that it set, which may be
    // missing from its options (Node::loadKnob(), setMissingOptionFromScript()): a set of its index would make another
    // option the active entry
    std::vector<std::pair<int, T> > loaded;
    for (int dim = 0; dim < live->getDimension(); ++dim) {
        if ( !live->isAnimated( dim, ViewSpec::all() ) ) {
            loaded.push_back( std::make_pair( dim, live->getRawValue(dim) ) );
        }
    }
    KnobChoice* const isChoice = dynamic_cast<KnobChoice*>( knob.get() );
    const ChoiceOption entry = isChoice ? isChoice->getActiveEntryIfSet() : ChoiceOption();
    // While the holder renders, they are queued after the plug-in's values. If the render has ended since
    // setQueuedValuesBeforeLoad() (the render thread may end it at any time), the plug-in's values are still queued
    // (the node dequeues them later, from the event loop): the set dequeues them first (Knob<T>::setValue()), then sets
    // the loaded values. (No test can end the render inside the load.)
    // (queued, they are the saved values: dequeued, they don't mark the project modified, Knob<T>::dequeueValuesSet())
    const typename Knob<T>::LoadedValuesScope loadedValues(live);
    live->blockValueChanges();
    for (std::size_t i = 0; i < loaded.size(); ++i) {
        live->setValue(loaded[i].second, ViewSpec::all(), loaded[i].first, eValueChangedReasonPluginEdited, NULL);
    }
    live->unblockValueChanges();
    if (isChoice) {
        isChoice->restoreActiveEntry(entry); // (given back when the queued values are set: onQueuedValuesDequeued())
    }

    return true;
}
} // anonymous namespace

void
setQueuedValuesBeforeLoad(const KnobIPtr& knob)
{
    KnobHolder* const holder = knob ? knob->getHolder() : NULL;
    if ( !holder || !holder->isSetValueCurrentlyPossible() ) {
        return;
    }
    (void)( setQueuedValuesOf<int>(knob) || setQueuedValuesOf<double>(knob) || setQueuedValuesOf<bool>(knob) ||
            setQueuedValuesOf<std::string>(knob) );
}

void
queueLoadedValues(const KnobIPtr& knob)
{
    KnobHolder* const holder = knob ? knob->getHolder() : NULL;
    if (!holder) {
        return;
    }
    (void)( queueLoadedValuesOf<int>(knob) || queueLoadedValuesOf<double>(knob) || queueLoadedValuesOf<bool>(knob) ||
            queueLoadedValuesOf<std::string>(knob) );
}

Node::KnobStates
Node::getKnobStates() const
{
    KnobStates states;
    if ( !isReadOrWriteNode( getEffectInstance() ) ) {
        return states;
    }
    const double time = getApp()->getTimeLine()->currentFrame();
    for (const KnobIPtr& knob : getKnobs()) {
        if ( knob->getIsPersistent() && !dynamic_cast<KnobPage * >( knob.get() ) && !dynamic_cast<KnobGroup * >( knob.get() ) ) {
            states.push_back( std::make_pair( KnobIWPtr(knob), knobLoadState(knob, time) ) );
        }
    }

    return states;
}

void
Node::notifyKnobChangesSince(const KnobStates& states,
                             const NodeSerialization* loaded,
                             bool ocioAsLoad)
{
    std::vector<KnobIPtr> changed;
    const double time = getApp()->getTimeLine()->currentFrame();
    for (const std::pair<KnobIWPtr, std::string>& state : states) {
        const KnobIPtr knob = state.first.lock();
        if ( knob && (knobLoadState(knob, time) != state.second) ) {
            changed.push_back(knob);
        }
    }
    notifyKnobChanges(changed, loaded, ocioAsLoad);
}

void
Node::removeMissingOptionsNotKeptAfterLoad()
{
    assert( QThread::currentThread() == qApp->thread() );
    const auto appended = [](const KnobIPtr & knob) {
        const KnobChoice* isChoice = dynamic_cast<const KnobChoice*>( knob.get() );

        return isChoice && isChoice->hasMissingOptionAppendedAtLoad();
    };
    const KnobsVec& knobs = getKnobs();
    if ( std::none_of(knobs.begin(), knobs.end(), appended) || isNodeDisabledIgnoringLifetime() ) {
        // (a disabled instance keeps the option, as at the end of a load: forgetSavedChoiceOptions())
        return;
    }
    // The plug-in has been told of the loaded values (the value changes of loadKnobs(), or notifyKnobChangesSince()
    // for the decoder or encoder of a Read or Write node): as at the end of a project load, it computes its clip
    // preferences, even if no clip preferences slave parameter changed, in which a layer menu sets its options again,
    // even to the same ones, to keep the option (openfx's kNatronOfxParamPropChoiceKeepsMissingOption)
    try {
        forceRefreshAllInputRelatedData();
    } catch (const std::exception& e) {
        std::cerr << getFullyQualifiedName() << ": the clip preferences after a load failed: " << e.what() << std::endl;
    } catch (...) {
        std::cerr << getFullyQualifiedName() << ": the clip preferences after a load failed" << std::endl;
    }
    const std::vector<KnobIPtr> changed = removeMissingOptionsAppendedAtLoad( getKnobs() );
    if ( isReadOrWriteNode( getEffectInstance() ) ) {
        // as of the loaded values (notifyKnobChangesSince())
        notifyKnobChanges(changed, NULL);
    } else {
        notifyMenusChangedAtLoadEnd(changed);
    }
}

void
Node::notifyKnobChanges(const std::vector<KnobIPtr>& knobs,
                        const NodeSerialization* loaded,
                        bool ocioAsLoad)
{
    assert( QThread::currentThread() == qApp->thread() );
    const EffectInstancePtr effect = getEffectInstance();
    if ( !isReadOrWriteNode(effect) || knobs.empty() ) {
        return;
    }
    // OpenFX, kOfxActionInstanceChanged, kOfxChangeUserEdited: "the user or host changed the instance somehow and
    // caused a change to something, this includes undo/redos, resets and loading values from files or presets"
    const double time = getApp()->getTimeLine()->currentFrame();
    const auto tell = [&effect, time](const KnobIPtr & knob) {
        effect->onKnobValueChanged_public(knob.get(), eValueChangedReasonUserEdited, time, ViewSpec::all(), true);
    };
    // the knobs still of the node: the file name and the decoder choice, in that order, and the others
    std::vector<KnobIPtr> fileAndChoice, others;
    for (const KnobIPtr& knob : knobs) {
        if ( getKnobByName( knob->getName() ) == knob ) {
            ( isFileOrDecoderChoice( knob->getName() ) ? fileAndChoice : others ).push_back(knob);
        }
    }
    std::stable_sort( fileAndChoice.begin(), fileAndChoice.end(), [](const KnobIPtr & a, const KnobIPtr & b) {
        return (a->getName() == kOfxImageEffectFileParamName) && (b->getName() != kOfxImageEffectFileParamName);
    } );
    if ( !fileAndChoice.empty() ) {
        // They are told first, as the user's changes of them are: they may replace the decoder (encoder), whose new
        // instance runs its create instance action, and the file resets the decoder choice
        // (ReadNodePrivate::refreshPluginSelectorKnob()) and values of the decoder to those of the file (the frame range,
        // the colorspace). The loaded values are then loaded again, onto the knobs of the same names (those of the new
        // decoder), without telling the plug-in, which is told of them below: all the values of loaded, else those of
        // knobs. The decoder is never recreated while the file and the decoder choice stay the same.
        std::list<KnobSerializationPtr> values;
        int major = getMajorVersion(), minor = getMinorVersion();
        if (loaded) {
            values = loaded->getKnobsValues();
            major = loaded->getPluginMajorVersion();
            minor = loaded->getPluginMinorVersion();
        } else {
            for (const std::vector<KnobIPtr>* list : { &fileAndChoice, &others }) {
                for (const KnobIPtr& knob : *list) {
                    if ( const KnobSerializationPtr copy = makeDetachedKnobSerialization(knob) ) {
                        values.push_back(copy);
                    }
                }
            }
            if ( const NodePtr embedded = embeddedPluginNode(effect) ) {
                major = embedded->getMajorVersion();
                minor = embedded->getMinorVersion();
            }
        }
        // the file name is not loaded again, and the plug-in ID and version follow the decoder
        values.remove_if( [](const KnobSerializationPtr & value) {
            return !value || (value->getName() == kOfxImageEffectFileParamName) || isDecoderIDOrVersion( value->getName() );
        } );
        // the file resets the decoder choice: a loaded choice that the file reset to the one it had is loaded again too
        const std::string choiceName = dynamic_cast<const ReadNode*>( effect.get() ) ?
                                       kNatronReadNodeParamDecodingPluginChoice : kNatronWriteNodeParamEncodingPluginChoice;
        const bool choiceChanged = ( std::find_if( fileAndChoice.begin(), fileAndChoice.end(),
        [&choiceName](const KnobIPtr & knob) {
            return knob->getName() == choiceName;
        } ) != fileAndChoice.end() );
        const bool choiceLoaded = ( std::find_if( values.begin(), values.end(), [&choiceName](const KnobSerializationPtr & value) {
            return value->getName() == choiceName;
        } ) != values.end() );
        if (!choiceChanged && choiceLoaded) {
            if ( const KnobIPtr choice = getKnobByName(choiceName) ) {
                fileAndChoice.push_back(choice);
            }
        }
        // indexed once for all the knobs (SavedKnobs)
        const SavedKnobs saved(*this, values);
        for (const KnobIPtr& fileOrChoice : fileAndChoice) {
            const KnobIPtr knob = getKnobByName( fileOrChoice->getName() );
            if (!knob) {
                continue;
            }
            if ( knob->getName() != kOfxImageEffectFileParamName ) {
                const std::string choiceBefore = knobStateString(knob);
                loadKnob(knob, saved, major, minor);
                if ( !choiceChanged && (knobStateString(knob) == choiceBefore) ) {
                    continue; // the file kept the loaded choice
                }
            }
            tell(knob);
        }
        const KnobStates afterFile = getKnobStates();
        std::vector<std::string> otherNames;
        for (const KnobIPtr& knob : others) {
            otherNames.push_back( knob->getName() );
        }
        others.clear();
        for (const KnobSerializationPtr& value : values) {
            // (or the knob of a parameter renamed by letter case only, as loadKnobs() loaded it, #2935)
            KnobIPtr knob = getKnobByName( value->getName() );
            if (!knob) {
                knob = getKnobOfSavedCaseVariant(value, saved);
            }
            if ( knob && !isFileOrDecoderChoice( knob->getName() ) ) {
                // (after the values that the plug-in set for the file, also while the node renders)
                setQueuedValuesBeforeLoad(knob);
                // the values only: the hidden and disabled states stay those that the plug-in set for the file, as on
                // a project load (loadKnobs())
                const bool secret = knob->getIsSecret();
                std::vector<bool> enabled;
                for (int i = 0; i < knob->getDimension(); ++i) {
                    enabled.push_back( knob->isEnabled(i) );
                }
                {
                    const BlockedPluginMenuChanges_RAII blocked( KnobsVec(1, knob) ); // told below if it changed
                    loadKnob(knob, saved, major, minor);
                }
                queueLoadedValues(knob);
                knob->setSecret(secret);
                for (int i = 0; i < (int)enabled.size(); ++i) {
                    knob->setEnabled(i, enabled[i]);
                }
            }
        }
        // the knobs that were told, and those that the file changed and the load set back
        for (const std::string& name : otherNames) {
            if ( const KnobIPtr knob = getKnobByName(name) ) {
                others.push_back(knob);
            }
        }
        for (const std::pair<KnobIWPtr, std::string>& state : afterFile) {
            const KnobIPtr knob = state.first.lock();
            if ( knob && ( getKnobByName( knob->getName() ) == knob ) && !isFileOrDecoderChoice( knob->getName() ) &&
                 ( std::find( others.begin(), others.end(), knob ) == others.end() ) && (knobLoadState(knob, time) != state.second) ) {
                others.push_back(knob);
            }
        }
    }
    // the decoder is told of its knobs in one bracket (OfxEffectInstance::beginKnobsValuesChanged()); the knobs of the
    // decoder belong to the node (OfxParamToKnob::getKnobHolder()), whose knobChanged() passes them on to the decoder.
    // The node is then told of its own knobs.
    std::unordered_set<const KnobI*> decoderKnobs;
    const NodePtr embedded = embeddedPluginNode(effect);
    if (embedded) {
        for (const KnobIPtr& knob : embedded->getKnobs()) {
            decoderKnobs.insert( knob.get() );
        }
    }
    std::vector<KnobIPtr> nodeKnobs;
    // with ocioAsLoad, the OpenColorIO knobs of a decoder that has them, told below
    const bool ocioDecoder = ocioAsLoad && embedded && getKnobByName(kOcioParamConfigFile);
    AppInstance::KnobsSetByScript ocioKnobs;
    if (embedded) {
        const EffectInstancePtr decoder = embedded->getEffectInstance();
        KnobsValuesChangedGroup_RAII group( decoder.get() ); // ended also on exceptions
        group.setReason(eValueChangedReasonUserEdited);
        for (const KnobIPtr& knob : others) {
            if ( !decoderKnobs.count( knob.get() ) ) {
                nodeKnobs.push_back(knob);
            } else if ( ocioDecoder && isOcioKnobName( knob->getName() ) ) {
                ocioKnobs[knob] = AppInstance::eKnobSetByScriptValue;
            } else if ( getKnobByName( knob->getName() ) == knob ) {
                tell(knob);
            }
        }
    } else {
        nodeKnobs = others;
    }
    for (const KnobIPtr& knob : nodeKnobs) {
        if ( getKnobByName( knob->getName() ) == knob ) {
            tell(knob);
        }
    }
    if (ocioDecoder) {
        // The decoder was created by a PyPlug's script with the default configuration (its create instance action saw
        // no other): it loads a configuration file that isn't the default one, also when the load didn't change it,
        // and sets its menus from its names, as an OpenColorIO node of a PyPlug or of a Python project
        // (notifyOcioKnobsSetByScript()), not as a user edit, after which it would show a dialog for a file that doesn't
        // load and replace a color space that the configuration doesn't have. Told of the configuration file, the
        // plug-in replaces the names that the configuration doesn't have: in a load, they keep what they have (what
        // the load or the script set), also those that the load didn't change; after the script, only those that the
        // script set (a name that the plug-in chose with the default configuration, such as the color space of a file,
        // is replaced).
        const KnobIPtr configFile = getKnobByName(kOcioParamConfigFile);
        if ( configFile && configFile->hasModifications() ) {
            ocioKnobs[configFile] = AppInstance::eKnobSetByScriptValue;
            if (loaded) {
                for (const KnobIPtr& knob : embedded->getKnobs()) {
                    if ( knob->getIsPersistent() && isOcioKnobName( knob->getName() ) ) {
                        ocioKnobs[knob] = AppInstance::eKnobSetByScriptValue;
                    }
                }
            }
        }
        if ( !ocioKnobs.empty() ) {
            const EffectInstancePtr decoder = embedded->getEffectInstance();
            KnobsValuesChangedGroup_RAII group( decoder.get() ); // ended also on exceptions
            group.setReason(eValueChangedReasonPluginEdited);
            notifyOcioKnobsSetByScript( embedded, ocioKnobs, [&effect, time](const KnobIPtr & knob) {
                effect->onKnobValueChanged_public(knob.get(), eValueChangedReasonPluginEdited, time, ViewSpec::all(), true);
            } );
        }
    }
} // Node::notifyKnobChanges

// The names of the user knobs (not the pages and the groups) that a serialization saves, which restoreUserKnobs()
// restores
static void
savedUserKnobNames(const std::list<KnobSerializationBasePtr>& knobs,
                   std::unordered_set<std::string>* names)
{
    for (const KnobSerializationBasePtr& knob : knobs) {
        const GroupKnobSerialization* isGrp = dynamic_cast<const GroupKnobSerialization*>( knob.get() );
        if (isGrp) {
            savedUserKnobNames(isGrp->getChildren(), names);
        } else if (knob) {
            names->insert( knob->getName() );
        }
    }
}

void
Node::loadKnobs(const NodeSerialization & serialization,
                bool /*updateKnobGui*/,
                const NodePtr& loadedEmbeddedNode,
                bool overScriptValues,
                bool creatingNode)
{
    ///Only called from the main thread
    assert( QThread::currentThread() == qApp->thread() );
    assert(_imp->knobsInitialized);
    if ( serialization.isNull() ) {
        return;
    }


    {
        QMutexLocker k(&_imp->createdComponentsMutex);
        _imp->createdComponents = serialization.getUserCreatedComponents();
    }

    // The knobs of the decoder (encoder) of a Read (Write) node are knobs of the node too
    // (OfxImageEffectInstance::newParam()). The decoder loaded them before its create instance action, where the
    // plug-in may change their values and their hidden and enabled states, which OpenFX allows (e.g. to update a value
    // saved by an older version, or to hide a parameter for the file): loading them again would undo these changes,
    // and the plug-in would not know (#2407, #2408).
    std::unordered_set<const KnobI*> loadedKnobs;
    if (loadedEmbeddedNode) {
        for (const KnobIPtr& knob : loadedEmbeddedNode->getKnobs()) {
            loadedKnobs.insert( knob.get() );
        }
    }
    // Over the values of a script (a PyPlug's), the user knobs that the serialization saves get their saved state too,
    // which it saves whole, as NodeSerialization saves every user knob: their values (restoreUserKnobs()), and their
    // expressions and links (storeKnobsLinks()), without those that the script set and that were removed (#2539)
    std::unordered_set<std::string> savedUserKnobs;
    if (overScriptValues) {
        for (const GroupKnobSerializationPtr& page : serialization.getUserPages()) {
            savedUserKnobNames(page->getChildren(), &savedUserKnobs);
        }
    }
    // a copy: loading a knob may change the knobs of the node, e.g. the decoder choice of a Read (Write) node, which
    // replaces its decoder (encoder, ReadNode::knobChanged()); the knobs of a replaced decoder are skipped
    const std::vector<KnobIPtr> nodeKnobs = getKnobs();
    // indexed once for all the knobs (SavedKnobs)
    const SavedKnobs saved( *this, serialization.getKnobsValues() );
    ///for all knobs of the node
    for (U32 j = 0; j < nodeKnobs.size(); ++j) {
        const KnobIPtr& knob = nodeKnobs[j];
        if ( loadedKnobs.count( knob.get() ) || ( getKnobByName( knob->getName() ) != knob ) ) {
            continue;
        }
        // The knobs that NodeSerialization saves (the user knobs are restored by restoreUserKnobs())
        const bool savable = overScriptValues && !knob->isUserKnob() && !dynamic_cast<KnobGroup*>( knob.get() ) &&
                             !dynamic_cast<KnobPage*>( knob.get() );
        const bool savedUserKnob = knob->isUserKnob() && savedUserKnobs.count( knob->getName() );
        if ( (savable || savedUserKnob) && !knob->getAliasMaster() ) {
            // the saved expressions and links are restored once all the nodes exist (storeKnobsLinks())
            for (int d = 0; d < knob->getDimension(); ++d) {
                if ( knob->isSlave(d) ) {
                    knob->unSlave(d, false);
                }
                if ( !knob->getExpression(d).empty() ) {
                    knob->clearExpression(d, true);
                }
            }
        }
        if ( !loadKnob( knob, saved, serialization.getPluginMajorVersion(), serialization.getPluginMinorVersion() ) ) {
            if ( savable && knob->getIsPersistent() ) {
                // not saved: it had its default value, with no expression and no link (NodeSerialization)
                for (int d = 0; d < knob->getDimension(); ++d) {
                    knob->resetToDefaultValue(d);
                }
            }
            // a new node from a project or a copy (the clipboard) of Natron 2.5 (a PyPlug:
            // AppInstance::createNodeInternal()). Not a preset, nor the saved values of a PyPlug's inner nodes over its
            // script's: there the knob keeps its value, as Natron 2.5 kept it.
            if ( creatingNode && knob->getIsPersistent() &&
                 ( !serialization.isSavedByNatron26OrLater() || ( getApp() && getApp()->getProject()->isLoadingProjectOlderThan26() ) ) ) {
                if (_imp->trackContext) {
                    _imp->trackContext->keepNatron25DefaultValue(knob);
                }
                _imp->effect->keepNatron25DefaultValue(knob);
            }
        }
    }
    ///now restore the roto context if the node has a roto context
    if (serialization.hasRotoContext() && _imp->rotoContext) {
        _imp->rotoContext->load( serialization.getRotoContext(), !serialization.isSavedByNatron26OrLater() );
    }

    if (serialization.hasTrackerContext() && _imp->trackContext) {
        _imp->trackContext->load( serialization.getTrackerContext() );
    }

    restoreUserKnobs(serialization);

    // A mask channel that a project older than Natron 2.6 left at its default keeps the default of Natron 2.5, the 5th
    // entry of the menu (refreshChannelSelectors())
    const AppInstancePtr app = getApp();
    if ( app && app->getProject()->isLoadingProjectOlderThan26() ) {
        for (std::map<int, MaskSelector>::iterator it = _imp->maskSelectors.begin(); it != _imp->maskSelectors.end(); ++it) {
            const KnobChoicePtr channel = it->second.channel.lock();
            if (channel) {
                channel->computeHasModifications();
                it->second.natron25Default = !channel->hasModifications();
            }
        }
    } else if ( app && app->isCreatingNodeTree() && serialization.isSavedByNatron26OrLater() ) {
        // A project or a copy saved by Natron 2.6 or later has the checkbox of each mask as the user left it, e.g.
        // unchecked by a channel set to None: the inputs connected next keep it (refreshMaskEnabledNess()), so that the
        // node renders as it did when it was saved
        for (std::map<int, MaskSelector>::iterator it = _imp->maskSelectors.begin(); it != _imp->maskSelectors.end(); ++it) {
            it->second.keepRestoredEnabled = true;
        }
    }

    setKnobsAge( serialization.getKnobsAge() );


    _imp->effect->onKnobsLoaded();
}

void
Node::restoreSublabel()
{
    //Check if natron custom tags are present and insert them if needed
    /// If the node has a sublabel, restore it in the label
    KnobStringPtr labelKnob = _imp->nodeLabelKnob.lock();

    if (labelKnob) {
        QString labeltext = QString::fromUtf8( labelKnob->getValue().c_str() );
        int foundNatronCustomTag = labeltext.indexOf( QString::fromUtf8(NATRON_CUSTOM_HTML_TAG_START) );
        if (foundNatronCustomTag == -1) {
            KnobIPtr sublabelKnob = getKnobByName(kNatronOfxParamStringSublabelName);
            if (sublabelKnob) {
                KnobString* sublabelKnobIsString = dynamic_cast<KnobString*>( sublabelKnob.get() );
                if (sublabelKnobIsString) {
                    QString sublabel = QString::fromUtf8( sublabelKnobIsString->getValue(0).c_str() );
                    if ( !sublabel.isEmpty() ) {
                        int fontEndTagFound = labeltext.lastIndexOf( QString::fromUtf8(kFontEndTag) );
                        if (fontEndTagFound == -1) {
                            labeltext.append( QString::fromUtf8(NATRON_CUSTOM_HTML_TAG_START) );
                            labeltext.append( QLatin1Char('(') + sublabel + QLatin1Char(')') );
                            labeltext.append( QString::fromUtf8(NATRON_CUSTOM_HTML_TAG_END) );
                        } else {
                            QString toAppend( QString::fromUtf8(NATRON_CUSTOM_HTML_TAG_START) );
                            toAppend += QLatin1Char('(');
                            toAppend += sublabel;
                            toAppend += QLatin1Char(')');
                            toAppend += QString::fromUtf8(NATRON_CUSTOM_HTML_TAG_END);
                            labeltext.insert(fontEndTagFound, toAppend);
                        }
                        labelKnob->setValue( labeltext.toStdString() );
                    }
                }
            }
        }
    }
}

namespace {
// the key of a name in the index of the names up to letter case: equal keys for the names that StrUtils::iequals() finds
// equal
std::string
lowerCaseKey(const std::string& name,
             const std::locale& locale)
{
    std::string key(name);

    for (char& c : key) {
        c = std::tolower(c, locale);
    }

    return key;
}
} // anonymous namespace

Node::SavedKnobs::SavedKnobs(const Node& node,
                             const std::list<KnobSerializationPtr>& values)
    : _values(&values)
{
    const ProjectBeingLoadedInfo projectInfos = node.getApp()->getProjectBeingLoadedInfo();
    const std::string pluginID = node.getPluginID();
    const int major = node.getMajorVersion();
    const int minor = node.getMinorVersion();
    const std::locale locale;

    _entries.reserve( values.size() );
    for (const KnobSerializationPtr& saved : values) {
        const std::size_t i = _entries.size();
        const std::string& name = saved->getName();
        std::string compatName = name;
        const bool renamed = filterKnobNameCompat(pluginID, major, minor, projectInfos.vMajor, projectInfos.vMinor,
                                                  projectInfos.vRev, &compatName);
        _entries.push_back( Entry{saved, renamed} );
        _byName[name].push_back(i);
        if (renamed) {
            _byCompatName[compatName].push_back(i);
        }
        _byLowerCaseName[lowerCaseKey(name, locale)].push_back(i);
        _position.emplace(saved.get(), i); // (the first: the only one of a case variant, onlyUpToCase())
    }
}

std::vector<KnobSerializationPtr>
Node::SavedKnobs::candidates(const std::string& name,
                             const KnobSerializationPtr& caseVariant) const
{
    std::vector<std::size_t> positions;

    for (const Positions * index : { &_byName, &_byCompatName }) {
        const Positions::const_iterator found = index->find(name);
        if ( found != index->end() ) {
            positions.insert( positions.end(), found->second.begin(), found->second.end() );
        }
    }
    if (caseVariant) {
        const std::unordered_map<const KnobSerialization*, std::size_t>::const_iterator found = _position.find( caseVariant.get() );
        if ( found != _position.end() ) {
            positions.push_back(found->second);
        }
    }
    std::sort( positions.begin(), positions.end() );
    positions.erase( std::unique( positions.begin(), positions.end() ), positions.end() );
    std::vector<KnobSerializationPtr> saved;
    saved.reserve( positions.size() );
    for (std::size_t i : positions) {
        saved.push_back(_entries[i].saved);
    }

    return saved;
}

KnobSerializationPtr
Node::SavedKnobs::onlyUpToCase(const std::string& name,
                               bool* renamed) const
{
    const Positions::const_iterator found = _byLowerCaseName.find( lowerCaseKey( name, std::locale() ) );

    if ( ( found == _byLowerCaseName.end() ) || (found->second.size() != 1) ) {
        return KnobSerializationPtr();
    }
    const Entry& entry = _entries[found->second.front()];
    *renamed = entry.renamed;

    return entry.saved;
}

KnobSerializationPtr
Node::getSavedCaseVariant(const KnobIPtr& knob,
                          const SavedKnobs& knobsValues) const
{
    const std::string& name = knob->getName();

    if ( knobsValues.hasName(name) ) {
        // the exact name

        return KnobSerializationPtr();
    }
    bool renamed = false;
    // none, or two case variants
    const KnobSerializationPtr caseVariant = knobsValues.onlyUpToCase(name, &renamed);
    if ( !caseVariant || (getKnobByNameUpToCase( caseVariant->getName() ) != knob) ) {
        // none, or also the case variant of another knob

        return KnobSerializationPtr();
    }
    if ( renamed || knobsValues.isRenamedTo(name) ) {
        // a saved knob that the filters rename to knob, or the case variant renamed to another knob

        return KnobSerializationPtr();
    }

    return caseVariant;
} // Node::getSavedCaseVariant

KnobIPtr
Node::getKnobOfSavedCaseVariant(const KnobSerializationPtr& saved,
                                const SavedKnobs& knobsValues) const
{
    const KnobIPtr knob = getKnobByNameUpToCase( saved->getName() );

    return ( knob && (getSavedCaseVariant(knob, knobsValues) == saved) ) ? knob : KnobIPtr();
}

KnobIPtr
Node::getKnobByNameUpToCase(const std::string& name) const
{
    KnobIPtr match;

    for (const KnobIPtr& knob : getKnobs()) {
        if ( StrUtils::iequals(knob->getName(), name) ) {
            if (match) {
                return KnobIPtr();
            }
            match = knob;
        }
    }

    return match;
}

bool
Node::isOfxOcioColorSpaceKnob(const KnobString& knob) const
{
    return Natron25OcioRoles::isColorSpaceParam( knob.getName() ) && !knob.isUserKnob() && knob.getIsPersistent() &&
           !knob.isAnimated(0) && dynamic_cast<OfxEffectInstance*>( _imp->effect.get() );
}

// A colorspace parameter of an OpenColorIO plug-in, in a project saved by Natron 2.5 or earlier, that names a role of
// the blender configuration: it gets the colorspace of that role in blender (Project::restoreNatron25OcioColorSpace()),
// before the plug-in instance is created. An animated value is left as it is. So is the value of a node that saved its
// own configuration file (its "OCIO Config File" parameter): that node reads the same file in this version, where the
// roles keep their meaning.
void
Node::restoreNatron25OcioColorSpace(KnobString& knob,
                                    const std::list<KnobSerializationPtr>& knobsValues)
{
    if ( !isOfxOcioColorSpaceKnob(knob) ) {
        return;
    }
    std::string value = knob.getValue();
    if ( !Natron25OcioRoles::blenderRoleColorSpace(value) ) {
        return;
    }
    const AppInstancePtr app = getApp();
    if ( !app || !app->getProject()->isLoadingProjectOlderThan26() ) {
        return;
    }
    for (const KnobSerializationPtr& saved : knobsValues) {
        if ( Natron25OcioRoles::isConfigFileParam( saved->getName() ) ) {
            KnobStringBase* configFile = dynamic_cast<KnobStringBase*>( saved->getKnob().get() );
            if ( configFile && !configFile->getValue().empty() ) {
                return;
            }
        }
    }
    // the node that the user sees: the Read or Write node of a decoder or an encoder
    const NodePtr container = getIOContainer();
    const std::string param = ( container ? container->getFullyQualifiedName() : getFullyQualifiedName() ) + '.' + knob.getName();
    if ( app->getProject()->restoreNatron25OcioColorSpace(param, &value) ) {
        knob.setValue(value, ViewSpec::all(), 0, eValueChangedReasonNatronInternalEdited, nullptr);
    }
}

void
Node::noteLoadedOcioColorSpace(KnobString& knob)
{
    if ( !isOfxOcioColorSpaceKnob(knob) ) {
        return;
    }
    const AppInstancePtr app = getApp();
    if (app) {
        app->getProject()->noteLoadedOcioColorSpace( shared_from_this(), knob.getValue() );
    }
}

void
Node::warnKnobLoadedByCase(const KnobI& knob,
                           const std::string& savedName) const
{
    reportKnobWarning( knob, tr("Warning: parameter \"%1\" loaded as \"%2\".").arg( QString::fromUtf8( savedName.c_str() ),
                                                                                    QString::fromUtf8( knob.getName().c_str() ) ) );
}

bool
Node::loadKnob(const KnobIPtr & knob,
               const NodeSerialization & serialization,
               bool /*updateKnobGui*/)
{
    return loadKnob( knob, serialization.getKnobsValues(), serialization.getPluginMajorVersion(), serialization.getPluginMinorVersion() );
}

bool
Node::loadKnob(const KnobIPtr & knob,
               const std::list<KnobSerializationPtr>& knobsValues,
               int pluginMajorVersion,
               int pluginMinorVersion)
{
    return loadKnob(knob, SavedKnobs(*this, knobsValues), pluginMajorVersion, pluginMinorVersion);
}

bool
Node::loadKnob(const KnobIPtr & knob,
               const SavedKnobs& saved,
               int pluginMajorVersion,
               int pluginMinorVersion)
{

    ///try to find a serialized value for this knob
    const ProjectBeingLoadedInfo projectInfos = getApp()->getProjectBeingLoadedInfo();
    const std::list<KnobSerializationPtr>& knobsValues = saved.values();

    const KnobSerializationPtr caseVariant = getSavedCaseVariant(knob, saved);
    // the serializations of knob, in their saved order: by its name, by its letter case, or by its name before a rename
    const std::vector<KnobSerializationPtr> savesKnob = saved.candidates(knob->getName(), caseVariant);

    KnobChoice* isChoice = dynamic_cast<KnobChoice*>( knob.get() );
    // A menu of a project of Natron 2.5 or older is restored as Natron 2.5 restored it, so that a project of an
    // official release renders as it did: the value stays when the options that the plug-in sets lack the saved option
    // (KnobChoice::setKeepsValueOfMissingOption()), where the option is found again if they have it, and a menu that
    // keeps a missing option (kNatronOfxParamPropChoiceKeepsMissingOption) doesn't append it. That covers the
    // old options of Natron 2.2 and older too, saved by their names of that time, which the conversion
    // (filterKnobChoiceOptionCompat()) doesn't map to an option of the menu. The menu appends a missing option again
    // after this knob; when the load has finished, a menu whose inputs are connected forgets the missing option
    // (Node::forgetSavedChoiceOptions()), so that the project saved again renders the same.
    struct AppendsMissingOptionOff
    {
        KnobChoice* choice = nullptr;
        ~AppendsMissingOptionOff()
        {
            if (choice) {
                choice->setAppendsMissingOptionAtLoad(true);
            }
        }
    } appendsMissingOptionOff;
    const bool olderProject = (projectInfos.vMajor >= 0) &&
                              ( (projectInfos.vMajor < 2) || ( (projectInfos.vMajor == 2) && (projectInfos.vMinor < 6) ) ) &&
                              getApp()->getProject()->isLoadingProject();
    // (not a menu restored by its index, nor a StrChoice param, which Natron 2.5 didn't have, and whose missing option
    // gets the default, as OFX recommends)
    if ( isChoice && olderProject && (isChoice->getOptionRestoration() != KnobChoice::eOptionRestorationIndex) &&
         (isChoice->getOptionRestoration() != KnobChoice::eOptionRestorationExactIDOrDefault) ) {
        isChoice->setKeepsValueOfMissingOption(true);
        _imp->olderProjectChoices.push_back( std::dynamic_pointer_cast<KnobChoice>(knob) );
        if ( isChoice->appendsMissingOptionAtLoad() ) {
            isChoice->setAppendsMissingOptionAtLoad(false);
            appendsMissingOptionOff.choice = isChoice;
        }
    }
    if (isChoice) {

        if (projectInfos.vMajor == 2 && projectInfos.vMinor < 3) {
            // Before Natron 2.3, all dynamic choice parameters for multiplane had a string parameter.
            // The string parameter had the same name as the choice parameter plus "Choice" appended.
            // If we found such a parameter, retrieve the string from it.
            for (NodeSerialization::KnobValues::const_iterator it = knobsValues.begin(); it != knobsValues.end(); ++it) {
                std::string savedChoiceName;
                if (getChoiceOfPre23PlaneHelper(**it, &savedChoiceName).get() != isChoice) {
                    continue;
                }
                KnobStringPtr stringKnob = std::dynamic_pointer_cast<KnobString>( (*it)->getKnob() );
                std::string serializedString = stringKnob->getValue();
                if ((*it)->_version < KNOB_SERIALIZATION_CHANGE_PLANES_SERIALIZATION) {
                    filterKnobChoiceOptionCompat(getPluginID(), getMajorVersion(), getMinorVersion(), projectInfos.vMajor, projectInfos.vMinor, projectInfos.vRev, savedChoiceName, &serializedString);
                }
                // (not appended if it is missing, as in Natron 2.5: see appendsMissingOptionOff)
                isChoice->setActiveEntry( ChoiceOption(serializedString) );
                break;
            }
        }
    }

    bool loaded = false;
    for (std::vector<KnobSerializationPtr>::const_iterator it = savesKnob.begin(); it != savesKnob.end(); ++it) {
        const std::string& serializedName = (*it)->getName();

        // don't load the value if the Knob is not persistent! (it is just the default value in this case)
        ///EDIT: Allow non persistent params to be loaded if we found a valid serialization for them
        //if ( knob->getIsPersistent() ) {
        KnobIPtr serializedKnob = (*it)->getKnob();

        // A view param (an OpenFX view chooser or view pair) saved as an Int param of the same name, its fallback
        // on hosts without view params (e.g. Natron 2.5): the saved value is the view index
        const bool intIntoViewParam = isChoice && (isChoice->getOptionRestoration() == KnobChoice::eOptionRestorationIndex) &&
                                      dynamic_cast<KnobInt*>( serializedKnob.get() ) && ( serializedKnob->getDimension() == knob->getDimension() );

        // A knob might change its type between versions, do not load it
        if ( ( knob->typeName() != serializedKnob->typeName() ) && !intIntoViewParam ) {
            continue;
        }

        // The visibility of the Views parameter of writers is not restored: it follows the format (set
        // by the plug-in) and the file name (refreshViewsSelectorVisibility()). Projects saved by Natron
        // 2.5 or older may have it hidden by mistake (#1312).
        // Nor the one of GPU Rendering: it follows the GPU APIs of this build.
        const bool keepSecret = ( _imp->effect->isWriter() && (knob->getName() == kWriteOIIOParamViewsSelector) ) ||
                                ( knob == _imp->openglRenderingEnabledKnob.lock() );
        const bool wasSecret = knob->getIsSecret();

        // The default of a StrChoice param is an option index: the options may have changed since the project
        // was saved, so it stays the plug-in's default.
        if ( !isChoice || (isChoice->getOptionRestoration() != KnobChoice::eOptionRestorationExactIDOrDefault) ) {
            knob->cloneDefaultValues( serializedKnob.get() );
        }

        if (intIntoViewParam) {
            isChoice->restoreIndices( serializedKnob.get() );
        } else if (isChoice) {
            const TypeExtraData* extraData = (*it)->getExtraData();
            const ChoiceExtraData* choiceData = dynamic_cast<const ChoiceExtraData*>(extraData);
            assert(choiceData);
            if (choiceData) {
                KnobChoice* choiceSerialized = dynamic_cast<KnobChoice*>( serializedKnob.get() );
                assert(choiceSerialized);
                if (choiceSerialized) {
                    std::string optionID = choiceData->_choiceString;
                    // first, try to get the id the easy way ( see choiceMatch() )
                    int id = isChoice->choiceRestorationId(choiceSerialized, optionID);
                    if (id < 0) {
                        // no luck, try the filters, which know the saved name (e.g. "Source_channels" of a
                        // channel selector, which filterKnobNameCompat() may have renamed). A knob that Natron 2.6
                        // or later saved (its serialization version) doesn't get the filters of older projects: a
                        // paste, a preset or a PyPlug loads it outside a project load, where the project version is
                        // unknown (-1, which every filter matches) or that of the last project loaded
                        const bool savedBy26 = ( (*it)->_version >= KNOB_SERIALIZATION_NATRON26 ) &&
                                               ( (projectInfos.vMajor < 2) || ( (projectInfos.vMajor == 2) && (projectInfos.vMinor < 6) ) );
                        filterKnobChoiceOptionCompat(getPluginID(), pluginMajorVersion, pluginMinorVersion,
                                                     savedBy26 ? 2 : projectInfos.vMajor, savedBy26 ? 6 : projectInfos.vMinor,
                                                     savedBy26 ? 0 : projectInfos.vRev, (*it)->getName(), &optionID);
                        id = isChoice->choiceRestorationId(choiceSerialized, optionID);
                    }
                    if ( ( (id < 0) || (isChoice->getEntryID_mt_safe(id) != optionID) ) && !optionID.empty() &&
                         ( (*it)->_version < KNOB_SERIALIZATION_CHANGE_PLANES_SERIALIZATION ) &&
                         (isChoice->getOptionRestoration() == KnobChoice::eOptionRestorationExactIDOrDefault) ) {
                        // Natron 2.2 and older (knob serialization 13 or older) saved the label of the option, also
                        // when the plug-in gave it an enum (kOfxParamPropChoiceEnum): a StrChoice param, which
                        // matches enums only, finds it by its label, if only one option has it, before an enum that
                        // differs from it by letter case only (#2953). Newer files saved the enum: an unknown one gets
                        // the default ("it is recommended that the host use the default value", OFX 1.5 StrChoice
                        // params).
                        const int labelIndex = isChoice->uniqueLabelIndex_mt_safe(optionID);
                        if (labelIndex >= 0) {
                            id = labelIndex;
                        }
                    }
                    isChoice->choiceRestoration(choiceSerialized, optionID, id, choiceData->_dimensionChoiceStrings, choiceData->_keyframeChoiceStrings);
                    //if (id >= 0) {
                    //    choiceData->_choiceString = isChoice->getEntry(id).id;
                    //}
                }
            }
        } else {
            KnobString* isString = dynamic_cast<KnobString*>( knob.get() );
            loadKnobWithCallbackRule(*knob, **it, [&knob, &serializedKnob]() {
                // There is a case where the dimension of a parameter might have changed between versions, e.g: the size
                // parameter of the Blur node was previously a Double1D and has become a Double2D to control both
                // dimensions. For compatibility, we do not load only the first dimension, otherwise the result wouldn't
                // be the same, instead we replicate the last dimension of the serialized knob to all other remaining
                // dimensions to fit the knob's dimensions.
                if ( serializedKnob->getDimension() < knob->getDimension() ) {
                    int nSerDims = serializedKnob->getDimension();
                    for (int i = 0; i < nSerDims; ++i) {
                        knob->cloneAndUpdateGui(serializedKnob.get(), i);
                    }
                    for (int i = nSerDims; i < knob->getDimension(); ++i) {
                        knob->cloneAndUpdateGui(serializedKnob.get(), i, nSerDims - 1);
                    }
                } else {
                    knob->cloneAndUpdateGui( serializedKnob.get() );
                }
            });
            if (isString) {
                restoreNatron25OcioColorSpace(*isString, knobsValues);
                noteLoadedOcioColorSpace(*isString);
            }
            // The interface of an OpenFX custom parameter is the plug-in's: hidden without an interact, the
            // plug-in's kOfxParamPropSecret and kOfxParamPropEnabled with one. Projects saved before custom
            // parameters with an interact were shown saved them all secret and disabled.
            if ( !isString || !isString->isCustomKnob() ) {
                knob->restoreSecretAndEnabled(*serializedKnob);
            }
        }
        // after choiceRestoration() too, which also clones the curves
        knob->dropKeyFramesIfNotAnimating();

        if (keepSecret) {
            knob->setSecret(wasSecret);
        }

        if (knob->getName() == kOfxImageEffectFileParamName) {
            computeFrameRangeForReader( knob.get() );
        }

        //}
        if (*it == caseVariant) {
            warnKnobLoadedByCase(*knob, serializedName);
        }
        loaded = true;
        break;

    }

    // The output components of a writer of Natron 2.0.0 or 2.0.1, before the writers of openfx-io had this choice
    // (openfx-io b84d15f0, in Natron 2.0.2): they wrote the components of the output layer ("Color.RGB"...)
    if ( isChoice && !loaded && _imp->effect->isWriter() && (knob->getName() == "outputComponents") &&
         (projectInfos.vMajor == 2) && (projectInfos.vMinor == 0) && (projectInfos.vRev <= 1) ) {
        for (NodeSerialization::KnobValues::const_iterator it = knobsValues.begin(); it != knobsValues.end(); ++it) {
            if ( !isWriterColorLayerHelper(**it) ) {
                continue;
            }
            std::string layer = std::dynamic_pointer_cast<KnobString>( (*it)->getKnob() )->getValue();
            const std::string::size_type dot = layer.find('.');
            const std::string components = (dot == std::string::npos) ? layer : layer.substr(dot + 1);
            const std::vector<ChoiceOption> options = isChoice->getEntries_mt_safe();
            for (std::size_t i = 0; i < options.size(); ++i) {
                if ( (options[i].id == components) || (options[i].label == components) ) {
                    isChoice->setValue( static_cast<int>(i) );
                    isChoice->setActiveEntry(options[i]);
                    loaded = true;
                    break;
                }
            }
            break;
        }
    }

    return loaded;
} // Node::loadKnob

KnobChoicePtr
Node::getChoiceOfPre23PlaneHelper(const KnobSerialization& saved,
                                  std::string* savedChoiceName) const
{
    const ProjectBeingLoadedInfo projectInfos = getApp()->getProjectBeingLoadedInfo();
    const std::string& name = saved.getName();
    const std::string suffix("Choice");

    if ( (projectInfos.vMajor != 2) || (projectInfos.vMinor >= 3) || (name.size() <= suffix.size()) ||
         (name.compare(name.size() - suffix.size(), suffix.size(), suffix) != 0) ||
         !std::dynamic_pointer_cast<KnobString>( saved.getKnob() ) ) {
        return KnobChoicePtr();
    }
    *savedChoiceName = name.substr(0, name.size() - suffix.size());
    KnobChoicePtr choice = std::dynamic_pointer_cast<KnobChoice>( getKnobByName(*savedChoiceName) );
    std::string newName = *savedChoiceName;
    if ( !choice && filterKnobNameCompat(getPluginID(), getMajorVersion(), getMinorVersion(), projectInfos.vMajor, projectInfos.vMinor, projectInfos.vRev, &newName) ) {
        // renamed since, e.g. Shuffle's "outputChannels", now "outputLayer"
        choice = std::dynamic_pointer_cast<KnobChoice>( getKnobByName(newName) );
    }

    return choice;
}

bool
Node::isWriterColorLayerHelper(const KnobSerialization& saved) const
{
    const ProjectBeingLoadedInfo projectInfos = getApp()->getProjectBeingLoadedInfo();
    KnobStringPtr layer = std::dynamic_pointer_cast<KnobString>( saved.getKnob() );

    if ( !_imp->effect->isWriter() || !layer || (saved.getName() != kNatronOfxParamOutputChannels "Choice") || saved.hasLinksOrExpressions() ) {
        return false;
    }
    std::string plane = layer->getValue();

    // "Color.RGB"... maps to the Color plane
    return filterKnobChoiceOptionCompat(getPluginID(), getMajorVersion(), getMinorVersion(), projectInfos.vMajor, projectInfos.vMinor, projectInfos.vRev, kNatronOfxParamOutputChannels, &plane) &&
           (plane == kNatronColorPlaneID);
}


void
Node::setPagesOrder(const std::list<std::string>& pages)
{
    //re-order the pages
    std::list<KnobIPtr> pagesOrdered;

    for (std::list<std::string>::const_iterator it = pages.begin(); it != pages.end(); ++it) {
        const KnobsVec &knobs = getKnobs();
        for (KnobsVec::const_iterator it2 = knobs.begin(); it2 != knobs.end(); ++it2) {
            if ( (*it2)->getName() == *it ) {
                pagesOrdered.push_back(*it2);
                _imp->effect->removeKnobFromList( it2->get() );
                break;
            }
        }
    }
    int index = 0;
    for (std::list<KnobIPtr>::iterator it =  pagesOrdered.begin(); it != pagesOrdered.end(); ++it, ++index) {
        _imp->effect->insertKnob(index, *it);
    }
}

std::list<std::string>
Node::getPagesOrder() const
{
    const KnobsVec& knobs = getKnobs();
    std::list<std::string> ret;

    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        KnobPage* ispage = dynamic_cast<KnobPage*>( it->get() );
        if (ispage) {
            ret.push_back( ispage->getName() );
        }
    }

    return ret;
}


void
Node::setKnobsAge(U64 newAge)
{
    ////Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    bool changed;
    {
        QWriteLocker l(&_imp->knobsAgeMutex);
        changed = _imp->knobsAge != newAge || !_imp->hash.value();
        if (changed) {
            _imp->knobsAge = newAge;
        }
        // newAge comes from a serialization or from the master node: the next change must give a fresh age (#1124)
        _imp->knobsAgeIsUniqueToSession = false;
    }
    if (changed) {
        Q_EMIT knobsAgeChanged(newAge);
        computeHash();
    }
}

void
Node::incrementKnobsAge_internal()
{
    {
        QWriteLocker l(&_imp->knobsAgeMutex);
        advanceKnobsAge(&_imp->knobsAge, &_imp->knobsAgeIsUniqueToSession);
    }
}

void
Node::incrementKnobsAge()
{
    U64 newAge;
    {
        QWriteLocker l(&_imp->knobsAgeMutex);
        advanceKnobsAge(&_imp->knobsAge, &_imp->knobsAgeIsUniqueToSession);
        newAge = _imp->knobsAge;
    }
    Q_EMIT knobsAgeChanged(newAge);

    computeHash();
}

U64
Node::getKnobsAge() const
{
    QReadLocker l(&_imp->knobsAgeMutex);

    return _imp->knobsAge;
}

U64
Node::getKnobsAge(bool* uniqueToSession) const
{
    QReadLocker l(&_imp->knobsAgeMutex);

    *uniqueToSession = _imp->knobsAgeIsUniqueToSession;

    return _imp->knobsAge;
}

void
Node::setCacheKeys(const std::string& cacheID,
                   U64 knobsAge,
                   U64 valuesDigest)
{
    assert( QThread::currentThread() == qApp->thread() );
    const AppInstancePtr app = getApp();
    if ( app && app->getProject()->isRunningPythonProjectScript() ) {
        // set at the end of the load, once the work that follows the script has changed the knobs ages
        app->getProject()->noteCacheKeysOfPythonProject(shared_from_this(), cacheID, knobsAge, valuesDigest);

        return;
    }
    adoptSavedCacheID(cacheID);
    if ( valuesDigest == getCacheKeysValuesDigest() ) {
        setKnobsAge(knobsAge);
    }
}

void
Node::adoptSavedCacheID(const std::string& cacheID)
{
    assert( QThread::currentThread() == qApp->thread() );
    const AppInstancePtr app = getApp();
    // not the ID of another project (Project::getCacheIDPrefix()), as a .ntp load (initNodeScriptName())
    if ( !cacheID.empty() && ( cacheID != getCacheID() ) && ( !app || app->getProject()->isCacheIDOfProject(cacheID) ) &&
         appPTR->reserveCacheID(cacheID) ) {
        // The images cached under the current ID are removed, as when the node is destroyed, and the ID is then given
        // to no other node of this process (#1848)
        const bool cacheEntriesRemoved = removeAllImagesFromCache(false);
        std::string oldCacheID;
        bool oldReserved;
        {
            QMutexLocker l(&_imp->nameMutex);
            oldCacheID = _imp->cacheID;
            oldReserved = _imp->cacheIDReserved;
            _imp->cacheID = cacheID;
            _imp->cacheIDReserved = true;
        }
        if (oldReserved) {
            appPTR->releaseCacheID(oldCacheID, cacheEntriesRemoved);
        }
    }
}

void
Node::releaseCacheIDForPythonProject()
{
    assert( QThread::currentThread() == qApp->thread() );
    QMutexLocker l(&_imp->nameMutex);
    if (_imp->cacheIDReserved) {
        // made by the script: no image is cached under it, the ID is not retired
        appPTR->releaseCacheID(_imp->cacheID, false);
        _imp->cacheIDReserved = false;
    }
}

void
Node::reserveCacheIDForPythonProject(const std::string& cacheID)
{
    assert( QThread::currentThread() == qApp->thread() );
    const AppInstancePtr app = getApp();
    const ProjectPtr project = app ? app->getProject() : ProjectPtr();
    // as Node::setNameInternal() makes one, with the prefix of the project, which the script may have set after it
    // made the node (App.setProjectCreationTime())
    const std::string baseCacheID = ( project ? project->getCacheIDPrefix() : std::string() ) + getFullyQualifiedName();
    // lock order: nameMutex, then the cacheIDsMutex of AppManager::reserveCacheID() and releaseCacheID(), which take no
    // other lock
    QMutexLocker l(&_imp->nameMutex);
    if (_imp->cacheIDReserved) {
        return;
    }
    std::string id = cacheID;
    // not the ID of another project, as a .ntp load (initNodeScriptName())
    if ( id.empty() || ( project && !project->isCacheIDOfProject(id) ) || !appPTR->reserveCacheID(id) ) {
        id = baseCacheID;
        for (int i = 1; !appPTR->reserveCacheID(id); ++i) {
            id = baseCacheID + std::to_string(i);
        }
    }
    _imp->cacheID = id;
    _imp->cacheIDReserved = true;
}

bool
Node::isRenderingPreview() const
{
    QMutexLocker l(&_imp->computingPreviewMutex);

    return _imp->computingPreview;
}


void
Node::Implementation::abortPreview_blocking(bool allowPreviewRenders)
{
    QMutexLocker l(&computingPreviewMutex);

    // No preview starts while this waits
    previewThreadQuit = true;
    while (computingPreview) {
        computingPreviewCond.wait( l.mutex() );
    }
    // destroyNode() forbids the previews for good (it doesn't hold isBeingDestroyedMutex while it locks
    // computingPreviewMutex, so this lock order is safe)
    bool beingDestroyed;
    {
        QMutexLocker k(&isBeingDestroyedMutex);
        beingDestroyed = isBeingDestroyed;
    }
    previewThreadQuit = !allowPreviewRenders || beingDestroyed;
}

void
Node::forbidPreviews_blocking()
{
    QMutexLocker l(&_imp->computingPreviewMutex);

    ++_imp->previewsForbidden;
    while (_imp->computingPreview) {
        _imp->computingPreviewCond.wait( l.mutex() );
    }
}

void
Node::allowPreviews()
{
    QMutexLocker l(&_imp->computingPreviewMutex);

    assert(_imp->previewsForbidden > 0);
    --_imp->previewsForbidden;
}

bool
Node::Implementation::tryBeginPreview()
{
    QMutexLocker l(&computingPreviewMutex);

    if ( previewThreadQuit || (previewsForbidden > 0) ) {
        return false;
    }
    computingPreview = true;

    return true;
}

void
Node::Implementation::endPreview()
{
    QMutexLocker l(&computingPreviewMutex);

    computingPreview = false;
    computingPreviewCond.wakeAll();
}

bool
Node::areAllProcessingThreadsQuit() const
{
    {
        QMutexLocker locker(&_imp->computingPreviewMutex);
        // A preview could start after this returns if previews were not forbidden
        if (!_imp->previewThreadQuit || _imp->computingPreview) {
            return false;
        }
    }

    //If this effect has a RenderEngine, make sure it is finished
    OutputEffectInstance* isOutput = dynamic_cast<OutputEffectInstance*>( _imp->effect.get() );

    if (isOutput) {
        if ( isOutput->getRenderEngine()->hasThreadsAlive() ) {
            return false;
        }
    }

    TrackerContextPtr trackerContext = getTrackerContext();
    if (trackerContext) {
        if ( !trackerContext->hasTrackerThreadQuit() ) {
            return false;
        }
    }

    return true;
}

void
Node::quitAnyProcessing_non_blocking()
{
    //If this effect has a RenderEngine, make sure it is finished
    OutputEffectInstance* isOutput = dynamic_cast<OutputEffectInstance*>( _imp->effect.get() );

    if (isOutput) {
        isOutput->getRenderEngine()->quitEngine(true);
    }

    TrackerContextPtr trackerContext = getTrackerContext();
    if (trackerContext) {
        trackerContext->quitTrackerThread_non_blocking();
    }

    if ( isRotoPaintingNode() ) {
        NodesList rotopaintNodes;
        getRotoContext()->getRotoPaintTreeNodes(&rotopaintNodes);
        for (NodesList::iterator it = rotopaintNodes.begin(); it != rotopaintNodes.end(); ++it) {
            (*it)->quitAnyProcessing_non_blocking();
        }
    }
}

void
Node::quitAnyProcessing_blocking(bool allowThreadsToRestart)
{
    {
        QMutexLocker k(&_imp->nodeIsDequeuingMutex);
        if (_imp->nodeIsDequeuing) {
            _imp->nodeIsDequeuing = false;

            //Attempt to wake-up  sleeping threads of the thread pool
            _imp->nodeIsDequeuingCond.wakeAll();
        }
    }


    //If this effect has a RenderEngine, make sure it is finished
    // getEffectInstance(), and a reference kept: a watcher thread calls this too (NodeRenderWatcher), while the main
    // thread may destroy the node
    const OutputEffectInstancePtr isOutput = std::dynamic_pointer_cast<OutputEffectInstance>( getEffectInstance() );

    if (isOutput) {
        RenderEnginePtr engine = isOutput->getRenderEngine();
        assert(engine);
        engine->quitEngine(allowThreadsToRestart);
        engine->waitForEngineToQuit_enforce_blocking();
    }

    //Returns when the preview is done computign
    _imp->abortPreview_blocking(allowThreadsToRestart);

    TrackerContextPtr trackerContext = getTrackerContext();
    if (trackerContext) {
        trackerContext->quitTrackerThread_blocking(allowThreadsToRestart);
    }

    if ( isRotoPaintingNode() ) {
        NodesList rotopaintNodes;
        getRotoContext()->getRotoPaintTreeNodes(&rotopaintNodes);
        for (NodesList::iterator it = rotopaintNodes.begin(); it != rotopaintNodes.end(); ++it) {
            (*it)->quitAnyProcessing_blocking(allowThreadsToRestart);
        }
    }
}

void
Node::abortAnyProcessing_non_blocking()
{
    // a reference kept, as in quitAnyProcessing_blocking()
    const OutputEffectInstancePtr isOutput = std::dynamic_pointer_cast<OutputEffectInstance>( getEffectInstance() );

    if (isOutput) {
        isOutput->getRenderEngine()->abortRenderingNoRestart();
    }

    TrackerContextPtr trackerContext = getTrackerContext();
    if (trackerContext) {
        trackerContext->abortTracking();
    }
}

void
Node::abortAnyProcessing_blocking()
{
    // a reference kept, as in quitAnyProcessing_blocking()
    const OutputEffectInstancePtr isOutput = std::dynamic_pointer_cast<OutputEffectInstance>( getEffectInstance() );

    if (isOutput) {
        RenderEnginePtr engine = isOutput->getRenderEngine();
        assert(engine);
        engine->abortRenderingNoRestart();
        engine->waitForAbortToComplete_enforce_blocking();
    }

    TrackerContextPtr trackerContext = getTrackerContext();
    if (trackerContext) {
        trackerContext->abortTracking_blocking();
    }

    _imp->abortPreview_blocking(false);
}

Node::~Node()
{
    destroyNode(true, false);
}



// Whether holder is of a node that was deleted, or of a node inside a deleted Group (see isKnobOfDeletedNode())
static bool
isHolderOfDeletedNode(const KnobHolder* holder)
{
    if (!holder) {
        // a node destroyed (Effect.destroy() in Python) while its parent Group's knobs are still linked to it
        return true;
    }
    NodePtr node;
    if ( const EffectInstance * effect = dynamic_cast<const EffectInstance * >(holder) ) {
        node = effect->getNode();
    } else if ( const TrackMarker * track = dynamic_cast<const TrackMarker * >(holder) ) {
        const TrackerContextPtr context = track->getContext();
        node = context ? context->getNode() : NodePtr();
    }
    while (node) {
        if ( node->isDeleted() ) {
            return true;
        }
        const NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( node->getGroup() );
        node = group ? group->getNode() : NodePtr();
    }

    return false;
}

bool
isKnobOfDeletedNode(const KnobI& knob)
{
    return isHolderOfDeletedNode( knob.getHolder() );
}

bool
isExpressionOfDeletedNode(const KnobI& knob)
{
    return isHolderOfDeletedNode( knob.getExpressionHolder() );
}

bool
isAliasOfAKnobInTheProject(const KnobI& knob)
{
    const KnobIPtr alias = knob.getAliasMaster();

    return alias && !isKnobOfDeletedNode(*alias);
}

AppInstancePtr
Node::getApp() const
{
    return _imp->app.lock();
}

bool
Node::isActivated() const
{
    QMutexLocker l(&_imp->activatedMutex);

    return _imp->activated;
}

bool
Node::isDeleted() const
{
    return _imp->isPartOfProject && _imp->removedFromInputsOutputs && !isActivated();
}

namespace {
// see Node::DeletedNodeChangesAllowed_RAII
thread_local int tDeletedNodeChangesAllowed = 0;
}

Node::DeletedNodeChangesAllowed_RAII::DeletedNodeChangesAllowed_RAII()
{
    ++tDeletedNodeChangesAllowed;
}

Node::DeletedNodeChangesAllowed_RAII::~DeletedNodeChangesAllowed_RAII()
{
    --tDeletedNodeChangesAllowed;
}

namespace {
// see Node::CallbackUsesNode_RAII
thread_local const Node* tNodeOfRunningCallback = nullptr;
}

Node::CallbackUsesNode_RAII::CallbackUsesNode_RAII(const Node* node)
    : _previousNode(tNodeOfRunningCallback)
    , _previousAllowed(tDeletedNodeChangesAllowed)
{
    tNodeOfRunningCallback = node;
    tDeletedNodeChangesAllowed = 0; // user Python: the refusals apply
}

Node::CallbackUsesNode_RAII::~CallbackUsesNode_RAII()
{
    tNodeOfRunningCallback = _previousNode;
    tDeletedNodeChangesAllowed = _previousAllowed;
}

bool
Node::isNodeOfRunningCallback(const Node* node)
{
    if (!node || !tNodeOfRunningCallback) {
        return false;
    }
    // The Group that contains n, or null
    const auto groupNodeOf = [](const Node * n) {
        NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( n->getGroup() );

        return group ? group->getNode() : NodePtr();
    };
    // What is being removed: the callback's node, or the outermost deleted Group that contains it. A Group's
    // deactivate() deactivates its nodes one by one, whose callbacks read the Group and the other nodes in it (e.g.
    // the beforeNodeRemoval callback of a PyPlug), and then runs the Group's own callback, which reads its nodes.
    const Node* removed = tNodeOfRunningCallback;
    for (NodePtr groupNode = groupNodeOf(removed); groupNode && groupNode->isDeleted(); groupNode = groupNodeOf( groupNode.get() )) {
        removed = groupNode.get();
    }
    // node is removed or inside it, at any depth
    for (const Node * n = node; n; ) {
        if (n == removed) {
            return true;
        }
        NodePtr groupNode = groupNodeOf(n);
        n = groupNode.get();
    }

    return false;
}

bool
Node::refuseChangeIfDeleted(const Node* input) const
{
    if (tDeletedNodeChangesAllowed > 0) {
        return false;
    }
    const Node* deleted = isDeleted() ? this : ( ( input && input->isDeleted() ) ? input : 0 );
    if (!deleted) {
        return false;
    }
    const QString message = tr("Node %1 was deleted: the change of %2 is refused.")
                            .arg( QString::fromUtf8( deleted->getScriptName_mt_safe().c_str() ) )
                            .arg( QString::fromUtf8( getScriptName_mt_safe().c_str() ) );
    appPTR->writeToErrorLog_mt_safe( QString::fromUtf8( getFullyQualifiedName().c_str() ), QDateTime::currentDateTime(), message );

    return true;
}

std::string
Node::makeCacheInfo() const
{
    std::size_t ram, disk;

    appPTR->getMemoryStatsForCacheEntryHolder(this, &ram, &disk);
    QString ramSizeStr = printAsRAM( (U64)ram );
    QString diskSizeStr = printAsRAM( (U64)disk );
    std::stringstream ss;
    ss << "<b><font color=\"green\">Cache occupancy:</font></b> RAM: <font color=#c8c8c8>" << ramSizeStr.toStdString() << "</font> / Disk: <font color=#c8c8c8>" << diskSizeStr.toStdString() << "</font>";

    return ss.str();
}

std::string
Node::makeInfoForInput(int inputNumber) const
{
    if ( (inputNumber < -1) || ( inputNumber >= getNInputs() ) ) {
        return "";
    }
    EffectInstancePtr input;
    if (inputNumber != -1) {
        input = _imp->effect->getInput(inputNumber);
        /*if (input) {
            input = input->getNearestNonIdentity( getApp()->getTimeLine()->currentFrame() );
        }*/
    } else {
        input = _imp->effect;
    }

    // An unconnected input of an OFX effect still has the properties that the plug-in reads from its clip (#121)
    OfxClipInstance* unconnectedClip = 0;
    if (!input) {
        OfxEffectInstance* isOfx = dynamic_cast<OfxEffectInstance*>( _imp->effect.get() );
        unconnectedClip = isOfx ? isOfx->getClipCorrespondingToInput(inputNumber) : 0;
        if (!unconnectedClip) {
            return "";
        }
    }


    double time = getApp()->getTimeLine()->currentFrame();
    std::stringstream ss;
    {   // input name
        QString inputName;
        if (inputNumber != -1) {
            inputName = QString::fromUtf8( getInputLabel(inputNumber).c_str() );
        } else {
            inputName = tr("Output");
        }
        ss << "<b><font color=\"orange\">" << tr("%1:").arg(inputName).toStdString() << "</font></b><br />";
    }
    if (unconnectedClip) {
        ss << "<font color=#c8c8c8>" << tr("not connected").toStdString() << "</font><br />";
        ss << "<b>" << tr("Components:").toStdString() << "</b> <font color=#c8c8c8>" << unconnectedClip->getComponents()
           << " (" << tr("unmapped: %1").arg( QString::fromUtf8( unconnectedClip->getUnmappedComponents().c_str() ) ).toStdString() << ")</font><br />";
        ss << "<b>" << tr("BitDepth:").toStdString() << "</b> <font color=#c8c8c8>" << unconnectedClip->getPixelDepth()
           << " (" << tr("unmapped: %1").arg( QString::fromUtf8( unconnectedClip->getUnmappedBitDepth().c_str() ) ).toStdString() << ")</font><br />";
        ss << "<b>" << tr("Alpha premultiplication:").toStdString() << "</b> <font color=#c8c8c8>" << unconnectedClip->getPremult() << "</font><br />";
        // read without the clip preferences lock that setAspectRatio() takes: a stale value is harmless in this panel
        ss << "<b>" << tr("Pixel aspect ratio:").toStdString() << "</b> <font color=#c8c8c8>" << unconnectedClip->getAspectRatio() << "</font><br />";
        ss << "<b>" << tr("Field order:").toStdString() << "</b> <font color=#c8c8c8>" << unconnectedClip->getFieldOrder() << "</font><br />";
        ss << "<b>" << tr("Continuous samples:").toStdString() << "</b> <font color=#c8c8c8>"
           << ( unconnectedClip->getContinuousSamples() ? tr("yes") : tr("no") ).toStdString() << "</font><br />";
        ss << "<b>" << tr("Frame rate:").toStdString() << "</b> <font color=#c8c8c8>" << tr("%1fps").arg( unconnectedClip->getFrameRate() ).toStdString()
           << " (" << tr("unmapped: %1fps").arg( unconnectedClip->getUnmappedFrameRate() ).toStdString() << ")</font><br />";
        double first = 1., last = 1., unmappedFirst = 1., unmappedLast = 1.;
        unconnectedClip->getFrameRange(first, last);
        unconnectedClip->getUnmappedFrameRange(unmappedFirst, unmappedLast);
        ss << "<b>" << tr("Frame range:").toStdString() << "</b> <font color=#c8c8c8>" << first << " - " << last
           << " (" << tr("unmapped: %1 - %2").arg(unmappedFirst).arg(unmappedLast).toStdString() << ")</font><br />";

        return ss.str();
    }
    {   // image format
        ss << "<b>" << tr("Layers:").toStdString() << "</b> <font color=#c8c8c8>";
        std::list<ImagePlaneDesc> availableLayers;
        input->getAvailableLayers(time, ViewIdx(0), -1, &availableLayers); // get the layers in the input's output (thus the -1)!
        std::list<ImagePlaneDesc>::iterator next = availableLayers.begin();
        if ( next != availableLayers.end() ) {
            ++next;
        }
        for (std::list<ImagePlaneDesc>::iterator it = availableLayers.begin(); it != availableLayers.end(); ++it) {

            ss << " "  << it->getPlaneLabel() << '.' << it->getChannelsLabel();
            if ( next != availableLayers.end() ) {
                ss << ", ";
                ++next;
            }
        }
        ss << "</font><br />";
    }
    {
        ImageBitDepthEnum depth = _imp->effect->getBitDepth(inputNumber);
        QString depthStr = tr("unknown");
        switch (depth) {
        case eImageBitDepthByte:
            depthStr = tr("8u");
            break;
        case eImageBitDepthShort:
            depthStr = tr("16u");
            break;
        case eImageBitDepthFloat:
            depthStr = tr("32fp");
            break;
        case eImageBitDepthHalf:
            depthStr = tr("16fp");
        case eImageBitDepthNone:
            break;
        }
        ss << "<b>" << tr("BitDepth:").toStdString() << "</b> <font color=#c8c8c8>" << depthStr.toStdString() << "</font><br />";
    }
    {   // premult
        ImagePremultiplicationEnum premult = input->getPremult();
        QString premultStr = tr("unknown");
        switch (premult) {
        case eImagePremultiplicationOpaque:
            premultStr = tr("opaque");
            break;
        case eImagePremultiplicationPremultiplied:
            premultStr = tr("premultiplied");
            break;
        case eImagePremultiplicationUnPremultiplied:
            premultStr = tr("unpremultiplied");
            break;
        }
        ss << "<b>" << tr("Alpha premultiplication:").toStdString() << "</b> <font color=#c8c8c8>" << premultStr.toStdString() << "</font><br />";
    }
    {
        RectI format = input->getOutputFormat();
        if ( !format.isNull() ) {
            ss << "<b>" << tr("Format (pixels):").toStdString() << "</b> <font color=#c8c8c8>";
            ss << tr("left = %1 bottom = %2 right = %3 top = %4").arg(format.x1).arg(format.y1).arg(format.x2).arg(format.y2).toStdString() << "</font><br />";
        }
    }
    {   // par
        double par = input->getAspectRatio(-1);
        ss << "<b>" << tr("Pixel aspect ratio:").toStdString() << "</b> <font color=#c8c8c8>" << par << "</font><br />";
    }
    {   // fps
        double fps = input->getFrameRate();
        ss << "<b>" << tr("Frame rate:").toStdString() << "</b> <font color=#c8c8c8>" << tr("%1fps").arg(fps).toStdString() << "</font><br />";
    }
    {
        double first = 1., last = 1.;
        input->getFrameRange_public(input->getHash(), &first, &last);
        ss << "<b>" << tr("Frame range:").toStdString() << "</b> <font color=#c8c8c8>" << first << " - " << last << "</font><br />";
    }
    {
        RectD rod;
        bool isProjectFormat;
        StatusEnum stat = input->getRegionOfDefinition_public(input->getHash(),
                                                              time,
                                                              RenderScale::identity, ViewIdx(0), &rod, &isProjectFormat);
        if (stat != eStatusFailed) {
            ss << "<b>" << tr("Region of Definition (at t=%1):").arg(time).toStdString() << "</b> <font color=#c8c8c8>";
            ss << tr("left = %1 bottom = %2 right = %3 top = %4").arg(rod.x1).arg(rod.y1).arg(rod.x2).arg(rod.y2).toStdString() << "</font><br />";
        }
    }

    return ss.str();
} // Node::makeInfoForInput

void
Node::findPluginFormatKnobs()
{
    findPluginFormatKnobs(getKnobs(), true);
}

void
Node::findRightClickMenuKnob(const KnobsVec& knobs)
{
    for (std::size_t i = 0; i < knobs.size(); ++i) {
        if (knobs[i]->getName() == kNatronOfxParamRightClickMenu) {
            KnobIPtr rightClickKnob = knobs[i];
            KnobChoice* isChoice = dynamic_cast<KnobChoice*>( rightClickKnob.get() );
            if (isChoice) {
                QObject::connect( isChoice, SIGNAL(populated()), this, SIGNAL(rightClickMenuKnobPopulated()) );
            }
            break;
        }
    }
}

void
Node::findPluginFormatKnobs(const KnobsVec & knobs,
                            bool loadingSerialization)
{
    ///Try to find a format param and hijack it to handle it ourselves with the project's formats
    KnobIPtr formatKnob;

    for (std::size_t i = 0; i < knobs.size(); ++i) {
        if (knobs[i]->getName() == kNatronParamFormatChoice) {
            formatKnob = knobs[i];
            break;
        }
    }
    if (formatKnob) {
        KnobIPtr formatSize;
        for (std::size_t i = 0; i < knobs.size(); ++i) {
            if (knobs[i]->getName() == kNatronParamFormatSize) {
                formatSize = knobs[i];
                break;
            }
        }
        KnobIPtr formatPar;
        for (std::size_t i = 0; i < knobs.size(); ++i) {
            if (knobs[i]->getName() == kNatronParamFormatPar) {
                formatPar = knobs[i];
                break;
            }
        }
        if (formatSize && formatPar) {
            _imp->pluginFormatKnobs.formatChoice = std::dynamic_pointer_cast<KnobChoice>(formatKnob);
            formatSize->setEvaluateOnChange(false);
            formatPar->setEvaluateOnChange(false);
            formatSize->setSecret(true);
            formatSize->setSecretByDefault(true);
            formatPar->setSecret(true);
            formatPar->setSecretByDefault(true);
            _imp->pluginFormatKnobs.size = std::dynamic_pointer_cast<KnobInt>(formatSize);
            _imp->pluginFormatKnobs.par = std::dynamic_pointer_cast<KnobDouble>(formatPar);

            std::vector<ChoiceOption> formats;
            int defValue;
            getApp()->getProject()->getProjectFormatEntries(&formats, &defValue);
            refreshFormatParamChoice(formats, defValue, loadingSerialization);
        }
    }
}

void
Node::createNodePage(const KnobPagePtr& settingsPage)
{
    KnobBoolPtr hideInputs = AppManager::createKnob<KnobBool>(_imp->effect.get(), tr("Hide inputs"), 1, false);

    hideInputs->setName("hideInputs");
    hideInputs->setDefaultValue(false);
    hideInputs->setAnimationEnabled(false);
    hideInputs->setAddNewLine(false);
    hideInputs->setIsPersistent(true);
    hideInputs->setEvaluateOnChange(false);
    hideInputs->setHintToolTip( tr("When checked, the input arrows of the node in the nodegraph will be hidden") );
    _imp->hideInputs = hideInputs;
    settingsPage->addKnob(hideInputs);


    KnobBoolPtr fCaching = AppManager::createKnob<KnobBool>(_imp->effect.get(), tr("Force caching"), 1, false);
    fCaching->setName("forceCaching");
    fCaching->setDefaultValue(false);
    fCaching->setAnimationEnabled(false);
    fCaching->setAddNewLine(false);
    fCaching->setIsPersistent(true);
    fCaching->setEvaluateOnChange(false);
    fCaching->setHintToolTip( tr("When checked, the output of this node will always be kept in the RAM cache for fast access of already computed "
                                 "images.") );
    _imp->forceCaching = fCaching;
    settingsPage->addKnob(fCaching);

    KnobBoolPtr previewEnabled = AppManager::createKnob<KnobBool>(_imp->effect.get(), tr("Preview"), 1, false);
    assert(previewEnabled);
    previewEnabled->setDefaultValue( makePreviewByDefault() );
    previewEnabled->setName(kEnablePreviewKnobName);
    previewEnabled->setAnimationEnabled(false);
    previewEnabled->setAddNewLine(false);
    previewEnabled->setIsPersistent(false);
    previewEnabled->setEvaluateOnChange(false);
    previewEnabled->setHintToolTip( tr("Whether to show a preview on the node box in the node-graph.") );
    settingsPage->addKnob(previewEnabled);
    _imp->previewEnabledKnob = previewEnabled;

    KnobBoolPtr disableNodeKnob = AppManager::createKnob<KnobBool>(_imp->effect.get(), tr("Disable"), 1, false);
    assert(disableNodeKnob);
    disableNodeKnob->setAnimationEnabled(false);
    disableNodeKnob->setIsMetadataSlave(true);
    disableNodeKnob->setName(kDisableNodeKnobName);
    disableNodeKnob->setAddNewLine(false);
    disableNodeKnob->setHintToolTip( tr("When disabled, this node acts as a pass through.") );
    settingsPage->addKnob(disableNodeKnob);
    _imp->disableNodeKnob = disableNodeKnob;



    KnobBoolPtr useFullScaleImagesWhenRenderScaleUnsupported = AppManager::createKnob<KnobBool>(_imp->effect.get(), tr("Render high def. upstream"), 1, false);
    useFullScaleImagesWhenRenderScaleUnsupported->setAnimationEnabled(false);
    useFullScaleImagesWhenRenderScaleUnsupported->setDefaultValue(false);
    useFullScaleImagesWhenRenderScaleUnsupported->setName("highDefUpstream");
    useFullScaleImagesWhenRenderScaleUnsupported->setHintToolTip( tr("This node does not support rendering images at a scale lower than 1, it "
                                                                     "can only render high definition images. When checked this parameter controls "
                                                                     "whether the rest of the graph upstream should be rendered with a high quality too or at "
                                                                     "the most optimal resolution for the current viewer's viewport. Typically checking this "
                                                                     "means that an image will be slow to be rendered, but once rendered it will stick in the cache "
                                                                     "whichever zoom level you are using on the Viewer, whereas when unchecked it will be much "
                                                                     "faster to render but will have to be recomputed when zooming in/out in the Viewer.") );
    if ( ( isRenderScaleSupportEnabledForPlugin() ) && (getEffectInstance()->supportsRenderScaleMaybe() == EffectInstance::eSupportsYes) ) {
        useFullScaleImagesWhenRenderScaleUnsupported->setSecretByDefault(true);
    }
    settingsPage->addKnob(useFullScaleImagesWhenRenderScaleUnsupported);
    _imp->useFullScaleImagesWhenRenderScaleUnsupported = useFullScaleImagesWhenRenderScaleUnsupported;


    KnobIntPtr lifeTimeKnob = AppManager::createKnob<KnobInt>(_imp->effect.get(), tr("Lifetime Range"), 2, false);
    assert(lifeTimeKnob);
    lifeTimeKnob->setAnimationEnabled(false);
    lifeTimeKnob->setIsMetadataSlave(true);
    lifeTimeKnob->setName(kLifeTimeNodeKnobName);
    lifeTimeKnob->setAddNewLine(false);
    lifeTimeKnob->setHintToolTip( tr("This is the frame range during which the node will be active if Enable Lifetime is checked") );
    settingsPage->addKnob(lifeTimeKnob);
    _imp->lifeTimeKnob = lifeTimeKnob;


    KnobBoolPtr enableLifetimeNodeKnob = AppManager::createKnob<KnobBool>(_imp->effect.get(), tr("Enable Lifetime"), 1, false);
    assert(enableLifetimeNodeKnob);
    enableLifetimeNodeKnob->setAnimationEnabled(false);
    enableLifetimeNodeKnob->setDefaultValue(false);
    enableLifetimeNodeKnob->setIsMetadataSlave(true);
    enableLifetimeNodeKnob->setName(kEnableLifeTimeNodeKnobName);
    enableLifetimeNodeKnob->setHintToolTip( tr("When checked, the node is only active during the specified frame range by the Lifetime Range parameter. "
                                               "Outside of this frame range, it behaves as if the Disable parameter is checked") );
    settingsPage->addKnob(enableLifetimeNodeKnob);
    _imp->enableLifeTimeKnob = enableLifetimeNodeKnob;

    // The plug-in supports a GPU API (GPURender.h): the node-level choice (enableGPURendering, as in Natron 2.5), and the
    // node's GPU API order, which depends only on the plug-in: shown on every computer. The choice is hidden if none of the
    // APIs is in this build: a project saved on another OS keeps it.
    bool anyGPUApi = false;
    bool anyBuiltGPUApi = false;
    if (_imp->plugin) {
        for (GPUApi api : gpuApis()) {
            if ( _imp->plugin->declaresGPUApi(api) ) {
                anyGPUApi = true;
                anyBuiltGPUApi = anyBuiltGPUApi || (api == GPUApi::OpenGL) || appPTR->getGPUBackend(api);
            }
        }
    }
    if (anyGPUApi) {
        KnobChoicePtr openglRenderingKnob = AppManager::createKnob<KnobChoice>(_imp->effect.get(), tr("GPU Rendering"), 1, false);
        assert(openglRenderingKnob);
        openglRenderingKnob->setAnimationEnabled(false);
        {
            std::vector<ChoiceOption> entries;
            entries.push_back(ChoiceOption("Enabled", "", tr("If a plug-in support GPU rendering, prefer rendering using the GPU if possible.").toStdString() ));
            entries.push_back(ChoiceOption("Disabled", "", tr("Disable GPU rendering for all plug-ins.").toStdString()));
            entries.push_back(ChoiceOption("Disabled if background", "", tr("Disable GPU rendering when rendering with NatronRenderer but not in GUI mode.").toStdString()));
            openglRenderingKnob->populateChoices(entries);

        }

        openglRenderingKnob->setName("enableGPURendering");
        openglRenderingKnob->setHintToolTip( tr("Select when to activate GPU rendering for this node. Note that if the GPU Rendering parameter in the Project settings is set to disabled then GPU rendering will not be activated regardless of that value.") );
        // (hidden if none of the APIs is in this build)
        openglRenderingKnob->setSecretByDefault(!anyBuiltGPUApi);
        settingsPage->addKnob(openglRenderingKnob);
        _imp->openglRenderingEnabledKnob = openglRenderingKnob;

        if ( _imp->effect->getKnobByName(kGPUApiOrderKnobName) ) {
            // a parameter of the plug-in has that name: the node has no list of its own
            qDebug() << getScriptName_mt_safe().c_str() << ": the plug-in has a parameter named" << kGPUApiOrderKnobName;
        } else {
            KnobStringPtr orderKnob = AppManager::createKnob<KnobString>(_imp->effect.get(), tr("GPU API Order"), 1, false);
            orderKnob->setName(kGPUApiOrderKnobName);
            orderKnob->setAsGPUApiOrder(GPUApiList::error);
            orderKnob->setAnimationEnabled(false);
            orderKnob->setHintToolTip( tr("The GPU APIs that this node may render with, in the order in which they are tried. "
                                          "Those below CPU are not used: to avoid a GPU API, move it below CPU. "
                                          "A plug-in that can't render on the CPU also uses those below CPU, after the others. "
                                          "In grey: what the plug-in can't render with on this computer. "
                                          "By default, the order of the plug-in in Preferences > Plug-ins, else the one of Preferences > GPU Rendering. "
                                          "Some plug-ins render on the GPU only between nodes that do: a list given here, or to the plug-in, is followed whatever the nodes around.\n"
                                          "In a script, a list such as \"OpenCL,OpenGL,CPU,CUDA,Metal\", or an empty string for the order of the Preferences.") );
            settingsPage->addKnob(orderKnob);
            _imp->gpuApiOrderKnob = orderKnob;
        }
    }


    KnobStringPtr knobChangedCallback = AppManager::createKnob<KnobString>(_imp->effect.get(), tr("After param changed callback"), 1, false);
    knobChangedCallback->setHintToolTip( tr("Name of a Python function to be called at each  "
                                            "parameter change. Either define this function in the Script Editor "
                                            "or in the init.py script or even in the script of a Python group plug-in.\n"
                                            "The signature of the callback is: callback(thisParam, thisNode, thisGroup, app, userEdited) where:\n"
                                            "- thisParam: The parameter which just had its value changed\n"
                                            "- userEdited: A boolean informing whether the change was due to user interaction or "
                                            "because something internally triggered the change.\n"
                                            "- thisNode: The node holding the parameter\n"
                                            "- app: points to the current application instance\n"
                                            "- thisGroup: The group holding thisNode (only if thisNode belongs to a group)") );
    knobChangedCallback->setAnimationEnabled(false);
    knobChangedCallback->setName("onParamChanged");
    settingsPage->addKnob(knobChangedCallback);
    _imp->knobChangedCallback = knobChangedCallback;

    KnobStringPtr inputChangedCallback = AppManager::createKnob<KnobString>(_imp->effect.get(), tr("After input changed callback"), 1, false);
    inputChangedCallback->setHintToolTip( tr("Name of a Python function to be called after "
                                             "an input connection of the node is changed. "
                                             "Either define this function in the Script Editor "
                                             "or in the init.py script or even in the script of a Python group plug-in.\n"
                                             "The signature of the callback is: callback(inputIndex, thisNode, thisGroup, app):\n"
                                             "- inputIndex: the index of the input which changed, you can query the node "
                                             "connected to the input by calling the getInput(...) function.\n"
                                             "- thisNode: The node holding the parameter\n"
                                             "- app: points to the current application instance\n"
                                             "- thisGroup: The group holding thisNode (only if thisNode belongs to a group)") );

    inputChangedCallback->setAnimationEnabled(false);
    inputChangedCallback->setName("onInputChanged");
    settingsPage->addKnob(inputChangedCallback);
    _imp->inputChangedCallback = inputChangedCallback;

    NodeGroup* isGroup = dynamic_cast<NodeGroup*>( _imp->effect.get() );
    if (isGroup) {
        KnobStringPtr onNodeCreated = AppManager::createKnob<KnobString>(_imp->effect.get(), tr("After Node Created"), 1, false);
        onNodeCreated->setName("afterNodeCreated");
        onNodeCreated->setHintToolTip( tr("Name of a Python function to be called each time a node "
                                          "is created in the group. This is called in addition to the After Node Created "
                                          " callback of the project for the group node and all nodes within it (not recursively).\n"
                                          "The boolean variable userEdited is set to True if the node was created "
                                          "by the user or False otherwise (such as when loading a project, or pasting a node).\n"
                                          "The signature of the callback is: callback(thisNode, app, userEdited) where:\n"
                                          "- thisNode: the node which has just been created\n"
                                          "- userEdited: a boolean indicating whether the node was created by user interaction or from "
                                          "a script/project load/copy-paste\n"
                                          "- app: points to the current application instance.") );
        onNodeCreated->setAnimationEnabled(false);
        _imp->nodeCreatedCallback = onNodeCreated;
        settingsPage->addKnob(onNodeCreated);

        KnobStringPtr onNodeDeleted = AppManager::createKnob<KnobString>(_imp->effect.get(), tr("Before Node Removal"), 1, false);
        onNodeDeleted->setName("beforeNodeRemoval");
        onNodeDeleted->setHintToolTip( tr("Add here the name of a Python-defined function that will be called each time a node "
                                          "is about to be deleted. This will be called in addition to the Before Node Removal "
                                          " callback of the project for the group node and all nodes within it (not recursively).\n"
                                          "This function will not be called when the project is closing.\n"
                                          "The signature of the callback is: callback(thisNode, app) where:\n"
                                          "- thisNode: the node about to be deleted\n"
                                          "- app: points to the current application instance.") );
        onNodeDeleted->setAnimationEnabled(false);
        _imp->nodeRemovalCallback = onNodeDeleted;
        settingsPage->addKnob(onNodeDeleted);
    }
    if ( _imp->effect->isWriter() && !getIOContainer() ) {
        KnobStringPtr beforeFrameRender =  AppManager::createKnob<KnobString>(_imp->effect.get(), tr("Before frame render"), 1, false);

        beforeFrameRender->setName("beforeFrameRender");
        beforeFrameRender->setAnimationEnabled(false);
        beforeFrameRender->setHintToolTip( tr("Add here the name of a Python defined function that will be called before rendering "
                                              "any frame.\n "
                                              "The signature of the callback is: callback(frame, thisNode, app) where:\n"
                                              "- frame: the frame to be rendered\n"
                                              "- thisNode: points to the writer node\n"
                                              "- app: points to the current application instance") );
        settingsPage->addKnob(beforeFrameRender);
        _imp->beforeFrameRender = beforeFrameRender;

        KnobStringPtr beforeRender =  AppManager::createKnob<KnobString>(_imp->effect.get(), tr("Before render"), 1, false);
        beforeRender->setName("beforeRender");
        beforeRender->setAnimationEnabled(false);
        beforeRender->setHintToolTip( tr("Add here the name of a Python defined function that will be called once when "
                                         "starting rendering.\n "
                                         "The signature of the callback is: callback(thisNode, app) where:\n"
                                         "- thisNode: points to the writer node\n"
                                         "- app: points to the current application instance") );
        settingsPage->addKnob(beforeRender);
        _imp->beforeRender = beforeRender;

        KnobStringPtr afterFrameRender =  AppManager::createKnob<KnobString>(_imp->effect.get(), tr("After frame render"), 1, false);
        afterFrameRender->setName("afterFrameRender");
        afterFrameRender->setAnimationEnabled(false);
        afterFrameRender->setHintToolTip( tr("Add here the name of a Python defined function that will be called after rendering "
                                             "any frame.\n "
                                             "The signature of the callback is: callback(frame, thisNode, app) where:\n"
                                             "- frame: the frame that has been rendered\n"
                                             "- thisNode: points to the writer node\n"
                                             "- app: points to the current application instance") );
        settingsPage->addKnob(afterFrameRender);
        _imp->afterFrameRender = afterFrameRender;

        KnobStringPtr afterRender =  AppManager::createKnob<KnobString>(_imp->effect.get(), tr("After render"), 1, false);
        afterRender->setName("afterRender");
        afterRender->setAnimationEnabled(false);
        afterRender->setHintToolTip( tr("Add here the name of a Python defined function that will be called once when the rendering "
                                        "is finished.\n "
                                        "The signature of the callback is: callback(aborted, thisNode, app) where:\n"
                                        "- aborted: True if the render ended because it was aborted, False upon completion\n"
                                        "- thisNode: points to the writer node\n"
                                        "- app: points to the current application instance") );
        settingsPage->addKnob(afterRender);
        _imp->afterRender = afterRender;
    }
} // Node::createNodePage

void
Node::createInfoPage()
{
    KnobPagePtr infoPage = AppManager::createKnob<KnobPage>(_imp->effect.get(), tr("Info").toStdString(), 1, false);

    infoPage->setName(NATRON_PARAMETER_PAGE_NAME_INFO);
    _imp->infoPage = infoPage;

    KnobStringPtr nodeInfos = AppManager::createKnob<KnobString>(_imp->effect.get(), std::string(), 1, false);
    nodeInfos->setName("nodeInfos");
    nodeInfos->setAnimationEnabled(false);
    nodeInfos->setIsPersistent(false);
    nodeInfos->setAsMultiLine();
    nodeInfos->setAsCustomHTMLText(true);
    nodeInfos->setEvaluateOnChange(false);
    nodeInfos->setHintToolTip( tr("Input and output information, press Refresh to update them with current values") );
    infoPage->addKnob(nodeInfos);
    _imp->nodeInfos = nodeInfos;


    KnobButtonPtr refreshInfoButton = AppManager::createKnob<KnobButton>(_imp->effect.get(), tr("Refresh Info"), 1, false);
    refreshInfoButton->setName("refreshButton");
    refreshInfoButton->setEvaluateOnChange(false);
    infoPage->addKnob(refreshInfoButton);
    _imp->refreshInfoButton = refreshInfoButton;
}

void
Node::createHostMixKnob(const KnobPagePtr& mainPage)
{
    KnobDoublePtr mixKnob = AppManager::createKnob<KnobDouble>(_imp->effect.get(), tr("Mix"), 1, false);

    mixKnob->setName("hostMix");
    mixKnob->setHintToolTip( tr("Mix between the source image at 0 and the full effect at 1.") );
    mixKnob->setMinimum(0.);
    mixKnob->setMaximum(1.);
    mixKnob->setDefaultValue(1.);
    if (mainPage) {
        mainPage->addKnob(mixKnob);
    }
    _imp->mixWithSource = mixKnob;
}

void
Node::createMaskSelectors(const std::vector<std::pair<bool, bool> >& hasMaskChannelSelector,
                          const std::vector<std::string>& inputLabels,
                          const KnobPagePtr& mainPage,
                          bool addNewLineOnLastMask,
                          KnobIPtr* lastKnobCreated)
{
    assert( hasMaskChannelSelector.size() == inputLabels.size() );

    for (std::size_t i = 0; i < hasMaskChannelSelector.size(); ++i) {
        if (!hasMaskChannelSelector[i].first) {
            continue;
        }


        MaskSelector sel;
        KnobBoolPtr enabled = AppManager::createKnob<KnobBool>(_imp->effect.get(), inputLabels[i], 1, false);

        enabled->setDefaultValue(false, 0);
        enabled->setAddNewLine(false);
        if ( isRequiredMask(i) ) {
            // always on (isMaskEnabled()): the checkbox can't turn off a required mask
            enabled->setDefaultValue(true, 0);
            enabled->setSecret(true);
        }
        if (hasMaskChannelSelector[i].second) {
            std::string enableMaskName(std::string(kEnableMaskKnobName) + "_" + inputLabels[i]);
            enabled->setName(enableMaskName);
            enabled->setHintToolTip( tr("Enable the mask to come from the channel named by the choice parameter on the right. "
                                        "Turning this off will act as though the mask was disconnected.") );
        } else {
            std::string enableMaskName(std::string(kEnableInputKnobName) + "_" + inputLabels[i]);
            enabled->setName(enableMaskName);
            enabled->setHintToolTip( tr("Enable the image to come from the channel named by the choice parameter on the right. "
                                        "Turning this off will act as though the input was disconnected.") );
        }
        enabled->setAnimationEnabled(false);
        if (mainPage) {
            mainPage->addKnob(enabled);
        }


        sel.enabled = enabled;

        KnobChoicePtr channel = AppManager::createKnob<KnobChoice>(_imp->effect.get(), std::string(), 1, false);
        // By default if connected it should be filled with None, Color.R, Color.G, Color.B, Color.A (@see refreshChannelSelectors)
        // (Color.A of an RGBA menu; for other menus, refreshChannelSelectors() selects Color.A by ID, #1685)
        channel->setDefaultValue(kMaskChannelDefaultEntry);
        channel->setAnimationEnabled(false);
        channel->setHintToolTip( tr("Use this channel from the original input to mix the output with the original input. "
                                    "Setting this to None is the same as disconnecting the input.") );
        if (hasMaskChannelSelector[i].second) {
            std::string channelMaskName(std::string(kMaskChannelKnobName) + "_" + inputLabels[i]);
            channel->setName(channelMaskName);
        } else {
            std::string channelMaskName(std::string(kInputChannelKnobName) + "_" + inputLabels[i]);
            channel->setName(channelMaskName);
        }
        sel.channel = channel;
        if (mainPage) {
            mainPage->addKnob(channel);
        }

        //Make sure the first default param in the vector is MaskInvert

        if (!addNewLineOnLastMask) {
            //If there is a MaskInvert parameter, make it on the same line as the Mask channel parameter
            channel->setAddNewLine(false);
        }
        if (!*lastKnobCreated) {
            *lastKnobCreated = enabled;
        }

        _imp->maskSelectors[i] = sel;
    } // for (int i = 0; i < inputsCount; ++i) {
} // Node::createMaskSelectors

KnobPagePtr
Node::getOrCreateMainPage()
{
    const KnobsVec & knobs = _imp->effect->getKnobs();
    KnobPagePtr mainPage;

    for (std::size_t i = 0; i < knobs.size(); ++i) {
        KnobPagePtr p = std::dynamic_pointer_cast<KnobPage>(knobs[i]);
        if ( p && (p->getLabel() != NATRON_PARAMETER_PAGE_NAME_INFO) &&
             (p->getLabel() != NATRON_PARAMETER_PAGE_NAME_EXTRA) ) {
            mainPage = p;
            break;
        }
    }
    if (!mainPage) {
        mainPage = AppManager::createKnob<KnobPage>( _imp->effect.get(), tr("Settings") );
    }

    return mainPage;
}

void
Node::createLabelKnob(const KnobPagePtr& settingsPage,
                      const std::string& label)
{
    KnobStringPtr nodeLabel = AppManager::createKnob<KnobString>(_imp->effect.get(), label, 1, false);

    assert(nodeLabel);
    nodeLabel->setName(kUserLabelKnobName);
    nodeLabel->setAnimationEnabled(false);
    nodeLabel->setEvaluateOnChange(false);
    nodeLabel->setAsMultiLine();
    nodeLabel->setUsesRichText(true);
    nodeLabel->setHintToolTip( tr("This label gets appended to the node name on the node graph.") );
    settingsPage->addKnob(nodeLabel);
    _imp->nodeLabelKnob = nodeLabel;
}

void
Node::findOrCreateChannelEnabled(const KnobPagePtr& mainPage)
{
    //Try to find R,G,B,A parameters on the plug-in, if found, use them, otherwise create them
    static const std::string channelLabels[4] = {kNatronOfxParamProcessRLabel, kNatronOfxParamProcessGLabel, kNatronOfxParamProcessBLabel, kNatronOfxParamProcessALabel};
    static const std::string channelNames[4] = {kNatronOfxParamProcessR, kNatronOfxParamProcessG, kNatronOfxParamProcessB, kNatronOfxParamProcessA};
    static const std::string channelHints[4] = {kNatronOfxParamProcessRHint, kNatronOfxParamProcessGHint, kNatronOfxParamProcessBHint, kNatronOfxParamProcessAHint};
    KnobBoolPtr foundEnabled[4];
    const KnobsVec & knobs = _imp->effect->getKnobs();

    for (int i = 0; i < 4; ++i) {
        KnobBoolPtr enabled;
        for (std::size_t j = 0; j < knobs.size(); ++j) {
            if (knobs[j]->getOriginalName() == channelNames[i]) {
                foundEnabled[i] = std::dynamic_pointer_cast<KnobBool>(knobs[j]);
                break;
            }
        }
    }

    bool foundAll = foundEnabled[0] && foundEnabled[1] && foundEnabled[2] && foundEnabled[3];
    bool isWriter = _imp->effect->isWriter();

    if (foundAll) {
        for (int i = 0; i < 4; ++i) {
            // Writers already have their checkboxes places correctly
            if (!isWriter) {
                if (foundEnabled[i]->getParentKnob() == mainPage) {
                    //foundEnabled[i]->setAddNewLine(i == 3);
                    mainPage->removeKnob( foundEnabled[i].get() );
                    mainPage->insertKnob(i, foundEnabled[i]);
                }
            }
            _imp->enabledChan[i] = foundEnabled[i];
        }
    }

    bool pluginDefaultPref[4];
    _imp->hostChannelSelectorEnabled = _imp->effect->isHostChannelSelectorSupported(&pluginDefaultPref[0], &pluginDefaultPref[1], &pluginDefaultPref[2], &pluginDefaultPref[3]);


    if (_imp->hostChannelSelectorEnabled) {
        if (foundAll) {
            std::cerr << getScriptName_mt_safe() << ": WARNING: property " << kNatronOfxImageEffectPropChannelSelector << " is different of " << kOfxImageComponentNone << " but uses its own checkboxes" << std::endl;
        } else {
            //Create the selectors
            for (int i = 0; i < 4; ++i) {
                foundEnabled[i] =  AppManager::createKnob<KnobBool>(_imp->effect.get(), channelLabels[i], 1, false);
                foundEnabled[i]->setName(channelNames[i]);
                foundEnabled[i]->setAnimationEnabled(false);
                foundEnabled[i]->setAddNewLine(i == 3);
                foundEnabled[i]->setDefaultValue(pluginDefaultPref[i]);
                foundEnabled[i]->setHintToolTip(channelHints[i]);
                mainPage->insertKnob(i, foundEnabled[i]);
                _imp->enabledChan[i] = foundEnabled[i];
            }
            foundAll = true;
        }
    }
    if ( !isWriter && foundAll && !getApp()->isBackground() ) {
        _imp->enabledChan[3].lock()->setAddNewLine(false);
        KnobStringPtr premultWarning = AppManager::createKnob<KnobString>(_imp->effect.get(), std::string(), 1, false);
        premultWarning->setIconLabel("dialog-warning");
        premultWarning->setSecretByDefault(true);
        premultWarning->setAsLabel();
        premultWarning->setEvaluateOnChange(false);
        premultWarning->setIsPersistent(false);
        premultWarning->setHintToolTip( tr("The alpha checkbox is checked and the RGB "
                                           "channels in output are alpha-premultiplied. Any of the unchecked RGB channel "
                                           "may be incorrect because the alpha channel changed but their value did not. "
                                           "To fix this, either check all RGB channels (or uncheck alpha) or unpremultiply the "
                                           "input image first.").toStdString() );
        mainPage->insertKnob(4, premultWarning);
        _imp->premultWarning = premultWarning;
        // the warning depends on whether A is enabled, which the plug-in may change (OFX kOfxParamPropEnabled)
        if ( KnobSignalSlotHandlerPtr alphaHandler = _imp->enabledChan[3].lock()->getSignalSlotHandler() ) {
            QObject::connect( alphaHandler.get(), &KnobSignalSlotHandler::enabledChanged, this, &Node::checkForPremultWarningAndCheckboxes );
        }
    }
} // Node::findOrCreateChannelEnabled

void
Node::createChannelSelectors(const std::vector<std::pair<bool, bool> >& hasMaskChannelSelector,
                             const std::vector<std::string>& inputLabels,
                             const KnobPagePtr& mainPage,
                             KnobIPtr* lastKnobBeforeAdvancedOption)
{
    ///Create input layer selectors
    for (std::size_t i = 0; i < inputLabels.size(); ++i) {
        if (!hasMaskChannelSelector[i].first) {
            _imp->createChannelSelector(i, inputLabels[i], false, mainPage, lastKnobBeforeAdvancedOption);
        }
    }
    ///Create output layer selectors
    _imp->createChannelSelector(-1, "Output", true, mainPage, lastKnobBeforeAdvancedOption);
}

void
Node::initializeDefaultKnobs(bool loadingSerialization)
{
    //Readers and Writers don't have default knobs since these knobs are on the ReadNode/WriteNode itself
    NodePtr ioContainer = getIOContainer();

    //Add the "Node" page
    KnobPagePtr settingsPage = AppManager::createKnob<KnobPage>(_imp->effect.get(), tr(NATRON_PARAMETER_PAGE_NAME_EXTRA), 1, false);
    _imp->nodeSettingsPage = settingsPage;

    //Create the "Label" knob
    Backdrop* isBackdropNode = dynamic_cast<Backdrop*>( _imp->effect.get() );
    QString labelKnobLabel = isBackdropNode ? tr("Name label") : tr("Label");
    createLabelKnob( settingsPage, labelKnobLabel.toStdString() );

    if (isBackdropNode) {
        //backdrops just have a label
        return;
    }


    ///find in all knobs a page param to set this param into
    const KnobsVec & knobs = _imp->effect->getKnobs();

    findPluginFormatKnobs(knobs, loadingSerialization);
    findRightClickMenuKnob(knobs);

    KnobPagePtr mainPage;


    // Scan all inputs to find masks and get inputs labels
    //Pair hasMaskChannelSelector, isMask
    int inputsCount = getNInputs();
    std::vector<std::pair<bool, bool> > hasMaskChannelSelector(inputsCount);
    std::vector<std::string> inputLabels(inputsCount);
    for (int i = 0; i < inputsCount; ++i) {
        inputLabels[i] = _imp->effect->getInputLabel(i);

        assert( i < (int)_imp->inputsComponents.size() );
        bool isMask = _imp->effect->isInputMask(i);
        bool supportsOnlyAlpha = isInputOnlyAlpha(i);

        hasMaskChannelSelector[i].first = false;
        hasMaskChannelSelector[i].second = isMask;

        if ( (isMask || supportsOnlyAlpha) &&
             !_imp->effect->isInputRotoBrush(i) ) {
            hasMaskChannelSelector[i].first = true;
            if (!mainPage) {
                mainPage = getOrCreateMainPage();
            }
        }
    }

    bool requiresLayerShuffle = _imp->effect->getCreateChannelSelectorKnob();

    // Create the Output Layer choice if needed plus input layers selectors
    KnobIPtr lastKnobBeforeAdvancedOption;
    if (requiresLayerShuffle) {
        if (!mainPage) {
            mainPage = getOrCreateMainPage();
        }
        createChannelSelectors(hasMaskChannelSelector, inputLabels, mainPage, &lastKnobBeforeAdvancedOption);
    }

    if (!mainPage) {
        mainPage = getOrCreateMainPage();
    }
    findOrCreateChannelEnabled(mainPage);

    ///Find in the plug-in the Mask/Mix related parameter to re-order them so it is consistent across nodes
    std::vector<std::pair<std::string, KnobIPtr> > foundPluginDefaultKnobsToReorder;
    foundPluginDefaultKnobsToReorder.push_back( std::make_pair( kOfxMaskInvertParamName, KnobIPtr() ) );
    foundPluginDefaultKnobsToReorder.push_back( std::make_pair( kOfxMixParamName, KnobIPtr() ) );

    ///Insert auto-added knobs before mask invert if found
    for (std::size_t i = 0; i < knobs.size(); ++i) {
        for (std::size_t j = 0; j < foundPluginDefaultKnobsToReorder.size(); ++j) {
            if (knobs[i]->getName() == foundPluginDefaultKnobsToReorder[j].first) {
                foundPluginDefaultKnobsToReorder[j].second = knobs[i];
            }
        }
    }


    assert(foundPluginDefaultKnobsToReorder.size() > 0 && foundPluginDefaultKnobsToReorder[0].first == kOfxMaskInvertParamName);

    createMaskSelectors(hasMaskChannelSelector, inputLabels, mainPage, !foundPluginDefaultKnobsToReorder[0].second.get(), &lastKnobBeforeAdvancedOption);


    //Create the host mix if needed
    if ( _imp->effect->isHostMixingEnabled() ) {
        if (!mainPage) {
            mainPage = getOrCreateMainPage();
        }
        createHostMixKnob(mainPage);
    }


    /*
     * Reposition the MaskInvert and Mix parameters declared by the plug-in
     */
    for (std::size_t i = 0; i < foundPluginDefaultKnobsToReorder.size(); ++i) {
        if (foundPluginDefaultKnobsToReorder[i].second) {
            if (!mainPage) {
                mainPage = getOrCreateMainPage();
            }
            if (foundPluginDefaultKnobsToReorder[i].second->getParentKnob() == mainPage) {
                mainPage->removeKnob( foundPluginDefaultKnobsToReorder[i].second.get() );
                mainPage->addKnob(foundPluginDefaultKnobsToReorder[i].second);
            }
        }
    }


    if (lastKnobBeforeAdvancedOption && mainPage) {

        KnobsVec mainPageChildren = mainPage->getChildren();
        int i = 0;
        for (KnobsVec::iterator it = mainPageChildren.begin(); it != mainPageChildren.end(); ++it, ++i) {
            if (*it == lastKnobBeforeAdvancedOption) {
                if (i > 0) {
                    int j = i - 1;
                    KnobsVec::iterator prev = it;
                    --prev;
                    while (j >= 0 && (*prev)->getIsSecret()) {
                        --j;
                        --prev;
                    }

                    if ( j >= 0 && !dynamic_cast<KnobSeparator * >( prev->get() ) ) {
                        KnobSeparatorPtr sep = AppManager::createKnob<KnobSeparator>(_imp->effect.get(), std::string(), 1, false);
                        sep->setName("advancedSep");
                        mainPage->insertKnob(i, sep);
                    }
                }

                break;
            }
        }
    }


    createNodePage(settingsPage);

    NodeGroup* isGroup = dynamic_cast<NodeGroup*>(_imp->effect.get());
    if (!isGroup && !isBackdropNode) {
        createInfoPage();
    }

    if ( _imp->effect->isWriter() && !ioContainer ) {
        //Create a frame step parameter for writers, and control it in OutputSchedulerThread.cpp
        if (!mainPage) {
            mainPage = getOrCreateMainPage();
        }

        KnobButtonPtr renderButton = AppManager::createKnob<KnobButton>(_imp->effect.get(), tr("Render"), 1, false);
        renderButton->setHintToolTip( tr("Starts rendering the specified frame range.") );
        renderButton->setAsRenderButton();
        renderButton->setName(kNatronWriteParamStartRender);
        renderButton->setEvaluateOnChange(false);
        _imp->renderButton = renderButton;
        mainPage->addKnob(renderButton);
        createInfoPage();
    }
} // Node::initializeDefaultKnobs

namespace {
// The script names of OFX parameters (KnobI::setPythonName()) that Python can't use fall back to the parameters' names,
// with one warning per plug-in and parameter in the error log: a name that is not an identifier, a Python keyword, the
// name or the script name of another knob of the node (or of its Read or Write node, otherKnobs), or an attribute of
// the Effect class (a method, such as getParam). Called when the knobs are created, and again by
// declarePythonFields(), after the user knobs of a project are restored or a user knob is added. Returns the script
// names that it rejected.
std::vector<std::string>
checkKnobPythonNames(const KnobsVec& knobs,
                     const KnobsVec& otherKnobs)
{
    std::vector<KnobIPtr> candidates;
    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        if ( (*it)->getPythonName() != (*it)->getName() ) {
            candidates.push_back(*it);
        }
    }
    std::vector<std::string> rejectedNames;
    if ( candidates.empty() ) {
        // most nodes: no Python to call

        return rejectedNames;
    }
    std::vector<std::pair<KnobIPtr, const char*> > rejected;
#ifndef NATRON_RUN_WITHOUT_PYTHON
    PythonGILLocker pgl;
    PyObject* module = PyImport_ImportModule(NATRON_ENGINE_PYTHON_MODULE_NAME);
    PyObject* effectClass = module ? PyObject_GetAttrString(module, "Effect") : NULL;
    Py_XDECREF(module);
    if (!effectClass) {
        PyErr_Clear();
    }
#endif
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const KnobIPtr& knob = candidates[i];
        const std::string& pythonName = knob->getPythonName();
        const char* reason = NULL;
        if ( (NATRON_PYTHON_NAMESPACE::makeNameScriptFriendly(pythonName) != pythonName) ||
             NATRON_PYTHON_NAMESPACE::isKeyword(pythonName) ) {
            reason = "is not a Python identifier";
        }
        for (const KnobsVec * list : { &knobs, &otherKnobs }) {
            for (KnobsVec::const_iterator other = list->begin(); !reason && other != list->end(); ++other) {
                if ( (*other != knob) && ( ( (*other)->getName() == pythonName ) || ( (*other)->getPythonName() == pythonName ) ) ) {
                    reason = "is the name or the script name of another parameter";
                }
            }
        }
#ifndef NATRON_RUN_WITHOUT_PYTHON
        if ( !reason && effectClass && PyObject_HasAttrString( effectClass, pythonName.c_str() ) ) {
            reason = "is an attribute of Effect";
        }
#endif
        if (reason) {
            rejected.push_back( std::make_pair(knob, reason) );
        }
    }
#ifndef NATRON_RUN_WITHOUT_PYTHON
    Py_XDECREF(effectClass);
#endif
    // once per plug-in and parameter: the knobs of each instance are checked. Only the main thread checks them
    // (initializeKnobs(), declarePythonFields()).
    static std::set<std::string> warned;
    for (std::size_t i = 0; i < rejected.size(); ++i) {
        const KnobIPtr& knob = rejected[i].first;
        // the plug-in of the knob: a decoder's or encoder's knobs are also the knobs of its Read or Write node
        const EffectInstance* effect = dynamic_cast<const EffectInstance*>( knob->getHolder() );
        const std::string pluginID = effect ? effect->getPluginID() : std::string();
        if ( warned.insert( pluginID + '/' + knob->getName() ).second ) {
            const std::string message = "warning: " + pluginID + ": the script name \"" + knob->getPythonName() +
                                        "\" of the parameter \"" + knob->getName() + "\" " + rejected[i].second +
                                        " (kOfxParamPropScriptName, ofxParam.h: \"ASCII string unique to all parameters in the plug-in\"): Python uses \"" +
                                        knob->getName() + "\"";
            appPTR->writeToErrorLog_mt_safe( QString::fromUtf8("OpenFX"), QDateTime::currentDateTime(),
                                             QString::fromUtf8( message.c_str() ) );
        }
        rejectedNames.push_back( knob->getPythonName() );
        knob->setPythonName( std::string() );
    }

    return rejectedNames;
} // checkKnobPythonNames
} // anonymous namespace

void
Node::initializeKnobs(bool loadingSerialization)
{
    ////Only called by the main-thread


    KnobChanges_RAII changes( _imp->effect.get() );

    assert( QThread::currentThread() == qApp->thread() );
    assert(!_imp->knobsInitialized);

    ///For groups, declare the plugin knobs after the node knobs because we want to use the Node page
    bool effectIsGroup = getPluginID() == PLUGINID_NATRON_GROUP;

    if (!effectIsGroup) {
        //Initialize plug-in knobs
        _imp->effect->initializeKnobsPublic();
    }

    InitializeKnobsFlag_RAII __isInitializingKnobsFlag__( _imp->effect.get() );

    if ( _imp->effect->getMakeSettingsPanel() ) {
        //initialize default knobs added by Natron
        initializeDefaultKnobs(loadingSerialization);
    }

    if (effectIsGroup) {
        _imp->effect->initializeKnobsPublic();
    }
    // ended while the knobs are still being initialized (__isInitializingKnobsFlag__)
    changes.end();

    checkKnobPythonNames( _imp->effect->getKnobs(), KnobsVec() );

    _imp->knobsInitialized = true;

    Q_EMIT knobsInitialized();
} // initializeKnobs

void
Node::Implementation::createChannelSelector(int inputNb,
                                            const std::string & inputName,
                                            bool isOutput,
                                            const KnobPagePtr& page,
                                            KnobIPtr* lastKnobBeforeAdvancedOption)
{
    ChannelSelector sel;

    KnobChoicePtr layer = AppManager::createKnob<KnobChoice>(effect.get(), isOutput ? tr("Output Layer") : tr("%1 Layer").arg( QString::fromUtf8( inputName.c_str() ) ), 1, false);
    layer->setHostCanAddOptions(isOutput);
    if (!isOutput) {
        layer->setName( inputName + std::string("_") + std::string(kOutputChannelsKnobName) );
    } else {
        layer->setName(kOutputChannelsKnobName);
    }
    if (isOutput) {
        layer->setHintToolTip( tr("Select here the layer onto which the processing should occur.") );
    } else {
        layer->setHintToolTip( tr("Select here the layer that will be used in input by %1.").arg( QString::fromUtf8( inputName.c_str() ) ) );
    }
    layer->setAnimationEnabled(false);
    layer->setSecretByDefault(!isOutput);
    page->addKnob(layer);
    sel.layer = layer;

    if (isOutput) {
        layer->setAddNewLine(false);
        KnobBoolPtr processAllKnob = AppManager::createKnob<KnobBool>(effect.get(), tr(kNodeParamProcessAllLayersLabel), 1, false);
        processAllKnob->setName(kNodeParamProcessAllLayers);
        processAllKnob->setHintToolTip(tr(kNodeParamProcessAllLayersHint));
        processAllKnob->setAnimationEnabled(false);
        processAllKnob->setIsMetadataSlave(true);
        page->addKnob(processAllKnob);

        // If the effect wants by default to render all planes set default value
        if ( isOutput && (effect->isPassThroughForNonRenderedPlanes() == EffectInstance::ePassThroughRenderAllRequestedPlanes) ) {
            processAllKnob->setDefaultValue(true);
            //Hide all other input selectors if choice is All in output
            for (std::map<int, ChannelSelector>::iterator it = channelsSelectors.begin(); it != channelsSelectors.end(); ++it) {
                it->second.layer.lock()->setSecret(true);
            }
        }
        processAllLayersKnob = processAllKnob;
    }


    layer->setDefaultValue(isOutput ? 0 : 1);

    if (!*lastKnobBeforeAdvancedOption) {
        *lastKnobBeforeAdvancedOption = layer;
    }

    channelsSelectors[inputNb] = sel;
} // Node::Implementation::createChannelSelector

int
Node::getFrameStepKnobValue() const
{
    KnobIPtr knob = getKnobByName(kNatronWriteParamFrameStep);
    if (!knob) {
        return 1;
    }
    KnobInt* k = dynamic_cast<KnobInt*>(knob.get());

    if (!k) {
        return 1;
    } else {
        int v = k->getValue();

        return std::max(1, v);
    }
}

bool
Node::handleFormatKnob(KnobI* knob)
{
    KnobChoicePtr choice = _imp->pluginFormatKnobs.formatChoice.lock();

    if (!choice) {
        return false;
    }

    if ( knob != choice.get() ) {
        return false;
    }
    if (choice->getIsSecret()) {
        return true;
    }
    int curIndex = choice->getValue();
    Format f;
    if ( !getApp()->getProject()->getProjectFormatAtIndex(curIndex, &f) ) {
        assert(false);

        return true;
    }

    KnobIntPtr size = _imp->pluginFormatKnobs.size.lock();
    KnobDoublePtr par = _imp->pluginFormatKnobs.par.lock();
    assert(size && par);

    const KnobChanges_RAII changes( _imp->effect.get() );
    size->blockValueChanges();
    size->setValues(f.width(), f.height(), ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    size->unblockValueChanges();
    par->blockValueChanges();
    par->setValue( f.getPixelAspectRatio() );
    par->unblockValueChanges();
    // a blocked change doesn't update whether the values differ from the defaults, which tells whether a project
    // saves them: the size set from the format was not saved, in an .ntp nor in a Python project (#2017)
    size->computeHasModifications();
    par->computeHasModifications();

    return true;
}

void
Node::refreshFormatParamChoice(const std::vector<ChoiceOption>& entries,
                               int defValue,
                               bool loadingProject)
{
    KnobChoicePtr choice = _imp->pluginFormatKnobs.formatChoice.lock();

    if (!choice) {
        return;
    }
    int curIndex = choice->getValue();
    choice->populateChoices(entries);
    const KnobChanges_RAII changes( choice->getHolder() );
    choice->setDefaultValueWithoutApplying(defValue);
    if (!loadingProject) {
        //changedKnob was not called because we are initializing knobs
        handleFormatKnob( choice.get() );
    } else {
        if ( curIndex < (int)entries.size() ) {
            choice->setValue(curIndex);
        }
    }
}

void
Node::refreshPreviewsAfterProjectLoad()
{
    computePreviewImage( getApp()->getTimeLine()->currentFrame() );
    Q_EMIT s_refreshPreviewsAfterProjectLoadRequested();
}


bool
Node::isForceCachingEnabled() const
{
    KnobBoolPtr b = _imp->forceCaching.lock();

    return b ? b->getValue() : false;
}

void
Node::onSetSupportRenderScaleMaybeSet(int support)
{
    if ( (EffectInstance::SupportsEnum)support == EffectInstance::eSupportsYes ) {
        KnobBoolPtr b = _imp->useFullScaleImagesWhenRenderScaleUnsupported.lock();
        if (b) {
            b->setSecretByDefault(true);
            b->setSecret(true);
        }
    }
}

bool
Node::useScaleOneImagesWhenRenderScaleSupportIsDisabled() const
{
    KnobBoolPtr b =  _imp->useFullScaleImagesWhenRenderScaleUnsupported.lock();

    return b ? b->getValue() : false;
}

void
Node::beginEditKnobs()
{
    _imp->effect->beginEditKnobs();
}

void
Node::endEditKnobs()
{
    if (_imp->effect) {
        _imp->effect->endEditKnobs();
    }
}

void
Node::setEffect(const EffectInstancePtr& effect)
{
    ////Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    EffectInstancePtr previous = effect;
    {
        QMutexLocker k(&_imp->effectMutex);
        previous.swap(_imp->effect);
    }
    // the previous effect (none from the only caller, OfxHost) is released here, outside the lock: its destructor may
    // call getEffectInstance()
    previous.reset();
    effect->initializeData();


    NodePtr thisShared = shared_from_this();
    NodePtr ioContainer = _imp->ioContainer.lock();
    if (ioContainer) {
        ReadNode* isReader = dynamic_cast<ReadNode*>( ioContainer->getEffectInstance().get() );
        if (isReader) {
            isReader->setEmbeddedReader(thisShared);
        } else {
            WriteNode* isWriter = dynamic_cast<WriteNode*>( ioContainer->getEffectInstance().get() );
            assert(isWriter);
            if (isWriter) {
                isWriter->setEmbeddedWriter(thisShared);
            }
        }
    }
}

EffectInstancePtr
Node::getEffectInstance() const
{
    // a render thread may read it while the main thread destroys the node (Node::destroyNode())
    QMutexLocker k(&_imp->effectMutex);

    return _imp->effect;
}

/**
 * @brief Returns the effects downstream of root (root included) that are a T for which isFound() is true, in the order
 * of the former recursion
 *     void visit(n) {
 *         if (n is marked) return;
 *         mark n;
 *         if (the effect of n is found) add it to found; else for (output : outputs of n, in order) visit(output);
 *     }
 * without its stack frame per node, which overflowed the stack on every connection in a deep chain (#1950)
 **/
template <typename T, typename IsFound>
static std::list<T*>
findEffectsDownstream(const Node* root,
                      IsFound isFound)
{
    std::list<T*> found;
    std::unordered_set<const Node*> visited;

    visitNodesDepthFirst( root, visited, [&found, &isFound](const Node * node) {
        NodesList outputs;
        T* effect = dynamic_cast<T*>( node->getEffectInstance().get() );
        if ( effect && isFound(effect) ) {
            found.push_back(effect);
        } else {
            node->getOutputsWithGroupRedirection(outputs);
        }

        return outputs;
    } );

    return found;
}

std::list<OutputEffectInstance*>
Node::getConnectedOutputNodes() const
{
    return findEffectsDownstream<OutputEffectInstance>( this, [](const OutputEffectInstance * writer) {
        return writer->isOutput() && !dynamic_cast<const GroupOutput*>(writer);
    } );
}

std::list<ViewerInstance*>
Node::getConnectedViewers() const
{
    return findEffectsDownstream<ViewerInstance>( this, [](const ViewerInstance*) {
        return true;
    } );
}




int
Node::getMajorVersion() const
{
    {
        QMutexLocker k(&_imp->pyPluginInfoMutex);
        if (_imp->pyPlugInfo.isPyPlug) {
            return _imp->pyPlugInfo.pyPlugVersion;
        }
    }
    if (!_imp->plugin) {
        return 0;
    }

    return _imp->plugin->getMajorVersion();
}

int
Node::getMinorVersion() const
{
    ///Thread safe as it never changes
    if (!_imp->plugin) {
        return 0;
    }
    {
        QMutexLocker k(&_imp->pyPluginInfoMutex);
        if ( _imp->pyPlugInfo.isPyPlug ) {
            return 0;
        }
    }

    return _imp->plugin->getMinorVersion();
}




void
Node::clearLastRenderedImage()
{
    EffectInstancePtr effect = getEffectInstance();
    if (!effect) {
        return;
    }

    effect->clearLastRenderedImage();
}

void
Node::unlinkListenerOfDeletedKnob(EffectInstance* listenerEffect,
                                  const KnobIPtr& listener,
                                  const KnobIPtr& knob,
                                  bool recordForActivate)
{
    const KnobChanges_RAII changes(listenerEffect, true);
    // the links that activate() restores (an alias as a whole)
    const bool isAlias = (listener->getAliasMaster() == knob);
    if (isAlias && recordForActivate) {
        _imp->linksRemovedByDeactivate.push_back( Node::Implementation::RemovedLink{ listener, -1, knob, -1 } );
    }
    for (int dim = 0; dim < listener->getDimension(); ++dim) {
        const std::pair<int, KnobIPtr> master = listener->getMaster(dim);
        if (master.second == knob) {
            if (!isAlias && recordForActivate) {
                _imp->linksRemovedByDeactivate.push_back( Node::Implementation::RemovedLink{ listener, dim, knob, master.first } );
            }
            listener->unSlave(dim, true);
        }
        if ( !listener->getExpression(dim).empty() ) {
            listener->setExpressionInvalid( dim, false, tr("Missing node %1 in expression.")
                                            .arg( QString::fromUtf8( getFullyQualifiedName().c_str() ) ).toStdString() );
        }
    }
    // an alias of the knob: unlinked above, with its values, and no longer an alias (which saving would write, with
    // the name of this node)
    if (listener->getAliasMaster() == knob) {
        listener->setKnobAsAliasOfThis(knob, false);
    }
}

/*After this call this node still knows the link to the old inputs/outputs
   but no other node knows this node.*/
void
Node::deactivate(const std::list<NodePtr> & outputsToDisconnect,
                 bool disconnectAll,
                 bool reconnect,
                 bool hideGui,
                 bool triggerRender,
                 bool unslaveKnobs)
{

    if ( !_imp->effect || !isActivated() ) {
        return;
    }
    // the nodes connected to this one may be deleted already (a selection deleted at once)
    const DeletedNodeChangesAllowed_RAII deleting;
    //first tell the gui to clear any persistent message linked to this node
    clearPersistentMessage(false);



    bool beingDestroyed;
    {
        QMutexLocker k(&_imp->isBeingDestroyedMutex);
        beingDestroyed = _imp->isBeingDestroyed;
    }


    ///kill any thread it could have started
    ///Commented-out: If we were to undo the deactivate we don't want all threads to be
    ///exited, just exit them when the effect is really deleted instead
    //quitAnyProcessing();
    if (!beingDestroyed) {
        _imp->effect->abortAnyEvaluation(false /*keepOldestRender*/);
    }

    NodeCollectionPtr parentCol = getGroup();


    if (unslaveKnobs) {
        ///For all knobs that have listeners, invalidate expressions
        _imp->linksRemovedByDeactivate.clear();
        NodeGroup* isParentGroup = dynamic_cast<NodeGroup*>( parentCol.get() );
        KnobsVec  knobs = _imp->effect->getKnobs_mt_safe();
        for (U32 i = 0; i < knobs.size(); ++i) {
            KnobI::ListenerDimsMap listeners;
            knobs[i]->getListeners(listeners);
            for (KnobI::ListenerDimsMap::iterator it = listeners.begin(); it != listeners.end(); ++it) {
                KnobIPtr listener = it->first.lock();
                if (!listener) {
                    continue;
                }
                // (a parameter of a Roto shape has no holder: its expressions are its Roto node's)
                KnobHolder* holder = listener->getExpressionHolder();
                if (!holder) {
                    continue;
                }
                // The parent Group's knobs (e.g. a user parameter that is an alias of a knob of this node) keep their
                // links: undoing the deletion (activate()) gives a working Group back, and the Group's nodes are also
                // deactivated while it is cleared (project reset, quit), when its knobs can't be unlinked. A project
                // load that deletes the node for good unlinks them itself (ProjectPrivate::restoreFromSerialization()).
                if ( ( holder == _imp->effect.get() ) || (holder == isParentGroup) ) {
                    continue;
                }

                EffectInstance* isEffect = dynamic_cast<EffectInstance*>(holder);
                if (!isEffect) {
                    continue;
                }

                NodeCollectionPtr effectParent = isEffect->getNode()->getGroup();
                if (!effectParent) {
                    continue;
                }
                NodeGroup* isEffectParentGroup = dynamic_cast<NodeGroup*>( effectParent.get() );
                if ( isEffectParentGroup && ( isEffectParentGroup == _imp->effect.get() ) ) {
                    continue;
                }

                unlinkListenerOfDeletedKnob(isEffect, listener, knobs[i], /*recordForActivate=*/true);
            }
        }
    }

    ///if the node has 1 non-optional input, attempt to connect the outputs to the input of the current node
    ///this node is the node the outputs should attempt to connect to
    NodePtr inputToConnectTo;
    NodePtr firstOptionalInput;
    int firstNonOptionalInput = -1;
    if (reconnect) {
        bool hasOnlyOneInputConnected = false;

        ///No need to lock guiInputs is only written to by the mainthread
        for (std::size_t i = 0; i < _imp->guiInputs.size(); ++i) {
            NodePtr input = _imp->guiInputs[i].lock();
            if (input) {
                if ( !_imp->effect->isInputOptional(i) ) {
                    if (firstNonOptionalInput == -1) {
                        firstNonOptionalInput = i;
                        hasOnlyOneInputConnected = true;
                    } else {
                        hasOnlyOneInputConnected = false;
                    }
                } else if (!firstOptionalInput) {
                    firstOptionalInput = input;
                    if (hasOnlyOneInputConnected) {
                        hasOnlyOneInputConnected = false;
                    } else {
                        hasOnlyOneInputConnected = true;
                    }
                }
            }
        }

        if (hasOnlyOneInputConnected) {
            if (firstNonOptionalInput != -1) {
                inputToConnectTo = getRealGuiInput(firstNonOptionalInput);
            } else if (firstOptionalInput) {
                inputToConnectTo = firstOptionalInput;
            }
        }
    }
    /*Removing this node from the output of all inputs*/
    _imp->deactivatedState.clear();
    _imp->clonesMadeIndependentByDeactivate.clear();


    std::vector<NodePtr> inputsQueueCopy;


    ///For multi-instances, if we deactivate the main instance without hiding the GUI (the default state of the tracker node)
    ///then don't remove it from outputs of the inputs
    // Each list of outputs follows its own inputs: the render inputs may differ from the GUI inputs while a connection
    // made during a render waits for dequeueActions() (#2586)
    if (hideGui || !_imp->isMultiInstance) {
        for (std::size_t i = 0; i < _imp->guiInputs.size(); ++i) {
            removeFromOutputsOf( _imp->inputs[i].lock(), _imp->guiInputs[i].lock() );
        }
        _imp->removedFromInputsOutputs = true;
    }


    ///For each output node we remember that the output node  had its input number inputNb connected
    ///to this node
    std::vector<std::pair<std::pair<NodePtr, int>, bool> > refused; // the link, and guiInputOnly
    for ( const std::pair<NodePtr, int>& link : getGuiOutputLinks() ) {
        const NodePtr& output = link.first;
        const int inputNb = link.second;
        if (output->getRealGuiInput(inputNb).get() != this) {
            continue; // changed since by a callback run for another link
        }
        const bool isListed = std::find(outputsToDisconnect.begin(), outputsToDisconnect.end(), output) !=
                              outputsToDisconnect.end();
        if (!disconnectAll && !isListed) {
            continue;
        }
        _imp->deactivatedState.push_back( std::make_pair(NodeWPtr(output), inputNb) );
        // The render doesn't read this node yet if it was connected during the render: the end of the render applies
        // the change
        const bool guiInputOnly = output->getRealInput(inputNb).get() != this;

        ///reconnect if inputToConnectTo is not null; if the output refuses it, it isn't left connected to this node
        if ( !inputToConnectTo || !output->replaceInputInternal(inputToConnectTo, inputNb, guiInputOnly) ) {
            output->disconnectInputInternal(inputNb, guiInputOnly);
            if (inputToConnectTo) {
                refused.push_back( std::make_pair(link, guiInputOnly) );
            }
        }
    }
    // An output without multi-resolution refuses an input of another size than its other inputs: if they read this node
    // too, it accepts it now that they have changed
    for (const std::pair<std::pair<NodePtr, int>, bool>& link : refused) {
        ignore_result( link.first.first->replaceInputInternal(inputToConnectTo, link.first.second, link.second) );
    }

    // If the effect was doing OpenGL rendering and had context(s) bound, detach them.
    _imp->effect->dettachAllOpenGLContexts();

    // A deactivated (deleted) node has no editor: the GUI also closes its settings panel, and opens it
    // again (with a new kOfxActionBeginInstanceEdit) if the node is activated again.
    _imp->effect->endEditKnobs();


#if NATRON_VERSION_ENCODED < NATRON_VERSION_ENCODE(3,0,0)
    // In Natron 2, the meta Read node is NOT a Group, hence the internal decoder node is not a child of the Read node.
    // As a result of it, if the user deleted the meta Read node, the internal decoder is node destroyed
    ReadNode* isReader = dynamic_cast<ReadNode*>(_imp->effect.get());
    if (isReader) {
        NodePtr internalDecoder = isReader->getEmbeddedReader();
        if (internalDecoder) {
            internalDecoder->deactivate();
        }
    }
#endif

    ///Free all memory used by the plug-in.

    ///COMMENTED-OUT: Don't do this, the node may still be rendering here since the abort call is not blocking.
    ///_imp->effect->clearPluginMemoryChunks();
    clearLastRenderedImage();

    if (parentCol && !beingDestroyed) {
        parentCol->notifyNodeDeactivated( shared_from_this() );
    }

    if (hideGui && !beingDestroyed) {
        Q_EMIT deactivated(triggerRender);
    }
    {
        QMutexLocker l(&_imp->activatedMutex);
        _imp->activated = false;
    }
    if (parentCol) {
        parentCol->onNodeNameFreed(); // its name may be given to a new node
    }


    ///If the node is a group, deactivate all nodes within the group. The nodes already deactivated
    ///(deleted by the user, but kept for undo) are not remembered, so that activate() leaves them deactivated.
    NodeGroup* isGrp = dynamic_cast<NodeGroup*>( _imp->effect.get() );
    if (isGrp) {
        isGrp->setIsDeactivatingGroup(true);
        _imp->nodesDeactivatedWithGroup.clear();
        NodesList nodes = isGrp->getNodes();
        for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
            if ( (*it)->isActivated() ) {
                _imp->nodesDeactivatedWithGroup.push_back(*it);
                (*it)->deactivate(std::list<NodePtr>(), false, false, true, false);
            }
        }
        isGrp->setIsDeactivatingGroup(false);
    }

    ///If the node has children (i.e it is a multi-instance), deactivate its children
    for (NodesWList::iterator it = _imp->children.begin(); it != _imp->children.end(); ++it) {
        it->lock()->deactivate(std::list<NodePtr>(), false, false, true, false);
    }


    AppInstancePtr app = getApp();
    if ( app && !app->getProject()->isProjectClosing() ) {
        // the callback reads its node, which is out of the graph by now; it can't change it (refusals)
        const CallbackUsesNode_RAII callbackUsesNode(this);
        _imp->runOnNodeDeleteCB();
    }

    deleteNodeVariableToPython( getFullyQualifiedName() );

    // A deleted node of a single-instance OFX plug-in doesn't keep its plug-in instance while it is
    // in the undo history (it is created again by activate()).
    if (!beingDestroyed) {
        OfxEffectInstance* isOfx = dynamic_cast<OfxEffectInstance*>( _imp->effect.get() );
        if (isOfx) {
            isOfx->suspendSingleInstance();
        }
    }
} // deactivate

void
Node::activate(const std::list<NodePtr> & outputsToRestore,
               bool restoreAll,
               bool triggerRender)
{
    ///Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    if ( !_imp->effect || isActivated() ) {
        return;
    }
    // undo restores the inputs and outputs of the node, and of the nodes connected to it, which may be deleted too
    const DeletedNodeChangesAllowed_RAII restoring;

    // Create the plug-in instance of a single-instance OFX plug-in again (see deactivate()), before
    // the inputs and outputs are restored.
    OfxEffectInstance* isOfx = dynamic_cast<OfxEffectInstance*>( _imp->effect.get() );
    if (isOfx) {
        isOfx->resumeSingleInstance();
    }

    ///No need to lock, guiInputs is only written to by the main-thread
    NodePtr thisShared = shared_from_this();

    // For all inputs, reconnect their output to this node, if deactivate() disconnected it: the render outputs of the
    // render inputs, the GUI outputs of the GUI inputs, which differ while a connection made during a render waits for
    // dequeueActions() (#2586). An input that would make a cycle is dropped: while this node was out of the graph, the
    // cycle check of the connections ignored it (isUpstreamOf()), so that a node downstream of it may have been
    // connected upstream of it, e.g. with a script, outside of the undo stack, after this node and the nodes between
    // them were deleted.
    std::vector<std::pair<int, NodePtr> > droppedInputs;
    if (_imp->removedFromInputsOutputs) {
        _imp->removedFromInputsOutputs = false;
        const auto makesCycle = [this](const NodePtr & input) {
            return input && ( ( input.get() == this ) || isUpstreamOf( input.get() ) );
        };
        for (std::size_t i = 0; i < _imp->inputs.size(); ++i) {
            NodePtr input = _imp->inputs[i].lock();
            NodePtr guiInput = _imp->guiInputs[i].lock();
            NodePtr dropped;
            if ( makesCycle(input) ) {
                dropped = input;
                input.reset();
                QMutexLocker l(&_imp->inputsMutex);
                _imp->inputs[i].reset();
            }
            if ( makesCycle(guiInput) ) {
                if (!dropped) {
                    dropped = guiInput;
                }
                guiInput.reset();
                QMutexLocker l(&_imp->inputsMutex);
                _imp->guiInputs[i].reset();
            }
            addToOutputsOf(input, guiInput);
            if (!dropped) {
                continue;
            }
            const QString message = tr("Input %1 (%2) was not restored: it is downstream of this node, and connecting it would make a cycle.")
                                    .arg(i)
                                    .arg( QString::fromUtf8( dropped->getFullyQualifiedName().c_str() ) );
            appPTR->writeToErrorLog_mt_safe( QString::fromUtf8( getFullyQualifiedName().c_str() ), QDateTime::currentDateTime(), message, false, LogEntry::LogEntryColor(), true /*printed*/ );
            std::cerr << getFullyQualifiedName() << ": " << message.toStdString() << std::endl;
            droppedInputs.push_back( std::make_pair( (int)i, dropped ) );
        }
    }


    ///Restore all outputs that was connected to this node
    for (DeactivatedState::iterator it = _imp->deactivatedState.begin();
         it != _imp->deactivatedState.end(); ++it) {
        NodePtr output = it->first.lock();
        if (!output) {
            continue;
        }

        bool restore = false;
        if (restoreAll) {
            restore = true;
        } else {
            for (NodesList::const_iterator found = outputsToRestore.begin(); found != outputsToRestore.end(); ++found) {
                if (*found == output) {
                    restore = true;
                    break;
                }
            }
        }

        if (restore) {
            ///before connecting the outputs to this node, disconnect any link that has been made
            ///between the outputs by the user. This should normally never happen as the undo/redo
            ///stack follow always the same order.
            ignore_result( output->disconnectInput(it->second) );

            ///and connect the output to this node
            ignore_result( output->restoreInput(thisShared, it->second) );
        }
    }

#if NATRON_VERSION_ENCODED < NATRON_VERSION_ENCODE(3,0,0)
    // In Natron 2, the meta Read node is NOT a Group, hence the internal decoder node is not a child of the Read node.
    // As a result of it, if the user deleted the meta Read node, the internal decoder is node destroyed
    ReadNode* isReader = dynamic_cast<ReadNode*>(_imp->effect.get());
    if (isReader) {
        NodePtr internalDecoder = isReader->getEmbeddedReader();
        if (internalDecoder) {
            internalDecoder->activate();
        }
    }
#endif

    {
        QMutexLocker l(&_imp->activatedMutex);
        _imp->activated = true; //< flag it true before notifying the GUI because the gui rely on this flag (especially the Viewer)
    }


    NodeCollectionPtr group = getGroup();
    if (group) {
        group->notifyNodeActivated( shared_from_this() );
    }
    Q_EMIT activated(triggerRender);


    // The clones that deactivate() made independent, without the links of their parameters, which are among those
    // restored below (or by the caller, if it unlinked them itself: NodeUpgradeUndo). Before the links, which a clone
    // doesn't list one by one (onKnobSlaved()).
    {
        NodesWList clones;
        clones.swap(_imp->clonesMadeIndependentByDeactivate);
        for (const NodeWPtr& weakClone : clones) {
            const NodePtr clone = weakClone.lock();
            const EffectInstancePtr cloneEffect = clone ? clone->getEffectInstance() : EffectInstancePtr();
            if (cloneEffect) {
                cloneEffect->slaveAllKnobs(_imp->effect.get(), true);
            }
        }
    }

    // The links of the other nodes that deactivate() removed, unless the knob was linked to another one since (#2450)
    {
        std::vector<Node::Implementation::RemovedLink> links;
        links.swap(_imp->linksRemovedByDeactivate);
        for (const Node::Implementation::RemovedLink& link : links) {
            const KnobIPtr listener = link.listener.lock();
            const KnobIPtr master = link.master.lock();
            if (!listener || !master) {
                continue;
            }
            const KnobChanges_RAII changes( listener->getHolder() );
            if (link.masterDimension == -1) {
                bool free = !listener->getAliasMaster();
                for (int dim = 0; free && dim < listener->getDimension(); ++dim) {
                    free = !listener->getMaster(dim).second;
                }
                if (free) {
                    listener->setKnobAsAliasOfThis(master, true);
                }
            } else if ( (link.dimension < listener->getDimension()) && (link.masterDimension < master->getDimension()) &&
                        !listener->getMaster(link.dimension).second && !listener->getAliasMaster() ) {
                listener->slaveTo(link.dimension, master, link.masterDimension);
            }
        }
    }

    declareAllPythonAttributes();
    getApp()->recheckInvalidExpressions();

    // A dropped input is disconnected as disconnectInput() does: the GUI removes its edge, the effect is told, the hash
    // no longer includes the input (images cached with it must not be used), and the Python inputChanged callback is
    // called, now that the node is in its group and its Python variable is declared again
    for (std::vector<std::pair<int, NodePtr> >::const_iterator it = droppedInputs.begin(); it != droppedInputs.end(); ++it) {
        stopFollowingInputLabelUnlessInput(it->second);
        Q_EMIT inputChanged(it->first);
        beginInputEdition();
        onInputChanged(it->first);
        computeHashAfterInputChange();
        const std::string inputChangedCB = getInputChangedCallback();
        if ( !inputChangedCB.empty() ) {
            _imp->runInputChangedCallback(it->first, inputChangedCB);
        }
        endInputEdition(true);
    }


    ///If the node is a group, activate the nodes within the group that deactivate() deactivated with it
    NodeGroup* isGrp = dynamic_cast<NodeGroup*>( _imp->effect.get() );
    if (isGrp) {
        isGrp->setIsActivatingGroup(true);
        NodesWList nodes;
        nodes.swap(_imp->nodesDeactivatedWithGroup);
        for (NodesWList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
            NodePtr node = it->lock();
            if (node) {
                node->activate(std::list<NodePtr>(), false, false);
            }
        }
        isGrp->setIsActivatingGroup(false);
    }

    ///If the node has children (i.e it is a multi-instance), activate its children
    for (NodesWList::iterator it = _imp->children.begin(); it != _imp->children.end(); ++it) {
        it->lock()->activate(std::list<NodePtr>(), false, false);
    }

    _imp->runOnNodeCreatedCB(true);
} // activate





KnobIPtr
Node::getKnobByName(const std::string & name) const
{
    assert(_imp->knobsInitialized);
    EffectInstancePtr effect = getEffectInstance();
    if (!effect) {
        return KnobIPtr();
    }

    return effect->getKnobByName(name);
}

NATRON_NAMESPACE_ANONYMOUS_ENTER

///output is always RGBA with alpha = 255
template<typename PIX, int maxValue, int srcNComps>
void
renderPreview(const Image & srcImg,
              int *dstWidth,
              int *dstHeight,
              bool convertToSrgb,
              unsigned int* dstPixels)
{
#if defined(DEBUG) && !defined(DEBUG_NAN)
    // Some plugins generate FP exceptions
    boost_adaptbx::floating_point::exception_trapping trap(0);
#endif
    ///recompute it after the rescaling
    const RectI & srcBounds = srcImg.getBounds();
    double yZoomFactor = *dstHeight / (double)srcBounds.height();
    double xZoomFactor = *dstWidth / (double)srcBounds.width();
    double zoomFactor;

    if (xZoomFactor < yZoomFactor) {
        zoomFactor = xZoomFactor;
        *dstHeight = srcBounds.height() * zoomFactor;
    } else {
        zoomFactor = yZoomFactor;
        *dstWidth = srcBounds.width() * zoomFactor;
    }

    Image::ReadAccess acc = srcImg.getReadRights();


    for (int i = 0; i < *dstHeight; ++i) {
        double y = (i - *dstHeight / 2.) / zoomFactor + (srcBounds.y1 + srcBounds.y2) / 2.;
        int yi = std::floor(y + 0.5);
        U32 *dst_pixels = dstPixels + *dstWidth * (*dstHeight - 1 - i);
        const PIX* src_pixels = (const PIX*)acc.pixelAt(srcBounds.x1, yi);
        if (!src_pixels) {
            // out of bounds
            for (int j = 0; j < *dstWidth; ++j) {
#ifndef __NATRON_WIN32__
                dst_pixels[j] = toBGRA(0, 0, 0, 0);
#else
                dst_pixels[j] = toBGRA(0, 0, 0, 255);
#endif
            }
        } else {
            for (int j = 0; j < *dstWidth; ++j) {
                // bilinear interpolation is pointless when downscaling a lot, and this is a preview anyway.
                // just use nearest neighbor
                double x = (j - *dstWidth / 2.) / zoomFactor + (srcBounds.x1 + srcBounds.x2) / 2.;
                int xi = std::floor(x + 0.5) - srcBounds.x1;     // round to nearest
                if ( (xi < 0) || ( xi >= (srcBounds.x2 - srcBounds.x1) ) ) {
#ifndef __NATRON_WIN32__
                    dst_pixels[j] = toBGRA(0, 0, 0, 0);
#else
                    dst_pixels[j] = toBGRA(0, 0, 0, 255);
#endif
                } else {
                    float rFilt = src_pixels[xi * srcNComps] * (1.f / maxValue);
                    float gFilt = srcNComps < 2 ? 0 : src_pixels[xi * srcNComps + 1] * (1.f / maxValue);
                    float bFilt = srcNComps < 3 ? 0 : src_pixels[xi * srcNComps + 2] * (1.f / maxValue);
                    if (srcNComps == 1) {
                        gFilt = bFilt = rFilt;
                    }
                    int r = Color::floatToInt<256>(convertToSrgb ? Color::to_func_srgb(rFilt) : rFilt);
                    int g = Color::floatToInt<256>(convertToSrgb ? Color::to_func_srgb(gFilt) : gFilt);
                    int b = Color::floatToInt<256>(convertToSrgb ? Color::to_func_srgb(bFilt) : bFilt);
                    dst_pixels[j] = toBGRA(r, g, b, 255);
                }
            }
        }
    }
}     // renderPreview

///output is always RGBA with alpha = 255
template<typename PIX, int maxValue>
void
renderPreviewForDepth(const Image & srcImg,
                      int elemCount,
                      int *dstWidth,
                      int *dstHeight,
                      bool convertToSrgb,
                      unsigned int* dstPixels)
{
    switch (elemCount) {
    case 0:

        return;
    case 1:
        renderPreview<PIX, maxValue, 1>(srcImg, dstWidth, dstHeight, convertToSrgb, dstPixels);
        break;
    case 2:
        renderPreview<PIX, maxValue, 2>(srcImg, dstWidth, dstHeight, convertToSrgb, dstPixels);
        break;
    case 3:
        renderPreview<PIX, maxValue, 3>(srcImg, dstWidth, dstHeight, convertToSrgb, dstPixels);
        break;
    case 4:
        renderPreview<PIX, maxValue, 4>(srcImg, dstWidth, dstHeight, convertToSrgb, dstPixels);
        break;
    default:
        break;
    }
}     // renderPreviewForDepth

NATRON_NAMESPACE_ANONYMOUS_EXIT


class ComputingPreviewSetter_RAII
{
    Node::Implementation* _imp;
    const bool _started;

public:
    explicit ComputingPreviewSetter_RAII(Node::Implementation* imp)
        : _imp(imp)
        , _started( imp->tryBeginPreview() )
    {
    }

    ComputingPreviewSetter_RAII(const ComputingPreviewSetter_RAII&) = delete;
    ComputingPreviewSetter_RAII& operator=(const ComputingPreviewSetter_RAII&) = delete;

    ~ComputingPreviewSetter_RAII()
    {
        if (_started) {
            _imp->endPreview();
        }
    }

    bool started() const
    {
        return _started;
    }
};

bool
Node::makePreviewImage(SequenceTime time,
                       int *width,
                       int *height,
                       unsigned int* buf)
{
    assert(_imp->knobsInitialized);


    {
        QMutexLocker k(&_imp->isBeingDestroyedMutex);
        // (or about to be: Effect.destroyLater())
        if (_imp->isBeingDestroyed || _imp->destroyPending) {
            return false;
        }
    }

    ComputingPreviewSetter_RAII computingPreviewRAII( _imp.get() );
    if ( !computingPreviewRAII.started() ) {
        return false;
    }

    RectD rod;
    bool isProjectFormat;
    if (!_imp->effect) {
        return false;
    }
    EffectInstancePtr effect;
    NodeGroup* isGroup = dynamic_cast<NodeGroup*>( _imp->effect.get() );
    if (isGroup) {
        // A group renders through its Output node. A group may have no Output node: the user may
        // have deleted it, or the group is being pasted/duplicated and its sub-graph is not
        // created yet (see #814). There is nothing to preview then.
        NodePtr outputNode = isGroup->getOutputNode(false);
        if (outputNode) {
            effect = outputNode->getEffectInstance();
        }
    } else {
        effect = _imp->effect;
    }
    if (!effect) {
        return false;
    }
    // The node that is actually rendered, and thus the root of the render tree: for a group, its
    // Output node, so that the Output node and the nodes inside the group get the rendering flag,
    // the thread-local render args, the frame requests and the abort info.
    NodePtr rootNode = effect->getNode();
    assert(rootNode);
    U64 nodeHash = rootNode->getHashValue();

    rootNode->clearMessageBeforePreview();

    RenderingFlagSetter flagIsRendering(rootNode);


    {
        AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(true, 0);
        const bool isRenderUserInteraction = true;
        const bool isSequentialRender = false;
        AbortableThread* isAbortable = dynamic_cast<AbortableThread*>( QThread::currentThread() );
        if (isAbortable) {
            isAbortable->setAbortInfo( isRenderUserInteraction, abortInfo, effect );
        }
        ParallelRenderArgsSetter frameRenderArgs( time,
                                                  ViewIdx(0), //< preview only renders view 0 (left)
                                                  isRenderUserInteraction, //<isRenderUserInteraction
                                                  isSequentialRender, //isSequential
                                                  abortInfo, // abort info
                                                  rootNode, // tree root
                                                  0, //texture index
                                                  getApp()->getTimeLine().get(), // timeline
                                                  NodePtr(), //rotoPaint node
                                                  false, // isAnalysis
                                                  true, // isDraft
                                                  RenderStatsPtr() );
        // The preview of an OpenFX effect is a thumbnail render of its output (OFX 1.5.1
        // kOfxImageEffectPropThumbnailRender: "a low-resolution image for use in the host's user interface"); the nodes
        // upstream render the ordinary images of its inputs. The flag is set before the first action of the preview:
        // the region of definition that sizes the preview is the one the plug-in gives in a thumbnail render.
        if ( effect->isOpenFX() ) {
            ParallelRenderArgsPtr rootArgs = effect->getParallelRenderArgsTLS();
            if (rootArgs) {
                rootArgs->isThumbnailRender = true;
            }
        }
        StatusEnum stat = effect->getRegionOfDefinition_public(nodeHash, time, RenderScale::identity, ViewIdx(0), &rod, &isProjectFormat);
        if ( (stat == eStatusFailed) || rod.isNull() ) {
            return false;
        }
        assert( !rod.isNull() );
        double yZoomFactor = (double) * height / (double)rod.height();
        double xZoomFactor = (double) * width / (double)rod.width();
        double closestPowerOf2X = xZoomFactor >= 1 ? 1 : ipow( 2, (int) - std::ceil( std::log(xZoomFactor) / M_LN2 ) );
        double closestPowerOf2Y = yZoomFactor >= 1 ? 1 : ipow( 2, (int) - std::ceil( std::log(yZoomFactor) / M_LN2 ) );
        int closestPowerOf2 = std::max(closestPowerOf2X, closestPowerOf2Y);
        unsigned int mipmapLevel = std::min(std::log( (double)closestPowerOf2 ) / std::log(2.), 5.);

        const RenderScale scale = RenderScale::fromMipmapLevel(mipmapLevel);

        const double par = effect->getAspectRatio(-1);
        const RectI renderWindow = rod.toPixelEnclosing(mipmapLevel, par);

        FrameRequestMap request;
        stat = EffectInstance::computeRequestPass(time, ViewIdx(0), mipmapLevel, rod, rootNode, request);
        if (stat == eStatusFailed) {
            return false;
        }

        frameRenderArgs.updateNodesRequest(request);

        std::list<ImagePlaneDesc> requestedComps;
        ImageBitDepthEnum depth = effect->getBitDepth(-1);
        {
            ImagePlaneDesc plane, pairedPlane;
            effect->getMetadataComponents(-1, &plane, &pairedPlane);
            requestedComps.push_back(plane);
        }


        // Exceptions are caught because the program can run without a preview,
        // but any exception in renderROI is probably fatal.
        std::map<ImagePlaneDesc, ImagePtr> planes;
        try {
            std::unique_ptr<EffectInstance::RenderRoIArgs> renderArgs( new EffectInstance::RenderRoIArgs(time,
                                                                                                         scale,
                                                                                                         mipmapLevel,
                                                                                                         ViewIdx(0), //< preview only renders view 0 (left)
                                                                                                         false,
                                                                                                         renderWindow,
                                                                                                         rod,
                                                                                                         requestedComps, //< preview is always rgb...
                                                                                                         depth,
                                                                                                         false,
                                                                                                         effect.get(),
                                                                                                         eStorageModeRAM /*returnStorage*/,
                                                                                                         time /*callerRenderTime*/) );
            EffectInstance::RenderRoIRetCode retCode;
            retCode = effect->renderRoI(*renderArgs, &planes);
            if (retCode != EffectInstance::eRenderRoIRetCodeOk) {
                return false;
            }
        } catch (...) {
            return false;
        }

        if ( planes.empty() ) {
            return false;
        }

        const ImagePtr& img = planes.begin()->second;
        const ImagePlaneDesc& components = img->getComponents();
        int elemCount = components.getNumComponents();

        ///we convert only when input is Linear.
        //Rec709 and srGB is acceptable for preview
        bool convertToSrgb = getApp()->getDefaultColorSpaceForBitDepth( img->getBitDepth() ) == eViewerColorSpaceLinear;

        switch ( img->getBitDepth() ) {
        case eImageBitDepthByte: {
            renderPreviewForDepth<unsigned char, 255>(*img, elemCount, width, height, convertToSrgb, buf);
            break;
        }
        case eImageBitDepthShort: {
            renderPreviewForDepth<unsigned short, 65535>(*img, elemCount, width, height, convertToSrgb, buf);
            break;
        }
        case eImageBitDepthHalf:
            break;
        case eImageBitDepthFloat: {
            renderPreviewForDepth<float, 1>(*img, elemCount, width, height, convertToSrgb, buf);
            break;
        }
        case eImageBitDepthNone:
            break;
        }
    } // ParallelRenderArgsSetter

    ///Exit of the thread
    appPTR->getAppTLS()->cleanupTLSForThread();

    return true;
} // makePreviewImage

bool
Node::isInputNode() const
{
    EffectInstancePtr effect = getEffectInstance();
    if (!effect) {
        return false;
    }

    return effect->isGenerator() && !effect->isFilter();
}

bool
Node::isOutputNode() const
{
    EffectInstancePtr effect = getEffectInstance();
    if (!effect) {
        return false;
    }

    return effect->isOutput();
}

bool
Node::isOpenFXNode() const
{
    EffectInstancePtr effect = getEffectInstance();
    if (!effect) {
        return false;
    }

    return effect->isOpenFX();
}

bool
Node::isRotoNode() const
{
    ///Runs only in the main thread (checked by getName())

    ///Crude way to distinguish between Rotoscoping and Rotopainting nodes.
    return getPluginID() == PLUGINID_OFX_ROTO;
}

/**
 * @brief Returns true if the node is a rotopaint node
 **/
bool
Node::isRotoPaintingNode() const
{
    EffectInstancePtr effect = getEffectInstance();
    return effect ? effect->isRotoPaintNode() : false;
}

ViewerInstance*
Node::isEffectViewer() const
{
    EffectInstancePtr effect = getEffectInstance();
    return dynamic_cast<ViewerInstance*>( effect.get() );
}

NodeGroup*
Node::isEffectGroup() const
{
    EffectInstancePtr effect = getEffectInstance();
    return dynamic_cast<NodeGroup*>( effect.get() );
}

RotoContextPtr
Node::getRotoContext() const
{
    return _imp->rotoContext;
}

TrackerContextPtr
Node::getTrackerContext() const
{
    return _imp->trackContext;
}

U64
Node::getRotoAge() const
{
    if (_imp->rotoContext) {
        return _imp->rotoContext->getAge();
    }

    RotoDrawableItemPtr item = _imp->paintStroke.lock();
    RotoContextPtr context = item ? item->getContext() : RotoContextPtr();
    if (context) {
        return context->getAge();
    }

    return 0;
}

const KnobsVec &
Node::getKnobs() const
{
    EffectInstancePtr effect = getEffectInstance();
    if (!effect) {
        static const KnobsVec noKnobs;

        return noKnobs;
    }

    return effect->getKnobs();
}

void
Node::setKnobsFrozen(bool frozen)
{
    ///MT-safe from EffectInstance::setKnobsFrozen
    _imp->effect->setKnobsFrozen(frozen);

    QMutexLocker l(&_imp->inputsMutex);
    for (std::size_t i = 0; i < _imp->inputs.size(); ++i) {
        NodePtr input = _imp->inputs[i].lock();
        if (input) {
            input->setKnobsFrozen(frozen);
        }
    }
}

std::string
Node::getPluginIconFilePath() const
{
    if (!_imp->plugin) {
        return std::string();
    }

    {
        QMutexLocker k(&_imp->pyPluginInfoMutex);
        if ( !_imp->pyPlugInfo.pyPlugIconFilePath.empty() ) {
            return _imp->pyPlugInfo.pyPlugIconFilePath;
        }
    }
    return _imp->plugin->getIconFilePath().toStdString();
}

std::string
Node::getPluginID() const
{
    if (!_imp->plugin) {
        return std::string();
    }

    {
        QMutexLocker k(&_imp->pyPluginInfoMutex);
        if ( _imp->pyPlugInfo.isPyPlug ) {
            return _imp->pyPlugInfo.pyPlugID;
        }
    }

    return _imp->plugin->getPluginID().toStdString();
}

std::string
Node::getPluginLabel() const
{
    {
        QMutexLocker k(&_imp->pyPluginInfoMutex);
        if ( !_imp->pyPlugInfo.pyPlugLabel.empty() ) {
            return _imp->pyPlugInfo.pyPlugLabel;
        }
    }

    return _imp->effect->getPluginLabel();
}

std::string
Node::getPluginResourcesPath() const
{
    {
        QMutexLocker k(&_imp->pyPluginInfoMutex);
        if ( !_imp->pyPlugInfo.pluginPythonModule.empty() ) {
            std::size_t foundSlash = _imp->pyPlugInfo.pluginPythonModule.find_last_of("/");
            if (foundSlash != std::string::npos) {
                return _imp->pyPlugInfo.pluginPythonModule.substr(0, foundSlash);
            }
        }
    }

    return _imp->plugin->getResourcesPath().toStdString();
}

std::string
Node::getPluginDescription() const
{
    {
        QMutexLocker k(&_imp->pyPluginInfoMutex);
        if ( _imp->pyPlugInfo.isPyPlug ) {
            return _imp->pyPlugInfo.pyPlugDesc;
        }
    }

    // if this is a Read or Write plugin, return the description from the embedded plugin
    std::string pluginID = getPluginID();
    if (pluginID == PLUGINID_NATRON_READ ||
        pluginID == PLUGINID_NATRON_WRITE) {
        EffectInstancePtr effectInstance = getEffectInstance();
        if ( effectInstance && effectInstance->isReader() ) {
            ReadNode* isReadNode = dynamic_cast<ReadNode*>( effectInstance.get() );

            if (isReadNode) {
                NodePtr subnode = isReadNode->getEmbeddedReader();
                if (subnode) {
                    return subnode->getPluginDescription();
                }
            }
        } else if ( effectInstance && effectInstance->isWriter() ) {
            WriteNode* isWriteNode = dynamic_cast<WriteNode*>( effectInstance.get() );

            if (isWriteNode) {
                NodePtr subnode = isWriteNode->getEmbeddedWriter();
                if (subnode) {
                    return subnode->getPluginDescription();
                }
            }
        }
    }

    return _imp->effect->getPluginDescription();
}

void
Node::getPluginGrouping(std::list<std::string>* grouping) const
{
    {
        QMutexLocker k(&_imp->pyPluginInfoMutex);
        if ( !_imp->pyPlugInfo.pyPlugGrouping.empty() ) {
            *grouping =  _imp->pyPlugInfo.pyPlugGrouping;
            return;
        }
    }
    _imp->effect->getPluginGrouping(grouping);
}

std::string
Node::getPyPlugID() const
{
    return _imp->pyPlugInfo.pyPlugID;
}

std::string
Node::getPyPlugLabel() const
{
    return _imp->pyPlugInfo.pyPlugLabel;
}

std::string
Node::getPyPlugDescription() const
{
    return _imp->pyPlugInfo.pyPlugDesc;
}

void
Node::getPyPlugGrouping(std::list<std::string>* grouping) const
{
    *grouping = _imp->pyPlugInfo.pyPlugGrouping;
}

std::string
Node::getPyPlugGroupingString() const
{
    std::string ret;

    for (const std::string& g : _imp->pyPlugInfo.pyPlugGrouping) {
        if ( !ret.empty() ) {
            ret += '/';
        }
        ret += g;
    }

    return ret;
}


std::string
Node::getPyPlugIconFilePath() const
{
    return _imp->pyPlugInfo.pyPlugIconFilePath;
}

int
Node::getPyPlugMajorVersion() const
{
    return _imp->pyPlugInfo.pyPlugVersion;
}

bool
Node::makePreviewByDefault() const
{
    EffectInstancePtr effect = getEffectInstance();
    if (!effect) {
        return false;
    }

    return effect->makePreviewByDefault();
}

void
Node::togglePreview()
{
    ///MT-safe from Knob
    assert(_imp->knobsInitialized);
    KnobBoolPtr b = _imp->previewEnabledKnob.lock();
    if (!b) {
        return;
    }
    b->setValue( !b->getValue() );
}

bool
Node::isPreviewEnabled() const
{
    ///MT-safe from EffectInstance
    if (!_imp->knobsInitialized) {
        qDebug() << "Node::isPreviewEnabled(): knobs not initialized (including previewEnabledKnob)";
    }
    KnobBoolPtr b = _imp->previewEnabledKnob.lock();
    if (!b) {
        return false;
    }

    return b->getValue();
}

bool
Node::aborted() const
{
    EffectInstancePtr effect = getEffectInstance();
    if (!effect) {
        return true;
    }

    return effect->aborted();
}

bool
Node::message(MessageTypeEnum type,
              const std::string & content) const
{
    EffectInstancePtr effect = getEffectInstance();
    if (type == eMessageTypeQuestion) {
        return question(content) == eStandardButtonYes;
    }

    ///If the node was aborted, don't transmit any message because we could cause a deadlock
    if ( !effect || effect->aborted() || (!_imp->nodeCreated && _imp->wasCreatedSilently)) {
        std::cerr << getScriptName_mt_safe() << " message: " << content << std::endl;
        return false;
    }

    // See https://github.com/MrKepzie/Natron/issues/1313
    // Messages posted from a separate thread should be logged and not show a pop-up. So are those posted on the main
    // thread while it has an OpenGL context (OpenGLFrameLease::messageMustBeLogged()).
    if ( OpenGLFrameLease::messageMustBeLogged() ) {

        LogEntry::LogEntryColor c;
        if (getColor(&c.r, &c.g, &c.b)) {
            c.colorSet = true;
        }
        appPTR->writeToErrorLog_mt_safe(QString::fromUtf8( getLabel_mt_safe().c_str() ), QDateTime::currentDateTime(), QString::fromUtf8( content.c_str() ), false, c);
        if (type == eMessageTypeError) {
            appPTR->showErrorLog();
        }
        return true;
    }

    NodePtr ioContainer = getIOContainer();
    if (ioContainer) {
        ioContainer->message(type, content);
        return true;
    }
    // Some nodes may be hidden from the user but may still report errors (such that the group is in fact hidden to the user)
    if ( !isPartOfProject() && getGroup() ) {
        NodeGroup* isGroup = dynamic_cast<NodeGroup*>( getGroup().get() );
        if (isGroup) {
            isGroup->message(type, content);
        }
    }

    switch (type) {
    case eMessageTypeInfo:
        Dialogs::informationDialog(getLabel_mt_safe(), content);

        return true;
    case eMessageTypeWarning:
        Dialogs::warningDialog(getLabel_mt_safe(), content);

        return true;
    case eMessageTypeError:
        Dialogs::errorDialog(getLabel_mt_safe(), content);

        return true;
    case eMessageTypeQuestion: // handled by question()
    default:

        return false;
    }
}

StandardButtonEnum
Node::question(const std::string & content) const
{
    EffectInstancePtr effect = getEffectInstance();
    // Only the user may answer: whenever nobody is asked, return eStandardButtonNoButton, never a reply
    // (OFX: "It is an error to post a question message if the plugin is not in an interactive session").

    ///If the node was aborted, don't transmit any message because we could cause a deadlock
    if ( !effect || effect->aborted() || (!_imp->nodeCreated && _imp->wasCreatedSilently) ) {
        std::cerr << getScriptName_mt_safe() << " question (not asked): " << content << std::endl;

        return eStandardButtonNoButton;
    }

    // As for the other messages, a question from a separate thread (e.g. a render thread), or posted on the main thread
    // while it has an OpenGL context (OpenGLFrameLease::messageMustBeLogged()), is not shown in a dialog (see
    // https://github.com/MrKepzie/Natron/issues/1313): it is logged, and not answered.
    if ( OpenGLFrameLease::messageMustBeLogged() ) {
        LogEntry::LogEntryColor c;
        if ( getColor(&c.r, &c.g, &c.b) ) {
            c.colorSet = true;
        }
        appPTR->writeToErrorLog_mt_safe(QString::fromUtf8( getLabel_mt_safe().c_str() ), QDateTime::currentDateTime(),
                                        tr("Question not asked (posted from a thread other than the main thread, or with an OpenGL context): %1").arg( QString::fromUtf8( content.c_str() ) ),
                                        false, c);

        return eStandardButtonNoButton;
    }

    // the user is asked through the Read/Write container node: its answer is the answer
    NodePtr ioContainer = getIOContainer();
    if (ioContainer) {
        return ioContainer->question(content);
    }
    // Some nodes may be hidden from the user but may still report errors (such that the group is in fact hidden to the user)
    if ( !isPartOfProject() && getGroup() ) {
        NodeGroup* isGroup = dynamic_cast<NodeGroup*>( getGroup().get() );
        if (isGroup) {
            return isGroup->question(content);
        }
    }

    // no interactive session (NatronRenderer, natron-python): nobody can answer
    if ( appPTR->isBackground() ) {
        std::cerr << getScriptName_mt_safe() << " question (not asked, no interactive session): " << content << std::endl;

        return eStandardButtonNoButton;
    }

    return Dialogs::questionDialog(getLabel_mt_safe(), content, false) == eStandardButtonYes ? eStandardButtonYes : eStandardButtonNo;
}

// the type of a message, as the background mode prints it
static const char*
messageTypeName(MessageTypeEnum type)
{
    switch (type) {
    case eMessageTypeInfo:

        return "info";
    case eMessageTypeError:

        return "error";
    case eMessageTypeWarning:

        return "warning";
    case eMessageTypeQuestion:

        return "question";
    }

    return "message";
}

void
Node::setPersistentMessage(MessageTypeEnum type,
                           const std::string & content)
{
    setPersistentMessageFrom(getMessageOrigin(), type, content);
}

Node::MessageOriginEnum
Node::getMessageOrigin() const
{
    // a decoder or encoder has no render args in an action before its render (e.g. the region of definition): those of its
    // Read or Write node
    const NodePtr container = getIOContainer();
    const EffectInstancePtr effects[2] = { _imp->effect, container ? container->getEffectInstance() : EffectInstancePtr() };
    const bool isMainThread = QThread::currentThread() == qApp->thread();

    for (const EffectInstancePtr& effect : effects) {
        const ParallelRenderArgsPtr args = effect ? effect->getParallelRenderArgsTLS() : ParallelRenderArgsPtr();
        if (!args) {
            continue;
        }
        // as EffectInstance::onKnobValueChanged_public() sets them (a tracker's are on another thread)
        if ( isMainThread && args->isAnalysis && args->treeRoot && ( (args->treeRoot.get() == this) || (args->treeRoot == container) ) ) {
            return eMessageOriginParamChange;
        }
        // (a playback is sequential too)
        const bool isPlayback = args->treeRoot && args->treeRoot->isEffectViewer();

        return (args->isSequentialRender && !isPlayback) ? eMessageOriginRenderToDisk : eMessageOriginShown;
    }
    // The start and the end of the render of a movie. Natron may set an error there itself (an unlicensed plug-in), and the
    // next render only clears an error of this origin.
    if (!isMainThread && _imp->effect && _imp->effect->isDiskRenderInProgress()) {
        return eMessageOriginRenderToDisk;
    }

    return eMessageOriginShown;
}

void
Node::setPersistentMessageFrom(MessageOriginEnum origin,
                               MessageTypeEnum type,
                               const std::string & content)
{
    if ( (!_imp->nodeCreated && _imp->wasCreatedSilently) || _imp->isDetachedFromIOContainer() ) {
        std::cerr << getScriptName_mt_safe() << " message: " << content << std::endl;
        return;
    }

    if ( !appPTR->isBackground() ) {
        //if the message is just an information, display a popup instead.
        NodePtr ioContainer = getIOContainer();
        if (ioContainer) {
            ioContainer->setPersistentMessageFrom(origin, type, content);

            return;
        }
        // Some nodes may be hidden from the user but may still report errors (such that the group is in fact hidden to the user)
        if ( !isPartOfProject() && getGroup() ) {
            NodeGroup* isGroup = dynamic_cast<NodeGroup*>( getGroup().get() );
            if (isGroup) {
                isGroup->getNode()->setPersistentMessageFrom(origin, type, content);
            }
        }

        if (type == eMessageTypeInfo) {
            message(type, content);

            return;
        }

        {
            QMutexLocker k(&_imp->persistentMessageMutex);
            QString mess = QString::fromUtf8( content.c_str() );
            const bool keepsError = _imp->hasErrorOfRenderToDisk();
            if (mess == _imp->persistentMessage) {
                if (!keepsError) {
                    _imp->persistentMessageOrigin = origin;
                }

                return;
            }
            const bool isErrorOfRenderToDisk = (origin == eMessageOriginRenderToDisk) && (type == eMessageTypeError);
            if ( keepsError && !isErrorOfRenderToDisk && (origin != eMessageOriginParamChange) ) {
                return;
            }
            _imp->persistentMessageOrigin = origin;
            _imp->persistentMessageType = (int)type;
            _imp->persistentMessage = mess;
            _imp->persistentMessageStamp = nextPersistentMessageStamp();
        }
        Q_EMIT persistentMessageChanged();
    } else {
        // nothing shows the message on the node: name the node, as the user sees it (#2067)
        const Node* node = this;
        // the Read or Write node, rather than its decoder or encoder
        const NodePtr ioContainer = getIOContainer();
        if (ioContainer) {
            node = ioContainer.get();
        }
        std::string name = node->getFullyQualifiedName();
        const std::string label = node->getLabel_mt_safe();
        if ( label != node->getScriptName_mt_safe() ) {
            name += " (" + label + ")";
        }
        std::cout << "Persistent message: " << name << ' ' << messageTypeName(type) << ": " << content << std::endl;
    }
}

bool
Node::hasPersistentMessage() const
{
    if ( _imp->isDetachedFromIOContainer() ) {
        return false;
    }
    const bool isRenderToDisk = getMessageOrigin() == eMessageOriginRenderToDisk;
    const NodePtr ioContainer = getIOContainer();
    const Implementation& holder = ioContainer ? *ioContainer->_imp : *_imp;
    QMutexLocker k(&holder.persistentMessageMutex);
    const bool hasMessage = isRenderToDisk ? holder.hasErrorOfRenderToDisk() : !holder.persistentMessage.isEmpty();

    return hasMessage || !holder.pluginUnavailableMessage.isEmpty();
}

U64
Node::nextPersistentMessageStamp()
{
    static std::atomic<U64> lastStamp(0);

    return ++lastStamp;
}

bool
Node::hasPersistentMessageSetBefore(U64 stamp) const
{
#ifdef NATRON_ENABLE_IO_META_NODES
    if ( _imp->isDetachedFromIOContainer() ) {
        return false; // as clearPersistentMessageInternal() clears nothing
    }
    NodePtr ioContainer = getIOContainer();
    if (ioContainer) {
        return ioContainer->hasPersistentMessageSetBefore(stamp);
    }
#endif
    QMutexLocker k(&_imp->persistentMessageMutex);

    return !_imp->persistentMessage.isEmpty() && (_imp->persistentMessageStamp < stamp);
}

bool
Node::hasAnyPersistentMessage() const
{
    QMutexLocker k(&_imp->persistentMessageMutex);
    return !_imp->persistentMessage.isEmpty() || !_imp->pluginUnavailableMessage.isEmpty();
}

void
Node::getPersistentMessage(QString* message,
                           int* type,
                           bool prefixLabelAndType) const
{
    if ( _imp->isDetachedFromIOContainer() ) {
        *type = eMessageTypeInfo;

        return;
    }
    NodePtr ioContainer = getIOContainer();
    if (ioContainer) {
        return ioContainer->getPersistentMessage(message, type, prefixLabelAndType);
    }
    QMutexLocker k(&_imp->persistentMessageMutex);
    // A node whose plug-in is unavailable says why when it has no other message: it is not cleared, as the messages
    // of the renders are (the node doesn't render), and it is there from the load on (#2800)
    const bool unavailable = _imp->persistentMessage.isEmpty() && !_imp->pluginUnavailableMessage.isEmpty();
    const QString& text = unavailable ? _imp->pluginUnavailableMessage : _imp->persistentMessage;

    *type = unavailable ? (int)eMessageTypeError : _imp->persistentMessageType;

    if ( prefixLabelAndType && !text.isEmpty() ) {
        message->append( QString::fromUtf8( getLabel_mt_safe().c_str() ) );
        if (*type == eMessageTypeError) {
            message->append( QString::fromUtf8(" error: ") );
        } else if (*type == eMessageTypeWarning) {
            message->append( QString::fromUtf8(" warning: ") );
        }
    }
    message->append(text);
}

void
Node::clearPersistentMessageUpstream(ClearedMessageEnum which)
{
    std::unordered_set<const Node*> visited;

    visitNodesDepthFirst( this, visited, [which](Node * node) {
        node->clearPersistentMessageInternal(which);
        NodesList inputs;
        int nInputs = node->getNInputs();
        ///No need to lock, guiInputs is only written to by the main-thread
        for (int i = 0; i < nInputs; ++i) {
            NodePtr input = node->getInput(i);
            if (input) {
                inputs.push_back( std::move(input) );
            }
        }

        return inputs;
    } );
}

void
Node::clearPersistentMessageInternal(ClearedMessageEnum which)
{
    if ( _imp->isDetachedFromIOContainer() ) {
        return; // the message of the Read or Write node may be its new decoder's or encoder's
    }
    NodePtr ioContainer = getIOContainer();
    if (ioContainer) {
        ioContainer->clearPersistentMessageInternal(which);

        return;
    }
    if ( (which != eClearedMessageOther) && !isPartOfProject() ) {
        // the group of a hidden node has its error too (setPersistentMessageFrom())
        const NodeGroup* const group = dynamic_cast<NodeGroup*>( getGroup().get() );
        if (group) {
            group->getNode()->clearPersistentMessageInternal(eClearedMessageErrorOfRenderToDisk);
        }
    }
    bool changed;
    {
        QMutexLocker k(&_imp->persistentMessageMutex);
        changed = !_imp->persistentMessage.isEmpty() &&
                  ( (which == eClearedMessageAny) ||
                    ( _imp->hasErrorOfRenderToDisk() == (which == eClearedMessageErrorOfRenderToDisk) ) );
        if (changed) {
            _imp->persistentMessage.clear();
        }
    }

    if (changed) {
        Q_EMIT persistentMessageChanged();
    }
}

void
Node::clearPersistentMessage(bool recurse)
{
    AppInstancePtr app = getApp();

    if (!app) {
        return;
    }
    if ( app->isBackground() ) {
        return;
    }
    if (recurse) {
        clearPersistentMessageUpstream(eClearedMessageAny);
    } else {
        clearPersistentMessageInternal(eClearedMessageAny);
    }
}

void
Node::clearErrorOfRenderToDisk(bool recurse)
{
    if (recurse) {
        clearPersistentMessageUpstream(eClearedMessageErrorOfRenderToDisk);
    } else {
        clearPersistentMessageInternal(eClearedMessageErrorOfRenderToDisk);
    }
}

void
Node::clearMessageOfPlugin()
{
    const AppInstancePtr app = getApp();
    if ( app && !app->isBackground() ) {
        clearPersistentMessageInternal(getMessageOrigin() == eMessageOriginParamChange ? eClearedMessageAny : eClearedMessageOther);
    }
}

void
Node::clearMessageBeforePreview()
{
    clearPersistentMessageInternal(eClearedMessageOther);
}

void
Node::purgeAllInstancesCaches()
{
    ///Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    assert(_imp->effect);
    _imp->effect->purgeCaches();
}

bool
Node::notifyInputNIsRendering(int inputNb)
{
    if ( !getApp() || getApp()->isGuiFrozen() ) {
        return false;
    }

    timeval now;


    gettimeofday(&now, 0);

    QMutexLocker l(&_imp->lastRenderStartedMutex);
    double t =  now.tv_sec  - _imp->lastInputNRenderStartedSlotCallTime.tv_sec +
                (now.tv_usec - _imp->lastInputNRenderStartedSlotCallTime.tv_usec) * 1e-6f;

    assert( inputNb >= 0 && inputNb < (int)_imp->inputIsRenderingCounter.size() );

    if ( (t > NATRON_RENDER_GRAPHS_HINTS_REFRESH_RATE_SECONDS) || (_imp->inputIsRenderingCounter[inputNb] == 0) ) {
        _imp->lastInputNRenderStartedSlotCallTime = now;
        ++_imp->inputIsRenderingCounter[inputNb];

        l.unlock();

        Q_EMIT inputNIsRendering(inputNb);

        return true;
    }

    return false;
}

void
Node::notifyInputNIsFinishedRendering(int inputNb)
{
    {
        QMutexLocker l(&_imp->lastRenderStartedMutex);
        assert( inputNb >= 0 && inputNb < (int)_imp->inputIsRenderingCounter.size() );
        --_imp->inputIsRenderingCounter[inputNb];
    }
    Q_EMIT inputNIsFinishedRendering(inputNb);
}

bool
Node::notifyRenderingStarted()
{
    if ( !getApp() || getApp()->isGuiFrozen() ) {
        return false;
    }

    timeval now;

    gettimeofday(&now, 0);


    QMutexLocker l(&_imp->lastRenderStartedMutex);
    double t =  now.tv_sec  - _imp->lastRenderStartedSlotCallTime.tv_sec +
                (now.tv_usec - _imp->lastRenderStartedSlotCallTime.tv_usec) * 1e-6f;

    if ( (t > NATRON_RENDER_GRAPHS_HINTS_REFRESH_RATE_SECONDS) || (_imp->renderStartedCounter == 0) ) {
        _imp->lastRenderStartedSlotCallTime = now;
        ++_imp->renderStartedCounter;


        l.unlock();

        Q_EMIT renderingStarted();

        return true;
    }

    return false;
}

void
Node::notifyRenderingEnded()
{
    {
        QMutexLocker l(&_imp->lastRenderStartedMutex);
        --_imp->renderStartedCounter;
    }
    Q_EMIT renderingEnded();
}

int
Node::getIsInputNRenderingCounter(int inputNb) const
{
    QMutexLocker l(&_imp->lastRenderStartedMutex);

    assert( inputNb >= 0 && inputNb < (int)_imp->inputIsRenderingCounter.size() );

    return _imp->inputIsRenderingCounter[inputNb];
}

int
Node::getIsNodeRenderingCounter() const
{
    QMutexLocker l(&_imp->lastRenderStartedMutex);

    return _imp->renderStartedCounter;
}

void
Node::setOutputFilesForWriter(const std::string & pattern)
{
    assert(_imp->effect);
    _imp->effect->setOutputFilesForWriter(pattern);
}

void
Node::registerPluginMemory(size_t nBytes)
{
    {
        QMutexLocker l(&_imp->memoryUsedMutex);
        _imp->pluginInstanceMemoryUsed += nBytes;
    }
    Q_EMIT pluginMemoryUsageChanged(nBytes);
}

void
Node::unregisterPluginMemory(size_t nBytes)
{
    {
        QMutexLocker l(&_imp->memoryUsedMutex);
        _imp->pluginInstanceMemoryUsed -= nBytes;
    }
    Q_EMIT pluginMemoryUsageChanged(-nBytes);
}

QMutex &
Node::getRenderInstancesSharedMutex()
{
    return _imp->renderInstancesSharedMutex;
}

void
Node::refreshPreviewsRecursivelyDownstream(double time)
{
    if ( !getNodeGui() ) {
        return;
    }
    // Each node is refreshed once (before #1611, once per path to it). The nodes without a GUI stop the walk.
    std::unordered_set<const Node*> visited;

    visitNodesDepthFirst( this, visited, [time](Node * node) {
        if ( node->isPreviewEnabled() ) {
            node->refreshPreviewImage( time );
        }
        NodesWList outputs;
        node->getOutputs_mt_safe(outputs);
        NodesList next = lockNodes(outputs);
        next.remove_if( [](const NodePtr & output) {
            return !output->getNodeGui();
        } );

        return next;
    } );
}

void
Node::onAllKnobsSlaved(bool isSlave,
                       KnobHolder* master)
{
    ///Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    if (isSlave) {
        EffectInstance* effect = dynamic_cast<EffectInstance*>(master);
        assert(effect);
        if (effect) {
            NodePtr masterNode = effect->getNode();
            {
                QMutexLocker l(&_imp->masterNodeMutex);
                _imp->masterNode = masterNode;
            }
            QObject::connect( masterNode.get(), SIGNAL(deactivated(bool)), this, SLOT(onMasterNodeDeactivated()) );
            QObject::connect( masterNode.get(), SIGNAL(knobsAgeChanged(U64)), this, SLOT(setKnobsAge(U64)) );
            QObject::connect( masterNode.get(), SIGNAL(previewImageChanged(double)), this, SLOT(refreshPreviewImage(double)) );
        }
    } else {
        NodePtr master = getMasterNode();
        QObject::disconnect( master.get(), SIGNAL(deactivated(bool)), this, SLOT(onMasterNodeDeactivated()) );
        QObject::disconnect( master.get(), SIGNAL(knobsAgeChanged(U64)), this, SLOT(setKnobsAge(U64)) );
        QObject::disconnect( master.get(), SIGNAL(previewImageChanged(double)), this, SLOT(refreshPreviewImage(double)) );
        {
            QMutexLocker l(&_imp->masterNodeMutex);
            _imp->masterNode.reset();
        }
    }

    Q_EMIT allKnobsSlaved(isSlave);
}

void
Node::onKnobSlaved(const KnobIPtr& slave,
                   const KnobIPtr& master,
                   int dimension,
                   bool isSlave)
{
    ///ignore the call if the node is a clone
    {
        QMutexLocker l(&_imp->masterNodeMutex);
        if ( _imp->masterNode.lock() ) {
            return;
        }
    }

    // A Roto item's parameter has no holder (an expression reads it with Python's ItemBase.getParam()): no node to
    // link to
    if ( !master->getHolder() ) {
        return;
    }

    ///If the holder isn't an effect, ignore it too
    EffectInstance* isEffect = dynamic_cast<EffectInstance*>( master->getHolder() );
    NodePtr parentNode;
    if (!isEffect) {
        TrackMarker* isMarker = dynamic_cast<TrackMarker*>( master->getHolder() );
        if (isMarker) {
            // the tracker may be gone while one of its tracks is destroyed (TrackMarker::~TrackMarker())
            const TrackerContextPtr context = isMarker->getContext();
            parentNode = context ? context->getNode() : NodePtr();
        }
    } else {
        parentNode = isEffect->getNode();
    }

    bool changed = false;
    {
        QMutexLocker l(&_imp->masterNodeMutex);
        KnobLinkList::iterator found = _imp->nodeLinks.end();
        for (KnobLinkList::iterator it = _imp->nodeLinks.begin(); it != _imp->nodeLinks.end(); ++it) {
            if (it->masterNode.lock() == parentNode) {
                found = it;
                break;
            }
        }

        if ( found == _imp->nodeLinks.end() ) {
            if (!isSlave) {
                ///We want to unslave from the given node but the link didn't existed, just return
                return;
            } else {
                ///Add a new link
                KnobLink link;
                link.masterNode = parentNode;
                link.slave = slave;
                link.master = master;
                link.dimension = dimension;
                _imp->nodeLinks.push_back(link);
                changed = true;
            }
        } else if ( found != _imp->nodeLinks.end() ) {
            if (isSlave) {
                ///We want to slave to the given node but it already has a link on another parameter, just return
                return;
            } else {
                ///Remove the given link
                _imp->nodeLinks.erase(found);
                changed = true;
            }
        }
    }
    if (changed) {
        Q_EMIT knobsLinksChanged();
    }
} // onKnobSlaved

void
Node::getKnobsLinks(std::list<Node::KnobLink> & links) const
{
    QMutexLocker l(&_imp->masterNodeMutex);

    links = _imp->nodeLinks;
}

void
Node::onMasterNodeDeactivated()
{
    ///Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    if (!_imp->effect) {
        return;
    }
    if ( const NodePtr master = getMasterNode() ) {
        master->_imp->clonesMadeIndependentByDeactivate.push_back( shared_from_this() );
    }
    _imp->effect->unslaveAllKnobs();
}

NodePtr
Node::getIOContainer() const
{
    return _imp->ioContainer.lock();
}

EffectInstancePtr
Node::getIOContainerEffect() const
{
    EffectInstancePtr effect = _imp->ioContainerEffect.lock();
    if (!effect) {
        // (none was set: the container had no effect yet when this node was loaded)
        const NodePtr ioContainer = getIOContainer();
        if (ioContainer) {
            effect = ioContainer->getEffectInstance();
        }
    }

    return effect;
}

NodePtr
Node::getMasterNode() const
{
    QMutexLocker l(&_imp->masterNodeMutex);

    return _imp->masterNode.lock();
}


ImagePlaneDesc
Node::findClosestInList(const ImagePlaneDesc& comp,
                        const std::list<ImagePlaneDesc> &components,
                        bool multiPlanar)
{
    if ( components.empty() ) {
        return ImagePlaneDesc::getNoneComponents();
    }
    std::list<ImagePlaneDesc>::const_iterator closestComp = components.end();
    for (std::list<ImagePlaneDesc>::const_iterator it = components.begin(); it != components.end(); ++it) {
        if ( closestComp == components.end() ) {
            if ( multiPlanar && ( it->getNumComponents() == comp.getNumComponents() ) ) {
                return comp;
            }
            closestComp = it;
        } else {
            if ( it->getNumComponents() == comp.getNumComponents() ) {
                if (multiPlanar) {
                    return comp;
                }
                closestComp = it;
                break;
            } else {
                int diff = it->getNumComponents() - comp.getNumComponents();
                int diffSoFar = closestComp->getNumComponents() - comp.getNumComponents();
                if ( (diff > 0) && (diff < diffSoFar) ) {
                    closestComp = it;
                }
            }
        }
    }
    if ( closestComp == components.end() ) {
        return ImagePlaneDesc::getNoneComponents();
    }

    return *closestComp;
}

ImagePlaneDesc
Node::findClosestSupportedComponents(int inputNb,
                                     const ImagePlaneDesc& comp) const
{
    std::list<ImagePlaneDesc> comps;
    {
        QMutexLocker l(&_imp->inputsMutex);

        if (inputNb >= 0) {
            // While a GroupInput is being activated, getNInputs() may be larger than inputsComponents.size():
            // no supported components then.
            if ( inputNb < (int)_imp->inputsComponents.size() ) {
                comps = _imp->inputsComponents[inputNb];
            }
        } else {
            assert(inputNb == -1);
            comps = _imp->outputComponents;
        }
    }

    EffectInstancePtr effect = getEffectInstance();

    return findClosestInList( comp, comps, effect ? effect->isMultiPlanar() : false );
}

int
Node::isMaskChannelKnob(const KnobI* knob) const
{
    for (std::map<int, MaskSelector >::const_iterator it = _imp->maskSelectors.begin(); it != _imp->maskSelectors.end(); ++it) {
        if (it->second.channel.lock().get() == knob) {
            return it->first;
        }
    }

    return -1;
}

KnobBoolPtr
Node::getMaskEnabledKnob(int inputNb) const
{
    std::map<int, MaskSelector >::const_iterator it = _imp->maskSelectors.find(inputNb);

    return ( it != _imp->maskSelectors.end() ) ? it->second.enabled.lock() : KnobBoolPtr();
}

bool
Node::isRequiredMask(int inputNb) const
{
    // (render threads call it, OfxClipInstance::getConnected(), while the main thread may destroy the node)
    const EffectInstancePtr effect = getEffectInstance();

    // an OpenFX clip (kOfxImageClipPropIsMask without kOfxImageClipPropOptional, which a plug-in describes once): the
    // inputs of a group, whose Input nodes may change, keep their checkbox
    return effect && effect->isOpenFX() && ( inputNb >= 0 ) && ( inputNb < getNInputs() ) && effect->isInputMask(inputNb) &&
           !effect->isInputOptional(inputNb);
}

bool
Node::isMaskEnabled(int inputNb) const
{
    std::map<int, MaskSelector >::const_iterator it = _imp->maskSelectors.find(inputNb);

    if ( it != _imp->maskSelectors.end() ) {
        // "Any clip that is not optional will always be connected during a render action" (kOfxImageClipPropConnected,
        // ofxImageEffect.h): a mask that is not optional is always enabled, whatever its (hidden) checkbox says, e.g.
        // in a project that switched it off; unconnected, it blocks the render as any required input. Its channel None
        // ("the same as disconnecting the input") switches it off: it reads unconnected, and blocks the render too,
        // instead of reading connected without an image
        if ( isRequiredMask(inputNb) ) {
            const KnobChoicePtr channel = it->second.channel.lock();

            return !channel || (channel->getActiveEntry().id != "None");
        }

        return it->second.enabled.lock()->getValue();
    } else {
        return true;
    }
}

void
Node::lock(const ImagePtr & image)
{
    QMutexLocker l(&_imp->imagesBeingRenderedMutex);
    std::list<ImagePtr>::iterator it =
        std::find(_imp->imagesBeingRendered.begin(), _imp->imagesBeingRendered.end(), image);

    while ( it != _imp->imagesBeingRendered.end() ) {
        _imp->imagesBeingRenderedCond.wait(l.mutex());
        it = std::find(_imp->imagesBeingRendered.begin(), _imp->imagesBeingRendered.end(), image);
    }
    ///Okay the image is not used by any other thread, claim that we want to use it
    assert( it == _imp->imagesBeingRendered.end() );
    _imp->imagesBeingRendered.push_back(image);
}

bool
Node::tryLock(const ImagePtr & image)
{
    QMutexLocker l(&_imp->imagesBeingRenderedMutex);
    std::list<ImagePtr>::iterator it =
        std::find(_imp->imagesBeingRendered.begin(), _imp->imagesBeingRendered.end(), image);

    if ( it != _imp->imagesBeingRendered.end() ) {
        return false;
    }
    ///Okay the image is not used by any other thread, claim that we want to use it
    assert( it == _imp->imagesBeingRendered.end() );
    _imp->imagesBeingRendered.push_back(image);

    return true;
}

void
Node::unlock(const ImagePtr & image)
{
    QMutexLocker l(&_imp->imagesBeingRenderedMutex);
    std::list<ImagePtr>::iterator it =
        std::find(_imp->imagesBeingRendered.begin(), _imp->imagesBeingRendered.end(), image);

    ///The image must exist, otherwise this is a bug
    assert( it != _imp->imagesBeingRendered.end() );
    _imp->imagesBeingRendered.erase(it);
    ///Notify all waiting threads that we're finished
    _imp->imagesBeingRenderedCond.wakeAll();
}


void
Node::onParentMultiInstanceInputChanged(int input)
{
    ++_imp->inputModifiedRecursion;
    _imp->effect->onInputChanged(input);
    --_imp->inputModifiedRecursion;
}

void
Node::onFileNameParameterChanged(KnobI* fileKnob)
{
    if ( _imp->effect->isReader() ) {
        ///Refresh the preview automatically if the filename changed
        incrementKnobsAge(); //< since evaluate() is called after knobChanged we have to do this  by hand
        //computePreviewImage( getApp()->getTimeLine()->currentFrame() );

        ///union the project frame range if not locked with the reader frame range
        bool isLocked = getApp()->getProject()->isFrameRangeLocked();
        if (!isLocked) {
            double leftBound = std::numeric_limits<int>::min(), rightBound = std::numeric_limits<int>::max();
            _imp->effect->getFrameRange_public(getHashValue(), &leftBound, &rightBound, true);

            if ( (leftBound != std::numeric_limits<int>::min()) && (rightBound != std::numeric_limits<int>::max()) ) {
                if ( getGroup() || getIOContainer() ) {
                    getApp()->getProject()->unionFrameRangeWith(leftBound, rightBound);
                }
            }
        }
    } else if ( _imp->effect->isWriter() ) {
        KnobIPtr sublabelKnob = getKnobByName(kNatronOfxParamStringSublabelName);
        KnobOutputFile* isFile = dynamic_cast<KnobOutputFile*>(fileKnob);
        if (isFile && sublabelKnob) {
            KnobStringBase* isString = dynamic_cast<KnobStringBase*>( sublabelKnob.get() );

            std::string pattern = isFile->getValue();
            if (isString) {
                std::size_t foundSlash = pattern.find_last_of("/");
                if (foundSlash != std::string::npos) {
                    pattern = pattern.substr(foundSlash + 1);
                }

                isString->setValue(pattern);
            }
        }

        refreshViewsSelectorVisibility();
    }
} // Node::onFileNameParameterChanged

void
Node::refreshViewsSelectorVisibility()
{
    if ( !_imp->effect || !_imp->effect->isWriter() ) {
        return;
    }
    KnobChoicePtr viewsSelector = std::dynamic_pointer_cast<KnobChoice>( getKnobByName(kWriteOIIOParamViewsSelector) );
    KnobOutputFilePtr fileParam = std::dynamic_pointer_cast<KnobOutputFile>( getKnobByName(kOfxImageEffectFileParamName) );
    if (!viewsSelector || !fileParam) {
        return;
    }
    // Look for the two-character pattern: find_first_of("%v") would match any '%' or 'v' (#1312).
    std::string pattern = fileParam->getValue();
    if ( ( pattern.find("%v") != std::string::npos ) || ( pattern.find("%V") != std::string::npos ) ) {
        viewsSelector->setSecret(true);
    }
}

void
Node::getOriginalFrameRangeForReader(const std::string& pluginID,
                                     const std::string& canonicalFileName,
                                     int* firstFrame,
                                     int* lastFrame)
{
    if ( ReadNode::isVideoReader(pluginID) ) {
        ///If the plug-in is a video, only ffmpeg may know how many frames there are
        *firstFrame = std::numeric_limits<int>::min();
        *lastFrame = std::numeric_limits<int>::max();
    } else {
        SequenceParsing::SequenceFromPattern seq;
        FileSystemModel::filesListFromPattern(canonicalFileName, &seq);
        if ( seq.empty() || (seq.size() == 1) ) {
            *firstFrame = 1;
            *lastFrame = 1;
        } else if (seq.size() > 1) {
            *firstFrame = seq.begin()->first;
            *lastFrame = seq.rbegin()->first;
        }
    }
}

void
Node::computeFrameRangeForReader(KnobI* fileKnob)
{
    /*
       We compute the original frame range of the sequence for the plug-in
       because the plug-in does not have access to the exact original pattern
       hence may not exactly end-up with the same file sequence as what the user
       selected from the file dialog.
     */
    ReadNode* isReadNode = dynamic_cast<ReadNode*>( _imp->effect.get() );
    std::string pluginID;

    if (isReadNode) {
        NodePtr embeddedPlugin = isReadNode->getEmbeddedReader();
        if (embeddedPlugin) {
            pluginID = embeddedPlugin->getPluginID();
        }
    } else {
        pluginID = getPluginID();
    }

    int leftBound = std::numeric_limits<int>::min();
    int rightBound = std::numeric_limits<int>::max();
    ///Set the originalFrameRange parameter of the reader if it has one.
    KnobIPtr knob = getKnobByName(kReaderParamNameOriginalFrameRange);
    if (knob) {
        KnobInt* originalFrameRange = dynamic_cast<KnobInt*>( knob.get() );
        if ( originalFrameRange && (originalFrameRange->getDimension() == 2) ) {
            KnobFile* isFile = dynamic_cast<KnobFile*>(fileKnob);
            assert(isFile);
            if (!isFile) {
                throw std::logic_error("Node::computeFrameRangeForReader");
            }

            if ( ReadNode::isVideoReader(pluginID) ) {
                ///If the plug-in is a video, only ffmpeg may know how many frames there are
                originalFrameRange->setValues(std::numeric_limits<int>::min(), std::numeric_limits<int>::max(), ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
            } else {
                std::string pattern = isFile->getValue();
                getApp()->getProject()->canonicalizePath(pattern);
                SequenceParsing::SequenceFromPattern seq;
                FileSystemModel::filesListFromPattern(pattern, &seq);
                if ( seq.empty() || (seq.size() == 1) ) {
                    leftBound = 1;
                    rightBound = 1;
                } else if (seq.size() > 1) {
                    leftBound = seq.begin()->first;
                    rightBound = seq.rbegin()->first;
                }
                originalFrameRange->setValues(leftBound, rightBound, ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
            }
        }
    }
}


void
Node::setPluginIDAndVersionForGui(const std::list<std::string>& grouping,
                                  const std::string& pluginLabel,
                                  const std::string& pluginID,
                                  const std::string& pluginDesc,
                                  const std::string& pluginIconFilePath,
                                  unsigned int version)
{
    assert( QThread::currentThread() == qApp->thread() );
    NodeGuiIPtr nodeGui = getNodeGui();

    setPyPlugEdited(false);
    {
        QMutexLocker k(&_imp->pyPluginInfoMutex);
        _imp->pyPlugInfo.pyPlugVersion = version;
        _imp->pyPlugInfo.pyPlugID = pluginID;
        _imp->pyPlugInfo.pyPlugDesc = pluginDesc;
        _imp->pyPlugInfo.pyPlugLabel = pluginLabel;
        _imp->pyPlugInfo.pyPlugGrouping = grouping;
        _imp->pyPlugInfo.pyPlugIconFilePath = pluginIconFilePath;
        _imp->pyPlugInfo.fromSavedGroup = false;
    }

    if (!nodeGui) {
        return;
    }

    nodeGui->setPluginIDAndVersion(grouping, pluginLabel, pluginID, pluginDesc, pluginIconFilePath, version);
}

bool
Node::hasPyPlugBeenEdited() const
{
    QMutexLocker k(&_imp->pyPluginInfoMutex);

    return !_imp->pyPlugInfo.isPyPlug || _imp->pyPlugInfo.pluginPythonModule.empty();
}

void
Node::setPyPlugEdited(bool edited)
{
    bool wasEdited = hasPyPlugBeenEdited();
    {
        QMutexLocker k(&_imp->pyPluginInfoMutex);

        _imp->pyPlugInfo.isPyPlug = !edited;
    }
    NodeGroup* isGroup = dynamic_cast<NodeGroup*>(_imp->effect.get());
    if (isGroup) {
        // the panels of its nodes, read-only while the PyPlug was not edited (DockablePanel::initializeKnobsInternal()),
        // become editable, whatever edits it: the unlock icon of its graph, Convert to Group, Manage User Params
        if ( edited && !wasEdited ) {
            assert( QThread::currentThread() == qApp->thread() );
            NodesList nodes = isGroup->getNodes();
            for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
                NodeGuiIPtr nodeGui = (*it)->getNodeGui();
                if (nodeGui) {
                    nodeGui->setPyPlugUIEnabled(true);
                }
            }
        }
        KnobButtonPtr convertToGroupButton = isGroup->getConvertToGroupButton();
        KnobButtonPtr exportPyPlugButton = isGroup->getExportAsPyPlugButton();
        if (convertToGroupButton) {
            convertToGroupButton->setSecret(edited);
        }
        if (exportPyPlugButton) {
            exportPyPlugButton->setSecret(!edited);
        }

    }
}

bool
Node::isPyPlug() const
{
    return _imp->pyPlugInfo.isPyPlug;
}

bool
Node::isPyPlugFromSavedGroup() const
{
    QMutexLocker k(&_imp->pyPluginInfoMutex);

    return _imp->pyPlugInfo.isPyPlug && _imp->pyPlugInfo.fromSavedGroup;
}

void
Node::setPyPlugFromSavedGroup(bool fromSavedGroup)
{
    QMutexLocker k(&_imp->pyPluginInfoMutex);

    _imp->pyPlugInfo.fromSavedGroup = fromSavedGroup;
}

void
Node::setPluginPythonModule(const std::string& pythonModule)
{
    QMutexLocker k(&_imp->pyPluginInfoMutex);

    _imp->pyPlugInfo.pluginPythonModule = pythonModule;
}

std::string
Node::getPluginPythonModule() const
{
    QMutexLocker k(&_imp->pyPluginInfoMutex);

    return _imp->pyPlugInfo.pluginPythonModule;
}


void
Node::pushUndoCommand(const UndoCommandPtr& command)
{
    NodeGuiIPtr nodeGui = getNodeGui();

    if (nodeGui) {
        nodeGui->pushUndoCommand(command);
    } else {
        command->redo();
    }
}



const std::vector<std::string>&
Node::getCreatedViews() const
{
    assert( QThread::currentThread() == qApp->thread() );

    return _imp->createdViews;
}

void
Node::refreshCreatedViews(bool silent)
{
    KnobIPtr knob = getKnobByName(kReadOIIOAvailableViewsKnobName);

    if (knob) {
        refreshCreatedViews( knob.get(), silent );
    }
}

void
Node::refreshCreatedViews(KnobI* knob, bool silent)
{
    assert( QThread::currentThread() == qApp->thread() );

    KnobString* availableViewsKnob = dynamic_cast<KnobString*>(knob);
    if (!availableViewsKnob) {
        return;
    }
    QString value = QString::fromUtf8( availableViewsKnob->getValue().c_str() );
    QStringList views = value.split( QLatin1Char(',') );

    _imp->createdViews.clear();

    const std::vector<std::string>& projectViews = getApp()->getProject()->getProjectViewNames();
    QStringList qProjectViews;
    for (std::size_t i = 0; i < projectViews.size(); ++i) {
        qProjectViews.push_back( QString::fromUtf8( projectViews[i].c_str() ) );
    }

    QStringList missingViews;
    for (QStringList::Iterator it = views.begin(); it != views.end(); ++it) {
        if ( !qProjectViews.contains(*it, Qt::CaseInsensitive) && !it->isEmpty() ) {
            missingViews.push_back(*it);
        }
        _imp->createdViews.push_back( it->toStdString() );
    }

    if ( !missingViews.isEmpty() && !silent ) {
        KnobIPtr fileKnob = getKnobByName(kOfxImageEffectFileParamName);
        KnobFile* inputFileKnob = dynamic_cast<KnobFile*>( fileKnob.get() );
        if (inputFileKnob) {
            std::string filename = inputFileKnob->getValue();
            std::stringstream ss;
            for (int i = 0; i < missingViews.size(); ++i) {
                ss << missingViews[i].toStdString();
                if (i < missingViews.size() - 1) {
                    ss << ", ";
                }
            }
            ss << std::endl;
            ss << std::endl;
            ss << tr("These views are in %1 but do not exist in the project.\nWould you like to create them?").arg( QString::fromUtf8( filename.c_str() ) ).toStdString();
            std::string question  = ss.str();
            StandardButtonEnum rep = Dialogs::questionDialog(tr("Views available").toStdString(), question, false, StandardButtons(eStandardButtonYes | eStandardButtonNo), eStandardButtonYes);
            if (rep == eStandardButtonYes) {
                std::vector<std::string> viewsToCreate;
                for (QStringList::Iterator it = missingViews.begin(); it != missingViews.end(); ++it) {
                    viewsToCreate.push_back( it->toStdString() );
                }
                getApp()->getProject()->createProjectViews(viewsToCreate);
            }
        }
    }

    Q_EMIT availableViewsChanged();
} // Node::refreshCreatedViews

bool
Node::getHideInputsKnobValue() const
{
    KnobBoolPtr k = _imp->hideInputs.lock();

    if (!k) {
        return false;
    }

    return k->getValue();
}

void
Node::setHideInputsKnobValue(bool hidden)
{
    KnobBoolPtr k = _imp->hideInputs.lock();

    if (!k) {
        return;
    }
    k->setValue(hidden);
}

void
Node::onRefreshIdentityStateRequestReceived()
{
    assert( QThread::currentThread() == qApp->thread() );
    if ( (_imp->refreshIdentityStateRequestsCount == 0) || !_imp->effect ) {
        //was already processed
        return;
    }
    _imp->refreshIdentityStateRequestsCount = 0;

    ProjectPtr project = getApp()->getProject();
    double time = project->currentFrame();
    double inputTime = 0;
    U64 hash = getHashValue();
    bool viewAware =  _imp->effect->isViewAware();
    int nViews = !viewAware ? 1 : project->getProjectViewsCount();
    // Do not test identity on the project format! intermediate images may be much bigger!
    // see https://github.com/MrKepzie/Natron/issues/1578#issuecomment-377640892
    //Format frmt;
    //project->getProjectDefaultFormat(&frmt);
    RectI frmt;
    frmt.x1 = frmt.y1 = kOfxFlagInfiniteMin;
    frmt.x2 = frmt.y2 = kOfxFlagInfiniteMax;

    //The one view node might report it is identity, but we do not want it to display it


    bool isIdentity = false;
    int inputNb = -1;
    OneViewNode* isOneView = dynamic_cast<OneViewNode*>( _imp->effect.get() );
    if (!isOneView) {
        for (int i = 0; i < nViews; ++i) {
            int identityInputNb = -1;
            ViewIdx identityView;
            bool isViewIdentity = _imp->effect->isIdentity_public(true, hash, time, RenderScale::identity, frmt, ViewIdx(i), &inputTime, &identityView, &identityInputNb);
            if ( (i > 0) && ( (isViewIdentity != isIdentity) || (identityInputNb != inputNb) || (identityView.value() != i) ) ) {
                isIdentity = false;
                inputNb = -1;
                break;
            }
            isIdentity |= isViewIdentity;
            inputNb = identityInputNb;
            if (!isIdentity) {
                break;
            }
        }
    }

    //Check for consistency across views or then say the effect is not identity since the UI cannot display 2 different states
    //depending on the view


    NodeGuiIPtr nodeUi = _imp->guiPointer.lock();
    assert(nodeUi);
    nodeUi->onIdentityStateChanged(isIdentity ? inputNb : -1);
} // Node::onRefreshIdentityStateRequestReceived

void
Node::refreshIdentityState()
{
    assert( QThread::currentThread() == qApp->thread() );

    if ( !_imp->guiPointer.lock() ) {
        return;
    }

    //Post a new request
    ++_imp->refreshIdentityStateRequestsCount;
    Q_EMIT refreshIdentityStateRequested();
}

/*
   This is called AFTER the instanceChanged action has been called on the plug-in
 */
bool
Node::onEffectKnobValueChanged(KnobI* what,
                               ValueChangedReasonEnum reason)
{
    if (!what) {
        return false;
    }
    // While a script runs (a Python project, a PyPlug, a toolset: the plug-ins handle no change then, see
    // EffectInstance::onKnobValueChanged_public()), the menus of the layers and of the masks don't have the options of
    // the inputs yet: a value that the script sets there is not the one they get once the inputs are connected
    // (KnobChoice::setMissingOptionFromScript(), findAndSetOldChoice(), which runs no handler). The states that the
    // handlers below derive from these menus (the enabled state of a mask's checkbox, the labels and the hidden state of
    // the R, G, B, A checkboxes) are the ones that the script sets, as an .ntp load restores them without the handlers.
    // Those that it doesn't set (a script that Natron 2.5 exported, a hand-written one) are derived from the final
    // values once the outermost script has ended (refreshStatesDerivedFromSelectors(), #3026).
    const AppInstancePtr app = getApp();
    const bool scriptSetsStates = app && app->isCreatingPythonGroup() && !app->isNotifyingKnobsSetByScript();
    // true if the node is listed for the derivation (main thread)
    const auto skipped = [this, &app]() {
        const NodePtr node = weak_from_this().lock();

        return node && app->addNodeWithStatesNotDerived(node);
    };
    for (std::map<int, MaskSelector >::iterator it = _imp->maskSelectors.begin(); it != _imp->maskSelectors.end(); ++it) {
        if (it->second.channel.lock().get() == what) {
            // a channel chosen by the user or a script (the changes that refreshChannelSelectors() makes don't come
            // here); a reset to the default (Reset to default, Restore Defaults) is not a choice: the default of a
            // project older than Natron 2.6 stays Natron 2.5's, as in Natron 2.5, where the reset changed nothing
            if (reason != eValueChangedReasonRestoreDefault) {
                it->second.natron25Default = false;
            }
            if (scriptSetsStates) {
                skipped();
            } else {
                _imp->onMaskSelectorChanged(it->first, it->second);
            }
            break;
        }
    }

    bool ret = true;
    if ( what == _imp->previewEnabledKnob.lock().get() ) {
        if ( (reason == eValueChangedReasonUserEdited) || (reason == eValueChangedReasonSlaveRefresh) || (reason == eValueChangedReasonNatronInternalEdited) ) {
            Q_EMIT previewKnobToggled();
        }
    } else if ( what == _imp->renderButton.lock().get() ) {
        if ( getEffectInstance()->isWriter() ) {
            /*if this is a button and it is a render button,we're safe to assume the plug-ins wants to start rendering.*/
            AppInstance::RenderWork w;
            w.writer = dynamic_cast<OutputEffectInstance*>( _imp->effect.get() );
            w.firstFrame = std::numeric_limits<int>::min();
            w.lastFrame = std::numeric_limits<int>::max();
            w.frameStep = std::numeric_limits<int>::min();
            w.useRenderStats = getApp()->isRenderStatsActionChecked();
            std::list<AppInstance::RenderWork> works;
            works.push_back(w);
            getApp()->startWritersRendering(false, works);
        }
    } else if ( ( what == _imp->disableNodeKnob.lock().get() ) && !_imp->isMultiInstance && !_imp->multiInstanceParent.lock() ) {
        // (a node whose plug-in is unavailable stays disabled)
        Q_EMIT disabledKnobToggled( _imp->disableNodeKnob.lock()->getValue() || isPluginUnavailable() );
        if ( QThread::currentThread() == qApp->thread() ) {
            getApp()->redrawAllViewers();
        }
        NodeGroup* isGroup = dynamic_cast<NodeGroup*>( _imp->effect.get() );
        if (isGroup) {
            ///When a group is disabled we have to force a hash change of all nodes inside otherwise the image will stay cached

            NodesList nodes = isGroup->getNodes();
            std::unordered_set<const Node*> markedNodes;
            for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
                //This will not trigger a hash recomputation
                (*it)->incrementKnobsAge_internal();
                (*it)->computeHashDownstream(markedNodes);
            }
            // The nodes inside (an encoder, in a Write node) computed their metadata with the group's old state: once
            // it is enabled, they get their plug-ins' getClipPreferences action, which they didn't get while it was
            // disabled (EffectInstance::getPreferredMetadata_public()), in which a layer menu sets its options (and
            // keeps the missing option that a load appended, Node::forgetSavedChoiceOptions()); once it is disabled,
            // they get the default metadata. Compute them again, on both changes, as the group itself does (its
            // Disable parameter is a metadata slave)
            if ( app && ( QThread::currentThread() == qApp->thread() ) && !app->getProject()->isLoadingProject() &&
                 !app->isCreatingNodeTree() ) {
                isGroup->forceComputeInputDependentDataOnAllTrees();
            }
        }
    } else if ( what == _imp->nodeLabelKnob.lock().get() ) {
        Q_EMIT nodeExtraLabelChanged( QString::fromUtf8( _imp->nodeLabelKnob.lock()->getValue().c_str() ) );
    } else if (what->getName() == kNatronOfxParamStringSublabelName) {
        //special hack for the merge node and others so we can retrieve the sublabel and display it in the node's label
        KnobString* strKnob = dynamic_cast<KnobString*>(what);
        if (strKnob) {
            QString operation = QString::fromUtf8( strKnob->getValue().c_str() );
            if ( !operation.isEmpty() ) {
                operation.prepend( QString::fromUtf8("(") );
                operation.append( QString::fromUtf8(")") );
            }
            replaceCustomDataInlabel(operation);
        }
    } else if ( what == _imp->hideInputs.lock().get() ) {
        Q_EMIT hideInputsKnobChanged( _imp->hideInputs.lock()->getValue() );
    } else if ( _imp->effect->isReader() && (what->getName() == kReadOIIOAvailableViewsKnobName) ) {
        refreshCreatedViews(what, false /*silent*/);
    } else if ( what == _imp->refreshInfoButton.lock().get() ||
                (what == _imp->infoPage.lock().get() && reason == eValueChangedReasonUserEdited) ) {
        std::stringstream ssinfo;
        int maxinputs = getNInputs();
        for (int i = 0; i < maxinputs; ++i) {
            std::string inputInfo = makeInfoForInput(i);
            if ( !inputInfo.empty() ) {
                ssinfo << inputInfo << "<br />";
            }
        }
        std::string outputInfo = makeInfoForInput(-1);
        ssinfo << outputInfo << "<br />";
        std::string cacheInfo = makeCacheInfo();
        ssinfo << cacheInfo << "<br />";
        ssinfo << "<b>" << tr("Supports tiles:").toStdString() << "</b> <font color=#c8c8c8>";
        ssinfo << ( getCurrentSupportTiles() ? tr("Yes") : tr("No") ).toStdString() << "</font><br />";
        if (_imp->effect) {
            ssinfo << "<b>" << tr("Supports multiresolution:").toStdString() << "</b> <font color=#c8c8c8>";
            ssinfo << ( _imp->effect->supportsMultiResolution() ? tr("Yes") : tr("No") ).toStdString() << "</font><br />";
            ssinfo << "<b>" << tr("Supports renderscale:").toStdString() << "</b> <font color=#c8c8c8>";
            switch ( _imp->effect->supportsRenderScaleMaybe() ) {
            case EffectInstance::eSupportsMaybe:
                ssinfo << tr("Maybe").toStdString();
                break;

            case EffectInstance::eSupportsNo:
                ssinfo << tr("No").toStdString();
                break;

            case EffectInstance::eSupportsYes:
                ssinfo << tr("Yes").toStdString();
                break;
            }
            ssinfo << "</font><br />";
            ssinfo << "<b>" << tr("Supports multiple clip PARs:").toStdString() << "</b> <font color=#c8c8c8>";
            ssinfo << ( _imp->effect->supportsMultipleClipPARs() ? tr("Yes") : tr("No") ).toStdString() << "</font><br />";
            ssinfo << "<b>" << tr("Supports multiple clip depths:").toStdString() << "</b> <font color=#c8c8c8>";
            ssinfo << ( _imp->effect->supportsMultipleClipDepths() ? tr("Yes") : tr("No") ).toStdString() << "</font><br />";
        }
        ssinfo << "<b>" << tr("Render thread safety:").toStdString() << "</b> <font color=#c8c8c8>";
        switch ( getCurrentRenderThreadSafety() ) {
        case eRenderSafetyUnsafe:
            ssinfo << tr("Unsafe").toStdString();
            break;

        case eRenderSafetyInstanceSafe:
            ssinfo << tr("Safe").toStdString();
            break;

        case eRenderSafetyFullySafe:
            ssinfo << tr("Fully safe").toStdString();
            break;

        case eRenderSafetyFullySafeFrame:
            ssinfo << tr("Fully safe frame").toStdString();
            break;
        }
        ssinfo << "</font><br />";
        ssinfo << "<b>" << tr("OpenGL Rendering Support:").toStdString() << "</b>: <font color=#c8c8c8>";
        PluginOpenGLRenderSupport glSupport = getCurrentOpenGLRenderSupport();
        switch (glSupport) {
        case ePluginOpenGLRenderSupportNone:
            ssinfo << tr("No").toStdString();
            break;
        case ePluginOpenGLRenderSupportNeeded:
            ssinfo << tr("Yes but CPU rendering is not supported").toStdString();
            break;
        case ePluginOpenGLRenderSupportYes:
            ssinfo << tr("Yes").toStdString();
            break;
        default:
            break;
        }
        ssinfo << "</font>";
        for (GPUApi api : gpuApis()) {
            if ( (api == GPUApi::OpenGL) || !_imp->plugin || (_imp->plugin->getGPUSupport(api) == GPUSupport::None) ) {
                continue;
            }
            ssinfo << "<br /><b>" << tr("%1 Rendering Support:").arg( QString::fromUtf8( gpuApiName(api) ) ).toStdString()
                   << "</b>: <font color=#c8c8c8>"
                   << ( (_imp->effect && _imp->effect->supportsGPURender(api) != GPUSupport::None) ? tr("Yes") : tr("No") ).toStdString()
                   << "</font>";
        }
        _imp->nodeInfos.lock()->setValue( ssinfo.str() );
    } else if ( what == _imp->openglRenderingEnabledKnob.lock().get() ) {
        // Do nothing. Knob value will be checked in getCurrentOpenGLRenderSupport() calls.
    } else if (what == _imp->processAllLayersKnob.lock().get() ) {

        std::map<int, ChannelSelector>::iterator foundOutput = _imp->channelsSelectors.find(-1);
        if (foundOutput != _imp->channelsSelectors.end()) {
            if (scriptSetsStates) {
                if ( skipped() ) {
                    _imp->outputSelectorSetByScript = true;
                }
            } else {
                _imp->onLayerChanged(foundOutput->first, foundOutput->second);
            }
        }
    } else {
        ret = false;
    }

    if (!ret) {
        KnobGroup* isGroup = dynamic_cast<KnobGroup*>(what);
        if ( isGroup && isGroup->getIsDialog() ) {
            NodeGuiIPtr gui = getNodeGui();
            if (gui) {
                gui->showGroupKnobAsDialog(isGroup);
                ret = true;
            }
        }
    }

    if (!ret) {
        for (std::map<int, ChannelSelector>::iterator it = _imp->channelsSelectors.begin(); it != _imp->channelsSelectors.end(); ++it) {
            if (it->second.layer.lock().get() == what) {
                if (scriptSetsStates) {
                    if ( skipped() && (it->first == -1) ) {
                        _imp->outputSelectorSetByScript = true;
                    }
                } else {
                    _imp->onLayerChanged(it->first, it->second);
                }
                ret = true;
                break;
            }
        }
    }

    if (!ret) {
        for (int i = 0; i < 4; ++i) {
            KnobBoolPtr enabled = _imp->enabledChan[i].lock();
            if (!enabled) {
                break;
            }
            if (enabled.get() == what) {
                checkForPremultWarningAndCheckboxes();
                ret = true;
                break;
            }
        }
    }

    if (!ret) {
        GroupInput* isInput = dynamic_cast<GroupInput*>( _imp->effect.get() );
        if (isInput) {
            if ( (what->getName() == kNatronGroupInputIsOptionalParamName)
                 || ( what->getName() == kNatronGroupInputIsMaskParamName) ) {
                NodeCollectionPtr col = isInput->getNode()->getGroup();
                assert(col);
                NodeGroup* isGrp = dynamic_cast<NodeGroup*>( col.get() );
                assert(isGrp);
                if (isGrp) {
                    ///Refresh input arrows of the node to reflect the state
                    isGrp->getNode()->initializeInputs();
                    ret = true;
                }
            }
        }
    }

    return ret;
} // Node::onEffectKnobValueChanged

void
Node::onOpenGLEnabledKnobChangedOnProject(bool activated)
{
    KnobChoicePtr k = _imp->openglRenderingEnabledKnob.lock();
    if (k) {
        // Make the enable state for the node knob match the
        // state of the project level GPU rendering state.
        // This makes it so you can't change node level GPU
        // rendering state if the project has GPU rendering disabled.
        k->setAllDimensionsEnabled(activated);
    }
    // (not the GPU API order: it can be set for another computer on one that can't render on the GPU)
}

bool
Node::getSelectedLayerChoiceRaw(int inputNb,
                                std::string& layer) const
{
    std::map<int, ChannelSelector>::iterator found = _imp->channelsSelectors.find(inputNb);

    if ( found == _imp->channelsSelectors.end() ) {
        return false;
    }
    KnobChoicePtr layerKnob = found->second.layer.lock();
    layer = layerKnob->getActiveEntry().label;

    return true;
}

ImagePlaneDesc
Node::Implementation::getSelectedLayerInternal(int inputNb,
                                               const std::list<ImagePlaneDesc>& availableLayers,
                                               const ChannelSelector& selector) const
{
    NodePtr node;

    assert(_publicInterface);
    if (!_publicInterface) {
        return ImagePlaneDesc();
    }
    if (inputNb == -1) {
        node = _publicInterface->shared_from_this();
    } else {
        node = _publicInterface->getInput(inputNb);
    }

    KnobChoicePtr layerKnob = selector.layer.lock();
    if (!layerKnob) {
        return ImagePlaneDesc();
    }
    ChoiceOption layerID = layerKnob->getActiveEntry();

    for (std::list<ImagePlaneDesc>::const_iterator it2 = availableLayers.begin(); it2 != availableLayers.end(); ++it2) {

        const std::string& layerName = it2->getPlaneID();
        if (layerID.id == layerName) {
            return *it2;
        }
    }
    return ImagePlaneDesc();
} // Node::Implementation::getSelectedLayerInternal

void
Node::Implementation::onLayerChanged(int inputNb,
                                     const ChannelSelector& selector)
{
    KnobChoicePtr layerKnob = selector.layer.lock();
    bool outputIsAll = processAllLayersKnob.lock()->getValue();

    if (inputNb == -1) {

        ///Disable all input selectors as it doesn't make sense to edit them whilst output is All
        for (std::map<int, ChannelSelector>::iterator it = channelsSelectors.begin(); it != channelsSelectors.end(); ++it) {

            NodePtr inp;
            if (it->first >= 0) {
                inp = _publicInterface->getInput(it->first);
            }
            bool mustBeSecret = (it->first >= 0 && !inp.get()) || outputIsAll;
            it->second.layer.lock()->setSecret(mustBeSecret);

        }
    }
    if (!isRefreshingInputRelatedData) {
        ///Clip preferences have changed
        effect->refreshMetadata_public(true);
    }
    if ( !enabledChan[0].lock() ) {
        return;
    }

    if (inputNb == -1) {
        if (outputIsAll) {
            for (int i = 0; i < 4; ++i) {
                enabledChan[i].lock()->setSecret(true);
            }
        } else {
            std::list<ImagePlaneDesc> availablePlanes;
            effect->getAvailableLayers(_publicInterface->getApp()->getTimeLine()->currentFrame(), ViewIdx(0), inputNb, &availablePlanes);

            ImagePlaneDesc comp = getSelectedLayerInternal(inputNb, availablePlanes, selector);
            _publicInterface->refreshEnabledKnobsLabel(comp);
        }

        _publicInterface->s_outputLayerChanged();
    }
}

void
Node::refreshEnabledKnobsLabel(const ImagePlaneDesc& comp)
{
    const std::vector<std::string>& channels = comp.getChannels();
    if (!_imp->enabledChan[0].lock()) {
        return;
    }
    switch ( channels.size() ) {
    case 1: {
        for (int i = 0; i < 3; ++i) {
            KnobBoolPtr enabled = _imp->enabledChan[i].lock();
            enabled->setSecret(true);
        }
        KnobBoolPtr alpha = _imp->enabledChan[3].lock();
        alpha->setSecret(false);
        alpha->setLabel(channels[0]);
        break;
    }
    case 2: {
        for (int i = 2; i < 4; ++i) {
            KnobBoolPtr enabled = _imp->enabledChan[i].lock();
            enabled->setSecret(true);
        }
        for (int i = 0; i < 2; ++i) {
            KnobBoolPtr enabled = _imp->enabledChan[i].lock();
            enabled->setSecret(false);
            enabled->setLabel(channels[i]);
        }
        break;
    }
    case 3: {
        for (int i = 3; i < 4; ++i) {
            KnobBoolPtr enabled = _imp->enabledChan[i].lock();
            enabled->setSecret(true);
        }
        for (int i = 0; i < 3; ++i) {
            KnobBoolPtr enabled = _imp->enabledChan[i].lock();
            enabled->setSecret(false);
            enabled->setLabel(channels[i]);
        }
        break;
    }
    case 4: {
        for (int i = 0; i < 4; ++i) {
            KnobBoolPtr enabled = _imp->enabledChan[i].lock();
            enabled->setSecret(false);
            enabled->setLabel(channels[i]);
        }
        break;
    }

    case 0:
    default: {
        for (int i = 0; i < 4; ++i) {
            KnobBoolPtr enabled = _imp->enabledChan[i].lock();
            enabled->setSecret(true);
        }
        break;
    }
    } // switch
} // Node::refreshEnabledKnobsLabel

void
Node::Implementation::onMaskSelectorChanged(int inputNb,
                                            const MaskSelector& selector)
{
    KnobChoicePtr channel = selector.channel.lock();
    int index = channel->getValue();
    KnobBoolPtr enabled = selector.enabled.lock();

    // "None" disables the mask; another channel enables it, if it was disabled. A disabled mask set to "None" stays
    // disabled: it was enabled again, e.g. by a Python project, which sets the enabled state of the mask, then its
    // channel (#2006).
    if (index == 0) {
        if ( enabled->isEnabled(0) ) {
            enabled->setValue(false);
            enabled->setEnabled(0, false);
        }
    } else if ( !enabled->isEnabled(0) ) {
        enabled->setEnabled(0, true);
        if ( _publicInterface->getInput(inputNb) ) {
            enabled->setValue(true);
        }
    }

    if (!isRefreshingInputRelatedData) {
        ///Clip preferences have changed
        effect->refreshMetadata_public(true);
    }
}

bool
Node::isPluginUsingHostChannelSelectors() const
{
    return _imp->hostChannelSelectorEnabled;
}

bool
Node::getProcessChannel(int channelIndex) const
{
    if (!isPluginUsingHostChannelSelectors()) {
        return true;
    }
    assert(channelIndex >= 0 && channelIndex < 4);
    KnobBoolPtr k = _imp->enabledChan[channelIndex].lock();
    if (k) {
        return k->getValue();
    }

    return true;
}

bool
Node::getSelectedLayer(int inputNb,
                       const std::list<ImagePlaneDesc>& availableLayers,
                       std::bitset<4> *processChannels,
                       bool* isAll,
                       ImagePlaneDesc* layer) const
{
    // If there's a mask channel selector, fetch the mask layer
    int chanIndex = getMaskChannel(inputNb, availableLayers, layer);
    if (chanIndex != -1) {
        *isAll = false;
        Q_UNUSED(chanIndex);
        if (processChannels) {
            (*processChannels)[0] = true;
            (*processChannels)[1] = true;
            (*processChannels)[2] = true;
            (*processChannels)[3] = true;
        }

        return true;
    }


    std::map<int, ChannelSelector>::const_iterator foundSelector = _imp->channelsSelectors.find(inputNb);

    if ( foundSelector == _imp->channelsSelectors.end() ) {
        // Fetch in input what the user has set for the output
        foundSelector = _imp->channelsSelectors.find(-1);
    }


    // Check if the checkbox "All layers" is checked or not
    KnobBoolPtr processAllKnob = _imp->processAllLayersKnob.lock();
    *isAll = false;
    if (processAllKnob) {
        *isAll = processAllKnob->getValue();
    }

    if (!*isAll && foundSelector != _imp->channelsSelectors.end()) {
        *layer = _imp->getSelectedLayerInternal(inputNb, availableLayers, foundSelector->second);
    }

    if (processChannels) {
        if (_imp->hostChannelSelectorEnabled &&  _imp->enabledChan[0].lock() ) {
            (*processChannels)[0] = _imp->enabledChan[0].lock()->getValue();
            (*processChannels)[1] = _imp->enabledChan[1].lock()->getValue();
            (*processChannels)[2] = _imp->enabledChan[2].lock()->getValue();
            (*processChannels)[3] = _imp->enabledChan[3].lock()->getValue();
        } else {
            (*processChannels)[0] = true;
            (*processChannels)[1] = true;
            (*processChannels)[2] = true;
            (*processChannels)[3] = true;
        }
    }
    return foundSelector != _imp->channelsSelectors.end();
}

bool
Node::hasAtLeastOneChannelToProcess() const
{
    std::map<int, ChannelSelector>::const_iterator foundSelector = _imp->channelsSelectors.find(-1);

    if ( foundSelector == _imp->channelsSelectors.end() ) {
        return true;
    }
    if ( _imp->enabledChan[0].lock() ) {
        std::bitset<4> processChannels;
        processChannels[0] = _imp->enabledChan[0].lock()->getValue();
        processChannels[1] = _imp->enabledChan[1].lock()->getValue();
        processChannels[2] = _imp->enabledChan[2].lock()->getValue();
        processChannels[3] = _imp->enabledChan[3].lock()->getValue();
        if (!processChannels[0] && !processChannels[1] && !processChannels[2] && !processChannels[3]) {
            return false;
        }
    }

    return true;
}

void
Node::replaceCustomDataInlabel(const QString & data)
{
    assert( QThread::currentThread() == qApp->thread() );
    KnobStringPtr labelKnob = _imp->nodeLabelKnob.lock();
    if (!labelKnob) {
        return;
    }
    QString label = QString::fromUtf8( labelKnob->getValue().c_str() );
    ///Since the label is html encoded, find the text's start
    int foundFontTag = label.indexOf( QString::fromUtf8("<font") );
    bool htmlPresent =  (foundFontTag != -1);
    ///we're sure this end tag is the one of the font tag
    QString endFont( QString::fromUtf8("\">") );
    int endFontTag = label.indexOf(endFont, foundFontTag);
    QString customTagStart( QString::fromUtf8(NATRON_CUSTOM_HTML_TAG_START) );
    QString customTagEnd( QString::fromUtf8(NATRON_CUSTOM_HTML_TAG_END) );
    int foundNatronCustomDataTag = label.indexOf(customTagStart, endFontTag == -1 ? 0 : endFontTag);
    if (foundNatronCustomDataTag != -1) {
        ///remove the current custom data
        int foundNatronEndTag = label.indexOf(customTagEnd, foundNatronCustomDataTag);
        assert(foundNatronEndTag != -1);

        foundNatronEndTag += customTagEnd.size();
        label.remove(foundNatronCustomDataTag, foundNatronEndTag - foundNatronCustomDataTag);
    }

    int i = htmlPresent ? endFontTag + endFont.size() : 0;
    label.insert(i, customTagStart);
    label.insert(i + customTagStart.size(), data);
    label.insert(i + customTagStart.size() + data.size(), customTagEnd);
    labelKnob->setValue( label.toStdString() );
}

KnobBoolPtr
Node::getDisabledKnob() const
{
    return _imp->disableNodeKnob.lock();
}

bool
Node::isLifetimeActivated(int *firstFrame,
                          int *lastFrame) const
{
    KnobBoolPtr enableLifetimeKnob = _imp->enableLifeTimeKnob.lock();

    if (!enableLifetimeKnob) {
        return false;
    }
    if ( !enableLifetimeKnob->getValue() ) {
        return false;
    }
    KnobIntPtr lifetimeKnob = _imp->lifeTimeKnob.lock();
    *firstFrame = lifetimeKnob->getValue(0);
    *lastFrame = lifetimeKnob->getValue(1);

    return true;
}

bool
Node::isNodeDisabled() const
{
    return isNodeDisabled_internal(true);
}

bool
Node::isNodeDisabledIgnoringLifetime() const
{
    return isNodeDisabled_internal(false);
}

bool
Node::isPluginUnavailable() const
{
    return _imp->pluginUnavailable;
}

bool
Node::refreshPluginAvailability()
{
    assert( QThread::currentThread() == qApp->thread() );
    bool unavailable = false;
    QString message;
    if ( const PlaceholderNode * placeholder = dynamic_cast<const PlaceholderNode * >( _imp->effect.get() ) ) {
        unavailable = true;
        message = placeholder->getDisabledMessage();
    } else if ( _imp->plugin && !_imp->plugin->isOffered() ) {
        unavailable = true;
        message = tr("This node is disabled, and passes its input through: %1. It renders again when a device that it can render with is found.")
                  .arg( PlaceholderNode::getNotOfferedReason(*_imp->plugin) );
    }
    bool messageChanged;
    {
        QMutexLocker k(&_imp->persistentMessageMutex);
        messageChanged = (message != _imp->pluginUnavailableMessage);
        _imp->pluginUnavailableMessage = message;
    }
    const bool changed = (_imp->pluginUnavailable.exchange(unavailable) != unavailable);
    if (!_imp->nodeCreated) {
        // Node::load(): its GUI and its hash come next
        return changed;
    }
    if (changed) {
        // as a change of the Disable parameter: the images and the actions cached for the enabled node don't apply
        _imp->effect->clearActionsCache();
        incrementKnobsAge();
        if ( !_imp->isMultiInstance && !_imp->multiInstanceParent.lock() ) {
            KnobBoolPtr b = _imp->disableNodeKnob.lock();
            Q_EMIT disabledKnobToggled( unavailable || ( b && b->getValue() ) );
        }
        refreshIdentityState();
    }
    if (changed || messageChanged) {
        Q_EMIT persistentMessageChanged();
    }

    return changed;
}

bool
Node::isNodeDisabled_internal(bool atCurrentFrame) const
{
    if (_imp->pluginUnavailable) {
        // (also for the decoder or encoder of a Read or Write node)
        return true;
    }
    KnobBoolPtr b = _imp->disableNodeKnob.lock();
    bool thisDisabled = b ? b->getValue() : false;
    const NodeGroupPtr isContainerGrp = std::dynamic_pointer_cast<NodeGroup>( getGroup() );

    if (isContainerGrp) {
        return thisDisabled || isContainerGrp->getNode()->isNodeDisabled_internal(atCurrentFrame);
    }
    NodePtr ioContainer = getIOContainer();
    if (ioContainer) {
        return ioContainer->isNodeDisabled_internal(atCurrentFrame);
    }
    if (!atCurrentFrame) {
        return thisDisabled;
    }

    int lifeTimeFirst, lifeTimeEnd;
    bool lifeTimeEnabled = isLifetimeActivated(&lifeTimeFirst, &lifeTimeEnd);
    EffectInstancePtr effect = getEffectInstance();
    if (!effect) {
        return thisDisabled;
    }
    double curFrame = effect->getCurrentTime();
    bool enabled = ( !lifeTimeEnabled || (curFrame >= lifeTimeFirst && curFrame <= lifeTimeEnd) ) && !thisDisabled;

    return !enabled;
}

void
Node::setNodeDisabled(bool disabled)
{
    KnobBoolPtr b = _imp->disableNodeKnob.lock();

    if (b) {
        b->setValue(disabled);

        // Clear the actions cache because if this function is called from another thread, the hash will not be incremented
        _imp->effect->clearActionsCache();
    }
}

void
Node::showKeyframesOnTimeline(bool emitSignal)
{
    assert( QThread::currentThread() == qApp->thread() );
    if ( _imp->keyframesDisplayedOnTimeline || appPTR->isBackground() ) {
        return;
    }
    _imp->keyframesDisplayedOnTimeline = true;
    std::list<SequenceTime> keys;
    getAllKnobsKeyframes(&keys);
    getApp()->addMultipleKeyframeIndicatorsAdded(keys, emitSignal);
}

void
Node::hideKeyframesFromTimeline(bool emitSignal)
{
    assert( QThread::currentThread() == qApp->thread() );
    if ( !_imp->keyframesDisplayedOnTimeline || appPTR->isBackground() ) {
        return;
    }
    _imp->keyframesDisplayedOnTimeline = false;
    std::list<SequenceTime> keys;
    getAllKnobsKeyframes(&keys);
    getApp()->removeMultipleKeyframeIndicator(keys, emitSignal);
}

bool
Node::areKeyframesVisibleOnTimeline() const
{
    assert( QThread::currentThread() == qApp->thread() );

    return _imp->keyframesDisplayedOnTimeline;
}

void
Node::getAllKnobsKeyframes(std::list<SequenceTime>* keyframes)
{
    assert(keyframes);
    const KnobsVec & knobs = getKnobs();

    for (U32 i = 0; i < knobs.size(); ++i) {
        if ( knobs[i]->getIsSecret() || !knobs[i]->getIsPersistent() ) {
            continue;
        }
        if ( !knobs[i]->canAnimate() ) {
            continue;
        }
        int dim = knobs[i]->getDimension();
        KnobFile* isFile = dynamic_cast<KnobFile*>( knobs[i].get() );
        if (isFile) {
            ///skip file knobs
            continue;
        }
        for (int j = 0; j < dim; ++j) {
            if ( knobs[i]->canAnimate() && knobs[i]->isAnimated( j, ViewIdx(0) ) ) {
                KeyFrameSet kfs = knobs[i]->getCurve(ViewIdx(0), j)->getKeyFrames_mt_safe();
                for (KeyFrameSet::iterator it = kfs.begin(); it != kfs.end(); ++it) {
                    keyframes->push_back( it->getTime() );
                }
            }
        }
    }
}

std::string
Node::getNodeExtraLabel() const
{
    KnobStringPtr s = _imp->nodeLabelKnob.lock();

    if (s) {
        return s->getValue();
    } else {
        return std::string();
    }
}


bool
Node::isTrackerNodePlugin() const
{
    EffectInstancePtr effect = getEffectInstance();
    if (!effect) {
        return false;
    }

    return effect->isTrackerNodePlugin();
}

bool
Node::isPointTrackerNode() const
{
    return getPluginID() == PLUGINID_OFX_TRACKERPM;
}

bool
Node::isBackdropNode() const
{
    return getPluginID() == PLUGINID_NATRON_BACKDROP;
}

void
Node::updateEffectLabelKnob(const QString & name)
{
    if (!_imp->effect) {
        return;
    }
    KnobIPtr knob = getKnobByName(kNatronOfxParamStringSublabelName);
    KnobString* strKnob = dynamic_cast<KnobString*>( knob.get() );
    if (strKnob) {
        strKnob->setValue( name.toStdString() );
    }
}

bool
Node::canOthersConnectToThisNode() const
{
    if ( dynamic_cast<Backdrop * >( _imp->effect.get() ) ) {
        return false;
    } else if ( dynamic_cast<GroupOutput * >( _imp->effect.get() ) ) {
        return false;
    } else if ( _imp->effect->isWriter() && (_imp->effect->getSequentialPreference() == eSequentialPreferenceOnlySequential) ) {
        return false;
    }
    ///In debug mode only allow connections to Writer nodes
# ifdef DEBUG

    return dynamic_cast<const ViewerInstance*>( _imp->effect.get() ) == NULL;
# else // !DEBUG
    return dynamic_cast<const ViewerInstance*>( _imp->effect.get() ) == NULL /* && !_imp->effect->isWriter()*/;
# endif // !DEBUG
}

void
Node::setNodeIsRenderingInternal(std::list<NodeWPtr>& markedNodes)
{
    ///If marked, we already set render args
    for (std::list<NodeWPtr>::iterator it = markedNodes.begin(); it != markedNodes.end(); ++it) {
        if (it->lock().get() == this) {
            return;
        }
    }

    ///Wait for the main-thread to be done dequeuing the connect actions queue
    if ( QThread::currentThread() != qApp->thread() ) {
        QMutexLocker k(&_imp->nodeIsDequeuingMutex);
        while ( _imp->nodeIsDequeuing && !aborted() ) {
            _imp->nodeIsDequeuingCond.wait(k.mutex());
        }
    }

    ///Increment the node is rendering counter
    {
        QMutexLocker nrLocker(&_imp->nodeIsRenderingMutex);
        ++_imp->nodeIsRendering;
    }


    ///mark this
    markedNodes.push_back( shared_from_this() );

    ///Call recursively

    int maxInpu = getNInputs();
    for (int i = 0; i < maxInpu; ++i) {
        NodePtr input = getInput(i);
        if (input) {
            input->setNodeIsRenderingInternal(markedNodes);
        }
    }
}

RenderingFlagSetter::RenderingFlagSetter(const NodePtr& n)
    : node(n)
    , nodes()
{
    n->setNodeIsRendering(nodes);
}

RenderingFlagSetter::~RenderingFlagSetter()
{
    for (std::list<NodeWPtr>::iterator it = nodes.begin(); it != nodes.end(); ++it) {
        NodePtr n = it->lock();
        if (!n) {
            continue;
        }
        n->unsetNodeIsRendering();
    }
}

void
Node::setNodeIsRendering(std::list<NodeWPtr>& nodes)
{
    setNodeIsRenderingInternal(nodes);
}

void
Node::unsetNodeIsRendering()
{
    bool mustDequeue;
    {
        int nodeIsRendering;
        ///Decrement the node is rendering counter
        QMutexLocker k(&_imp->nodeIsRenderingMutex);
        if (_imp->nodeIsRendering > 1) {
            --_imp->nodeIsRendering;
        } else {
            _imp->nodeIsRendering = 0;
        }
        nodeIsRendering = _imp->nodeIsRendering;


        mustDequeue = nodeIsRendering == 0 && !appPTR->isBackground();
    }

    if (mustDequeue) {
        Q_EMIT mustDequeueActions();
    }
}

bool
Node::isNodeRendering() const
{
    QMutexLocker k(&_imp->nodeIsRenderingMutex);

    return _imp->nodeIsRendering > 0;
}

void
Node::dequeueActions()
{
    assert( QThread::currentThread() == qApp->thread() );

    ///Flag that the node is dequeuing.
    {
        QMutexLocker k(&_imp->nodeIsDequeuingMutex);
        assert(!_imp->nodeIsDequeuing);
        _imp->nodeIsDequeuing = true;
    }
    bool hasChanged = false;
    // the values of a node rendering to disk are set when its render ends
    // (EffectInstance::applyValuesQueuedDuringDiskRender()), not between two of its frames
    if ( _imp->effect && !_imp->effect->isDiskRenderInProgress() ) {
        hasChanged |= _imp->effect->dequeueValuesSet();
    }
    if (_imp->effect) {
        NodeGroup* isGroup = dynamic_cast<NodeGroup*>( _imp->effect.get() );
        if (isGroup) {
            isGroup->dequeueConnexions();
        }
    }
    if (_imp->rotoContext) {
        _imp->rotoContext->dequeueGuiActions();
    }


    std::set<int> inputChanges;
    std::set<int> changesInNodeTree; // those that the user didn't make
    changesInNodeTree.swap(_imp->inputsQueuedInNodeTree);
    std::vector<std::pair<NodePtr, NodePtr> > renderInputChanges; // (old, new) render inputs
    {
        QMutexLocker k(&_imp->inputsMutex);
        assert( _imp->guiInputs.size() == _imp->inputs.size() );

        for (std::size_t i = 0; i < _imp->inputs.size(); ++i) {
            NodePtr inp = _imp->inputs[i].lock();
            NodePtr guiInp = _imp->guiInputs[i].lock();
            if (inp != guiInp) {
                inputChanges.insert(i);
                _imp->inputs[i] = guiInp;
                renderInputChanges.push_back( std::make_pair(inp, guiInp) );
            }
        }
    }
    // The render outputs of a node list the nodes that have it as a render input, once per input, as its GUI outputs
    // do for the GUI inputs: they change with the render inputs of this node, not when the node itself dequeues (the
    // cycle check walks them, Node::isUpstreamOf(), #2186). Copying the GUI outputs of this node to its render outputs
    // dropped an output whose render inputs were not dequeued yet.
    for (std::vector<std::pair<NodePtr, NodePtr> >::const_iterator it = renderInputChanges.begin(); it != renderInputChanges.end(); ++it) {
        // (nothing to remove for a node that deactivate() took out of the graph: it removed it)
        removeFromOutputsOf( it->first, NodePtr() );
        // as in connectInput(): a node that deactivate() took out of the graph is not in the outputs of its inputs
        if (!_imp->removedFromInputsOutputs) {
            addToOutputsOf( it->second, NodePtr() );
        }
    }

    if ( !inputChanges.empty() ) {
        beginInputEdition();
        hasChanged = true;
        for (std::set<int>::iterator it = inputChanges.begin(); it != inputChanges.end(); ++it) {
            onInputChanged( *it, true, !changesInNodeTree.count(*it) );
        }
        endInputEdition(true);
    }
    if (hasChanged) {
        computeHash();
        refreshIdentityState();
    }

    {
        QMutexLocker k(&_imp->nodeIsDequeuingMutex);
        //Another slots in this thread might have aborted the dequeuing
        if (_imp->nodeIsDequeuing) {
            _imp->nodeIsDequeuing = false;

            //There might be multiple threads waiting
            _imp->nodeIsDequeuingCond.wakeAll();
        }
    }
    // a render to disk of this node that waited for its values set during the last one
    if (_imp->effect) {
        _imp->effect->startRenderWaitingForHeldValues();
    }
} // Node::dequeueActions

/**
 * @brief Visits node for addIdentityNodesDownstream(): if it is not an identity at time and view, adds it to outputs
 * and returns nothing, else returns the nodes to visit next, in order (its outputs).
 **/
static NodesWList
addIdentityNode(const Node* caller,
                const Node* node,
                double time,
                ViewIdx view,
                std::list<const Node*>* outputs)
{
    if (caller != node) {
        ParallelRenderArgsPtr inputFrameArgs = node->getEffectInstance()->getParallelRenderArgsTLS();
        const FrameViewRequest* request = 0;
        bool isIdentity = false;
        if (inputFrameArgs && inputFrameArgs->request) {
            request = inputFrameArgs->request->getFrameViewRequest(time, view);
            if (request) {
                isIdentity = request->globalData.identityInputNb != -1;
            }
        }

        if (!request) {
            /*
               Very unlikely that there's no request pass. But we still check
             */
            double inputTimeId;
            ViewIdx identityView;
            int inputNbId;
            U64 renderHash;

            renderHash = node->getEffectInstance()->getRenderHash();

            RectI format = node->getEffectInstance()->getOutputFormat();

            isIdentity = node->getEffectInstance()->isIdentity_public(true, renderHash, time, RenderScale::identity, format, view, &inputTimeId, &identityView, &inputNbId);
        }


        if (!isIdentity) {
            outputs->push_back(node);

            return NodesWList();
        }
    }

    ///Append outputs of this node instead
    NodesWList nodeOutputs;
    node->getOutputs_mt_safe(nodeOutputs);
    NodesWList outputsToAdd;
    for (NodesWList::iterator it = nodeOutputs.begin(); it != nodeOutputs.end(); ++it) {
        NodePtr output = it->lock();
        if (!output) {
            continue;
        }
        GroupOutput* isOutputNode = dynamic_cast<GroupOutput*>( output->getEffectInstance().get() );
        //If the node is an output node, add all the outputs of the group node instead
        if (isOutputNode) {
            NodeCollectionPtr collection = output->getGroup();
            assert(collection);
            NodeGroup* isGrp = dynamic_cast<NodeGroup*>( collection.get() );
            if (isGrp) {
                NodesWList groupOutputs;
                isGrp->getNode()->getOutputs_mt_safe(groupOutputs);
                for (NodesWList::iterator it2 = groupOutputs.begin(); it2 != groupOutputs.end(); ++it2) {
                    outputsToAdd.push_back(*it2);
                }
            }
        }

        //If the node is a group, add all its inputs
        NodeGroup* isGrp = dynamic_cast<NodeGroup*>(output->getEffectInstance().get());
        if (isGrp) {
            NodesList inputOutputs;
            isGrp->getInputsOutputs(&inputOutputs, false);
            for (NodesList::iterator it2 = inputOutputs.begin(); it2 != inputOutputs.end(); ++it2) {
                outputsToAdd.push_back(*it2);
            }

        }

    }
    nodeOutputs.insert( nodeOutputs.end(), outputsToAdd.begin(), outputsToAdd.end() );

    return nodeOutputs;
} // addIdentityNode

/**
 * @brief Adds to outputs the first nodes downstream of caller that are not identities at time and view (the identity
 * nodes are skipped, and the nodes downstream of them are added instead).
 **/
static void
addIdentityNodesDownstream(const Node* caller,
                           double time,
                           ViewIdx view,
                           std::list<const Node*>* outputs)
{
    std::unordered_set<const Node*> visited;

    visitNodesDepthFirst( caller, visited, [caller, time, view, outputs](const Node * node) {
        return lockNodes( addIdentityNode(caller, node, time, view, outputs) );
    } );
} // addIdentityNodesDownstream

bool
Node::shouldCacheOutput(bool isFrameVaryingOrAnimated,
                        double time,
                        ViewIdx view,
                        int /*visitsCount*/) const
{
    /*
     * Here is a list of reasons when caching is enabled for a node:
     * - It is references multiple times below in the graph
     * - Its single output has its settings panel opened,  meaning the user is actively editing the output
     * - The force caching parameter in the "Node" tab is checked
     * - The aggressive caching preference of Natron is checked
     * - We are in a recursive action (such as an analysis)
     * - The plug-in does temporal clip access
     * - Preview image is enabled (and Natron is not running in background)
     * - The node is a direct input of a viewer, this is to overcome linear graphs where all nodes would not be cached
     * - The node is not frame varying, meaning it will always produce the same image at any time
     * - The node is a roto node and it is being edited
     * - The node does not support tiles
     */

    EffectInstancePtr effect = getEffectInstance();
    if (!effect) {
        return false;
    }

    std::list<const Node*> outputs;
    addIdentityNodesDownstream(this, time, view, &outputs);
    std::size_t sz = outputs.size();

    if (sz > 1) {
        ///The node is referenced multiple times below, cache it
        return true;
    } else {
        if (sz == 1) {
            const Node* output = outputs.front();
            ViewerInstance* isViewer = output->isEffectViewer();
            if (isViewer) {
                int activeInputs[2];
                isViewer->getActiveInputs(activeInputs[0], activeInputs[1]);
                if ( (output->getInput(activeInputs[0]).get() == this) ||
                     ( output->getInput(activeInputs[1]).get() == this) ) {
                    ///The node is a direct input of the viewer. Cache it because it is likely the user will make

                    ///changes to the viewer that will need this image.
                    return true;
                }
            }

            RotoPaint* isRoto = dynamic_cast<RotoPaint*>(output->getEffectInstance().get());
            if (isRoto) {
                // THe roto internally makes multiple references to the input so cache it
                return true;
            }

            if (!isFrameVaryingOrAnimated) {
                //This image never changes, cache it once.
                return true;
            }
            if ( output->isSettingsPanelVisible() ) {
                //Output node has panel opened, meaning the user is likely to be heavily editing

                //that output node, hence requesting this node a lot. Cache it.
                return true;
            }
            if ( effect->doesTemporalClipAccess() ) {
                //Very heavy to compute since many frames are fetched upstream. Cache it.
                return true;
            }
            if ( !effect->supportsTiles() ) {
                //No tiles, image is going to be produced fully, cache it to prevent multiple access

                //with different RoIs
                return true;
            }
            if (effect->getRecursionLevel() > 0) {
                //We are in a call from getImage() and the image needs to be computed, so likely in an

                //analysis pass. Cache it because the image is likely to get asked for severla times.
                return true;
            }
            if ( isForceCachingEnabled() ) {
                //Users wants it cached
                return true;
            }
            NodeGroup* parentIsGroup = dynamic_cast<NodeGroup*>( getGroup().get() );
            if ( parentIsGroup && parentIsGroup->getNode()->isForceCachingEnabled() && (parentIsGroup->getOutputNodeInput(false).get() == this) ) {
                //if the parent node is a group and it has its force caching enabled, cache the output of the Group Output's node input.
                return true;
            }

            if ( appPTR->isAggressiveCachingEnabled() ) {
                ///Users wants all nodes cached
                return true;
            }

            if ( isPreviewEnabled() && !appPTR->isBackground() ) {
                // The node has a preview, refreshed after each change: cache its output, so that the image of a
                // preview and the images of the Viewer's renders are rendered once. For an OpenFX node, the image of
                // the preview is a thumbnail render, cached apart from the Viewer's (makePreviewImage()): the preview
                // and the Viewer each find their own image of the node again, and share the images of its inputs.
                return true;
            }

            if ( isRotoPaintingNode() && isSettingsPanelVisible() ) {
                ///The Roto node is being edited, cache its output (special case because Roto has an internal node tree)
                return true;
            }

            const NodePtr attachedStrokeContextNode = getRotoNodeOfItem( _imp->paintStroke.lock() );
            if ( attachedStrokeContextNode && attachedStrokeContextNode->isSettingsPanelVisible() ) {
                ///Internal RotoPaint tree and the Roto node has its settings panel opened, cache it.
                return true;
            }
        } else {
            // outputs == 0, never cache, unless explicitly set or rotopaint internal node
            const NodePtr attachedStrokeContextNode = getRotoNodeOfItem( _imp->paintStroke.lock() );

            return isForceCachingEnabled() || appPTR->isAggressiveCachingEnabled() ||
                   ( attachedStrokeContextNode && attachedStrokeContextNode->isSettingsPanelVisible() );
        }
    }

    return false;
} // Node::shouldCacheOutput

void
Node::refreshStatesDerivedFromSelectors(const std::function<bool(const KnobIPtr&)>& stateSetByScript)
{
    // whether the script that has ended set All or the output layer menu (see below)
    const bool outputSetByScript = _imp->outputSelectorSetByScript;
    _imp->outputSelectorSetByScript = false;
    // as Implementation::onMaskSelectorChanged(): None disables the checkbox, another channel enables it. The active
    // entry, not the index: a channel that the menu doesn't offer yet (the mask input isn't connected, or the inputs
    // aren't refreshed yet, as for a PyPlug created from a project or a paste) is the active entry, with the index of
    // None (KnobChoice::setMissingOptionFromScript()); "None" is the ID of the first option (refreshChannelSelectors())
    for (std::map<int, MaskSelector>::const_iterator it = _imp->maskSelectors.begin(); it != _imp->maskSelectors.end(); ++it) {
        const KnobChoicePtr channel = it->second.channel.lock();
        const KnobBoolPtr enabled = it->second.enabled.lock();
        if ( channel && enabled && !stateSetByScript(enabled) ) {
            enabled->setEnabled( 0, channel->getActiveEntry().id != "None" );
        }
    }
    // as Implementation::onLayerChanged() for the output: All hides the checkboxes and the layer menus (the output's
    // and the inputs'); another layer hides the checkboxes of the channels that it lacks (refreshEnabledKnobsLabel())
    const KnobBoolPtr processAll = _imp->processAllLayersKnob.lock();
    if ( !processAll || !processAll->getValue() ) {
        const std::map<int, ChannelSelector>::const_iterator output = _imp->channelsSelectors.find(-1);
        if ( (output == _imp->channelsSelectors.end()) || !_imp->effect || !getApp() ) {
            return;
        }
        std::list<ImagePlaneDesc> availablePlanes;
        _imp->effect->getAvailableLayers(getApp()->getTimeLine()->currentFrame(), ViewIdx(0), -1, &availablePlanes);
        const std::size_t count = _imp->getSelectedLayerInternal(-1, availablePlanes, output->second).getChannels().size();
        if (count == 0) {
            // not an available layer: leave the states as they are
            return;
        }
        for (int i = 0; i < 4; ++i) {
            const KnobBoolPtr enabled = _imp->enabledChan[i].lock();
            if ( enabled && !stateSetByScript(enabled) ) {
                // a single channel is shown in the A checkbox
                enabled->setSecret( (count == 1) ? (i < 3) : ( i >= static_cast<int>(count) ) );
            }
        }

        return;
    }
    // All at its default (a plug-in that renders all the requested planes, such as LensDistortion), and a script that
    // set neither All nor the output layer menu: as a script that Natron 2.5 exported, which writes the values that are
    // not the defaults; Natron 2.5's handler, which ran when the script set one of them, then hid nothing, and an .ntp
    // load doesn't either
    if ( ( processAll->getValue() == processAll->getDefaultValue(0) ) && !outputSetByScript ) {
        return;
    }
    for (int i = 0; i < 4; ++i) {
        const KnobBoolPtr enabled = _imp->enabledChan[i].lock();
        if ( enabled && !stateSetByScript(enabled) ) {
            enabled->setSecret(true);
        }
    }
    for (std::map<int, ChannelSelector>::const_iterator it = _imp->channelsSelectors.begin(); it != _imp->channelsSelectors.end(); ++it) {
        const KnobChoicePtr layer = it->second.layer.lock();
        if ( layer && !stateSetByScript(layer) ) {
            layer->setSecret(true);
        }
    }
}

Node::DerivedStateEnum
Node::getStateDerivedFromSelectors(const KnobI* knob) const
{
    if (!knob) {
        return eDerivedStateNone;
    }
    for (std::map<int, MaskSelector>::const_iterator it = _imp->maskSelectors.begin(); it != _imp->maskSelectors.end(); ++it) {
        if (it->second.enabled.lock().get() == knob) {
            return eDerivedStateEnabled;
        }
    }
    for (int i = 0; i < 4; ++i) {
        if (_imp->enabledChan[i].lock().get() == knob) {
            return eDerivedStateVisible;
        }
    }
    for (std::map<int, ChannelSelector>::const_iterator it = _imp->channelsSelectors.begin(); it != _imp->channelsSelectors.end(); ++it) {
        if (it->second.layer.lock().get() == knob) {
            return eDerivedStateVisible;
        }
    }

    return eDerivedStateNone;
}

bool
Node::refreshLayersChoiceSecretness(int inputNb)
{
    std::map<int, ChannelSelector>::iterator foundChan = _imp->channelsSelectors.find(inputNb);
    NodePtr inp = getInputInternal(false /*useGuiInput*/, false /*useGroupRedirections*/, inputNb);

    if ( foundChan != _imp->channelsSelectors.end() ) {
        std::map<int, ChannelSelector>::iterator foundOuptut = _imp->channelsSelectors.find(-1);
        bool outputIsAll = false;
        if ( foundOuptut != _imp->channelsSelectors.end() ) {
            KnobChoicePtr outputChoice = foundOuptut->second.layer.lock();
            if (outputChoice) {
                outputIsAll = _imp->processAllLayersKnob.lock()->getValue();
            }
        }
        KnobChoicePtr chanChoice = foundChan->second.layer.lock();
        if (chanChoice) {
            bool isSecret = chanChoice->getIsSecret();
            bool mustBeSecret = !inp.get() || outputIsAll;
            bool changed = isSecret != mustBeSecret;
            if (changed) {
                chanChoice->setSecret(mustBeSecret);

                return true;
            }
        }
    }

    return false;
}

bool
Node::refreshMaskEnabledNess(int inputNb)
{
    std::map<int, MaskSelector>::iterator found = _imp->maskSelectors.find(inputNb);
    NodePtr inp = getInput(inputNb);
    bool changed = false;

    if ( found != _imp->maskSelectors.end() ) {
        if (found->second.keepRestoredEnabled) {
            const AppInstancePtr app = getApp();
            if ( app && app->isCreatingNodeTree() ) {
                // the load connects the input: the checkbox stays as it was saved
                return false;
            }
            found->second.keepRestoredEnabled = false;
        }
        KnobBoolPtr enabled = found->second.enabled.lock();
        assert(enabled);
        enabled->blockValueChanges();
        bool curValue = enabled->getValue();
        bool newValue = inp ? true : false;
        changed = curValue != newValue;
        if (changed) {
            enabled->setValue(newValue);
        }
        enabled->unblockValueChanges();
    }

    return changed;
}

void
Node::onMaskChannelChosenByScript(const KnobIPtr& knob,
                                  int chosenIndex)
{
    // the option chosen, not the value of the knob, which a set queued during a render doesn't change yet
    if (chosenIndex != kMaskChannelNoneEntry) {
        return;
    }
    if ( QThread::currentThread() != qApp->thread() ) {
        // natron25Default and the checkbox are changed on the main thread only, as in onEffectKnobValueChanged():
        // a script of a render thread (a render callback) or of a Python thread sets them there
        const NodeWPtr weakThis = shared_from_this();
        const KnobIWPtr weakKnob = knob;
        QMetaObject::invokeMethod(qApp, [weakThis, weakKnob, chosenIndex]() {
            const NodePtr node = weakThis.lock();
            const KnobIPtr k = weakKnob.lock();
            if (node && k) {
                node->onMaskChannelChosenByScript(k, chosenIndex);
            }
        }, Qt::QueuedConnection);

        return;
    }
    for (std::map<int, MaskSelector>::iterator it = _imp->maskSelectors.begin(); it != _imp->maskSelectors.end(); ++it) {
        const KnobChoicePtr channel = it->second.channel.lock();
        if (channel != knob) {
            continue;
        }
        // A mask that a project of Natron 2.5 left at its default shows None, with its checkbox checked, where the
        // menu has no 5th entry (refreshChannelSelectors()). In Natron 2.5 its value was the out-of-range default, so
        // that a script that set None changed it, and the value-change handler unchecked the checkbox; here the value
        // is already None, and the set changes nothing: do what that handler does (onEffectKnobValueChanged()). A set
        // that changes the value has run it already, which cleared natron25Default.
        if (it->second.natron25Default) {
            it->second.natron25Default = false;
            _imp->onMaskSelectorChanged(it->first, it->second);
        }
        break;
    }
}

bool
Node::refreshDraftFlagInternal(const std::vector<NodeWPtr>& inputs)
{
    bool hasDraftInput = false;

    for (std::size_t i = 0; i < inputs.size(); ++i) {
        NodePtr input = inputs[i].lock();
        if (input) {
            hasDraftInput |= input->isDraftModeUsed();
        }
    }
    hasDraftInput |= _imp->effect->supportsRenderQuality();
    bool changed;
    {
        QMutexLocker k(&_imp->pluginsPropMutex);
        changed = _imp->draftModeUsed != hasDraftInput;
        _imp->draftModeUsed = hasDraftInput;
    }

    return changed;
}

void
Node::refreshAllInputRelatedData(bool canChangeValues)
{
    refreshAllInputRelatedData( canChangeValues, getInputs_copy() );
}

bool
Node::refreshAllInputRelatedData(bool /*canChangeValues*/,
                                 const std::vector<NodeWPtr>& inputs)
{
    assert( QThread::currentThread() == qApp->thread() );
    RefreshingInputData_RAII _refreshingflag( _imp.get() );
    bool hasChanged = false;
    hasChanged |= refreshDraftFlagInternal(inputs);

    bool loadingProject = getApp()->getProject()->isLoadingProject();
    ///if all non optional clips are connected, call getClipPrefs
    ///The clip preferences action is never called until all non optional clips have been attached to the plugin.
    /// EDIT: we allow calling getClipPreferences even if some non optional clip is not connected so that layer menus get properly created
    const bool canCallRefreshMetadata = true; // = !hasMandatoryInputDisconnected();

    if (canCallRefreshMetadata) {
        // While a project loads, the actions run before this node's clip preferences may have cached results that don't
        // hold under the hash it keeps: forget them. An .ntp load forces the hash saved in the file, while the actions
        // run when the nodes were created may have failed (e.g. empty RoDs). A Python project's nodes have their
        // hashes, but a plug-in's clip preferences may set what its getClipComponents reads (the options of its layer
        // menus) without changing its hash, and the encoder of a Write created again from its node's state
        // (AppInstance::runPythonProjectScript()) asks the nodes upstream for their layers before they had their clip
        // preferences: the Support library's default reply to a failure of their getClipComponents was cached.
        if ( loadingProject || getApp()->getProject()->isRunningPythonProjectScript() ) {
            _imp->effect->clearActionsCache();
        }

        double time = (double)getApp()->getTimeLine()->currentFrame();
        ///Render scale support might not have been set already because getRegionOfDefinition could have failed until all non optional inputs were connected
        if (_imp->effect->supportsRenderScaleMaybe() == EffectInstance::eSupportsMaybe) {
            RectD rod;
            StatusEnum stat = _imp->effect->getRegionOfDefinition(getHashValue(), time, RenderScale::identity, ViewIdx(0), &rod);
            if (stat != eStatusFailed) {
                stat = _imp->effect->getRegionOfDefinition(getHashValue(), time, RenderScale::fromMipmapLevel(1), ViewIdx(0), &rod);
                if (stat != eStatusFailed) {
                    _imp->effect->setSupportsRenderScaleMaybe(EffectInstance::eSupportsYes);
                } else {
                    _imp->effect->setSupportsRenderScaleMaybe(EffectInstance::eSupportsNo);
                }
            }
        }
        hasChanged |= _imp->effect->refreshMetadata_public(false);
    }

    hasChanged |= refreshChannelSelectors();

    refreshIdentityState();

    if (loadingProject) {
        //When loading the project, refresh the hash of the nodes in a recursive manner in the proper order
        //for the disk cache to work
        hasChanged |= computeHashInternal();
    }

    {
        QMutexLocker k(&_imp->pluginsPropMutex);
        _imp->mustComputeInputRelatedData = false;
    }

    return hasChanged;
} // Node::refreshAllInputRelatedData

void
Node::refreshInputRelatedDataInternal(InputRelatedDataRefresh& refresh)
{
    // The former recursion, on this node (which the caller has visited downstream), with mark = false, and on its
    // inputs, with mark = true:
    //     void refresh(n, mark) {
    //         if ( !n->isInputRelatedDataDirty() || (mark && n is visited downstream or refreshed upstream) ) return;
    //         for (i : inputs of n, in order) {
    //             if (n->getRealInput(i) is dirty) refresh(n->getRealInput(i), true);
    //             inputs[i] = n->getInput(i);
    //             if (inputs[i] is dirty) refresh(inputs[i], true);
    //         }
    //         if (mark) n is refreshed upstream;
    //         n->refreshAllInputRelatedData(false, inputs);
    //         if (n is a RotoPaint node) its bottom Merge node->refreshInputRelatedDataRecursiveInternal(refresh);
    //     }
    // without its stack frame per node, which may overflow the stack on project load (#1628). The walk downstream of the
    // bottom Merge node stays nested once: the nodes downstream of it are inside the RotoPaint node, and none of them is a
    // RotoPaint node.
    // getInput() skips the Group nodes, their Output nodes and their Input nodes: the input as connected
    // (getRealInput()), which may be one of them, is refreshed first, so that a refresh from the node after a Group
    // reaches the Group and its Input nodes, as on project load (#2100). The inputs passed to
    // refreshAllInputRelatedData() are still those of getInput().
    if ( !isInputRelatedDataDirty() ) {
        return;
    }
    const auto mustRefresh = [&refresh](const NodePtr & node) {
        return node && node->isInputRelatedDataDirty() &&
               !refresh.visitedDownstream.count( node.get() ) && !refresh.refreshedUpstream.count( node.get() );
    };
    struct Refresh
    {
        NodePtr node;
        std::vector<NodeWPtr> inputs;
        int nextInput;
    };
    std::vector<Refresh> toRefresh; // the path from this node to the current one
    toRefresh.push_back( Refresh{shared_from_this(), std::vector<NodeWPtr>( getNInputs() ), 0} );
    while ( !toRefresh.empty() ) {
        Refresh& current = toRefresh.back();
        if ( current.nextInput < (int)current.inputs.size() ) {
            const int i = current.nextInput;
            // the input as connected first; once it is refreshed (or if it needn't be), the input of getInput()
            NodePtr input = current.node->getRealInput(i);
            if ( !mustRefresh(input) ) {
                ++current.nextInput;
                input = current.node->getInput(i);
                current.inputs[i] = input;
            }
            if ( mustRefresh(input) ) {
                const int nInputs = input->getNInputs();
                toRefresh.push_back( Refresh{std::move(input), std::vector<NodeWPtr>(nInputs), 0} ); // invalidates current
            }
            continue;
        }
        const Refresh refreshed = std::move(current);
        toRefresh.pop_back(); // invalidates current
        if ( !toRefresh.empty() ) { // not this node
            refresh.refreshedUpstream.insert( refreshed.node.get() );
        }
        refreshed.node->refreshAllInputRelatedData(false, refreshed.inputs);

        if ( refreshed.node->isRotoPaintingNode() ) {
            RotoContextPtr roto = refreshed.node->getRotoContext();
            assert(roto);
            NodePtr bottomMerge = roto->getRotoPaintBottomMergeNode();
            if (bottomMerge) {
                bottomMerge->refreshInputRelatedDataRecursiveInternal(refresh);
            }
        }
    }
} // Node::refreshInputRelatedDataInternal

bool
Node::isInputRelatedDataDirty() const
{
    QMutexLocker k(&_imp->pluginsPropMutex);

    return _imp->mustComputeInputRelatedData;
}

void
Node::forceRefreshAllInputRelatedData()
{
    markInputRelatedDataDirtyRecursive();
    // on a Group, the Group node, then its Input nodes and the nodes downstream of them (#1989, #2100)
    refreshInputRelatedDataRecursive();
}

void
Node::markAllInputRelatedDataDirty()
{
    {
        QMutexLocker k(&_imp->pluginsPropMutex);
        _imp->mustComputeInputRelatedData = true;
    }
    if ( isRotoPaintingNode() ) {
        RotoContextPtr roto = getRotoContext();
        assert(roto);
        NodesList rotoNodes;
        roto->getRotoPaintTreeNodes(&rotoNodes);
        for (NodesList::iterator it = rotoNodes.begin(); it != rotoNodes.end(); ++it) {
            (*it)->markAllInputRelatedDataDirty();
        }
    }
}

void
Node::markInputRelatedDataDirtyRecursive()
{
    // This node and every node downstream (getInputRelatedDataOutputs()), each once, in the order of the former
    // recursion (#1628)
    std::unordered_set<const Node*> marked;

    visitNodesDepthFirst( this, marked, [](Node * node) {
        node->markAllInputRelatedDataDirty();
        NodesList outputs;
        node->getInputRelatedDataOutputs(outputs);

        return outputs;
    } );
}

void
Node::refreshInputRelatedDataRecursiveInternal(InputRelatedDataRefresh& refresh)
{
    // The former recursion
    //     void refreshDownstream(n) {
    //         if ( n->getApp()->isCreatingNodeTree() || n is visited downstream ) return;
    //         n is visited downstream; n->refreshInputRelatedDataInternal(refresh);
    //         for (output : outputs of n, in order) refreshDownstream(output);
    //     }
    // without its stack frame per node (#1628). A node that refreshInputRelatedDataInternal() refreshed upstream, through
    // the dirty inputs of a node, is still visited here (it is already clean, so it isn't refreshed again): its other
    // outputs, which may not be downstream of that node, are refreshed too (#1951).
    std::vector<NodePtr> toVisit; // the nodes to visit, last first
    NodePtr node = shared_from_this();
    for (;;) {
        if ( !node->getApp()->isCreatingNodeTree() && refresh.visitedDownstream.insert( node.get() ).second ) {
            node->refreshInputRelatedDataInternal(refresh);
            // Now notify the outputs that we have changed
            NodesList outputs;
            node->getInputRelatedDataOutputs(outputs);
            toVisit.insert( toVisit.end(), outputs.rbegin(), outputs.rend() );
        }
        if ( toVisit.empty() ) {
            break;
        }
        node = std::move( toVisit.back() );
        toVisit.pop_back();
    }
}

void
Node::refreshInputRelatedDataRecursive()
{
    InputRelatedDataRefresh refresh;

    refreshInputRelatedDataRecursiveInternal(refresh);
}

bool
Node::isDraftModeUsed() const
{
    QMutexLocker k(&_imp->pluginsPropMutex);

    return _imp->draftModeUsed;
}

NATRON_NAMESPACE_ANONYMOUS_ENTER
// A node that sets its GUI data while a Python project is loaded: the file has GUI data (see
// Project::fileHasGuiData())
void
notifyGuiDataSet(const Node& node)
{
    // the nodes of a PyPlug instance are placed by the PyPlug, not by the file, unless they are those that the file
    // saved for it (#2950)
    for (NodeCollectionPtr collection = node.getGroup(); collection; ) {
        NodeGroup* isGroup = dynamic_cast<NodeGroup*>( collection.get() );
        if (!isGroup) {
            break;
        }
        NodePtr groupNode = isGroup->getNode();
        if ( !groupNode || ( groupNode->isPyPlug() && !groupNode->isPyPlugFromSavedGroup() ) ) {
            return;
        }
        collection = groupNode->getGroup();
    }
    AppInstancePtr app = node.getApp();
    ProjectPtr project = app ? app->getProject() : ProjectPtr();

    if (project) {
        project->onGuiDataSet();
    }
}

// The GUI data of a node without a NodeGui, created if it has none (see Node::getGuiDataWithoutGui())
NodeGuiSerialization&
guiDataWithoutGui(NodeGuiSerializationPtr& data)
{
    if (!data) {
        data = std::make_shared<NodeGuiSerialization>();
    }

    return *data;
}
NATRON_NAMESPACE_ANONYMOUS_EXIT

void
Node::setPosition(double x,
                  double y)
{
    NodeGuiIPtr gui = _imp->guiPointer.lock();

    if (gui) {
        gui->setPosition(x, y);
    } else {
        QMutexLocker l(&_imp->guiDataMutex);
        guiDataWithoutGui(_imp->guiDataWithoutGui).setPosition(x, y);
    }
    notifyGuiDataSet(*this);
}

void
Node::getPosition(double *x,
                  double *y) const
{
    NodeGuiIPtr gui = _imp->guiPointer.lock();

    if (gui) {
        gui->getPosition(x, y);
    } else {
        QMutexLocker l(&_imp->guiDataMutex);
        if (_imp->guiDataWithoutGui) {
            *x = _imp->guiDataWithoutGui->getX();
            *y = _imp->guiDataWithoutGui->getY();
        } else {
            *x = 0.;
            *y = 0.;
        }
    }
}

void
Node::setSize(double w,
              double h)
{
    NodeGuiIPtr gui = _imp->guiPointer.lock();

    if (gui) {
        gui->setSize(w, h);
    } else {
        QMutexLocker l(&_imp->guiDataMutex);
        guiDataWithoutGui(_imp->guiDataWithoutGui).setSize(w, h);
    }
    notifyGuiDataSet(*this);
}

void
Node::getSize(double* w,
              double* h) const
{
    NodeGuiIPtr gui = _imp->guiPointer.lock();

    if (gui) {
        gui->getSize(w, h);
    } else {
        QMutexLocker l(&_imp->guiDataMutex);
        if (_imp->guiDataWithoutGui) {
            _imp->guiDataWithoutGui->getSize(w, h);
        } else {
            *w = 0.;
            *h = 0.;
        }
    }
}

bool
Node::getColor(double* r,
               double *g,
               double* b) const
{
    NodeGuiIPtr gui = _imp->guiPointer.lock();

    if (gui) {
        gui->getColor(r, g, b);

        return true;
    }
    QMutexLocker l(&_imp->guiDataMutex);
    if ( _imp->guiDataWithoutGui && _imp->guiDataWithoutGui->colorWasFound() ) {
        float fr, fg, fb;
        _imp->guiDataWithoutGui->getColor(&fr, &fg, &fb);
        *r = fr;
        *g = fg;
        *b = fb;

        return true;
    }
    *r = 0.;
    *g = 0.;
    *b = 0.;

    return false;
}

void
Node::setColor(double r,
               double g,
               double b)
{
    NodeGuiIPtr gui = _imp->guiPointer.lock();

    if (gui) {
        gui->setColor(r, g, b);
    } else {
        QMutexLocker l(&_imp->guiDataMutex);
        guiDataWithoutGui(_imp->guiDataWithoutGui).setColor( static_cast<float>(r), static_cast<float>(g), static_cast<float>(b) );
    }
    notifyGuiDataSet(*this);
}

void
Node::getDefaultColor(double* r,
                      double* g,
                      double* b) const
{
    SettingsPtr settings = appPTR->getCurrentSettings();
    EffectInstancePtr effect = getEffectInstance();
    std::list<std::string> grouping;

    getPluginGrouping(&grouping);
    const std::string majGroup = grouping.empty() ? "" : grouping.front();
    float fr, fg, fb;
    if ( effect && effect->isReader() ) {
        settings->getReaderColor(&fr, &fg, &fb);
    } else if ( dynamic_cast<Backdrop * >( effect.get() ) ) {
        settings->getDefaultBackdropColor(&fr, &fg, &fb);
    } else if ( effect && effect->isWriter() ) {
        settings->getWriterColor(&fr, &fg, &fb);
    } else if ( effect && effect->isGenerator() ) {
        settings->getGeneratorColor(&fr, &fg, &fb);
    } else if (majGroup == PLUGIN_GROUP_COLOR) {
        settings->getColorGroupColor(&fr, &fg, &fb);
    } else if (majGroup == PLUGIN_GROUP_FILTER) {
        settings->getFilterGroupColor(&fr, &fg, &fb);
    } else if (majGroup == PLUGIN_GROUP_CHANNEL) {
        settings->getChannelGroupColor(&fr, &fg, &fb);
    } else if (majGroup == PLUGIN_GROUP_KEYER) {
        settings->getKeyerGroupColor(&fr, &fg, &fb);
    } else if (majGroup == PLUGIN_GROUP_MERGE) {
        settings->getMergeGroupColor(&fr, &fg, &fb);
    } else if (majGroup == PLUGIN_GROUP_PAINT) {
        settings->getDrawGroupColor(&fr, &fg, &fb);
    } else if (majGroup == PLUGIN_GROUP_TIME) {
        settings->getTimeGroupColor(&fr, &fg, &fb);
    } else if (majGroup == PLUGIN_GROUP_TRANSFORM) {
        settings->getTransformGroupColor(&fr, &fg, &fb);
    } else if (majGroup == PLUGIN_GROUP_MULTIVIEW) {
        settings->getViewsGroupColor(&fr, &fg, &fb);
    } else if (majGroup == PLUGIN_GROUP_DEEP) {
        settings->getDeepGroupColor(&fr, &fg, &fb);
    } else {
        settings->getDefaultNodeColor(&fr, &fg, &fb);
    }
    *r = Image::clamp<double>(fr, 0., 1.);
    *g = Image::clamp<double>(fg, 0., 1.);
    *b = Image::clamp<double>(fb, 0., 1.);
}

bool
Node::hasGuiData() const
{
    if ( _imp->guiPointer.lock() ) {
        return true;
    }
    QMutexLocker l(&_imp->guiDataMutex);

    return (bool)_imp->guiDataWithoutGui;
}

NodeGuiSerializationPtr
Node::getGuiDataWithoutGui() const
{
    if ( _imp->guiPointer.lock() ) {
        return NodeGuiSerializationPtr();
    }
    QMutexLocker l(&_imp->guiDataMutex);
    if (!_imp->guiDataWithoutGui) {
        return NodeGuiSerializationPtr();
    }

    return std::make_shared<NodeGuiSerialization>(*_imp->guiDataWithoutGui);
}

void
Node::setGuiDataWithoutGui(const NodeGuiSerialization& data)
{
    NodeGuiSerializationPtr copy = std::make_shared<NodeGuiSerialization>(data);

    // the children are the GUI data of the nodes of a group, which they keep
    copy->setChildren( std::list<NodeGuiSerializationPtr>() );
    QMutexLocker l(&_imp->guiDataMutex);
    _imp->guiDataWithoutGui = copy;
}

void
Node::setNodeGuiPointer(const NodeGuiIPtr& gui)
{
    assert( !_imp->guiPointer.lock() );
    assert( QThread::currentThread() == qApp->thread() );
    _imp->guiPointer = gui;
}

NodeGuiIPtr
Node::getNodeGui() const
{
    return _imp->guiPointer.lock();
}

bool
Node::isUserSelected() const
{
    NodeGuiIPtr gui = _imp->guiPointer.lock();

    if (!gui) {
        return false;
    }

    return gui->isUserSelected();
}

bool
Node::isSettingsPanelMinimized() const
{
    NodeGuiIPtr gui = _imp->guiPointer.lock();

    if (!gui) {
        return false;
    }

    return gui->isSettingsPanelMinimized();
}

bool
Node::isSettingsPanelVisibleInternal(std::set<const Node*>& recursionList) const
{
    NodeGuiIPtr gui = _imp->guiPointer.lock();

    if (!gui) {
        return false;
    }
    NodePtr parent = _imp->multiInstanceParent.lock();
    if (parent) {
        return parent->isSettingsPanelVisible();
    }

    if ( recursionList.find(this) != recursionList.end() ) {
        return false;
    }
    recursionList.insert(this);

    {
        NodePtr master = getMasterNode();
        if (master) {
            return master->isSettingsPanelVisible();
        }
        for (KnobLinkList::iterator it = _imp->nodeLinks.begin(); it != _imp->nodeLinks.end(); ++it) {
            NodePtr masterNode = it->masterNode.lock();
            if ( masterNode && (masterNode.get() != this) && masterNode->isSettingsPanelVisibleInternal(recursionList) ) {
                return true;
            }
        }
    }

    return gui->isSettingsPanelVisible();
}

bool
Node::isSettingsPanelVisible() const
{
    std::set<const Node*> tmplist;

    return isSettingsPanelVisibleInternal(tmplist);
}

void
Node::attachRotoItem(const RotoDrawableItemPtr& stroke)
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->paintStroke = stroke;
    _imp->useAlpha0ToConvertFromRGBToRGBA = true;
    setProcessChannelsValues(true, true, true, true);
}

void
Node::setUseAlpha0ToConvertFromRGBToRGBA(bool use)
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->useAlpha0ToConvertFromRGBToRGBA = use;
}

RotoDrawableItemPtr
Node::getAttachedRotoItem() const
{
    return _imp->paintStroke.lock();
}

// In background mode, the variables of the nodes of the first project are attributes of "app" (see
// AppInstance::getAppIDString()), which a script may rebind to another App object than app1 (#1525). app1.<node>
// was then not defined, and an expression that uses it, as the GUI writes them, failed and read 0 (#1251). This
// makes app1.<nodeName> what app.<nodeName> is, or deletes it if app has no such attribute. Only the variables of
// the top-level nodes: those of the nodes inside a Group are attributes of the Group, the same object for both.
static void
mirrorNodeVariableOnApp1(const AppInstancePtr& app,
                         const std::string& nodeName)
{
    if ( !app || (app->getAppIDString() != "app") || (nodeName.find('.') != std::string::npos) ) {
        return;
    }
    {
        // Usually "app" is app1: nothing to do, without running a script for each node (#1565)
        PythonGILLocker pgl;
        PyObject* globals = PyModule_GetDict( appPTR->getMainModule() ); // borrowed
        PyObject* appObj = globals ? PyDict_GetItemString(globals, "app") : 0; // borrowed
        PyObject* app1Obj = globals ? PyDict_GetItemString(globals, "app1") : 0; // borrowed
        if ( !appObj || !app1Obj || (appObj == app1Obj) ) {
            return;
        }
    }
    const std::string script =
        "if \"app1\" in globals() and app is not app1:\n"
        "    if hasattr(app, \"" + nodeName + "\"):\n"
        "        app1." + nodeName + " = app." + nodeName + "\n"
        "    elif hasattr(app1, \"" + nodeName + "\"):\n"
        "        del app1." + nodeName + "\n";
    std::string err;
    if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0) ) {
        qDebug() << err.c_str();
    }
}

void
Node::declareNodeVariableToPython(const std::string& nodeName)
{
#ifdef NATRON_RUN_WITHOUT_PYTHON

    return;
#endif
    if (getScriptName_mt_safe().empty()) {
        return;
    }
    if ( NATRON_PYTHON_NAMESPACE::isKeyword(nodeName) ) {
        throw std::runtime_error(nodeName + " is a Python keyword");
    }

    PythonGILLocker pgl;
    PyObject* mainModule = appPTR->getMainModule();
    assert(mainModule);

    std::string appID = getApp()->getAppIDString();
    std::string nodeFullName = appID + "." + nodeName;
    bool alreadyDefined = false;
    const PythonObjectRef nodeObj = NATRON_PYTHON_NAMESPACE::getAttrRecursive(nodeFullName, mainModule, &alreadyDefined);
    assert( nodeObj.get() );

    if (!alreadyDefined) {
        std::stringstream ss;
        ss << nodeFullName << " = " << appID << ".getNode(\"" << nodeName << "\")\n";
#ifdef DEBUG
        ss << "if not " << nodeFullName << ":\n";
        ss << "    print(\"[BUG]: " << nodeFullName << " does not exist!\")";
#endif
        std::string script = ss.str();
        std::string output;
        std::string err;
        if ( !appPTR->isBackground() ) {
            getApp()->printAutoDeclaredVariable(script);
        }
        if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, &output) ) {
            qDebug() << err.c_str();
        }
    }
    mirrorNodeVariableOnApp1(getApp(), nodeName);
}

void
Node::setNodeVariableToPython(const std::string& oldName,
                              const std::string& newName)
{
#ifdef NATRON_RUN_WITHOUT_PYTHON

    return;
#endif
    if (getScriptName_mt_safe().empty()) {
        return;
    }
    QString appID = QString::fromUtf8( getApp()->getAppIDString().c_str() );
    QString str = QString( appID + QString::fromUtf8(".%1 = ") + appID + QString::fromUtf8(".%2\ndel ") + appID + QString::fromUtf8(".%2\n") ).arg( QString::fromUtf8( newName.c_str() ) ).arg( QString::fromUtf8( oldName.c_str() ) );
    std::string script = str.toStdString();
    std::string err;
    if ( !appPTR->isBackground() ) {
        getApp()->printAutoDeclaredVariable(script);
    }
    if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0) ) {
        qDebug() << err.c_str();
    }
    mirrorNodeVariableOnApp1(getApp(), oldName);
    mirrorNodeVariableOnApp1(getApp(), newName);
}

void
Node::deleteNodeVariableToPython(const std::string& nodeName)
{
#ifdef NATRON_RUN_WITHOUT_PYTHON

    return;
#endif
    if (getScriptName_mt_safe().empty()) {
        return;
    }
    if ( getParentMultiInstance() ) {
        return;
    }
    // The project may be reset after Python was finalized: in interpreter mode (-t),
    // Py_Main() finalizes Python before it returns. The variable went away with the
    // interpreter, and taking the GIL now would crash (#1253).
    if ( !Py_IsInitialized() ) {
        return;
    }

    AppInstancePtr app = getApp();
    if (!app) {
        return;
    }
    QString appID = QString::fromUtf8( getApp()->getAppIDString().c_str() );
    std::string nodeFullName = appID.toStdString() + "." + nodeName;
    bool alreadyDefined = false;
    const PythonObjectRef nodeObj = NATRON_PYTHON_NAMESPACE::getAttrRecursive(nodeFullName, appPTR->getMainModule(), &alreadyDefined);
    assert( nodeObj.get() );
    if (alreadyDefined) {
        std::string script = "del " + nodeFullName;
        std::string err;
        if ( !appPTR->isBackground() ) {
            getApp()->printAutoDeclaredVariable(script);
        }
        if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0) ) {
            qDebug() << err.c_str();
        }
    }
    mirrorNodeVariableOnApp1(app, nodeName);
}

void
Node::declarePythonFields()
{
#ifdef NATRON_RUN_WITHOUT_PYTHON

    return;
#endif
    if (getScriptName_mt_safe().empty()) {
        return;
    }
    PythonGILLocker pgl;

    if ( !getGroup() ) {
        return;
    }

    std::locale locale;
    std::string nodeName;
    if (getIOContainer()) {
        nodeName = getIOContainer()->getFullyQualifiedName();
    } else {
        nodeName = getFullyQualifiedName();
    }
    // the knobs of a Read or Write node and its decoder or encoder share its Python attributes
    const NodePtr ioContainer = getIOContainer();
    const std::vector<std::string> rejectedNames = checkKnobPythonNames( getKnobs(), ioContainer ? ioContainer->getKnobs() : KnobsVec() );
    std::string appID = getApp()->getAppIDString();
    bool alreadyDefined = false;
    std::string nodeFullName = appID + "." + nodeName;
    const PythonObjectRef nodeRef = NATRON_PYTHON_NAMESPACE::getAttrRecursive(nodeFullName, NATRON_PYTHON_NAMESPACE::getMainModule(), &alreadyDefined);
    PyObject* const nodeObj = nodeRef.get();
    assert(nodeObj);
    if (!alreadyDefined) {
        qDebug() << QString::fromUtf8("declarePythonFields(): attribute ") + QString::fromUtf8( nodeFullName.c_str() ) + QString::fromUtf8(" is not defined");
        throw std::logic_error(std::string("declarePythonFields(): attribute ") + nodeFullName + " is not defined");
    }


    std::stringstream ss;
#ifdef DEBUG
    ss << "if not " << nodeFullName << ":\n";
    ss << "    print(\"[BUG]: " << nodeFullName << " is not defined!\")\n";
#endif
    // a script name rejected after it was declared (e.g. a user param of that name restored by a preset): its attribute
    // goes before the knobs are declared, so that the knob that has that name gets it (an attribute of Effect, a class
    // attribute, stays: deleting it from the node fails)
    for (std::size_t i = 0; i < rejectedNames.size(); ++i) {
        if ( PyObject_HasAttrString( nodeObj, rejectedNames[i].c_str() ) && (PyObject_DelAttrString( nodeObj, rejectedNames[i].c_str() ) < 0) ) {
            PyErr_Clear();
        }
    }
    const KnobsVec& knobs = getKnobs();
    for (U32 i = 0; i < knobs.size(); ++i) {
        const std::string& knobName = knobs[i]->getName();
        // the script name of an OFX parameter (KnobI::getPythonName()), checked by initializeKnobs(), and its name
        const std::string& pythonName = knobs[i]->getPythonName();
        if ( (pythonName != knobName) && !PyObject_HasAttrString( nodeObj, pythonName.c_str() ) ) {
            ss << nodeFullName <<  "." << pythonName << " = ";
            ss << nodeFullName << ".getParam(\"" << knobName << "\")\n";
        }
        if ( !knobName.empty() && (knobName.find(" ") == std::string::npos) && !std::isdigit(knobName[0], locale) ) {
            if ( PyObject_HasAttrString( nodeObj, knobName.c_str() ) ) {
                continue;
            }
            // a user parameter may be named with a keyword, as in Natron 2.5: a SyntaxError would stop the whole script
            ss << NATRON_PYTHON_NAMESPACE::pythonSetAttr(nodeFullName, knobName, nodeFullName + ".getParam(\"" + knobName + "\")") << "\n";
        }
    }

    std::string script = ss.str();
    if ( !script.empty() ) {
        if ( !appPTR->isBackground() ) {
            getApp()->printAutoDeclaredVariable(script);
        }
        std::string err;
        std::string output;
        if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, &output) ) {
            qDebug() << err.c_str();
        }
    }
} // Node::declarePythonFields

void
Node::removeParameterFromPython(const std::string& parameterName)
{
#ifdef NATRON_RUN_WITHOUT_PYTHON

    return;
#endif
    if (getScriptName_mt_safe().empty()) {
        return;
    }
    PythonGILLocker pgl;
    std::string appID = getApp()->getAppIDString();
    std::string nodeName;
    if (getIOContainer()) {
        nodeName = getIOContainer()->getFullyQualifiedName();
    } else {
        nodeName = getFullyQualifiedName();
    }
    std::string nodeFullName = appID + "." + nodeName;
    bool alreadyDefined = false;
    const PythonObjectRef nodeObj = NATRON_PYTHON_NAMESPACE::getAttrRecursive(nodeFullName, NATRON_PYTHON_NAMESPACE::getMainModule(), &alreadyDefined);
    assert( nodeObj.get() );
    if (!alreadyDefined) {
        qDebug() << QString::fromUtf8("removeParameterFromPython(): attribute ") + QString::fromUtf8( nodeFullName.c_str() ) + QString::fromUtf8(" is not defined");
        throw std::logic_error(std::string("removeParameterFromPython(): attribute ") + nodeFullName + " is not defined");
    }
    // only an attribute that is a parameter: a parameter that a project or a script named after another attribute of
    // the node (a node of its group, a method of Effect) has none, and that attribute stays (#2615)
    if (getPythonAttribute(parameterName, std::string()) != ePythonAttributeParam) {
        return;
    }
    std::string script = NATRON_PYTHON_NAMESPACE::pythonDelAttr(nodeFullName, parameterName);
    if ( !appPTR->isBackground() ) {
        getApp()->printAutoDeclaredVariable(script);
    }
    std::string err;
    if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0) ) {
        qDebug() << err.c_str();
    }
}

// The Python object of node (a new reference), or null if it has none: app1.Group1.Blur1, or for the decoder or encoder
// of a Read or Write node the object of its container, which has its parameters (see Node::declarePythonFields()).
// The GIL must be held.
static PythonObjectRef
getPythonObjectOfNode(const Node& node)
{
    if ( node.getScriptName_mt_safe().empty() || !node.getApp() ) {
        return PythonObjectRef();
    }
    const NodePtr ioContainer = node.getIOContainer();
    const std::string name = node.getApp()->getAppIDString() + "." + ( ioContainer ? ioContainer->getFullyQualifiedName() : node.getFullyQualifiedName() );
    bool defined = false;
    PythonObjectRef obj = NATRON_PYTHON_NAMESPACE::getAttrRecursive(name, NATRON_PYTHON_NAMESPACE::getMainModule(), &defined);

    return defined ? std::move(obj) : PythonObjectRef();
}

// Whether attr is a parameter (NatronEngine.Param) whose script name is paramScriptName, or any parameter if it is
// empty. The GIL must be held.
static bool
isPythonParam(PyObject* attr,
              const std::string& paramScriptName)
{
    const PythonObjectRef module( PyImport_ImportModule(NATRON_ENGINE_PYTHON_MODULE_NAME) );
    const PythonObjectRef paramType( module.get() ? PyObject_GetAttrString(module.get(), "Param") : nullptr );
    bool isParam = paramType.get() && (PyObject_IsInstance(attr, paramType.get()) == 1);

    if ( isParam && !paramScriptName.empty() ) {
        const PythonObjectRef scriptName( PyObject_CallMethod(attr, "getScriptName", nullptr) );
        isParam = scriptName.get() && PyUnicode_Check( scriptName.get() ) &&
                  (NATRON_PYTHON_NAMESPACE::PyStringToStdString( scriptName.get() ) == paramScriptName);
    }
    if ( PyErr_Occurred() ) {
        PyErr_Clear();
    }

    return isParam;
}

Node::PythonAttributeEnum
Node::getPythonAttribute(const std::string& attrName,
                         const std::string& paramScriptName) const
{
#ifdef NATRON_RUN_WITHOUT_PYTHON

    return ePythonAttributeNone;
#endif
    if ( attrName.empty() || !Py_IsInitialized() ) {
        return ePythonAttributeNone;
    }
    PythonGILLocker pgl;
    const PythonObjectRef nodeObj = getPythonObjectOfNode(*this);
    if ( !nodeObj.get() || !PyObject_HasAttrString( nodeObj.get(), attrName.c_str() ) ) {
        return ePythonAttributeNone;
    }
    const PythonObjectRef attr( PyObject_GetAttrString( nodeObj.get(), attrName.c_str() ) );
    if ( !attr.get() ) {
        PyErr_Clear();

        return ePythonAttributeOther;
    }

    return isPythonParam(attr.get(), paramScriptName) ? ePythonAttributeParam : ePythonAttributeOther;
}

void
Node::movePythonAttributeOfParam(const std::string& oldAttrName,
                                 const std::string& newAttrName,
                                 const std::string& paramScriptName)
{
#ifdef NATRON_RUN_WITHOUT_PYTHON

    return;
#endif
    if ( oldAttrName.empty() || (oldAttrName == newAttrName) || !Py_IsInitialized() ) {
        return;
    }
    PythonGILLocker pgl;
    const PythonObjectRef nodeObj = getPythonObjectOfNode(*this);
    if ( !nodeObj.get() || !PyObject_HasAttrString( nodeObj.get(), oldAttrName.c_str() ) ) {
        return;
    }
    const PythonObjectRef attr( PyObject_GetAttrString( nodeObj.get(), oldAttrName.c_str() ) );
    if ( !attr.get() ) {
        PyErr_Clear();

        return;
    }
    if ( !isPythonParam(attr.get(), paramScriptName) ) {
        return;
    }
    if ( (PyObject_DelAttrString( nodeObj.get(), oldAttrName.c_str() ) < 0) ||
         ( !newAttrName.empty() && (PyObject_SetAttrString( nodeObj.get(), newAttrName.c_str(), attr.get() ) < 0) ) ) {
        PyErr_Clear();
    }
}

void
Node::declareAllPythonAttributes()
{
#ifdef NATRON_RUN_WITHOUT_PYTHON

    return;
#endif
    try {
        declareNodeVariableToPython( getFullyQualifiedName() );
        declarePythonFields();
        if (_imp->rotoContext) {
            declareRotoPythonField();
        }
        if (_imp->trackContext) {
            declareTrackerPythonField();
        }
    } catch (const std::exception& e) {
        qDebug() << e.what();
    }
}

// The text of a callback knob, and in nameOnly (if not null) whether it must be a function name
// (KnobString::isCallbackNameOnly()): an empty text without the knob
static std::string
callbackOf(const KnobStringPtr& knob,
           bool* nameOnly)
{
    if (!knob) {
        if (nameOnly) {
            *nameOnly = false;
        }

        return std::string();
    }

    return knob->getCallback(nameOnly);
}

std::string
Node::getKnobChangedCallback(bool* nameOnly) const
{
    return callbackOf(_imp->knobChangedCallback.lock(), nameOnly);
}

std::string
Node::getInputChangedCallback(bool* nameOnly) const
{
    return callbackOf(_imp->inputChangedCallback.lock(), nameOnly);
}

void
Node::Implementation::runOnNodeCreatedCBInternal(const std::string& cb,
                                                 bool userEdited,
                                                 bool nameOnly)
{
    std::vector<std::string> args;
    std::string error;
    if (_publicInterface->getScriptName_mt_safe().empty()) {
        return;
    }
    try {
        NATRON_PYTHON_NAMESPACE::getFunctionArguments(cb, &error, &args, nameOnly);
    } catch (const std::exception& e) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor( std::string("Failed to get signature onNodeCreated callback: ")
                                                                   + e.what() );

        return;
    }

    if ( !error.empty() ) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor("Failed to get signature onNodeCreated callback: " + error);

        return;
    }

    std::string signatureError;
    signatureError.append("The on node created callback supports the following signature(s):\n");
    signatureError.append("- callback(thisNode,app,userEdited)");
    if (args.size() != 3) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor("Wrong signature of onNodeCreated callback: " + signatureError);

        return;
    }

    if ( (args[0] != "thisNode") || (args[1] != "app") || (args[2] != "userEdited") ) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor("Wrong signature of onNodeCreated callback: " + signatureError);

        return;
    }

    std::string appID = _publicInterface->getApp()->getAppIDString();
    std::string scriptName = _publicInterface->getScriptName_mt_safe();
    if ( scriptName.empty() ) {
        return;
    }
    std::stringstream ss;
    ss << cb << "(" << appID << "." << _publicInterface->getFullyQualifiedName() << "," << appID << ",";
    if (userEdited) {
        ss << "True";
    } else {
        ss << "False";
    }
    ss << ")\n";
    std::string output;
    std::string script = ss.str();
    PythonCallbackScope callbackScope;
    if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output) ) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor("Failed to run onNodeCreated callback: " + error);
    } else if ( !output.empty() ) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor(output);
    }
} // Node::Implementation::runOnNodeCreatedCBInternal

void
Node::Implementation::runOnNodeDeleteCBInternal(const std::string& cb,
                                                bool nameOnly)
{
    std::vector<std::string> args;
    std::string error;

    try {
        NATRON_PYTHON_NAMESPACE::getFunctionArguments(cb, &error, &args, nameOnly);
    } catch (const std::exception& e) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor( std::string("Failed to get signature of onNodeDeletion callback: ")
                                                                   + e.what() );

        return;
    }

    if ( !error.empty() ) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor("Failed to get signature of onNodeDeletion callback: " + error);

        return;
    }

    std::string signatureError;
    signatureError.append("The on node deletion callback supports the following signature(s):\n");
    signatureError.append("- callback(thisNode,app)");
    if (args.size() != 2) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor("Wrong signature of onNodeDeletion callback: " + signatureError);

        return;
    }

    if ( (args[0] != "thisNode") || (args[1] != "app") ) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor("Wrong signature of onNodeDeletion callback: " + signatureError);

        return;
    }

    std::string appID = _publicInterface->getApp()->getAppIDString();
    std::stringstream ss;
    ss << cb << "(" << appID << "." << _publicInterface->getFullyQualifiedName() << "," << appID << ")\n";

    std::string err;
    std::string output;
    PythonCallbackScope callbackScope;
    if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(ss.str(), &err, &output) ) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor("Failed to run onNodeDeletion callback: " + err);
    } else if ( !output.empty() ) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor(output);
    }
}

void
Node::Implementation::runOnNodeCreatedCB(bool userEdited)
{
    if (!isPartOfProject) {
        return;
    }
    bool nameOnly = false;
    std::string cb = _publicInterface->getApp()->getProject()->getOnNodeCreatedCB(&nameOnly);
    NodeCollectionPtr group = _publicInterface->getGroup();

    if (!group) {
        return;
    }
    if ( !cb.empty() ) {
        runOnNodeCreatedCBInternal(cb, userEdited, nameOnly);
    }

    // Then the Group's own callback: that of the Group containing this node, or that of this node if it is a Group.
    // A node at the top level of the project has none: the project's callback must not run again (#488).
    NodeGroup* isGroup = dynamic_cast<NodeGroup*>( group.get() );
    KnobStringPtr nodeCreatedCbKnob = nodeCreatedCallback.lock();
    std::string groupCb;
    bool groupNameOnly = false;
    if (!nodeCreatedCbKnob && isGroup) {
        groupCb = isGroup->getNode()->getAfterNodeCreatedCallback(&groupNameOnly);
    } else if (nodeCreatedCbKnob) {
        groupCb = nodeCreatedCbKnob->getCallback(&groupNameOnly);
    }
    if ( !groupCb.empty() ) {
        runOnNodeCreatedCBInternal(groupCb, userEdited, groupNameOnly);
    }
}

void
Node::Implementation::runOnNodeDeleteCB()
{
    if (!isPartOfProject) {
        return;
    }

    if (_publicInterface->getScriptName_mt_safe().empty()) {
        return;
    }
    bool nameOnly = false;
    std::string cb = _publicInterface->getApp()->getProject()->getOnNodeDeleteCB(&nameOnly);
    NodeCollectionPtr group = _publicInterface->getGroup();

    if (!group) {
        return;
    }
    if ( !cb.empty() ) {
        runOnNodeDeleteCBInternal(cb, nameOnly);
    }


    // Then the Group's own callback, as in runOnNodeCreatedCB(): never the project's callback again (#488).
    NodeGroup* isGroup = dynamic_cast<NodeGroup*>( group.get() );
    KnobStringPtr nodeDeletedKnob = nodeRemovalCallback.lock();
    std::string groupCb;
    bool groupNameOnly = false;
    if (!nodeDeletedKnob && isGroup) {
        NodePtr grpNode = isGroup->getNode();
        if (grpNode) {
            groupCb = grpNode->getBeforeNodeRemovalCallback(&groupNameOnly);
        }
    } else if (nodeDeletedKnob) {
        groupCb = nodeDeletedKnob->getCallback(&groupNameOnly);
    }
    if ( !groupCb.empty() ) {
        runOnNodeDeleteCBInternal(groupCb, groupNameOnly);
    }
}

std::string
Node::getBeforeRenderCallback(bool* nameOnly) const
{
    return callbackOf(_imp->beforeRender.lock(), nameOnly);
}

std::string
Node::getBeforeFrameRenderCallback(bool* nameOnly) const
{
    return callbackOf(_imp->beforeFrameRender.lock(), nameOnly);
}

std::string
Node::getAfterRenderCallback(bool* nameOnly) const
{
    return callbackOf(_imp->afterRender.lock(), nameOnly);
}

std::string
Node::getAfterFrameRenderCallback(bool* nameOnly) const
{
    return callbackOf(_imp->afterFrameRender.lock(), nameOnly);
}

std::string
Node::getAfterNodeCreatedCallback(bool* nameOnly) const
{
    return callbackOf(_imp->nodeCreatedCallback.lock(), nameOnly);
}

std::string
Node::getBeforeNodeRemovalCallback(bool* nameOnly) const
{
    return callbackOf(_imp->nodeRemovalCallback.lock(), nameOnly);
}

void
Node::runInputChangedCallback(int index)
{
    std::string cb = getInputChangedCallback();

    if ( !cb.empty() ) {
        _imp->runInputChangedCallback(index, cb);
    }
}

void
Node::Implementation::runInputChangedCallback(int index,
                                              const std::string& cb)
{
    std::vector<std::string> args;
    std::string error;
    // cb is the text of the knob
    const KnobStringPtr cbKnob = inputChangedCallback.lock();
    const bool nameOnly = cbKnob && cbKnob->isCallbackNameOnly();

    try {
        NATRON_PYTHON_NAMESPACE::getFunctionArguments(cb, &error, &args, nameOnly);
    } catch (const std::exception& e) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor( std::string("Failed to get signature of onInputChanged callback: ")
                                                                   + e.what() );

        return;
    }

    if ( !error.empty() ) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor("Failed to get signature of onInputChanged callback: " + error);

        return;
    }

    std::string signatureError;
    signatureError.append("The on input changed callback supports the following signature(s):\n");
    signatureError.append("- callback(inputIndex,thisNode,thisGroup,app)");
    if (args.size() != 4) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor("Wrong signature of onInputChanged callback: " + signatureError);

        return;
    }

    if ( (args[0] != "inputIndex") || (args[1] != "thisNode") || (args[2] != "thisGroup") || (args[3] != "app") ) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor("Wrong signature of onInputChanged callback: " + signatureError);

        return;
    }

    std::string appID = _publicInterface->getApp()->getAppIDString();
    NodeCollectionPtr collection = _publicInterface->getGroup();
    assert(collection);
    if (!collection) {
        return;
    }

    std::string thisGroupVar;
    NodeGroup* isParentGrp = dynamic_cast<NodeGroup*>( collection.get() );
    if (isParentGrp) {
        std::string nodeName = isParentGrp->getNode()->getFullyQualifiedName();
        std::string nodeFullName = appID + "." + nodeName;
        thisGroupVar = nodeFullName;
    } else {
        thisGroupVar = appID;
    }

    std::stringstream ss;
    ss << cb << "(" << index << "," << appID << "." << _publicInterface->getFullyQualifiedName() << "," << thisGroupVar << "," << appID << ")\n";

    std::string script = ss.str();
    std::string output;
    PythonCallbackScope callbackScope;
    if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output) ) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor( tr("Failed to execute callback: %1").arg( QString::fromUtf8( error.c_str() ) ).toStdString() );
    } else {
        if ( !output.empty() ) {
            _publicInterface->getApp()->appendPlainTextToScriptEditor(output);
        }
    }
} // Node::Implementation::runInputChangedCallback

KnobChoicePtr
Node::getChannelSelectorKnob(int inputNb) const
{
    std::map<int, ChannelSelector>::const_iterator found = _imp->channelsSelectors.find(inputNb);

    if ( found == _imp->channelsSelectors.end() ) {
        if (inputNb == -1) {
            ///The effect might be multi-planar and supply its own
            KnobIPtr knob = getKnobByName(kNatronOfxParamOutputChannels);
            if (!knob) {
                return KnobChoicePtr();
            }

            return std::dynamic_pointer_cast<KnobChoice>(knob);
        }

        return KnobChoicePtr();
    }

    return found->second.layer.lock();
}

KnobBoolPtr
Node::getProcessAllLayersKnob() const
{
    return _imp->processAllLayersKnob.lock();
}

void
Node::checkForPremultWarningAndCheckboxes()
{
    if ( isOutputNode() ) {
        return;
    }
    KnobBoolPtr chans[4];
    KnobStringPtr premultWarn = _imp->premultWarning.lock();
    if (!premultWarn) {
        return;
    }
    NodePtr prefInput = getPreferredInputNode();

    //Do not display a warning for Roto paint
    if ( !prefInput || _imp->effect->isRotoPaintNode() ) {
        //No input, do not warn
        premultWarn->setSecret(true);

        return;
    }
    for (int i = 0; i < 4; ++i) {
        chans[i] = _imp->enabledChan[i].lock();

        //No checkboxes
        if (!chans[i]) {
            premultWarn->setSecret(true);

            return;
        }

        //not RGBA
        if ( chans[i]->getIsSecret() ) {
            return;
        }
    }

    ImagePremultiplicationEnum premult = _imp->effect->getPremult();

    //not premult
    if (premult != eImagePremultiplicationPremultiplied) {
        premultWarn->setSecret(true);

        return;
    }

    bool checked[4];
    checked[3] = chans[3]->getValue();

    //alpha unchecked
    if (!checked[3]) {
        premultWarn->setSecret(true);

        return;
    }

    // A greyed out by the plug-in: a plug-in greys out A when it leaves the alpha unchanged (openfx-misc's colour
    // nodes with (Un)premult on), so the unchecked RGB channels stay consistent with it. This is Natron's convention:
    // OpenFX's kOfxParamPropEnabled only says that the user can't edit the param. The state that the plug-in set
    // counts, not the knob's: Natron also disables a linked A (a clone's, or one linked by the user), although the
    // node processes its alpha, and the plug-in of a node whose A is linked sets the state from that node's own params.
    const bool alphaEnabled = chans[3]->getEnabledByPlugin(true);
    if (!alphaEnabled) {
        premultWarn->setSecret(true);

        return;
    }
    for (int i = 0; i < 3; ++i) {
        checked[i] = chans[i]->getValue();
        if (!checked[i]) {
            premultWarn->setSecret(false);

            return;
        }
    }

    //RGB checked
    premultWarn->setSecret(true);
} // Node::checkForPremultWarningAndCheckboxes

int
Node::getMaskChannel(int inputNb, const std::list<ImagePlaneDesc>& availableLayers, ImagePlaneDesc* comps) const
{
    *comps = ImagePlaneDesc::getNoneComponents();

    std::map<int, MaskSelector >::const_iterator it = _imp->maskSelectors.find(inputNb);

    if ( it == _imp->maskSelectors.end() ) {
        return -1;
    }
    ChoiceOption maskChannelID =  it->second.channel.lock()->getActiveEntry();

    for (std::list<ImagePlaneDesc>::const_iterator it2 = availableLayers.begin(); it2 != availableLayers.end(); ++it2) {

        std::size_t nChans = (std::size_t)it2->getNumComponents();
        for (std::size_t c = 0; c < nChans; ++c) {
            ChoiceOption channelOption = it2->getChannelOption(c);
            if (channelOption.id == maskChannelID.id) {
                *comps = *it2;
                return c;
            }
        }
    }
    return -1;
}

bool
Node::refreshChannelSelectors()
{
    if ( !isNodeCreated() ) {
        return false;
    }

    double time = getApp()->getTimeLine()->currentFrame();
    // Refresh each layer selector (input and output)
    bool hasChanged = false;
    for (std::map<int, ChannelSelector>::iterator it = _imp->channelsSelectors.begin(); it != _imp->channelsSelectors.end(); ++it) {

        int inputNb = it->first;


        // The Output Layer menu has a All choice, input layers menus have a None choice.
        std::vector<ChoiceOption> choices;
        if (inputNb >= 0) {
            choices.push_back(ChoiceOption("None", "", ""));
        }


        std::list<ImagePlaneDesc> availableComponents;
        _imp->effect->getAvailableLayers(time, ViewIdx(0), inputNb,  &availableComponents);

        for (std::list<ImagePlaneDesc>::const_iterator it2 = availableComponents.begin(); it2 != availableComponents.end(); ++it2) {
            ChoiceOption layerOption = it2->getPlaneOption();
            choices.push_back(layerOption);
        }

        {
            KnobChoicePtr layerKnob = it->second.layer.lock();

            bool menuChanged = layerKnob->populateChoices(choices);
            if (menuChanged) {
                hasChanged = true;
                if (inputNb == -1) {
                    s_outputLayerChanged();
                }
            }
        }
    }  // for each layer selector

    // Refresh each mask channel selector

    for (std::map<int, MaskSelector>::iterator it = _imp->maskSelectors.begin(); it != _imp->maskSelectors.end(); ++it) {

        int inputNb = it->first;
        std::vector<ChoiceOption> choices;
        choices.push_back(ChoiceOption("None", "", ""));

        // Get the mask input components
        std::list<ImagePlaneDesc> availableComponents;

        _imp->effect->getAvailableLayers(time, ViewIdx(0), inputNb,  &availableComponents);


        for (std::list<ImagePlaneDesc>::const_iterator it2 = availableComponents.begin(); it2 != availableComponents.end(); ++it2) {

            std::size_t nChans = (std::size_t)it2->getNumComponents();
            for (std::size_t c = 0; c < nChans; ++c) {
                choices.push_back(it2->getChannelOption(c));
            }
        }


        KnobChoicePtr channelKnob = it->second.channel.lock();

        // The default, the 5th entry, is Color.A for an RGBA input only. Until the user or a script
        // chooses an entry, select Color.A by ID when the menu has it, e.g. the 2nd entry of
        // None, Color.A for an alpha-only input, where the 5th entry does not exist and the mask
        // selected nothing (#1685). The modification flag is computed again first: when the user or
        // a script chooses an entry, this runs in the handler of that value change, before the knob's
        // holder computes the flag (KnobHolder::endChanges()), so that the choice was replaced by Color.A.
        // A channel that a Python project or a PyPlug chose before the mask was connected is kept as the active
        // entry (ChoiceParam.set()), with the default value: it is selected below, as for an .ntp (#2017).
        // A channel that a project older than Natron 2.6 left at its default, until the user or a script chooses one,
        // is the 5th entry, as in Natron 2.5, so that the project renders as it did: a menu without a 5th entry, e.g.
        // of an alpha-only input, selected nothing, which is None with the checkbox checked (which the project then
        // saves). The first menu that has a 5th entry, e.g. when the input becomes RGBA, or when the project was saved
        // with an RGBA input, selects it, Color.A, and from then on the mask is an ordinary Color.A at its default,
        // selected by ID in every later menu, also of an alpha-only input, as in Natron 2.5, where the out-of-range
        // index resolved to Color.A then. (A 5th entry that is not Color.A, e.g. of an Alpha input with another layer,
        // gets Color.A at the next refresh, where Natron 2.5 kept that entry.)
        channelKnob->computeHasModifications();
        int natron25Entry = -1;
        if (it->second.natron25Default) {
            if ( !availableComponents.empty() ) {
                natron25Entry = ( (int)choices.size() > kMaskChannelDefaultEntry ) ? kMaskChannelDefaultEntry : kMaskChannelNoneEntry;
            }
        } else if ( !channelKnob->hasModifications() && channelKnob->isActiveEntryPresentInEntries() ) {
            const ChoiceOption alpha = ImagePlaneDesc::getRGBAComponents().getChannelOption(3);
            for (std::size_t c = 0; c < choices.size(); ++c) {
                if (choices[c].id == alpha.id) {
                    channelKnob->setActiveEntry(alpha);
                    break;
                }
            }
        }

        hasChanged |= channelKnob->populateChoices(choices);
        if ( (natron25Entry >= 0) && (channelKnob->getValue() != natron25Entry) ) {
            // The checkbox stays checked, as in Natron 2.5: a checked mask without a channel masks the node's effect out
            // (the plug-in gets a connected mask clip without an image), while an unchecked one would disconnect the
            // mask (OfxClipInstance::getConnected()) and apply the effect everywhere. No value-change handler runs, as
            // in Natron 2.5, where the menu kept its value (onMaskSelectorChanged() would uncheck the checkbox, and a
            // mask connected after the load would call the Python onParamChanged callbacks).
            channelKnob->blockValueChanges();
            channelKnob->setValue(natron25Entry, ViewSpec::all(), 0, eValueChangedReasonNatronInternalEdited, nullptr);
            channelKnob->unblockValueChanges();
        }
        if (natron25Entry == kMaskChannelDefaultEntry) {
            // the 5th entry is selected (also when the value was already the 5th entry, e.g. an RGBA input at the
            // load): the mask now follows Color.A, as a mask of Natron 2.6 at its default
            it->second.natron25Default = false;
        }

    }
    //Notify the effect channels have changed (the viewer needs this)
    _imp->effect->onChannelsSelectorRefreshed();

    return hasChanged;
} // Node::refreshChannelSelectors()

// The menu that shows a plane created on the node: layerMenu if it is a menu of the node to which the host can add
// options (kNatronOfxParamPropChoiceHostCanAddOptions), as the menu where the user picked "New"; else the output plane
// menu (kNatronOfxParamOutputChannels, or Natron's output channel selector). A node that has neither, but has a menu to
// which the host can add options, gets the plane with no menu set: the plug-in lists it (kNatronOfxExtraCreatedPlanes)
// in the menus that it chooses.
KnobChoicePtr
Node::getOutputPlaneMenu() const
{
    KnobIPtr outputLayerKnob = getKnobByName(kNatronOfxParamOutputChannels);

    if (!outputLayerKnob) {
        // the effect does not have kNatronOfxParamOutputChannels, but maybe the selector provided by Natron
        std::map<int, ChannelSelector>::const_iterator found = _imp->channelsSelectors.find(-1);
        if ( found != _imp->channelsSelectors.end() ) {
            outputLayerKnob = found->second.layer.lock();
        }
    }

    return std::dynamic_pointer_cast<KnobChoice>(outputLayerKnob);
}

bool
Node::addUserComponents(const ImagePlaneDesc& comps,
                        const KnobChoicePtr& layerMenu)
{
    KnobChoicePtr targetMenu;
    if ( layerMenu && layerMenu->getHostCanAddOptions() && (layerMenu->getHolder() == _imp->effect.get()) ) {
        targetMenu = layerMenu;
    } else {
        targetMenu = getOutputPlaneMenu();
        if (!targetMenu) {
            // no output plane menu: a node can only have the plane if one of its menus may show it
            bool hasHostCanAddMenu = false;
            const KnobsVec& knobs = getKnobs();
            for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
                const KnobChoice* choice = dynamic_cast<const KnobChoice*>( it->get() );
                if ( choice && choice->getHostCanAddOptions() ) {
                    hasHostCanAddMenu = true;
                    break;
                }
            }
            if (!hasHostCanAddMenu) {
                return false;
            }
        }
    }

    {
        QMutexLocker k(&_imp->createdComponentsMutex);
        for (std::list<ImagePlaneDesc>::iterator it = _imp->createdComponents.begin(); it != _imp->createdComponents.end(); ++it) {
            if ( it->getPlaneID() == comps.getPlaneID() ) {
                return false;
            }
        }

        _imp->createdComponents.push_back(comps);
    }
    if (!_imp->isRefreshingInputRelatedData) {
        ///Clip preferences have changed: the plug-in sets the options of its menus again
        getEffectInstance()->refreshMetadata_public(true);
    }
    if (targetMenu) {
        // select the new plane in the menu: its plane option, or the option of its first channel in a menu of
        // channels (the IDs of ImagePlaneDesc::getPlaneOption() and getChannelOption(), which the Support library's
        // plane menus use, without the clip name that they prefix in a menu of several clips). The IDs are compared
        // exactly: setValueFromID() alone would also match an option by its label or by the ID in another case.
        const std::string planeID = comps.getPlaneID();
        const std::string channelID = (comps.getNumComponents() > 0) ? comps.getChannelOption(0).id : std::string();
        std::string optionID;
        const std::vector<ChoiceOption> options = targetMenu->getEntries_mt_safe();
        for (std::size_t i = 0; i < options.size(); ++i) {
            if (options[i].id == planeID) {
                optionID = planeID;
                break;
            }
            if ( optionID.empty() && !channelID.empty() && (options[i].id == channelID) ) {
                optionID = channelID;
            }
        }
        if ( !optionID.empty() ) {
            targetMenu->setValueFromID(optionID, 0);
        }
    }

    return true;
} // Node::addUserComponents

void
Node::getUserCreatedComponents(std::list<ImagePlaneDesc>* comps)
{
    QMutexLocker k(&_imp->createdComponentsMutex);

    *comps = _imp->createdComponents;
}

double
Node::getHostMixingValue(double time,
                         ViewIdx view) const
{
    KnobDoublePtr mix = _imp->mixWithSource.lock();

    return mix ? mix->getValueAtTime(time, 0, view) : 1.;
}


NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_Node.cpp"
