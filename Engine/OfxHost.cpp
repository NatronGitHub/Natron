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

#include "OfxHost.h"

#include <atomic>
#include <cassert>
#include <optional>
#include <cstdarg>
#include <cstdint> // std::uint64_t
#include <map>
#include <memory>
#include <fstream>
#include <iostream>
#include <new> // std::bad_alloc
#include <stdexcept> // std::exception
#include <cctype> // tolower
#include <algorithm> // transform, min, max
#include <string>
#include <cstring> // for std::memcpy, std::memset, std::strcmp
#include <set>
#include <sstream>
#include <utility> // pair
#include <vector>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
// clang-format off
CLANG_DIAG_OFF(deprecated-register) //'register' storage class specifier is deprecated
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QSemaphore>
#include <QThreadPool>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDebug>
#include <QRegularExpression>
#include <QRegularExpressionMatch>
#include <QSaveFile>
CLANG_DIAG_ON(deprecated-register)
// clang-format on
#ifdef OFX_SUPPORTS_MULTITHREAD
#include <QThread>
#include <QThreadStorage>
#endif
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

//ofx
#include <ofxParametricParam.h>
#include <ofxOpenGLRender.h>
#ifdef OFX_EXTENSIONS_NUKE
#include <nuke/fnOfxExtensions.h>
#endif
#include <ofxInteract.h>
#include <ofxNatron.h>

//ofx host support
#include <ofxhPluginAPICache.h>
// ofxhPropertySuite.h:565:37: warning: 'this' pointer cannot be null in well-defined C++ code; comparison may be assumed to always evaluate to true [-Wtautological-undefined-compare]
// clang-format off
CLANG_DIAG_OFF(unknown-pragmas)
CLANG_DIAG_OFF(tautological-undefined-compare) // appeared in clang 3.5
#include <ofxhImageEffect.h>
CLANG_DIAG_ON(tautological-undefined-compare)
CLANG_DIAG_ON(unknown-pragmas)
// clang-format on
#include <ofxhPluginCache.h>
#include <ofxhImageEffectAPI.h>
#include <ofxhHost.h>
#include <ofxhParam.h>

#include <tuttle/ofxReadWrite.h>
#include <ofxhParametricParam.h> //our version of parametric param suite support
#include <ofxhUtilities.h> // setLogHook()

#include "Global/GlobalDefines.h"
#include "Global/StrUtils.h"
#include "Global/FStreamsSupport.h"
#include "Global/QtCompat.h"
#include "Global/KeySymbols.h"
#ifdef DEBUG
#include "Global/FloatingPointExceptions.h"
#endif

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/GPUContextPool.h"
#include "Engine/GPURender.h"
#include "Engine/GPURenderOpenCL.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/KnobTypes.h"
#include "Engine/LibraryBinary.h"
#include "Engine/MemoryInfo.h" // printAsRAM
#include "Engine/Node.h"
#include "Engine/NodeSerialization.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/OfxImageEffectInstance.h"
#include "Engine/OutputSchedulerThread.h"
#include "Engine/OfxMemory.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/Settings.h"
#include "Engine/StandardPaths.h"
#include "Engine/TLSHolder.h"
#include "Engine/ThreadPool.h"

//An effect may not use more than this amount of threads
#define NATRON_MULTI_THREAD_SUITE_MAX_NUM_CPU 4

NATRON_NAMESPACE_ENTER
// to disambiguate with the global-scope ::OfxHost

NATRON_NAMESPACE_ANONYMOUS_ENTER

// The messages of core HostSupport (OFX::Host::setLogHook(), ofxhUtilities.h: the plug-in scan and cache, Load and
// Describe failures, a write to a read-only property): printed, as without a hook, and the errors and warnings also in
// Natron's error log, without their "OFX: " prefix (#2202). It may run on any thread: it must not throw, log or take a
// lock that a thread calling HostSupport may hold. The error log's mutex is only held to append to it. After
// ~AppManager has started, appPTR is null: printed only.
void
logHostSupportMessage(OFX::Host::LogLevel level,
                      const std::string& message,
                      void* /*user*/)
{
    try {
        std::cerr << message << std::endl;
        AppManager* app = appPTR;
        if ( app && ( (level == OFX::Host::LogLevel::Error) || (level == OFX::Host::LogLevel::Warning) ) ) {
            const std::string prefix("OFX: ");
            const std::string text = (message.compare(0, prefix.size(), prefix) == 0) ? message.substr( prefix.size() ) : message;
            app->writeToErrorLog_mt_safe( QString::fromUtf8("OpenFX"), QDateTime::currentDateTime(), QString::fromUtf8( text.c_str() ),
                                          false, LogEntry::LogEntryColor(), true /*printed*/ );
        }
    } catch (...) {
        // nothing else can be done with the message
    }
}

NATRON_NAMESPACE_ANONYMOUS_EXIT


#ifdef OFX_SUPPORTS_MULTITHREAD
// A mutex of the multithread suite: the OfxMutexHandle is its address. A suite function returns
// kOfxStatErrBadHandle "if the handle was bad" (ofxMultiThread.h): the magic number tells a handle that
// mutexCreate() returned from any other pointer, and from a destroyed mutex, as the property suite does
// with the magic number of its property sets (OFX::Host::Property::Set::verifyMagic()). The magic is
// atomic so that the store in the destructor is not optimized away.
struct OfxSuiteMutex
{
    static const std::uint64_t kMagic = 0x4f66784d75746578ULL; // "OfxMutex"

    std::atomic<std::uint64_t> magic;
    QRecursiveMutex mutex;

    OfxSuiteMutex()
        : magic(kMagic)
        , mutex()
    {
    }

    ~OfxSuiteMutex()
    {
        magic = 0;
    }
};

// The mutex of a suite handle, or NULL if the handle is NULL or not a live mutex of the suite.
static OfxSuiteMutex*
suiteMutexFromHandle(OfxMutexHandle handle)
{
    OfxSuiteMutex* m = reinterpret_cast<OfxSuiteMutex*>(handle);

    return ( m && (m->magic == OfxSuiteMutex::kMagic) ) ? m : nullptr;
}
#endif

NATRON_NAMESPACE_ANONYMOUS_ENTER

// The image effect plug-in cache of the scan. HostSupport's ignores the plug-ins that can't render on the host
// (ImageEffect::canRenderOnHost(), "A host SHOULD NOT offer a plug-in that sets this property to "false" if none of
// these GPU APIs is supported by both the host (on its descriptor) and the plug-in", ofxGPURender.h), with the GPU
// properties of the host at the scan. This one keeps them: Natron applies that rule itself, to the plug-ins it offers
// for new nodes (Plugin::isOffered(), OfxHost::canOfferPlugin()), again whenever a re-probe changes these properties
// (AppManager::reprobeGPUApi()), so that a device found later offers them again, and the nodes of a plug-in that is
// no longer offered keep their OFX plug-in.
class NatronImageEffectPluginCache
    : public OFX::Host::ImageEffect::PluginCache
{
public:
    explicit NatronImageEffectPluginCache(OFX::Host::ImageEffect::Host* host)
        : OFX::Host::ImageEffect::PluginCache(host)
    {
    }

    virtual bool pluginSupported(OFX::Host::Plugin* p,
                                 std::string& reason) const OVERRIDE
    {
        // the rest of the base's check: the host's own (OfxHost::pluginSupported())
        return OFX::Host::ImageEffect::gImageEffectHost->pluginSupported(dynamic_cast<OFX::Host::ImageEffect::ImageEffectPlugin*>(p), reason);
    }
};

NATRON_NAMESPACE_ANONYMOUS_EXIT

struct OfxHostPrivate
{
    OFX::Host::ImageEffect::PluginCachePtr imageEffectPluginCache;
    std::shared_ptr<TLSHolder<OfxHost::OfxHostTLSData> > tlsData;

    // The state of the plug-in loading that the host name hook (getStringProperty(kOfxPropName)) reads.
    // Only the thread that loads plug-ins (loadingThread) writes and reads the members below: the scan
    // (loadOFXPlugins(), loadingStatus(), loadingBinary()), or getPluginContextAndDescribe(), under
    // describeMutex. The other threads (renders...) only read loadingThread, which is never theirs, and
    // use the plug-in of the effect that is calling the action instead.
    std::atomic<QThread*> loadingThread;
    std::string loadingPluginID; // ID of the plugin being loaded
    int loadingPluginVersionMajor;
    int loadingPluginVersionMinor;
    bool settingHost; // the OfxSetHost (OFX 1.5) of a binary is being called, see loadingBinary()
    std::string setHostBundleID; // if settingHost, the bundle identifier of the binary, or ""
    // Serializes the loading and description of the plug-ins after the scan (getPluginContextAndDescribe()):
    // HostSupport requires that the getPluginHandle() call that loads a plug-in (OfxSetHost of its binary if
    // the binary was only known from the cache, kOfxActionLoad, kOfxActionDescribe) and getContext()
    // (kOfxImageEffectActionDescribeInContext) be serialized with every other getPluginHandle(),
    // getContext() and createInstance() call for all the plug-ins of the binary. The other callers are the
    // instances, which exist only once their plug-in is loaded and described: they only call
    // getPluginHandle() on a loaded plug-in, which only reads, and nothing is unloaded before exit
    // (keepPluginsLoadedAfterScan()).
    QMutex describeMutex;
    std::atomic<QThread*> describeThread; // the thread that holds describeMutex, or NULL
    std::atomic<bool> pluginsUnloaded; // unloadPlugins() was called
    QStringList bundlesPyPlugsPaths; // see getBundlesPyPlugsPaths(): written by loadOFXPlugins() only
    // The plug-ins that the scan found but that loadOFXPlugins() did not register (getLeftOutPlugin()), by identifier
    // and major version. Guarded by leftOutMutex.
    typedef std::map<std::pair<std::string, int>, OfxHost::LeftOutPlugin> LeftOutPlugins;
    LeftOutPlugins leftOutPlugins;
    mutable QMutex leftOutMutex;

    void clearLoadingState()
    {
        loadingPluginID.clear();
        loadingPluginVersionMajor = 0;
        loadingPluginVersionMinor = 0;
        settingHost = false;
        setHostBundleID.clear();
        loadingThread = nullptr;
    }

    OfxHostPrivate()
        : imageEffectPluginCache()
        , tlsData( new TLSHolder<OfxHost::OfxHostTLSData>() )
        , loadingThread(nullptr)
        , loadingPluginID()
        , loadingPluginVersionMajor(0)
        , loadingPluginVersionMinor(0)
        , settingHost(false)
        , setHostBundleID()
        , describeMutex()
        , describeThread(nullptr)
        , pluginsUnloaded(false)
        , bundlesPyPlugsPaths()
    {
    }
};

OfxHost::OfxHost()
    : _imp( new OfxHostPrivate() )
{
    // Plug-in writes to properties that are read-only for plug-ins (e.g. a clip's
    // kOfxImageClipPropDepth in contexts where Natron can't handle multiple depths) were
    // silently accepted before openfx #91: warn instead of failing the action, so that
    // existing third-party plug-ins keep working.
    OFX::Host::Property::setPluginReadOnlyPolicy(OFX::Host::Property::ePluginReadOnlyWarn);
    // before the plug-in scan (loadOFXPlugins()), whose messages would otherwise only be printed
    OFX::Host::setLogHook(logHostSupportMessage, 0);
    _imp->imageEffectPluginCache = std::make_shared<NatronImageEffectPluginCache>((OFX::Host::ImageEffect::Host*)this);
}

OfxHost::~OfxHost()
{
    //Clean up, to be polite.
    unloadPlugins();
    OFX::Host::setLogHook(0, 0);
}

OfxHost::OfxHostDataTLSPtr
OfxHost::getTLSData() const
{
    return _imp->tlsData->getOrCreateTLSData();
}

void
OfxHost::setOfxHostOSHandle(void* handle)
{
    _properties.setPointerProperty(kOfxPropHostOSHandle, handle);
}

void
OfxHost::setProperties()
{
    /* Known OpenFX host names:
       uk.co.thefoundry.nuke
       com.eyeonline.Fusion
       com.vegascreativesoftware.vegas (VEGAS Pro 19 and later; com.sonycreativesoftware.vegas before)
       Autodesk Toxik
       Assimilator
       Dustbuster
       DaVinciResolve
       DaVinciResolveLite
       Mistika
       com.apple.shake
       Baselight
       IRIDAS Framecycler
       com.chinadigitalvideo.dx
       com.newblue.titlerpro
       Ramen
       TuttleOfx
       fr.inria.Natron

       Other possible names:
       Nuke
       Autodesk Toxik Render Utility
       Autodesk Toxik Python Bindings
       Toxik
       Fusion
       film master
       film cutter
       data conform
       nucoda
       phoenix
       Film Master
       Baselight
       Scratch
       DS OFX Host
       Avid DS
       Vegas
       CDV DX
       Resolve

     */

    // see hostStuffs in ofxhImageEffect.cpp

    _properties.setStringProperty( kOfxPropName, appPTR->getCurrentSettings()->getHostName() );
    _properties.setGetHook(kOfxPropName, this);
    _properties.setStringProperty(kOfxPropLabel, NATRON_APPLICATION_NAME); // "nuke" //< use this to pass for nuke
    // OpenFX API v1.5 (1.5.1). The 1.5 features are opt-ins that each have their own host property or
    // suite, so plug-ins must not rely on the version number alone. Natron supports the DrawSuite
    // (supportsDrawSuite()), Bytes params (kOfxHostSupportHostPropSupportsBytes, below), StrChoice params
    // (kOfxParamHostPropSupportsStrChoice, below) and the display order of choices (kOfxParamPropChoiceOrder,
    // which has no host property), and the GPU APIs that have a device (below); HostSupport declares the others
    // (colour management...) as "not supported" until Natron implements them.
    _properties.setIntProperty(kOfxPropAPIVersion, 1, 0);
    _properties.setIntProperty(kOfxPropAPIVersion, 5, 1);
    _properties.setIntProperty(kOfxPropVersion, NATRON_VERSION_MAJOR, 0);
    _properties.setIntProperty(kOfxPropVersion, NATRON_VERSION_MINOR, 1);
    _properties.setIntProperty(kOfxPropVersion, NATRON_VERSION_REVISION, 2);
    _properties.setStringProperty(kOfxPropVersionLabel, NATRON_VERSION_STRING);
    _properties.setIntProperty( kOfxImageEffectHostPropIsBackground, (int)appPTR->isBackground() );
    _properties.setIntProperty(kOfxImageEffectPropSupportsOverlays, 1);
    _properties.setIntProperty(kOfxImageEffectPropSupportsMultiResolution, 1);
    _properties.setIntProperty(kOfxImageEffectPropSupportsTiles, 1);
    _properties.setIntProperty(kOfxImageEffectPropTemporalClipAccess, 1);
    {
        // each value "must be one of" the components (ofxImageEffect.h): no gap where RGB is left out (a fixed index
        // after it made an empty string)
        std::vector<const char*> components;
        components.push_back(kOfxImageComponentRGBA);
        components.push_back(kOfxImageComponentAlpha);
        if ( appPTR->getCurrentSettings()->areRGBPixelComponentsSupported() ) {
            components.push_back(kOfxImageComponentRGB);
        }
        components.push_back(kFnOfxImageComponentMotionVectors);
        components.push_back(kFnOfxImageComponentStereoDisparity);
#ifdef OFX_EXTENSIONS_NATRON
        components.push_back(kNatronOfxImageComponentXY);
#endif
        OFX::Host::Property::String* prop = _properties.fetchStringProperty(kOfxImageEffectPropSupportedComponents);
        assert(prop);
        if (prop) {
            // sets the dimension too
            prop->setValueN( components.data(), static_cast<int>( components.size() ) );
        }
    }
    _properties.setStringProperty(kOfxImageEffectPropSupportedPixelDepths, kOfxBitDepthFloat, 0);
    _properties.setStringProperty(kOfxImageEffectPropSupportedPixelDepths, kOfxBitDepthShort, 1);
    _properties.setStringProperty(kOfxImageEffectPropSupportedPixelDepths, kOfxBitDepthByte, 2);

    _properties.setStringProperty(kOfxImageEffectPropSupportedContexts, kOfxImageEffectContextGenerator, 0 );
    _properties.setStringProperty(kOfxImageEffectPropSupportedContexts, kOfxImageEffectContextFilter, 1);
    _properties.setStringProperty(kOfxImageEffectPropSupportedContexts, kOfxImageEffectContextGeneral, 2 );
    _properties.setStringProperty(kOfxImageEffectPropSupportedContexts, kOfxImageEffectContextTransition, 3 );

    ///Setting these makes The Foundry Furnace plug-ins fail in the load action
    //_properties.setStringProperty(kOfxImageEffectPropSupportedContexts, kOfxImageEffectContextReader, 4 );
    //_properties.setStringProperty(kOfxImageEffectPropSupportedContexts, kOfxImageEffectContextWriter, 5 );

    _properties.setIntProperty(kOfxImageEffectPropSupportsMultipleClipDepths, 1);
    _properties.setIntProperty(kOfxImageEffectPropSupportsMultipleClipPARs, 1);
    // The output frame rate a plug-in sets in getClipPreferences is honoured (metadata FPS: viewer
    // playback, writers, downstream nodes). Natron does not remap the frame range or the input clip times
    // for it (OFX clipprefs "nFrames' = nFrames * FPS' / FPS"): a plug-in that changes the number of
    // frames does it itself, with getTimeDomain and getFramesNeeded (openfx-misc Deinterlace "Double
    // Framerate"). This stays 1: the openfx-io readers set their file's frame rate whatever this says,
    // and Deinterlace and NoOp only offer their frame-rate options when it is 1 (#1107).
    _properties.setIntProperty(kOfxImageEffectPropSetableFrameRate, 1);
    // "1 - which means a plugin is able to change the output clip's fielding in the
    // kOfxImageEffectActionGetClipPreferences action" (ofxImageEffect.h): Natron keeps the fielding that the
    // plug-in sets, gives it to the output clip and to the input clips that it feeds
    // (OfxClipInstance::getFieldOrder()), where a writer reads it (WriteFFmpeg encodes interlaced material).
    // openfx-misc's Deinterlace sets "none" whatever this says, and NoOp offers its field order options only when
    // it is 1. Natron renders full frames (kOfxImageEffectPropFieldToRender is always kOfxImageFieldNone).
    _properties.setIntProperty(kOfxImageEffectPropSetableFielding, 1);
    _properties.setIntProperty(kOfxParamHostPropSupportsCustomInteract, 1 );
    _properties.setIntProperty( kOfxParamHostPropSupportsStringAnimation, KnobString::canAnimateStatic() );
    _properties.setIntProperty( kOfxParamHostPropSupportsChoiceAnimation, KnobChoice::canAnimateStatic() );
    _properties.setIntProperty( kOfxParamHostPropSupportsBooleanAnimation, KnobBool::canAnimateStatic() );
    _properties.setIntProperty( kOfxParamHostPropSupportsCustomAnimation, KnobString::canAnimateStatic() );
    // OFX 1.5 Bytes params (OfxBytesInstance). The standard has no host property for them (plug-ins learn
    // that a host doesn't support them from paramDefine): this HostSupport property lets paramDefine accept them.
    _properties.setIntProperty(kOfxHostSupportHostPropSupportsBytes, 1);
    // OFX 1.5 StrChoice params (OfxStrChoiceInstance, a KnobChoice whose value is the enum of the option). "The following
    // may animate, depending on the host. [...] If the host does support animation on them, then they do **not**
    // animate by default" (ofxParameter.rst, which lists kOfxParamTypeStrChoice): they animate with step interpolation,
    // as Choice params, and a project saves the enum of each keyframe next to its option index (KnobChoice::
    // getKeyframeOptionIDs()), so that the keyframes keep their enums when the plug-in reorders its options.
    _properties.setIntProperty(kOfxParamHostPropSupportsStrChoice, 1);
    _properties.setIntProperty( kOfxParamHostPropSupportsStrChoiceAnimation, KnobChoice::canAnimateStatic() );
    _properties.setPointerProperty(kOfxPropHostOSHandle, NULL);
    _properties.setIntProperty(kOfxParamHostPropSupportsParametricAnimation, 0);

    _properties.setIntProperty(kOfxParamHostPropMaxParameters, -1);
    _properties.setIntProperty(kOfxParamHostPropMaxPages, 0);
    _properties.setIntProperty(kOfxParamHostPropPageRowColumnCount, 0, 0 );
    _properties.setIntProperty(kOfxParamHostPropPageRowColumnCount, 0, 1 );
    _properties.setIntProperty(kOfxImageEffectInstancePropSequentialRender, 2); // OFX 1.2
#ifdef OFX_SUPPORTS_OPENGLRENDER
    // "true" only if the startup probe found an OpenGL renderer (before the plug-in scan): then a plug-in that needs
    // OpenGL fails kOfxActionDescribe ("Effects that cannot run without OpenGL support should examine this in
    // kOfxActionDescribe action and return a kOfxStatErrMissingHostFeature status flag if it is not set to "true"",
    // ofxGPURender.h). It doesn't depend on the settings: the plug-in cache, which keeps the descriptions, has one
    // file per value (getCacheFilePath()).
    _properties.setStringProperty( kOfxImageEffectPropOpenGLRenderSupported,
                                   appPTR->hasOpenGLForRequirements(eOpenGLRequirementsTypeRendering) ? "true" : "false" ); // OFX 1.3
#endif
    // The other GPU APIs (GPURender.h): "true" when a device can render, before the plug-in scan, as for OpenGL above
    // (the plug-in cache has a file per set of APIs, getCacheFilePath())
    for (GPUApi api : gpuApis()) {
        if (const GPUApiBackend* backend = appPTR->getGPUBackend(api)) {
            backend->setHostProperties(_properties);
        }
    }
    _properties.setIntProperty(kOfxImageEffectPropRenderQualityDraft, 1); // OFX 1.4
    _properties.setStringProperty(kOfxImageEffectHostPropNativeOrigin, kOfxHostNativeOriginBottomLeft); // OFX 1.4

#ifdef OFX_EXTENSIONS_NUKE
    ///Plane suite
    _properties.setIntProperty(kFnOfxImageEffectPropMultiPlanar, 1);
    ///Nuke transform suite
    _properties.setIntProperty(kFnOfxImageEffectCanTransform, 1);
#endif
#ifdef OFX_EXTENSIONS_NATRON
    ///Natron extensions
    _properties.setIntProperty(kNatronOfxHostIsNatron, 1);
    _properties.setIntProperty(kNatronOfxParamHostPropSupportsDynamicChoices, 1);
    _properties.setIntProperty(kNatronOfxParamPropChoiceCascading, 1);
    // A Choice param saved in a project loads into a StrChoice param of the same name: the value by its saved option
    // ID, the keyframes by their saved option IDs, or by their saved indices through the options of the StrChoice param
    // (KnobChoice::restoreKeyframeOptions()). A plug-in may then replace a Choice param by a StrChoice param whose enums
    // are the option IDs of the Choice param (or its options, where it had no IDs). HostSupport declares the property
    // on the host descriptor, 0 by default.
    _properties.setIntProperty(kNatronOfxParamHostPropRestoresChoiceAsStrChoice, 1);
    _properties.setStringProperty(kNatronOfxImageEffectPropChannelSelector, kOfxImageComponentRGBA);
    _properties.setIntProperty(kNatronOfxImageEffectPropHostMasking, 1);
    _properties.setIntProperty(kNatronOfxImageEffectPropHostMixing, 1);
    // Natron applies the rule of this property (GPUOnlyInChain.h): a plug-in that can set it relies on that, and one
    // that can't may declare no GPU render at all. Hence the version of the plug-in cache (getPluginCacheVersion())
    _properties.setIntProperty(kNatronOfxImageEffectPropGPUOnlyInChain, 1);

    _properties.setIntProperty(kNatronOfxPropDescriptionIsMarkdown, 1);

    // keyboard modifiers in the interact actions (proposed OFX 1.6, ofxInteract.h): HostSupport then
    // declares kOfxInteractPropKeyModifiers in the inArgs of the actions of the interacts
    // whose supportsKeyModifiers() returns true (OfxOverlayInteract and OfxParamOverlayInteract).
    _properties.setIntProperty(kOfxInteractHostPropSupportsKeyModifiers, 1);

    // edge handling of folded transforms (ofxNatron.h): Natron reads kNatronOfxImageEffectPropTransformEdges in
    // the out args of the transform action, folds the values of a chain of transforms
    // (EffectInstance::tryConcatenateTransforms()), and sets the folded value on the image next to kFnOfxPropMatrix2D
    _properties.setIntProperty(kNatronOfxImageEffectHostPropSupportsTransformEdges, 1);

    // interact cursors (NatronGitHub/openfx#4): the CSS cursor names Natron can display,
    // plus custom PNG cursors from the plug-in resources
    {
        std::vector<std::string> cursors;
        OfxImageEffectInstance::getSupportedOfxCursors(&cursors);
        cursors.push_back(kOfxInteractCursorCustom);
        for (std::size_t i = 0; i < cursors.size(); ++i) {
            _properties.setStringProperty(kOfxInteractHostPropSupportedCursors, cursors[i], (int)i);
        }
    }
#endif
} // OfxHost::setProperties

PluginOpenGLRenderSupport
OfxHost::applyCPURenderSupport(PluginOpenGLRenderSupport openGLSupport,
                               const OFX::Host::Property::Set& effectProps)
{
    // HostSupport declares kOfxImageEffectPropCPURenderSupported on every descriptor, and so on every
    // instance, with its spec default "true". A plug-in that supports neither the CPU nor OpenGL keeps
    // ePluginOpenGLRenderSupportNone: it may render with another GPU API (GPURender.h), or not at all.
    if ( (openGLSupport == ePluginOpenGLRenderSupportYes) &&
         (effectProps.getStringProperty(kOfxImageEffectPropCPURenderSupported) == "false") ) {
        return ePluginOpenGLRenderSupportNeeded;
    }

    return openGLSupport;
}

bool
OfxHost::isPluginObsolete(const OFX::Host::Property::Set& descriptorProps)
{
    // kOfxImageEffectPluginPropObsolete: "available for use in old projects but not offered to users for
    // new use", which is what Natron does with these plug-ins: they are disabled by default
    // (Plugin::isActivated(), see Plugin::getIsUserCreatable()), and the user may enable them (#171).
    // HostSupport declares it, with a default of 0, on every image effect descriptor, including the
    // ones loaded from the plug-in cache.
    return descriptorProps.getIntProperty(kOfxImageEffectPluginPropObsolete) != 0;
}

static
Settings::KnownHostNameEnum
getHostNameProxy(const std::string& pluginID,
                 int pluginVersionMajor,
                 int pluginVersionMinor)
{
    Q_UNUSED(pluginVersionMajor);
    Q_UNUSED(pluginVersionMinor);

    assert( !pluginID.empty() );

    static const std::string neatvideo("com.absoft.neatvideo");
    static const std::string hitfilm("com.FXHOME.HitFilm");
    static const std::string redgiant("com.redgiantsoftware.Universe_");
    static const std::string digitalfilmtools("com.digitalfilmtools.");
    static const std::string tiffen("com.tiffen.");
    //static const std::string digitalanarchy("com.digitalanarchy.");

    if ( !pluginID.compare(0, neatvideo.size(), neatvideo) ) {
        // Neat Video plugins work with Nuke, Resolve and Mistika
        // https://www.neatvideo.com/download.html

        // tested with neat video 4.0.9, maj=4,min=0
        return Settings::eKnownHostNameNuke;
    } else if ( !pluginID.compare(0, hitfilm.size(), hitfilm) ) {
        // HitFilm plugins (work with Vegas, Resolve and TitlerPro,
        // Vegas and TitlerPro support more plugins than Resolve
        // tested with HitFilm 3.1.0113
        // maj=1 or 2 (depends on plugin), min=0
        // HitFilm Ignite also supports NewBlue OFX Bridge, Sony Catalyst Edit, The Foundry Nuke
        // tested with HitFilm Ignite 1.0.0118
        // Clone Stamp from HitFilm Ignite is officially only compatible with Nuke
        if ( pluginID == (hitfilm + ".CloneStamp") ) {
            return Settings::eKnownHostNameNuke;
        }

        return Settings::eKnownHostNameVegas;
    } else if ( !pluginID.compare(0, redgiant.size(), redgiant) ) {
        // Red Giant Universe plugins 1.5 work with Vegas and Resolve
        return Settings::eKnownHostNameVegas;
    } else if ( !pluginID.compare(0, digitalfilmtools.size(), digitalfilmtools) ||
                !pluginID.compare(0, tiffen.size(), tiffen) ) {
        // Digital film tools plug-ins work with Nuke, Vegas, Scratch and Resolve

        // http://www.digitalfilmtools.com/supported-hosts/ofx-host-plugins.php
        return Settings::eKnownHostNameNuke;
        //} else if (!pluginID.compare(0, digitalanarchy.size(), digitalanarchy)) {
        //    // Digital Anarchy plug-ins work with Scratch, Resolve, and any OFX host, but they are tested with Scratch.
        //    // http://digitalanarchy.com/demos/psd_mac.html
        //    return Settings::eKnownHostNameScratch;
    }
    //printf("%s v%d.%d\n", pluginID.c_str(), pluginVersionMajor, pluginVersionMinor);

    return Settings::eKnownHostNameNone;
} // getHostNameProxy

const std::string &
OfxHost::getStringProperty(const std::string &name,
                           int n) const OFX_EXCEPTION_SPEC
{
    if ( (name == kOfxPropName) && (n == 0) ) {
        // depending on the current plugin ID and version, return a compatible host name.
        std::string pluginID;
        int pluginVersionMajor = 0;
        int pluginVersionMinor = 0;
        // the loading state is only that of the thread that loads plug-ins (see OfxHostPrivate)
        const bool loadingThread = ( _imp->loadingThread.load() == QThread::currentThread() );
        if (loadingThread && _imp->settingHost) {
            // OfxSetHost of a binary, before any of its plug-ins is known, at the scan and when a binary
            // known from the cache is loaded: the vendor prefixes of getHostNameProxy() are those of the
            // bundle identifier too. With no bundle identifier, the host name is Natron's.
            pluginID = _imp->setHostBundleID;
            if ( pluginID.empty() ) {
                return _properties.getStringPropertyRaw(kOfxPropName);
            }
        } else if ( loadingThread && !_imp->loadingPluginID.empty() ) {
            // plugin is not yet created: we are loading or describing it
            pluginID = _imp->loadingPluginID;
            pluginVersionMajor = _imp->loadingPluginVersionMajor;
            pluginVersionMinor = _imp->loadingPluginVersionMinor;
        } else {
            OfxHostDataTLSPtr tls = _imp->tlsData->getOrCreateTLSData();
            // the effect whose action is running on this thread: outside actions (e.g. in a thread of the
            // plug-in), there is none
            OfxImageEffectInstance* effect = tls ? tls->effectCallingMainEntry() : NULL;
            if (effect) {
                pluginID = effect->getPlugin()->getIdentifier();
                pluginVersionMajor = effect->getPlugin()->getVersionMajor();
                pluginVersionMinor = effect->getPlugin()->getVersionMinor();
            }
        }

        ///Proxy known plug-ins that filter hostnames
        // (no plugin ID outside actions, e.g. in a thread of the plug-in: Natron's host name)
        if ( !pluginID.empty() ) {
            Settings::KnownHostNameEnum e = getHostNameProxy(pluginID, pluginVersionMajor, pluginVersionMinor);
            if (e != Settings::eKnownHostNameNone) {
                const std::string& ret = appPTR->getCurrentSettings()->getKnownHostName(e);

                return ret;
            }
        }

        // kOfxPropName was set at host creation, let the value decided by the user
        return _properties.getStringPropertyRaw(kOfxPropName);
    } else if (name == kOfxPropName) {
        // kOfxPropName has one dimension: "kOfxStatErrBadIndex - if the property index is invalid"
        // (ofxProperty.h, the propGet* functions)
        throw OFX::Host::Property::Exception(kOfxStatErrBadIndex);
    } else {
        // the hook is only installed for kOfxPropName (see the OfxHost constructor)
        throw OFX::Host::Property::Exception(kOfxStatErrUnknown);
    }
}

OFX::Host::ImageEffect::Instance*
OfxHost::newInstance(void*,
                     OFX::Host::ImageEffect::ImageEffectPlugin* plugin,
                     OFX::Host::ImageEffect::Descriptor & desc,
                     const std::string & context)
{
    assert(plugin);


    return new OfxImageEffectInstance(plugin, desc, context, false);
}

/// Override this to create a descriptor, this makes the 'root' descriptor
OFX::Host::ImageEffect::Descriptor *
OfxHost::makeDescriptor(OFX::Host::ImageEffect::ImageEffectPlugin* plugin)
{
    assert(plugin);
    OFX::Host::ImageEffect::Descriptor *desc = new OfxImageEffectDescriptor(plugin);

    return desc;
}

/// used to construct a context description, rootContext is the main context
OFX::Host::ImageEffect::Descriptor *
OfxHost::makeDescriptor(const OFX::Host::ImageEffect::Descriptor &rootContext,
                        OFX::Host::ImageEffect::ImageEffectPlugin *plugin)
{
    assert(plugin);
    OFX::Host::ImageEffect::Descriptor *desc = new OfxImageEffectDescriptor(rootContext, plugin);

    return desc;
}

/// used to construct populate the cache
OFX::Host::ImageEffect::Descriptor *
OfxHost::makeDescriptor(const std::string &bundlePath,
                        OFX::Host::ImageEffect::ImageEffectPlugin *plugin)
{
    assert(plugin);
    OFX::Host::ImageEffect::Descriptor *desc = new OfxImageEffectDescriptor(bundlePath, plugin);

    return desc;
}

/// message
OfxStatus
OfxHost::vmessage(const char* msgtype,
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

    // the log, which in background mode, where nothing shows it, also prints them (writeToErrorLog_mt_safe())
    if (type == kOfxMessageLog) {
        appPTR->writeToErrorLog_mt_safe( tr("Plug-in"), QDateTime::currentDateTime(), QString::fromUtf8( message.c_str() ) );
    } else if ( (type == kOfxMessageFatal) || (type == kOfxMessageError) ) {
        ///It seems that the only errors or warning that passes here are exceptions thrown by plug-ins
        ///(mainly Sapphire) while aborting a render. Instead of spamming the user of meaningless dialogs,
        ///just write to the log instead.
        //Dialogs::errorDialog(NATRON_APPLICATION_NAME, message);
        appPTR->writeToErrorLog_mt_safe(tr("Plug-in"), QDateTime::currentDateTime(), QString::fromUtf8( message.c_str() ) );
    } else if (type == kOfxMessageWarning) {
        ///It seems that the only errors or warning that passes here are exceptions thrown by plug-ins
        ///(mainly Sapphire) while aborting a render. Instead of spamming the user of meaningless dialogs,
        ///just write to the log instead.
        //        Dialogs::warningDialog(NATRON_APPLICATION_NAME, message);
        appPTR->writeToErrorLog_mt_safe( tr("Plug-in"), QDateTime::currentDateTime(), QString::fromUtf8( message.c_str() ) );
    } else if (type == kOfxMessageMessage) {
        // as Node::message(): logged from another thread, which a dialog would make wait for the main thread, or while
        // this thread has an OpenGL context, where a modal dialog must not run its event loop
        if ( OpenGLFrameLease::messageMustBeLogged() ) {
            appPTR->writeToErrorLog_mt_safe( tr("Plug-in"), QDateTime::currentDateTime(), QString::fromUtf8( message.c_str() ) );
        } else {
            Dialogs::informationDialog(NATRON_APPLICATION_NAME, message);
        }
    } else if (type == kOfxMessageQuestion) {
        // As for a question posted on an effect (OfxImageEffectInstance::vmessage(), Node::question()): the user's
        // reply, or an error if nobody can answer: in background mode or before the first project window (where
        // Dialogs::questionDialog() answers yes, e.g. during the plug-in scan), or from another thread or while this
        // thread has an OpenGL context (OpenGLFrameLease::messageMustBeLogged()). "It is an error to post a question
        // message if the plugin is not in an interactive session" (ofxMessage.h).
        if ( appPTR->isBackground() || OpenGLFrameLease::messageMustBeLogged() || !appPTR->getTopLevelInstance() ) {
            // as Node::question(): say which question was not asked
            const QString notAsked = QString::fromUtf8("Question not asked (nobody can answer it): %1").arg( QString::fromUtf8( message.c_str() ) );
            // (printed on stderr too in background mode, by writeToErrorLog_mt_safe())
            appPTR->writeToErrorLog_mt_safe( QString::fromUtf8(NATRON_APPLICATION_NAME), QDateTime::currentDateTime(), notAsked );

            return kOfxStatFailed;
        }
        // as Node::question(): any reply but yes (no, the dialog dismissed) is no
        return Dialogs::questionDialog(NATRON_APPLICATION_NAME, message, false) == eStandardButtonYes ? kOfxStatReplyYes : kOfxStatReplyNo;
    } else {
        // not one of the kOfxMessage* types: "kOfxStatFailed - if the message could not be posted for
        // some reason" (ofxMessage.h)
        return kOfxStatFailed;
    }

    // "kOfxStatOK - if the message was successfully posted" (ofxMessage.h)
    return kOfxStatOK;
}

OfxStatus
OfxHost::setPersistentMessage(const char* type,
                              const char* id,
                              const char* format,
                              va_list args)
{
    vmessage(type, id, format, args);

    return kOfxStatOK;
}

/// clearPersistentMessage
OfxStatus
OfxHost::clearPersistentMessage()
{
    return kOfxStatOK;
}

std::vector<std::string>
OfxHost::getSupportedContexts(const std::set<std::string> & pluginContexts)
{
    // The contexts Natron can instantiate a plug-in in, by order of preference. Generator, Filter,
    // General and Transition are the ones it advertises in kOfxImageEffectPropSupportedContexts (see
    // setProperties()); Reader, Writer and Tracker (a Natron extension) are not advertised, but Natron
    // implements them; Paint is handled like General with the clips of the Paint context. Retimer is not
    // supported: Natron does not drive the "SourceTime" parameter.
    static const char* const supportedContexts[] = {
        kOfxImageEffectContextReader,
        kOfxImageEffectContextWriter,
        kNatronOfxImageEffectContextTracker,
        kOfxImageEffectContextGeneral,
        kOfxImageEffectContextFilter,
        kOfxImageEffectContextPaint,
        kOfxImageEffectContextGenerator,
        kOfxImageEffectContextTransition,
    };
    std::vector<std::string> ret;

    for (std::size_t i = 0; i < sizeof(supportedContexts) / sizeof(supportedContexts[0]); ++i) {
        if ( pluginContexts.count(supportedContexts[i]) ) {
            ret.push_back(supportedContexts[i]);
        }
    }

    return ret;
}

OFX::Host::ImageEffect::Descriptor*
OfxHost::getPluginContextAndDescribe(OFX::Host::ImageEffect::ImageEffectPlugin* plugin,
                                     ContextEnum* ctx)
{
    // Re-entry from the thread that is describing a plug-in: e.g. a plug-in opens a modal dialog in
    // kOfxActionLoad or a describe action, and the user creates a node from its nested event loop.
    // describeMutex is not recursive, so this would deadlock, and a recursive mutex would be no better:
    // the nested call would overwrite the loading state of the plug-in being described, and could
    // describe a plug-in of the same binary (or the same plug-in) while it is half-loaded, which
    // HostSupport forbids. Refuse it: the node is not created, and the error is reported.
    if ( _imp->describeThread.load() == QThread::currentThread() ) {
        throw std::runtime_error( tr("Cannot load %1 while another OpenFX plug-in is being loaded.")
                                  .arg( QString::fromUtf8( plugin->getIdentifier().c_str() ) ).toStdString() );
    }
    QMutexLocker l(&_imp->describeMutex);

    // clear the loading state on every exit, including the exceptions
    struct DescribeScope
    {
        OfxHostPrivate* imp;
        explicit DescribeScope(OfxHostPrivate* imp_)
            : imp(imp_)
        {
            imp->clearLoadingState();
            imp->describeThread = QThread::currentThread();
            imp->loadingThread = QThread::currentThread();
        }

        ~DescribeScope()
        {
            imp->clearLoadingState();
            imp->describeThread = nullptr;
        }
    };
    DescribeScope scope( _imp.get() );

    OFX::Host::PluginBinary* binary = plugin->getBinary();
    std::unique_ptr<OFX::Host::PluginHandle> binaryHandle;
    if ( binary && !binary->isLoaded() ) {
        // A binary known from the plug-in cache, loaded at the first use of one of its plug-ins: load it
        // with no plug-in being loaded, so that its OfxSetHost (OFX 1.5) sees the same host name as at the
        // scan (from the bundle identifier, see loadingBinary()), and kOfxActionLoad and the describe
        // actions the same as at the scan too (from the plug-in, set below). HostSupport calls OfxSetHost
        // and Load from the same getPluginHandle() call, with no hook in between. This handle keeps the
        // binary loaded until getPluginHandle() below has taken its own reference, so that OfxSetHost is
        // called once. (It also calls the plug-in's OfxPlugin::setHost, which getPluginHandle() calls
        // again with the same host.) If OfxSetHost refuses this host, getPluginHandle() returns NULL.
        try {
            binaryHandle.reset( new OFX::Host::PluginHandle(plugin, this) );
        } catch (...) {
            throw std::runtime_error( tr("Error: Loading the binary (OfxSetHost) failed while loading %1.")
                                      .arg( QString::fromUtf8( plugin->getIdentifier().c_str() ) ).toStdString() );
        }
        _imp->settingHost = false;
        _imp->setHostBundleID.clear();
    }

    _imp->loadingPluginID = plugin->getRawIdentifier();
    _imp->loadingPluginVersionMajor = plugin->getVersionMajor();
    _imp->loadingPluginVersionMinor = plugin->getVersionMinor();

    OFX::Host::PluginHandle *pluginHandle;
    // getPluginHandle() must be called before getContexts():
    // it calls kOfxActionLoad on the plugin and kOfxActionDescribe, which may set properties (including supported contexts)
    try {
        pluginHandle = plugin->getPluginHandle();
    } catch (...) {
        throw std::runtime_error( tr("Error: Description (kOfxActionLoad and kOfxActionDescribe) failed while loading %1.")
                                  .arg( QString::fromUtf8( plugin->getIdentifier().c_str() ) ).toStdString() );
    }

    if (!pluginHandle) {
        // NULL also if the binary can't be loaded, refuses this host (OfxSetHost), or no longer has this
        // plug-in: a stale plug-in cache (the binary's plug-ins changed, but not its mtime and size)
        throw std::runtime_error( tr("Error: %1 could not be loaded. Its binary could not be loaded, refused this host, "
                                     "or no longer has this plug-in (then the OpenFX plug-in cache is stale: use "
                                     "Cache > Clear Plug-ins Load Cache and restart, or launch with --clear-openfx-cache), "
                                     "or its description (kOfxActionLoad and kOfxActionDescribe) failed.")
                                  .arg( QString::fromUtf8( plugin->getIdentifier().c_str() ) ).toStdString() );
    }
    assert(pluginHandle->getOfxPlugin() && pluginHandle->getOfxPlugin()->mainEntry);

    // "kOfxImageEffectActionDescribeInContext will be called once for each context that the host and
    // plug-in mutually support" (ofxCore.h). A Natron node has a single context, so the contexts are
    // described lazily, by order of preference, until one succeeds: a context whose description returns
    // kOfxStatErrMissingHostFeature "will be ignored by the host" (ofxImageEffect.h), and the next one
    // is tried.
    const std::vector<std::string> contexts = getSupportedContexts( plugin->getContexts() );
    if ( contexts.empty() ) {
        throw std::invalid_argument( tr("OpenFX plug-in does not have any valid context.").toStdString() );
    }

    OFX::Host::PluginHandle* ph = plugin->getPluginHandle();
    assert( ph->getOfxPlugin() );
    assert(ph->getOfxPlugin()->mainEntry);
    Q_UNUSED(ph);
    OFX::Host::ImageEffect::Descriptor* desc = NULL;
    std::string context;
    QStringList failedContexts;
    for (std::vector<std::string>::const_iterator it = contexts.begin(); it != contexts.end(); ++it) {
        //This will call kOfxImageEffectActionDescribeInContext
        desc = plugin->getContext(*it);
        if (desc) {
            context = *it;
            break;
        }
        failedContexts.push_back( QString::fromUtf8( it->c_str() ) );
        if ( (*it == kOfxImageEffectContextReader) || (*it == kOfxImageEffectContextWriter) ) {
            // Natron registers the plug-in as a reader or a writer (Plugin::isReader(), isWriter()), and
            // creates its nodes as such: don't make it a General or Filter effect instead.
            break;
        }
    }
    if (!desc) {
        throw std::runtime_error( tr("Plug-in parameters and inputs description (kOfxImageEffectActionDescribeInContext) failed in context %1.")
                                  .arg( failedContexts.join( QString::fromUtf8(", ") ) ).toStdString() );
    }

    // The OpenColorIO plug-ins (their parameters are named ocio..., such as ocioConfigFile and ocioInputSpace) read the
    // OCIO environment variable when they describe their parameters: their menus and the default of their OCIO Config
    // File keep that configuration in this process (see Project::useOcioConfig()). Those without such parameters
    // (OCIOFileTransform, OCIOCDLTransform) read it through OCIO::GetCurrentConfig(), which keeps the first
    // configuration it reads in this process.
    bool readsOcioConfig = AppManager::isOCIOPluginID( plugin->getIdentifier() );
    const std::map<std::string, OFX::Host::Param::Descriptor*>& params = desc->getParams();
    for (std::map<std::string, OFX::Host::Param::Descriptor*>::const_iterator it = params.begin();
         !readsOcioConfig && it != params.end(); ++it) {
        readsOcioConfig = AppManager::isOCIOParamName(it->first);
    }
    if (readsOcioConfig) {
        appPTR->noteOCIOConfigUsedByPlugins();
    }

    //Create the mask clip if needed
    if ( desc->isHostMaskingEnabled() ) {
        const std::map<std::string, OFX::Host::ImageEffect::ClipDescriptor*>& clips = desc->getClips();
        std::map<std::string, OFX::Host::ImageEffect::ClipDescriptor*>::const_iterator found = clips.find("Mask");
        if ( found == clips.end() ) {
            OFX::Host::ImageEffect::ClipDescriptor* clip = desc->defineClip("Mask");
            OFX::Host::Property::Set& props = clip->getProps();
            props.setIntProperty(kOfxImageClipPropIsMask, 1);
            props.setStringProperty(kOfxImageEffectPropSupportedComponents, kOfxImageComponentAlpha, 0);
            if (context == kOfxImageEffectContextGeneral) {
                props.setIntProperty(kOfxImageClipPropOptional, 1);
            }
            props.setIntProperty(kOfxImageEffectPropSupportsTiles, desc->getProps().getIntProperty(kOfxImageEffectPropSupportsTiles) != 0);
            props.setIntProperty(kOfxImageEffectPropTemporalClipAccess, 0);
        }
    }


    *ctx = OfxEffectInstance::mapToContextEnum(context);

    return desc;
} // OfxHost::getPluginContextAndDescribe

AbstractOfxEffectInstancePtr
OfxHost::createOfxEffect(NodePtr node,
                         const CreateNodeArgs& args)
{
    assert(node);
    const Plugin* natronPlugin = node->getPlugin();
    assert(natronPlugin);
    ContextEnum ctx;
    OFX::Host::ImageEffect::Descriptor* desc = natronPlugin->getOfxDesc(&ctx);
    OFX::Host::ImageEffect::ImageEffectPlugin* plugin = natronPlugin->getOfxPlugin();
    assert(plugin && desc && ctx != eContextNone);


    // destroyed on the main thread if its last reference drops on another thread (#2240) or on a thread that holds an
    // OpenGL context (#2133)
    AbstractOfxEffectInstancePtr hostSideEffect( new OfxEffectInstance(node), GPUContextPool::EffectDeleter() );
    NodeSerializationPtr serialization = args.getProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization);
    std::string fixedName = args.getProperty<std::string>(kCreateNodeArgsPropNodeInitialName);

    if ( node && !node->getEffectInstance() ) {
        node->setEffect(hostSideEffect);
        node->initNodeScriptName(serialization.get(), QString::fromUtf8(fixedName.c_str()));
    }

    hostSideEffect->createOfxImageEffectInstance(plugin, desc, ctx, serialization.get(), args
                                                 );

    return hostSideEffect;
}

///Return the xml cache file used before Natron 2 RC2
static QString
getOldCacheFilePath()
{
    QString cachePath = appPTR->getDiskCacheLocation() + QLatin1Char('/');
    QString oldOfxCache = cachePath + QString::fromUtf8("OFXCache.xml");

    return oldOfxCache;
}

static QString
getOFXCacheDirPath()
{
    QString cachePath = appPTR->getDiskCacheLocation() + QLatin1Char('/');
    QString ofxCachePath = cachePath + QString::fromUtf8("OFXLoadCache");

    return ofxCachePath;
}

/// "_gpu-<api>-<api>..." for the GPU APIs of this build (OpenGL excepted: "_nogl", below) that have a usable device,
/// in their order (e.g. "_gpu-metal-opencl"), "" if none: the plug-ins are described with those APIs only. A cache
/// written by a host that declared none of them (before Natron renders with them, or without a device) is not read
/// by one that declares some: a plug-in may declare a GPU API only when the host's property is "true".
static QString
gpuApisCacheSuffix()
{
    QString ret;
    for (GPUApi api : gpuApis()) {
        const GPUApiBackend* backend = (api == GPUApi::OpenGL) ? nullptr : appPTR->getGPUBackend(api);
        if ( backend && backend->hasUsableDevice() ) {
            ret += QLatin1Char('-');
            ret += QString::fromUtf8( gpuApiName(api) ).toLower();
        }
    }

    return ret.isEmpty() ? ret : QString::fromUtf8("_gpu") + ret;
}

///Return the xml cache file used after Natron 2 RC2
static QString
getCacheFilePath()
{
    QString ofxCachePath = getOFXCacheDirPath() + QLatin1Char('/');
    // the plug-ins are described with or without OpenGL rendering (kOfxImageEffectPropOpenGLRenderSupported, see
    // setProperties()), and with the other GPU APIs that have a device: one cache per case, e.g. when the GPU is gone
    QString ofxCacheFilePath = ofxCachePath + QString::fromUtf8("OFXCache_") +
                               QString::fromUtf8(NATRON_VERSION_STRING) + QString::fromUtf8("_") +
                               QString::fromUtf8(NATRON_DEVELOPMENT_STATUS) + QString::fromUtf8("_") +
                               QString::number(NATRON_BUILD_NUMBER) +
                               ( appPTR->hasOpenGLForRequirements(eOpenGLRequirementsTypeRendering) ? QString() : QString::fromUtf8("_nogl") ) +
                               gpuApisCacheSuffix() +
                               QString::fromUtf8(".xml");

    return ofxCacheFilePath;
}


// The viewer shortcuts that a plug-in declares (kNatronOfxImageEffectPropInViewerContextDefaultShortcuts, ofxNatron.h).
// Each modifier property has one item per shortcut, or none: the Support library of openfx before
// NatronGitHub/openfx#647 writes no kNatronOfxImageEffectPropInViewerContextShortcutHasKeypadModifier, and bit masks
// (2 for Control) instead of 0 or 1. A missing property means no such modifier, any non-zero value the modifier.
// They are read at load time from the base descriptor (kOfxActionDescribe), before any context is described: the
// shortcuts that a plug-in declares only in kOfxImageEffectActionDescribeInContext are not read. The parameters are
// usually defined there, so the base descriptor has none of them: a shortcut takes its parameter's label if the base
// descriptor has the parameter, else the parameter's name.
static void
getPluginShortcuts(const OFX::Host::ImageEffect::Descriptor& desc, std::list<PluginActionShortcut>* shortcuts)
{
    const OFX::Host::Property::Set& props = desc.getProps();
    const int nDims = props.getDimension(kNatronOfxImageEffectPropInViewerContextDefaultShortcuts);

    if (nDims == 0) {
        return;
    }
    struct Modifier
    {
        const char* property;
        KeyboardModifierEnum modifier;
    };
    const Modifier modifiers[] = {
        { kNatronOfxImageEffectPropInViewerContextShortcutHasControlModifier, eKeyboardModifierControl },
        { kNatronOfxImageEffectPropInViewerContextShortcutHasShiftModifier, eKeyboardModifierShift },
        { kNatronOfxImageEffectPropInViewerContextShortcutHasAltModifier, eKeyboardModifierAlt },
        { kNatronOfxImageEffectPropInViewerContextShortcutHasMetaModifier, eKeyboardModifierMeta },
        { kNatronOfxImageEffectPropInViewerContextShortcutHasKeypadModifier, eKeyboardModifierKeypad },
    };
    bool valid = props.getDimension(kNatronOfxImageEffectPropInViewerContextShortcutSymbol) == nDims;
    for (const Modifier& m : modifiers) {
        const int d = props.getDimension(m.property);
        valid = valid && (d == nDims || d == 0);
    }
    if (!valid) {
        std::cerr << desc.getPlugin()->getIdentifier() << ": Invalid dimension setup of the NatronOfxImageEffectPropInViewerContextDefaultShortcuts property." << std::endl;

        return;
    }

    const std::map<std::string, OFX::Host::Param::Descriptor*> & paramDescriptors = desc.getParams();

    for (int i = 0; i < nDims; ++i) {
        const std::string& paramName = props.getStringProperty(kNatronOfxImageEffectPropInViewerContextDefaultShortcuts, i);
        const int symbol = props.getIntProperty(kNatronOfxImageEffectPropInViewerContextShortcutSymbol, i);
        std::map<std::string, OFX::Host::Param::Descriptor*>::const_iterator foundParamDesc = paramDescriptors.find(paramName);
        const std::string label = (foundParamDesc != paramDescriptors.end()) ? foundParamDesc->second->getLabel() : paramName;
        KeyboardModifiers eMods;
        for (const Modifier& m : modifiers) {
            if ( (props.getDimension(m.property) > 0) && (props.getIntProperty(m.property, i) != 0) ) {
                eMods |= m.modifier;
            }
        }
        // the Key enum is a mapping 1:1 of the symbols defined in ofxKeySyms.h
        shortcuts->push_back( PluginActionShortcut(paramName, label, (Key)symbol, eMods) );
    }
}

#ifndef QT_NO_DEBUG_OUTPUT
// used by qDebug() below (with QT_NO_DEBUG_OUTPUT, qDebug() accepts anything)
static inline
QDebug operator<<(QDebug dbg, const std::list<std::string> &l)
{
    for (std::list<std::string>::const_iterator it = l.begin(); it != l.end(); ++it) {
        dbg.nospace() << QString::fromUtf8( it->c_str() ) << ' ';
    }

    return dbg.space();
}
#endif

void
OfxHost::loadOFXPlugins(IOPluginsMap* readersMap,
                        IOPluginsMap* writersMap)
{
    qDebug() << "Load OFX Plugins...";
    SettingsPtr settings = appPTR->getCurrentSettings();
    assert(settings);
    bool useStdOFXPluginsLocation = settings->getUseStdOFXPluginsLocation();
    if (!useStdOFXPluginsLocation) {
        qDebug() << "Load OFX Plugins: do not use std plugins location";
        // only set if false, else use the previous value (which is set for example in BaseTest::SetUp())
        OFX::Host::PluginCache::useStdOFXPluginsLocation(useStdOFXPluginsLocation);
    }
    OFX::Host::PluginCache* pluginCache = OFX::Host::PluginCache::getPluginCache();
    assert(pluginCache);
    /// set the version label in the global cache
    // v2: HostSupport of openfx 4476791d (read-only properties, bundle architecture folders): describe the plug-ins again
    pluginCache->setCacheVersion( getPluginCacheVersion( appPTR->getCurrentSettings()->getHostName() ) );

    // the host passed to each binary's OfxSetHost (OFX 1.5) at the scan: the same host as when a plug-in
    // known from the cache is loaded later (HostSupport's default, the image effect host, is this one too)
    pluginCache->setScanHost(this);

    /// register the image effect cache with the global plugin cache
    _imp->imageEffectPluginCache->registerInCache( *pluginCache );

    if (useStdOFXPluginsLocation) {
        pluginCache->setPluginHostPath(NATRON_APPLICATION_NAME);
        pluginCache->setPluginHostPath("Nuke"); // most Nuke OFX plugins are compatible
    }
    std::list<std::string> extraPluginsSearchPaths;
    settings->getOpenFXPluginsSearchPaths(&extraPluginsSearchPaths);
    for (std::list<std::string>::iterator it = extraPluginsSearchPaths.begin(); it != extraPluginsSearchPaths.end(); ++it) {
        if ( !(*it).empty() ) {
            qDebug() << "Load OFX Plugins: append extra plugins dir" << it->c_str();
            pluginCache->addFileToPath(*it);
        }
    }

    // if Natron is /usr/bin/Natron, /usr/bin/../OFX/Natron points to Natron-specific plugins
    QDir dir( QCoreApplication::applicationDirPath() );
    dir.cdUp();
    std::string natronBundledPluginsPath = QString( dir.absolutePath() +  QString::fromUtf8("/Plugins/OFX/") + QString::fromUtf8(NATRON_APPLICATION_NAME) ).toStdString();
    try {
        if ( settings->loadBundledPlugins() ) {
            if ( settings->preferBundledPlugins() ) {
                qDebug() << "Load OFX Plugins: prepend bundled plugins dir" << natronBundledPluginsPath.c_str();
                pluginCache->prependFileToPath(natronBundledPluginsPath);
            } else {
                qDebug() << "Load OFX Plugins: append bundled plugins dir" << natronBundledPluginsPath.c_str();
                pluginCache->addFileToPath(natronBundledPluginsPath);
            }
        }
    } catch (std::logic_error&) {
        // ignore
    }

    // The cache location depends on the OS.
    // On OSX, it will be ~/Library/Caches/<organization>/<application>/OFXLoadCache/
    //on Linux ~/.cache/<organization>/<application>/OFXLoadCache/
    //on windows: C:\Users\<username>\App Data\Local\<organization>\<application>\Caches\OFXLoadCache
    QString ofxCacheFilePath = getCacheFilePath();
    qDebug() << "Load OFX Plugins: reading cache file" << ofxCacheFilePath;

    {
        FStreamsSupport::ifstream ifs;
        FStreamsSupport::open( &ifs, ofxCacheFilePath.toStdString() );
        if (!ifs) {
            qDebug() << "Load OFX Plugins: cannot open cache file" << ofxCacheFilePath;
        } else {
            try {
                pluginCache->readCache(ifs);
                qDebug() << "Load OFX Plugins: reading cache file... done!";
            } catch (const std::exception& e) {
                appPTR->writeToErrorLog_mt_safe( QLatin1String("OpenFX"), QDateTime::currentDateTime(),
                                                 tr("Failure to read OpenFX plug-ins cache: %1").arg( QString::fromUtf8( e.what() ) ) );
            }
        }
    }
    
    qDebug() << "Load OFX Plugins: plugin path is" << pluginCache->getPluginPath();
    qDebug() << "Load OFX Plugins: scan plugins...";
    pluginCache->scanPluginFiles();
    qDebug() << "Load OFX Plugins: scan plugins... done!";
    _imp->clearLoadingState(); // finished loading plugins

    if ( pluginCache->dirty() ) {
        // write the cache NOW (it won't change anyway)
        qDebug() << "Load OFX Plugins: writing cache file" << ofxCacheFilePath;
        /// flush out the current cache
        writeOFXCache();
        qDebug() << "Load OFX Plugins: writing cache file... done!";
    }

    /*Filling node name list and plugin grouping*/
    typedef std::map<OFX::Host::ImageEffect::MajorPlugin, OFX::Host::ImageEffect::ImageEffectPlugin *> PMap;
    const PMap& ofxPlugins =
        _imp->imageEffectPluginCache->getPluginsByIDMajor();


    // the bundles of the plug-ins registered below, for getBundlesPyPlugsPaths()
    std::list<std::string> loadedBundlePaths;
    {
        QMutexLocker l(&_imp->leftOutMutex);
        _imp->leftOutPlugins.clear();
    }
    for (PMap::const_iterator it = ofxPlugins.begin();
         it != ofxPlugins.end(); ++it) {
        OFX::Host::ImageEffect::ImageEffectPlugin* p = it->second;
        assert(p);
        // "If a plug-in does not report to support any context supported by host, host should not enable
        // the plug-in." (ofxCore.h)
        if ( getSupportedContexts( p->getContexts() ).empty() ) {
            LeftOutPlugin leftOut;
            leftOut.majorVersion = p->getVersionMajor();
            leftOut.minorVersion = p->getVersionMinor();
            if ( !p->getContexts().empty() ) {
                QStringList pluginContexts;
                for (std::set<std::string>::const_iterator itc = p->getContexts().begin(); itc != p->getContexts().end(); ++itc) {
                    pluginContexts.push_back( QString::fromUtf8( itc->c_str() ) );
                }
                const QString contexts = pluginContexts.join( QString::fromUtf8(", ") );
                QString message = tr("%1 is not loaded: none of its contexts (%2) is supported.")
                                  .arg( QString::fromUtf8( p->getIdentifier().c_str() ) )
                                  .arg(contexts);
                appPTR->writeToErrorLog_mt_safe( QLatin1String("OpenFX"), QDateTime::currentDateTime(), message );
                leftOut.reason = tr("none of its contexts (%1) is supported").arg(contexts);
                leftOut.refused = false;
            } else {
                // no context: kOfxActionLoad or kOfxActionDescribe failed (HostSupport's getPluginHandle() logged it).
                // A binary whose OfxSetHost declines this host has no plug-ins at the scan, and one that declines
                // later was registered from the cache: neither gets here, and their nodes say "not installed", as
                // the spec's "skipped silently" wants
                leftOut.reason = tr("it refused to load on this host (the error log may say why)");
                leftOut.refused = true;
            }
            QMutexLocker l(&_imp->leftOutMutex);
            _imp->leftOutPlugins[std::make_pair( p->getIdentifier(), p->getVersionMajor() )] = leftOut;
            continue;
        }
        assert( p->getBinary() );
        if ( !p->getBinary() ) {
            continue;
        }

        std::string openfxId = p->getIdentifier();
        const std::string & grouping = p->getDescriptor().getPluginGrouping();
        const std::string & bundlePath = p->getBinary()->getBundlePath();
        loadedBundlePaths.push_back(bundlePath);
        std::string pluginLabel = OfxEffectInstance::makePluginLabel( openfxId, p->getDescriptor() );
        QStringList groups = OfxEffectInstance::makePluginGrouping(p->getIdentifier(),
                                                                   p->getVersionMajor(), p->getVersionMinor(),
                                                                   pluginLabel, grouping);
        for (int i = 0; i < groups.size(); ++i) {
            groups[i] = groups[i].trimmed();
        }

        const std::string resourcesPathStr(bundlePath + "/Contents/Resources/");
        QString resourcesPath = QString::fromUtf8( resourcesPathStr.c_str() );
        QString iconFileName;
        std::string pngIcon;
        try {
            // kOfxPropIcon is normally only defined for parameter desctriptors
            // (see <http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#ParameterProperties>)
            // but let's assume it may also be defained on the plugin descriptor.
            pngIcon = p->getDescriptor().getProps().getStringProperty(kOfxPropIcon, 1); // dimension 1 is PNG icon
        } catch (OFX::Host::Property::Exception) {
        }

        if ( pngIcon.empty() ) {
            // no icon defined by kOfxPropIcon, use the default value
            pngIcon = openfxId + ".png";
        }
        iconFileName.append(resourcesPath);
        iconFileName.append( QString::fromUtf8( pngIcon.c_str() ) );
        // the plugin grouping has no descriptor, just try the default filename:
        // Resources/<group>.png, Resources/<group>/<subgroup>.png, etc.
        // If that file does not exist, use the safe slug of each level (see Plugin::makeGroupingId()),
        // e.g. Resources/GMIC.png for the "G'MIC" group.
        QStringList groupIcons;
        if ( groups.isEmpty() ) {
            //Use default Misc group when the plug-in doesn't belong to a group
            groups.push_back( QString::fromUtf8(PLUGIN_GROUP_DEFAULT) );
            groupIcons << QString();
        }
        for (int i = groupIcons.size(); i < groups.size(); ++i) {
            QString groupIconPath = resourcesPath + groups.mid(0, i + 1).join( QLatin1Char('/') ) + QString::fromUtf8(".png");
            if ( !QFile::exists(groupIconPath) ) {
                QStringList slugs;
                for (int j = 0; j <= i; ++j) {
                    slugs << Plugin::makeGroupingId( QStringList(groups[j]) );
                }
                QString slugIconPath = resourcesPath + slugs.join( QLatin1Char('/') ) + QString::fromUtf8(".png");
                if ( QFile::exists(slugIconPath) ) {
                    groupIconPath = slugIconPath;
                }
            }
            groupIcons << groupIconPath;
        }

        const std::set<std::string> & contexts = p->getContexts();
        std::set<std::string>::const_iterator foundReader = contexts.find(kOfxImageEffectContextReader);
        std::set<std::string>::const_iterator foundWriter = contexts.find(kOfxImageEffectContextWriter);
        const bool isObsolete = isPluginObsolete( p->getDescriptor().getProps() );
        Plugin* natronPlugin = appPTR->registerPlugin( resourcesPath,
                                                       groups,
                                                       QString::fromUtf8( openfxId.c_str() ),
                                                       QString::fromUtf8( pluginLabel.c_str() ),
                                                       iconFileName,
                                                       groupIcons,
                                                       foundReader != contexts.end(),
                                                       foundWriter != contexts.end(),
                                                       new LibraryBinary(LibraryBinary::eLibraryTypeBuiltin),
                                                       p->getDescriptor().getRenderThreadSafety() == kOfxImageEffectRenderUnsafe,
                                                       p->getVersionMajor(), p->getVersionMinor(), isObsolete );
        bool isInternalOnly = openfxId == PLUGINID_OFX_ROTO;
        if (isInternalOnly) {
            natronPlugin->setForInternalUseOnly(true);
        }

        PluginOpenGLRenderSupport glSupport = ePluginOpenGLRenderSupportNone;
        {
            const std::string& str = p->getDescriptor().getProps().getStringProperty(kOfxImageEffectPropOpenGLRenderSupported);
            if (str == "false") {
                glSupport = ePluginOpenGLRenderSupportNone;
            } else if (str == "needed") {
                glSupport = ePluginOpenGLRenderSupportNeeded;
            } else if (str == "true") {
                glSupport = ePluginOpenGLRenderSupportYes;
            }
        }
        glSupport = applyCPURenderSupport( glSupport, p->getDescriptor().getProps() );
        natronPlugin->setOpenGLRenderSupport(glSupport);
        // the other GPU APIs of this build (GPURender.h); and those that the descriptor declares, for the node's
        // checkboxes, whatever the build
        GPUApiSet declared = 0;
        for (GPUApi api : gpuApis()) {
            if (api == GPUApi::OpenGL) {
                continue;
            }
            const GPUSupport support = bufferApiSupport( api, p->getDescriptor().getProps() );
            if ( appPTR->getGPUBackend(api) ) {
                natronPlugin->setGPUSupport(api, support);
            }
            if (support != GPUSupport::None) {
                declared |= gpuApiBit(api);
            }
        }
        natronPlugin->setDeclaredGPUApis(declared);
        natronPlugin->setCPURenderSupported(p->getDescriptor().getProps().getStringProperty(kOfxImageEffectPropCPURenderSupported) != "false");

        natronPlugin->setOfxPlugin(p);
        {
            std::string reason;
            if ( !canOfferPlugin(*p, &reason) ) {
                natronPlugin->setOffered(false, reason);
                // as HostSupport's scan said ("ignoring plugin"): its nodes still load from projects
                // the form of the re-probe's messages (AppManager::refreshOfferedPlugins())
                const QString id = QString::fromUtf8( openfxId.c_str() ) + QString::fromUtf8(" %1.%2").arg( p->getVersionMajor() ).arg( p->getVersionMinor() );
                const QString message = tr("%1 is not offered for new nodes: %2.").arg( id, QString::fromUtf8( reason.c_str() ) );
                appPTR->writeToErrorLog_mt_safe( QLatin1String("OpenFX"), QDateTime::currentDateTime(), message );
            }
        }

        std::list<PluginActionShortcut> shortcuts;
        getPluginShortcuts(p->getDescriptor(), &shortcuts);
        natronPlugin->setShorcuts(shortcuts);

        ///if this plugin's descriptor has the kTuttleOfxImageEffectPropSupportedExtensions property,
        ///use it to fill the readersMap and writersMap
        int formatsCount = p->getDescriptor().getProps().getDimension(kTuttleOfxImageEffectPropSupportedExtensions);
        std::vector<std::string> formats(formatsCount);
        for (int k = 0; k < formatsCount; ++k) {
            formats[k] = p->getDescriptor().getProps().getStringProperty(kTuttleOfxImageEffectPropSupportedExtensions, k);
            std::transform(formats[k].begin(), formats[k].end(), formats[k].begin(), ::tolower);
        }

        double evaluation = p->getDescriptor().getProps().getDoubleProperty(kTuttleOfxImageEffectPropEvaluation);


        // every reader and writer is in the maps, offered or not: the lookups keep the offered ones
        // (AppManager::getReaderPluginIDForFileType()), which follow the re-probes
        if (!isObsolete && ( foundReader != contexts.end() ) && (formatsCount > 0) && readersMap) {
            ///we're safe to assume that this plugin is a reader
            for (std::size_t k = 0; k < formats.size(); ++k) {
                IOPluginSetForFormat& evalForFormat = (*readersMap)[formats[k]];
                evalForFormat.insert( IOPluginEvaluation(openfxId, evaluation) );
            }
        } else if (!isObsolete && ( foundWriter != contexts.end() ) && (formatsCount > 0) && writersMap) {
            ///we're safe to assume that this plugin is a writer.
            for (std::size_t k = 0; k < formats.size(); ++k) {
                IOPluginSetForFormat& evalForFormat = (*writersMap)[formats[k]];
                evalForFormat.insert( IOPluginEvaluation(openfxId, evaluation) );
            }
        }
    }
    _imp->bundlesPyPlugsPaths = makeBundlesPyPlugsPaths(pluginCache->getPluginPath(), loadedBundlePaths);
    qDebug() << "Load OFX Plugins: PyPlugs directories of the bundles" << _imp->bundlesPyPlugsPaths;
    qDebug() << "Load OFX Plugins... done!";
} // loadOFXPlugins

const QStringList&
OfxHost::getBundlesPyPlugsPaths() const
{
    return _imp->bundlesPyPlugsPaths;
}

QStringList
OfxHost::makeBundlesPyPlugsPaths(const std::list<std::string>& pluginSearchPath,
                                 const std::list<std::string>& bundlePaths)
{
    // the first entry of the search path that contains each bundle (HostSupport scans the entries recursively),
    // or pluginSearchPath.size() for a bundle that is in none of them
    std::vector<QString> searchDirs;
    for (std::list<std::string>::const_iterator it = pluginSearchPath.begin(); it != pluginSearchPath.end(); ++it) {
        QString dir = QDir::cleanPath( QString::fromUtf8( it->c_str() ) );
        if ( !dir.endsWith( QLatin1Char('/') ) ) {
            dir += QLatin1Char('/');
        }
        searchDirs.push_back(dir);
    }
    std::vector<std::pair<std::size_t, QString> > found; // (search path entry, PyPlugs directory), in bundlePaths order
    std::set<QString> seenBundles; // a bundle comes once per plug-in
    for (std::list<std::string>::const_iterator it = bundlePaths.begin(); it != bundlePaths.end(); ++it) {
        const QString bundle = QDir::cleanPath( QString::fromUtf8( it->c_str() ) );
        if ( !seenBundles.insert(bundle).second ) {
            continue;
        }
        const QString pyPlugsDir = bundle + QString::fromUtf8("/Contents/Resources/PyPlugs");
        if ( !QFileInfo(pyPlugsDir).isDir() ) {
            continue;
        }
        std::size_t entry = 0;
        while ( entry < searchDirs.size() && !bundle.startsWith(searchDirs[entry]) ) {
            ++entry;
        }
        found.push_back( std::make_pair(entry, pyPlugsDir) );
    }
    std::stable_sort( found.begin(), found.end(),
                      [](const std::pair<std::size_t, QString>& a, const std::pair<std::size_t, QString>& b) { return a.first < b.first; } );
    QStringList ret;
    for (std::size_t i = 0; i < found.size(); ++i) {
        ret.push_back(found[i].second);
    }

    return ret;
}

void
OfxHost::writeOFXCache()
{
    /// and write a new cache, long version with everything in there
    QString ofxCachePath = getOFXCacheDirPath();
    QString ofxCacheFilePath = getCacheFilePath();
    OFX::Host::PluginCache* pluginCache = OFX::Host::PluginCache::getPluginCache();
    assert(pluginCache);
    std::ostringstream os;
    pluginCache->writePluginCache(os);
    const std::string cache = os.str();

    // QSaveFile writes a temporary file next to the cache, and replaces the cache with it only once it is complete:
    // TMPDIR is not needed, and a failure keeps the previous cache
    QString error;
    if ( !QDir().mkpath(ofxCachePath) ) {
        error = tr("cannot create the folder %1").arg( QDir::toNativeSeparators(ofxCachePath) );
    } else {
        QSaveFile file(ofxCacheFilePath);
        if ( !file.open(QIODevice::WriteOnly) ||
             ( file.write( cache.data(), static_cast<qint64>( cache.size() ) ) != static_cast<qint64>( cache.size() ) ) ||
             !file.commit() ) {
            error = file.errorString();
        }
    }
    if ( !error.isEmpty() ) {
        // the plug-ins are scanned again at the next launch; printed on stderr too in background mode
        appPTR->writeToErrorLog_mt_safe( QString::fromUtf8("OpenFX"), QDateTime::currentDateTime(),
                                         tr("Cannot write the OpenFX plug-ins cache %1: %2")
                                         .arg( QDir::toNativeSeparators(ofxCacheFilePath), error ) );
    }
}

void
OfxHost::clearPluginsLoadedCache()
{
    QString oldOfxCache = getOldCacheFilePath();

    if ( QFile::exists(oldOfxCache) ) {
        QFile::remove(oldOfxCache);
    }

    QDir OFXCacheDir( getOFXCacheDirPath() );
    OFXCacheDir.removeRecursively();
}

void
OfxHost::writeOFXCacheIfDirty()
{
    // after unloadPlugins(), getPluginCache() would make a new, empty, cache
    if (_imp->pluginsUnloaded) {
        return;
    }
    // also true if the cache was already dirty at the scan, which wrote it (loadOFXPlugins()): then it is written again
    if ( OFX::Host::PluginCache::getPluginCache()->dirty() ) {
        qDebug() << "OpenFX: the plug-in cache changed since the scan: writing it again";
        writeOFXCache();
    }
}

void
OfxHost::unloadPlugins()
{
    // clearPluginCache() deletes the plug-in cache and forgets it: a second call deletes nothing, so the plug-ins
    // get kOfxActionUnload once, whether this was called at Python exit (AppManager::cleanUpAtPythonExit()) or not.
    _imp->pluginsUnloaded = true;
    OFX::Host::PluginCache::clearPluginCache();
}

bool
OfxHost::arePluginsUnloaded() const
{
    return _imp->pluginsUnloaded;
}

bool
OfxHost::isActionRunningInThisThread() const
{
    // mainEntry() pushes -1 on the thread indexes of the thread that calls an action (setThreadAsActionCaller())
    OfxHostDataTLSPtr tls = _imp->tlsData->getTLSData();

    return tls && !tls->threadIndexes.empty();
}

void
OfxHost::loadingStatus(bool loading,
                       const std::string & pluginId,
                       int versionMajor,
                       int versionMinor)
{
    // set the pluginID in case the plug-in tries to fetch the hostname property (called by the scan,
    // before kOfxActionLoad and kOfxActionDescribe, and after them)
    _imp->loadingThread = QThread::currentThread();
    _imp->loadingPluginID = pluginId;
    _imp->loadingPluginVersionMajor = versionMajor;
    _imp->loadingPluginVersionMinor = versionMinor;
    _imp->settingHost = false;
    _imp->setHostBundleID.clear();
    if (loading && appPTR) {
        appPTR->setLoadingStatus( QString::fromUtf8("OpenFX: loading ") + QString::fromUtf8( pluginId.c_str() ) + QString::fromUtf8(" v") + QString::number(versionMajor) + QLatin1Char('.') + QString::number(versionMinor) );
#     ifdef DEBUG
        qDebug() << QString::fromUtf8("OpenFX: loading ") + QString::fromUtf8( pluginId.c_str() ) + QString::fromUtf8(" v") + QString::number(versionMajor) + QLatin1Char('.') + QString::number(versionMinor);
#     endif
    }
}

void
OfxHost::loadingBinary(const std::string& filePath)
{
    // OfxSetHost is called next, before any plug-in of the binary is known: at the scan, and when a
    // binary known from the cache is loaded (see getPluginContextAndDescribe(), which loads it with no
    // plug-in being loaded). The host name it sees follows the bundle identifier, not the plug-in that
    // was loaded before (the last plug-in of the scan, from another binary). The next loadingStatus()
    // or getPluginContextAndDescribe() ends it.
    _imp->loadingThread = QThread::currentThread();
    _imp->loadingPluginID.clear();
    _imp->loadingPluginVersionMajor = 0;
    _imp->loadingPluginVersionMinor = 0;
    _imp->settingHost = true;
    _imp->setHostBundleID = getBundleIdentifier(filePath);
}

std::string
OfxHost::getPluginCacheVersion(const std::string& hostName)
{
    // v3: OfxSetHost (OFX 1.5). A binary whose OfxSetHost refuses this host is cached with no plug-ins,
    // and its answer may depend on the host name and version (kOfxPropName, kOfxPropVersion): the
    // plug-ins are scanned again when they change. The version is in the cache file name (see
    // getCacheFilePath()). The host name, which the user can set in the preferences, goes in as a hash:
    // HostSupport writes the version unescaped in an XML attribute (<cache version="...">), so a '"',
    // '<' or '&' would make the cache unreadable, and the plug-ins would be scanned at every launch.
    // v4: kNatronOfxImageEffectPropGPUOnlyInChain on the host: a plug-in described without it may have no GPU render.
    const QByteArray hash = QCryptographicHash::hash(QByteArray( hostName.data(), (int)hostName.size() ),
                                                     QCryptographicHash::Sha1).toHex();

    return std::string(NATRON_APPLICATION_NAME "OFXCachev4-") + std::string( hash.constData(), hash.size() );
}

std::string
OfxHost::getBundleIdentifier(const std::string& binaryFilePath)
{
    // The bundle is the ancestor directory whose name ends with ".bundle". HostSupport builds the paths
    // with the native separator ("\\" on Windows, see DIRSEP in ofxhPluginCache.cpp), and a directory of
    // OFX_PLUGIN_PATH may use either one: on Windows, the separators are made "/" first, and a "\\" after
    // ".bundle" is a separator on every system (a directory name that ends with ".bundle\\" is unlikely).
    const QString path = QDir::fromNativeSeparators( QString::fromUtf8( binaryFilePath.c_str() ) );
    const QString bundleSuffix = QString::fromUtf8(".bundle");
    const int pos = std::max( path.lastIndexOf(bundleSuffix + QLatin1Char('/'), -1, Qt::CaseInsensitive),
                              path.lastIndexOf(bundleSuffix + QLatin1Char('\\'), -1, Qt::CaseInsensitive) );
    if (pos < 0) {
        return std::string();
    }
    QFile plist( path.left( pos + bundleSuffix.size() ) + QString::fromUtf8("/Contents/Info.plist") );
    if ( !plist.open(QIODevice::ReadOnly) ) {
        return std::string();
    }
    const QString contents = QString::fromUtf8( plist.readAll() );
    const QRegularExpression re( QString::fromUtf8("<key>\\s*CFBundleIdentifier\\s*</key>\\s*<string>\\s*([^<]*?)\\s*</string>") );
    const QRegularExpressionMatch m = re.match(contents);

    return m.hasMatch() ? m.captured(1).toStdString() : std::string();
}

std::optional<OfxHost::LeftOutPlugin>
OfxHost::getLeftOutPlugin(const std::string& pluginID,
                          int majorVersion) const
{
    QMutexLocker l(&_imp->leftOutMutex);
    OfxHostPrivate::LeftOutPlugins::const_iterator found = _imp->leftOutPlugins.end();

    if (majorVersion >= 0) {
        found = _imp->leftOutPlugins.find( std::make_pair(pluginID, majorVersion) );
    } else {
        // the map is sorted by identifier, then major version: the last one of pluginID
        for (OfxHostPrivate::LeftOutPlugins::const_iterator it = _imp->leftOutPlugins.begin(); it != _imp->leftOutPlugins.end(); ++it) {
            if (it->first.first == pluginID) {
                found = it;
            }
        }
    }
    if ( found == _imp->leftOutPlugins.end() ) {
        return std::nullopt;
    }

    return found->second;
}

bool
OfxHost::canOfferPlugin(const OFX::Host::ImageEffect::ImageEffectPlugin& plugin,
                        std::string* reason)
{
    std::string why;
    // reads the host descriptor (gImageEffectHost), whose GPU properties AppManager::reprobeGPUApi() updates
    const bool ok = OFX::Host::ImageEffect::canRenderOnHost(plugin.getDescriptor(), why);

    if (reason) {
        *reason = ok ? std::string() : why;
    }

    return ok;
}

bool
OfxHost::pluginSupported(OFX::Host::ImageEffect::ImageEffectPlugin */*plugin*/,
                         std::string & /*reason*/) const
{
    //We support all OpenFX plug-ins.
    return true;
}

const void*
OfxHost::fetchSuite(const char *suiteName,
                    int suiteVersion)
{
    if ( (std::strcmp(suiteName, kOfxParametricParameterSuite) == 0) && (suiteVersion == 1) ) {
        return OFX::Host::ParametricParam::GetSuite(suiteVersion);
    } else {
        return OFX::Host::ImageEffect::Host::fetchSuite(suiteName, suiteVersion);
    }
}

OFX::Host::Memory::Instance*
OfxHost::newMemoryInstance(size_t nBytes)
{
    OfxMemory* ret = new OfxMemory( OfxEffectInstancePtr() );
    bool allocated = ret->alloc(nBytes);

    // (test allocated first: after a failed allocation, PluginMemory::getPtr() must not be called)
    if ( !allocated || ( (nBytes != 0) && !ret->getPtr() ) ) {
        delete ret;
        // This may be called from a render thread: log the error, never open a dialog.
        appPTR->writeToErrorLog_mt_safe( QLatin1String("OpenFX"), QDateTime::currentDateTime(),
                                         tr("Failed to allocate memory (%1).").arg( printAsRAM(nBytes) ) );
        // Returning NULL would make HostSupport allocate the memory itself. Throwing bad_alloc makes
        // imageMemoryAlloc() return kOfxStatErrMemory and set *memoryHandle to NULL, as the spec says.
        throw std::bad_alloc();
    }

    return ret;
}

/////////////////
/////////////////////////////////////////////////// MULTI_THREAD SUITE ///////////////////////////////////////////////////
/////////////////


#ifdef OFX_SUPPORTS_MULTITHREAD

void
OfxHost::setThreadAsActionCaller(OfxImageEffectInstance* instance,
                                 bool actionCaller)
{
    OfxHostDataTLSPtr tls = _imp->tlsData->getOrCreateTLSData();

    if (actionCaller) {
        // both or none (push_back may throw std::bad_alloc)
        tls->effectsCallingMainEntry.push_back(instance);
        try {
            tls->threadIndexes.push_back(-1);
        } catch (...) {
            tls->effectsCallingMainEntry.pop_back();
            throw;
        }
    } else {
        // back to the action that called this one on this thread, if any: keeping the effect whose action
        // returned would give a later action of the caller its host name, and the effect may be destroyed
        // after its action returned (#1497)
        assert( !tls->effectsCallingMainEntry.empty() && (tls->effectsCallingMainEntry.back() == instance) );
        if ( !tls->effectsCallingMainEntry.empty() ) {
            tls->effectsCallingMainEntry.pop_back();
        }
        assert( !tls->threadIndexes.empty() );
        if ( !tls->threadIndexes.empty() ) {
            tls->threadIndexes.pop_back();
        }
    }
}

NATRON_NAMESPACE_ANONYMOUS_ENTER

// In a thread function of the multithread suite, the effect whose action called multiThread() is the one whose
// action runs on the thread, as in the sequential path, which runs the functions in the calling thread: the
// plug-in gets the same host name (#1497). The calling thread waits for the thread functions, so the effect
// lives longer than they do. Nothing if effect is NULL (multiThread() called outside actions).
class SpawnedThreadEffect_RAII
{
    OfxHost::OfxHostDataTLSPtr _tls;
    OfxImageEffectInstance* _effect;
    /// the GPU render session of the spawner's action (GPURender.h), on this thread: HostSupport's GPURenderScope, the
    /// API's thread scope, and the session that clipGetImage uses
    std::optional<GPURenderSessionThread> _gpuSession;

public:
    SpawnedThreadEffect_RAII(const OfxHost::OfxHostDataTLSPtr& tls,
                             OfxImageEffectInstance* effect,
                             GPURenderSession* gpuSession)
        : _tls(tls)
        , _effect(effect)
    {
        if (_effect) {
            _tls->effectsCallingMainEntry.push_back(_effect);
        }
        // (nothing on the spawner's thread, which runs the last thread function: it has the session already)
        if ( gpuSession && _effect && !GPURenderSessionThread::find(*_effect) ) {
            _gpuSession.emplace(gpuSession, true /*spawned*/);
        }
    }

    ~SpawnedThreadEffect_RAII()
    {
        if (_effect) {
            assert( !_tls->effectsCallingMainEntry.empty() && (_tls->effectsCallingMainEntry.back() == _effect) );
            if ( !_tls->effectsCallingMainEntry.empty() ) {
                _tls->effectsCallingMainEntry.pop_back();
            }
        }
    }
};

///Using QtConcurrent doesn't work with The Foundry Furnace plug-ins because they expect fresh threads
///to be created. As QtConcurrent's thread-pool recycles thread, it seems to make Furnace crash.
///We think this is because Furnace must keep an internal thread-local state that becomes then dirty
///if we re-use the same thread.

/**
 * @brief Releases a semaphore once: when release() is called, or else when it is destroyed (also if an exception is
 * thrown before). Null: does nothing.
 **/
class SemaphoreReleaser
{
public:
    explicit SemaphoreReleaser(QSemaphore* semaphore)
        : _semaphore(semaphore)
    {
    }

    ~SemaphoreReleaser()
    {
        release();
    }

    SemaphoreReleaser(const SemaphoreReleaser&) = delete;
    SemaphoreReleaser& operator=(const SemaphoreReleaser&) = delete;

    void release()
    {
        if (_semaphore) {
            _semaphore->release();
            _semaphore = nullptr;
        }
    }

private:
    QSemaphore* _semaphore;
};

// A thread function, on spawnerThread (the last one, see multiThread()) or on another thread, which copies the
// thread-local storage of spawnerThread at once (not when it first needs it) and cleans it up at the end. tlsCopied, if
// not null, is released once that copy is made: multiThread() waits for it before the spawner runs a thread function
// itself, which may change that storage (e.g. clipGetImage), else the copy would race with it (#2208).
static OfxStatus
threadFunctionWrapper(OfxThreadFunctionV1 func,
                      unsigned int threadIndex,
                      unsigned int threadMax,
                      QThread* spawnerThread,
                      OfxImageEffectInstance* effect,
                      GPURenderSession* gpuSession,
                      void *customArg,
                      QSemaphore* tlsCopied = nullptr,
                      RenderLock* spawnerRenderLock = nullptr)
{
    SemaphoreReleaser copied(tlsCopied);
#ifdef DEBUG
    boost_adaptbx::floating_point::exception_trapping trap(boost_adaptbx::floating_point::exception_trapping::division_by_zero |
                                                           boost_adaptbx::floating_point::exception_trapping::invalid |
                                                           boost_adaptbx::floating_point::exception_trapping::overflow);
#endif
    assert(threadIndex < threadMax);
    OfxHost::OfxHostDataTLSPtr tls = appPTR->getOFXHost()->getTLSData();

    const CopiedTLS_RAII copiedTLS(spawnerThread); // the copy may throw
    // the lock of the Unsafe plug-in whose action started this thread, held for the action with its thread (#2697):
    // taken before the action's thread may release it (it waits for tlsCopied first)
    const EffectInstance::SpawnedThreadRenderLock renderLock(spawnerRenderLock);
    copied.release();
    // pushed after the copy, and popped below: nothing but the try block in between
    tls->threadIndexes.push_back( (int)threadIndex );

    OfxStatus ret = kOfxStatOK;
    try {
#ifdef DEBUG
        // Uncomment if using plugins that generate FP exceptions
        boost_adaptbx::floating_point::exception_trapping trap(0);
#endif
        SpawnedThreadEffect_RAII spawnedEffect(tls, effect, gpuSession);
        // what the thread function renders (clipGetImage) is on the CPU (#1927)
        const OpenGLParallelWork parallelWork;
        func(threadIndex, threadMax, customArg);
    } catch (const std::bad_alloc & ba) {
        ret =  kOfxStatErrMemory;
    } catch (...) {
        ret =  kOfxStatFailed;
    }

    ///reset back the index otherwise it could mess up the indexes if the same thread is re-used
    tls->threadIndexes.pop_back();

    return ret;
}

class OfxThread
    : public QThread
      , public AbortableThread
{
public:
    OfxThread(OfxThreadFunctionV1 func,
              unsigned int threadIndex,
              unsigned int threadMax,
              QThread* spawnerThread,
              OfxImageEffectInstance* effect,
              GPURenderSession* gpuSession,
              void *customArg,
              OfxStatus *stat,
              QSemaphore* tlsCopied = nullptr,
              RenderLock* spawnerRenderLock = nullptr)
        : QThread()
        , AbortableThread(this)
        , _func(func)
        , _threadIndex(threadIndex)
        , _threadMax(threadMax)
        , _spawnerThread(spawnerThread)
        , _effect(effect)
        , _gpuSession(gpuSession)
        , _customArg(customArg)
        , _stat(stat)
        , _tlsCopied(tlsCopied)
        , _spawnerRenderLock(spawnerRenderLock)
    {
        setThreadName("Multi-thread suite");
    }

    void run() OVERRIDE
    {
        // first: the thread was created (see started())
        _started = true;
        assert(*_stat == kOfxStatFailed);
        try {
            *_stat = threadFunctionWrapper(_func, _threadIndex, _threadMax, _spawnerThread, _effect, _gpuSession, _customArg, _tlsCopied,
                                           _spawnerRenderLock);
        } catch (...) {
            *_stat = kOfxStatErrMemory; // the wrapper catches the exceptions of func: the copy of the storage failed
        }
    }

private:
    OfxThreadFunctionV1 *_func;
    unsigned int _threadIndex;
    unsigned int _threadMax;
    QThread* _spawnerThread;
    OfxImageEffectInstance* _effect;
    GPURenderSession* _gpuSession;
    void *_customArg;
    OfxStatus *_stat;
    QSemaphore* _tlsCopied; // see threadFunctionWrapper()
    RenderLock* _spawnerRenderLock; // likewise
    std::atomic<bool> _started{false}; // set first in run()

public:
    /// true once run() started. After start(), !isRunning() && !started() means that the system could not create the
    /// thread: Qt then leaves isFinished() false on Unix but sets it on Windows, and run() never runs.
    bool started() const
    {
        return _started;
    }
};

NATRON_NAMESPACE_ANONYMOUS_EXIT


// Function to spawn SMP threads
//  This function will spawn nThreads separate threads of computation (typically one per CPU) to allow something to perform symmetric multi processing. Each thread will call 'func' passing in the index of the thread and the number of threads actually launched.
// multiThread will not return until all the spawned threads have returned. It is up to the host how it waits for all the threads to return (busy wait, blocking, whatever).
// nThreads can be more than the value returned by multiThreadNumCPUs, however the threads will be limited to the number of CPUs returned by multiThreadNumCPUs.
// This function cannot be called recursively.
// Note that the thread indexes are from 0 to nThreads-1.
// http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#OfxMultiThreadSuiteV1_multiThread

OfxStatus
OfxHost::multiThread(OfxThreadFunctionV1 func,
                     unsigned int nThreads,
                     void *customArg)
{
    if (!func) {
        return kOfxStatFailed;
    }

    // "This function cannot be called recursively", "kOfxStatErrExists, failed in an attempt to call
    // multiThread recursively" (ofxMultiThread.h): a thread function (in a spawned thread, or in the
    // calling thread on the sequential path below) may not call multiThread. An action called from a
    // thread function (e.g. the render of an upstream effect through clipGetImage) pushes -1 on the
    // thread index stack (setThreadAsActionCaller()), so that effect may call multiThread again.
    if ( multiThreadIsSpawnedThread() ) {
        return kOfxStatErrExists;
    }

    // The spawned threads copy the thread-local storage of this thread: the render args of the whole tree first
    ParallelRenderArgsSetter::setUpPendingTree();

    unsigned int maxConcurrentThread;
    OfxStatus st = multiThreadNumCPUS(&maxConcurrentThread);
    if (st != kOfxStatOK) {
        return st;
    }

    // "nThreads can be more than the value returned by multiThreadNumCPUs, however the threads will be limited to
    // the number of CPUs returned by multiThreadNumCPUs", and "Each thread will call 'func' passing in the index of
    // the thread and the number of threads actually launched" (ofxMultiThread.h, OFX 1.5.1): launch at most that
    // many, each told how many were launched (#2148). The serial path below then runs one function, told 1, and the
    // other paths run all of them at the same time (#2208), so thread functions that wait for each other (a barrier)
    // return.
    nThreads = std::min(nThreads, maxConcurrentThread);

    // A plug-in that can't render on the CPU upstream of the effect in the frame (it needs OpenGL, or another GPU API):
    // only the frame's thread may render it, so the thread functions run on this thread, and what they render may use
    // the GPU (#1927). The thread functions also run on this thread when only one CPU is available or multi-threading
    // is off (#2148). One thread function then, with nThreads 1 (#2131, #2148): "Each thread will call 'func' passing
    // in the index of the thread and the number of threads actually launched", and "the threads will be limited to
    // the number of CPUs returned by multiThreadNumCPUs" (ofxMultiThread.h, OFX 1.5.1), which gives 1 then. Thread
    // functions that wait for each other (a barrier) would never return if they ran one after the other.
    const bool upstreamNeedsGPU = callerUpstreamNeedsGPU();
    // (nThreads 0: no thread function runs, kOfxStatOK)
    // In the calling thread also while it holds an OpenGL context: it waits for nothing that may wait for a context,
    // and the spawned threads could (render locks, pixels being rendered; see RenderLock in EffectInstanceRenderRoI.cpp)
    if ( upstreamNeedsGPU || OpenGLFrameLease::contextOfThisThread() || (nThreads <= 1) || (maxConcurrentThread <= 1) ||
         (appPTR->getCurrentSettings()->getNumberOfThreads() == -1) ) {
        nThreads = std::min(nThreads, 1u);
        // Run the thread function in the calling thread. Inside func(0, ...), multiThreadIndex() must give 0 ("the
        // same as the threadIndex argument passed to the OfxThreadFunctionV1", ofxMultiThread.h) and
        // multiThreadIsSpawnedThread() 1, as in the spawned threads: push the index as threadFunctionWrapper() does.
        OfxHostDataTLSPtr tls = _imp->tlsData->getOrCreateTLSData();
        for (unsigned int i = 0; i < nThreads; ++i) {
            tls->threadIndexes.push_back( (int)i );
            OfxStatus stat = kOfxStatOK;
            try {
                // as in the spawned threads, the CPU, unless the GPU is needed upstream (see above)
                std::optional<OpenGLParallelWork> parallelWork;
                if (!upstreamNeedsGPU) {
                    parallelWork.emplace();
                }
                func(i, nThreads, customArg);
            } catch (const std::bad_alloc &) {
                stat = kOfxStatErrMemory;
            } catch (...) {
                stat = kOfxStatFailed;
            }
            tls->threadIndexes.pop_back();
            if (stat != kOfxStatOK) {
                return stat;
            }
        }

        return kOfxStatOK;
    }

    // The thread functions may need the GIL (e.g. to evaluate a Python expression of a parameter): don't hold it
    // while waiting for them, e.g. in kOfxActionInstanceChanged triggered by a Python script (#1653).
    PythonGILUnlocker gilUnlocker;

    QThread* spawnerThread = QThread::currentThread();
    // the effect whose action called multiThread(), for the thread functions (see SpawnedThreadEffect_RAII)
    OfxImageEffectInstance* const effect = _imp->tlsData->getOrCreateTLSData()->effectCallingMainEntry();
    // its GPU render session, if the action renders with a buffer API (GPURender.h): the thread functions get its queue
    // (GPURenderScope) and its images (clipGetImage)
    GPURenderSession* const gpuSession = effect ? GPURenderSessionThread::find(*effect) : nullptr;
    bool useThreadPool = appPTR->getUseThreadPool();
    std::vector<OfxStatus> status(nThreads, kOfxStatFailed); // the return status of each thread function
    // The lock of the Unsafe plug-in whose render action calls this, if any: the spawned threads hold it for the action
    // with this thread, which releases its own hold while it waits for them (#2697). Otherwise a thread function that
    // renders another node of the plug-in upstream waits for the lock, which this thread holds while it waits for the
    // thread function. The spawned threads take it before this thread can release it: they hold it once they have
    // copied the thread-local storage (tlsCopied), which this thread waits for first.
    RenderLock* const spawnerRenderLock = EffectInstance::getRenderLockForSpawnedThreads();
    QSemaphore tlsCopied; // released by each launched thread once it copied the storage of this thread

    if (useThreadPool) {
        // The thread functions run at the same time: they may wait for each other (e.g. at a barrier). The last one
        // runs on this thread, which waits for the others anyway (multiThreadNumCPUs counts it). Each other one runs
        // on a thread of the global pool if one is free when it is launched, else on a thread of its own: the pool may
        // have fewer free threads than multiThreadNumCPUs gave, e.g. when this thread is itself a thread of the pool,
        // which keeps its slot while it waits (#2208). Queued on the pool, a thread function would only start when
        // another one returns.
        assert(nThreads >= 2);
        const unsigned int last = nThreads - 1;
        QSemaphore poolFunctionsDone; // released by each thread function run by the pool
        int poolFunctions = 0;
        bool tlsWaited = false;
        std::vector<std::unique_ptr<OfxThread> > threads; // the threads of their own
        OfxStatus launchStatus = kOfxStatOK;
        try {
            threads.reserve(last);
            for (unsigned int i = 0; i < last; ++i) {
                const bool inPool = QThreadPool::globalInstance()->tryStart([&, i]() {
                    // released in all cases: multiThread() waits for it (E.6)
                    try {
                        status[i] = threadFunctionWrapper(func, i, nThreads, spawnerThread, effect, gpuSession, customArg, &tlsCopied,
                                                          spawnerRenderLock);
                    } catch (...) {
                        status[i] = kOfxStatErrMemory; // the wrapper catches the exceptions of func
                    }
                    poolFunctionsDone.release();
                });
                if (inPool) {
                    ++poolFunctions;
                } else {
                    threads.push_back( std::make_unique<OfxThread>(func, i, nThreads, spawnerThread, effect, gpuSession, customArg, &status[i], &tlsCopied,
                                                                   spawnerRenderLock) );
                    threads.back()->start();
                    if ( !threads.back()->isRunning() && !threads.back()->started() ) {
                        // the system could not create the thread: its function never runs, and its status stays
                        // kOfxStatFailed (multiThread() returns it); not waited for, neither its copy of the storage
                        threads.pop_back();
                    } else {
                        appPTR->fetchAndAddNRunningThreads(1);
                    }
                }
            }
            // This thread runs the last one once the launched threads have copied its thread-local storage
            // (threadFunctionWrapper()), which the thread function may change (e.g. clipGetImage) (#2208). (Spawned and
            // spawner are the same thread here: the wrapper neither copies nor cleans up its storage.)
            tlsCopied.acquire( poolFunctions + (int)threads.size() );
            tlsWaited = true;
            status[last] = threadFunctionWrapper(func, last, nThreads, spawnerThread, effect, gpuSession, customArg);
        } catch (...) {
            // Out of memory while launching them (or any other failure): the thread functions launched so far still
            // run, and are waited for below. One that waits for all nThreads (a barrier) then never returns:
            // accepted, the render can't go on without memory anyway.
            launchStatus = kOfxStatErrMemory;
        }
        if (!tlsWaited) {
            tlsCopied.acquire( poolFunctions + (int)threads.size() );
        }
        // the thread functions hold the plug-in lock for the action meanwhile (see spawnerRenderLock)
        const EffectInstance::SpawnerRenderLockRelease renderLockReleased(spawnerRenderLock);
        // the thread functions use the local variables of this function: wait for all of them
        poolFunctionsDone.acquire(poolFunctions);
        for (const std::unique_ptr<OfxThread>& thread : threads) {
            thread->wait();
            appPTR->fetchAndAddNRunningThreads(-1);
        }
        if (launchStatus != kOfxStatOK) {
            return launchStatus;
        }
    } else {
        // one new thread per thread function, all at the same time (nThreads <= maxConcurrentThread, see above)
        std::vector<std::unique_ptr<OfxThread> > threads;
        try {
            // all created before any starts: if one can't be, none runs
            threads.reserve(nThreads);
            for (unsigned int i = 0; i < nThreads; ++i) {
                threads.push_back( std::make_unique<OfxThread>(func, i, nThreads, spawnerThread, effect, gpuSession, customArg, &status[i], &tlsCopied,
                                                               spawnerRenderLock) );
            }
        } catch (const std::bad_alloc &) {
            return kOfxStatErrMemory;
        }
        int launched = 0;
        for (const std::unique_ptr<OfxThread>& thread : threads) {
            thread->start();
            // not when the system could not create it: its function never runs, nor copies the storage
            if ( thread->isRunning() || thread->started() ) {
                ++launched;
            }
        }
        appPTR->fetchAndAddNRunningThreads( (int)nThreads );
        tlsCopied.acquire(launched);
        // the thread functions hold the plug-in lock for the action meanwhile (see spawnerRenderLock)
        const EffectInstance::SpawnerRenderLockRelease renderLockReleased(spawnerRenderLock);
        // a thread that the system could not create returns at once, and its status stays kOfxStatFailed
        for (const std::unique_ptr<OfxThread>& thread : threads) {
            thread->wait();
        }
        appPTR->fetchAndAddNRunningThreads( -(int)nThreads );
    } // useThreadPool

    // the first error, if any
    for (std::vector<OfxStatus>::const_iterator it = status.begin(); it != status.end(); ++it) {
        if (*it != kOfxStatOK) {
            return *it;
        }
    }

    return kOfxStatOK;
} // multiThread

bool
OfxHost::callerUpstreamNeedsGPU() const
{
    // known once the render args of the tree are set up, also when the caller is the root
    ParallelRenderArgsSetter::setUpPendingTree();

    OfxImageEffectInstance* caller = _imp->tlsData->getOrCreateTLSData()->effectCallingMainEntry();
    OfxEffectInstancePtr callerEffect = caller ? caller->getOfxEffectInstance() : OfxEffectInstancePtr();
    ParallelRenderArgsPtr frameArgs = callerEffect ? callerEffect->getParallelRenderArgsTLS() : ParallelRenderArgsPtr();

    return frameArgs && frameArgs->upstreamNeedsGPU;
}

// Function which indicates the number of CPUs available for SMP processing
//  This value may be less than the actual number of CPUs on a machine, as the host may reserve other CPUs for itself.
// http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#OfxMultiThreadSuiteV1_multiThreadNumCPUs
OfxStatus
OfxHost::multiThreadNumCPUS(unsigned int *nCPUs) const
{
    if (!nCPUs) {
        return kOfxStatFailed;
    }

    int nThreadsToRender, nThreadsPerEffect;
    appPTR->getNThreadsSettings(&nThreadsToRender, &nThreadsPerEffect);

    if ( (nThreadsToRender == -1) || callerUpstreamNeedsGPU() ) {
        // (multiThread() runs one thread function, on the calling thread, when a plug-in upstream can't render on the
        // CPU, #2131)
        *nCPUs = 1;
    } else {
        // activeThreadCount may be negative (for example if releaseThread() is called)
        int activeThreadsCount = QThreadPool::globalInstance()->activeThreadCount();

        // Add the number of threads already running by the multiThreadSuite + parallel renders
        activeThreadsCount += appPTR->getNRunningThreads();

        // Clamp to 0
        activeThreadsCount = std::max( 0, activeThreadsCount);

        assert(activeThreadsCount >= 0);

        // better than QThread::idealThreadCount();, because it can be set by a global preference:
        int maxThreadsCount = QThreadPool::globalInstance()->maxThreadCount();
        assert(maxThreadsCount >= 0);

        if (nThreadsPerEffect == 0) {
            ///Simple heuristic: limit 1 effect to start at most 8 threads because otherwise it might spend too much
            ///time scheduling than just processing
            int hwConcurrency = appPTR->getMaxThreadCount();

            if (hwConcurrency <= 0) {
                nThreadsPerEffect = 1;
            } else {
                nThreadsPerEffect = hwConcurrency;
            }
            /*else if (hwConcurrency <= NATRON_MULTI_THREAD_SUITE_MAX_NUM_CPU) {
                nThreadsPerEffect = hwConcurrency;
               } else {
                nThreadsPerEffect = NATRON_MULTI_THREAD_SUITE_MAX_NUM_CPU;
               }*/
        }
        ///+1 because the current thread is going to wait during the multiThread call so we're better off
        ///not counting it.
        *nCPUs = std::max( 1, std::min(maxThreadsCount - activeThreadsCount + 1, nThreadsPerEffect) );
    }

    return kOfxStatOK;
}

// Function which indicates the index of the current thread
//  This function returns the thread index, which is the same as the threadIndex argument passed to the OfxThreadFunctionV1.
// If there are no threads currently spawned, then this function will set threadIndex to 0
// http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#OfxMultiThreadSuiteV1_multiThreadIndex
// Note that the thread indexes are from 0 to nThreads-1, so a return value of 0 does not mean that it's not a spawned thread
// (use multiThreadIsSpawnedThread() to check if it's a spawned thread)
OfxStatus
OfxHost::multiThreadIndex(unsigned int *threadIndex) const
{
    if (!threadIndex) {
        return kOfxStatFailed;
    }
    OfxHostDataTLSPtr tls = _imp->tlsData->getOrCreateTLSData();

    if ( !tls->threadIndexes.empty() && (tls->threadIndexes.back() != -1) ) {
        *threadIndex = tls->threadIndexes.back();
    } else {
        *threadIndex = 0;
    }


    return kOfxStatOK;
}

// Function to enquire if the calling thread was spawned by multiThread
// http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#OfxMultiThreadSuiteV1_multiThreadIsSpawnedThread
int
OfxHost::multiThreadIsSpawnedThread() const
{
    OfxHostDataTLSPtr tls = _imp->tlsData->getOrCreateTLSData();

    return !tls->threadIndexes.empty() && tls->threadIndexes.back() != -1;
}

// Create a mutex
//  Creates a new mutex with lockCount locks on the mutex initially set.
// http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#OfxMultiThreadSuiteV1_mutexCreate
OfxStatus
OfxHost::mutexCreate(OfxMutexHandle *mutex,
                     int lockCount)
{
    if (!mutex) {
        return kOfxStatFailed;
    }

    // suite functions should not throw
    try {
        OfxSuiteMutex* m = new OfxSuiteMutex();

        for (int i = 0; i < lockCount; ++i) {
            m->mutex.lock();
        }
        *mutex = (OfxMutexHandle)(m);

        return kOfxStatOK;
    } catch (std::bad_alloc&) {
        qDebug() << "mutexCreate(): memory error.";

        return kOfxStatErrMemory;
    } catch (const std::exception & e) {
        qDebug() << "mutexCreate(): " << e.what();

        return kOfxStatErrUnknown;
    } catch (...) {
        qDebug() << "mutexCreate(): unknown error.";

        return kOfxStatErrUnknown;
    }
}

// Destroy a mutex
//  Destroys a mutex initially created by mutexCreate.
// http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#OfxMultiThreadSuiteV1_mutexDestroy
OfxStatus
OfxHost::mutexDestroy(const OfxMutexHandle mutex)
{
    OfxSuiteMutex* m = suiteMutexFromHandle(mutex);
    if (!m) {
        return kOfxStatErrBadHandle;
    }
    // suite functions should not throw
    try {
        // mutexCreate() allocates an OfxSuiteMutex, whose QRecursiveMutex is destroyed as one (in Qt6 it
        // does not derive from QMutex)
        delete m;

        return kOfxStatOK;
    } catch (std::bad_alloc&) {
        qDebug() << "mutexDestroy(): memory error.";

        return kOfxStatErrMemory;
    } catch (const std::exception & e) {
        qDebug() << "mutexDestroy(): " << e.what();

        return kOfxStatErrUnknown;
    } catch (...) {
        qDebug() << "mutexDestroy(): unknown error.";

        return kOfxStatErrUnknown;
    }
}

// Blocking lock on the mutex
//  This tries to lock a mutex and blocks the thread it is in until the lock succeeds.
// A successful lock causes the mutex's lock count to be increased by one and to block any other calls to lock the mutex until it is unlocked.
// http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#OfxMultiThreadSuiteV1_mutexLock
OfxStatus
OfxHost::mutexLock(const OfxMutexHandle mutex)
{
    OfxSuiteMutex* m = suiteMutexFromHandle(mutex);
    if (!m) {
        return kOfxStatErrBadHandle;
    }
    // suite functions should not throw
    try {
        // Lock order: a suite mutex before the Python GIL. This thread may hold the GIL (an action called from
        // Python, e.g. kOfxActionInstanceChanged after a param.set() in a script), and the thread that holds the
        // mutex may need the GIL before it unlocks it (a Python expression read in a render): never wait for the
        // mutex with the GIL held (#1862). The GIL is taken again once the mutex is locked. The OFX API locks and
        // unlocks in separate calls, so no RAII lock is possible here (CP.20,
        // https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rconc-raii).
        if ( !m->mutex.tryLock() ) {
            PythonGILUnlocker gilUnlocker; // if this thread holds the GIL
            m->mutex.lock();
        }

        return kOfxStatOK;
    } catch (std::bad_alloc&) {
        qDebug() << "mutexLock(): memory error.";

        return kOfxStatErrMemory;
    } catch (const std::exception & e) {
        qDebug() << "mutexLock(): " << e.what();

        return kOfxStatErrUnknown;
    } catch (...) {
        qDebug() << "mutexLock(): unknown error.";

        return kOfxStatErrUnknown;
    }
}

// Unlock the mutex
//  This unlocks a mutex. Unlocking a mutex decreases its lock count by one.
// http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#OfxMultiThreadSuiteV1_mutexUnLock
OfxStatus
OfxHost::mutexUnLock(const OfxMutexHandle mutex)
{
    OfxSuiteMutex* m = suiteMutexFromHandle(mutex);
    if (!m) {
        return kOfxStatErrBadHandle;
    }
    // suite functions should not throw
    try {
        m->mutex.unlock();

        return kOfxStatOK;
    } catch (std::bad_alloc&) {
        qDebug() << "mutexUnLock(): memory error.";

        return kOfxStatErrMemory;
    } catch (const std::exception & e) {
        qDebug() << "mutexUnLock(): " << e.what();

        return kOfxStatErrUnknown;
    } catch (...) {
        qDebug() << "mutexUnLock(): unknown error.";

        return kOfxStatErrUnknown;
    }
}

// Non blocking attempt to lock the mutex
//  This attempts to lock a mutex, if it cannot, it returns and says so, rather than blocking.
// A successful lock causes the mutex's lock count to be increased by one, if the lock did not succeed, the call returns immediately and the lock count remains unchanged.
// http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#OfxMultiThreadSuiteV1_mutexTryLock
OfxStatus
OfxHost::mutexTryLock(const OfxMutexHandle mutex)
{
    OfxSuiteMutex* m = suiteMutexFromHandle(mutex);
    if (!m) {
        return kOfxStatErrBadHandle;
    }
    // suite functions should not throw
    try {
        if ( m->mutex.tryLock() ) {
            return kOfxStatOK;
        } else {
            return kOfxStatFailed;
        }
    } catch (std::bad_alloc&) {
        qDebug() << "mutexTryLock(): memory error.";

        return kOfxStatErrMemory;
    } catch (const std::exception & e) {
        qDebug() << "mutexTryLock(): " << e.what();

        return kOfxStatErrUnknown;
    } catch (...) {
        qDebug() << "mutexTryLock(): unknown error.";

        return kOfxStatErrUnknown;
    }
}

#endif // ifdef OFX_SUPPORTS_MULTITHREAD

#ifdef OFX_SUPPORTS_DIALOG
// dialog
/// @see OfxDialogSuiteV1.RequestDialog()
OfxStatus
OfxHost::requestDialog(OfxImageEffectHandle instance,
                       OfxPropertySetHandle inArgs,
                       void* instanceData)
{
    Q_UNUSED(inArgs);
    // suite functions should not throw
    try {
        OfxImageEffectInstance *effectInstance = NULL;
        if (instance) {
            // NULL if the handle is not an effect (its magic number): kOfxStatFailed below, ofxDialog.h has no
            // kOfxStatErrBadHandle
            OFX::Host::ImageEffect::Base *effectBase = OFX::Host::fromHandle<OFX::Host::ImageEffect::Base>(instance);
            effectInstance = dynamic_cast<OfxImageEffectInstance*>(effectBase);
        } else {
            // A NULL instance handle (OfxDialogSuiteV2 with a NULL handle; HostSupport also passes NULL for
            // OfxDialogSuiteV1, which is not compiled in: OFX_SUPPORTS_DIALOG_V1 is not defined): the effect is the
            // one whose action runs on the requesting thread. It must be found here, on that thread: the request is
            // queued to the main thread, where another effect's action, or none, may be running (#1497).
            effectInstance = _imp->tlsData->getOrCreateTLSData()->effectCallingMainEntry();
        }
        const OfxEffectInstancePtr effect = effectInstance ? effectInstance->getOfxEffectInstance() : OfxEffectInstancePtr();
        if (!effect) {
            // ofxDialog.h: "kOfxStatFailed - The host has no provision for this or can not deal with it currently."
            return kOfxStatFailed;
        }
        appPTR->requestOFXDIalogOnMainThread(effect, instanceData);

        return kOfxStatOK;
    } catch (const std::exception & e) {
        // ofxDialog.h lists only kOfxStatOK and kOfxStatFailed, also for std::bad_alloc
        qDebug() << "requestDialog(): " << e.what();

        return kOfxStatFailed;
    } catch (...) {
        qDebug() << "requestDialog(): unknown error.";

        return kOfxStatFailed;
    }
}

/// @see OfxDialogSuiteV1.NotifyRedrawPending()
OfxStatus
OfxHost::notifyRedrawPending(OfxImageEffectHandle instance,
                             OfxPropertySetHandle inArgs)
{
    Q_UNUSED(instance);
    Q_UNUSED(inArgs);

    return kOfxStatReplyDefault;
}

#endif

#ifdef OFX_SUPPORTS_OPENGLRENDER
/// @see OfxImageEffectOpenGLRenderSuiteV1.flushResources()
OfxStatus
OfxHost::flushOpenGLResources() const
{
    // "When a plug-in fails to allocate GPU resources, it can call this function to request the host to flush its GPU
    // resources if it holds any" (ofxGPURender.h): the idle textures that the contexts keep for later renders. Those
    // of the plug-in's context, current on this thread, are deleted now, the other contexts' when they are next
    // current. "kOfxStatOK - the host has actually released some resources" tells the plug-in to retry its
    // allocation, so only if some were deleted now, else "kOfxStatReplyDefault - nothing the host could do". The
    // contexts themselves stay (HostSupport's OpenGL::flushResources() would also destroy the idle ones).
    GPUContextPool* pool = appPTR ? appPTR->getGPUContextPool() : nullptr;

    return ( pool && pool->trimTexturePools() ) ? kOfxStatOK : kOfxStatReplyDefault;
}

#endif

bool
OfxHost::supportsOpenCLProgramSuite() const
{
    const GPUApiBackend* backend = appPTR->getGPUBackend(GPUApi::OpenCL);

    return backend && backend->hasUsableDevice();
}

OfxStatus
OfxHost::compileOpenCLProgram(const char* pszProgramSource,
                              int fOptional,
                              void* pResult)
{
    return NATRON_NAMESPACE::compileOpenCLProgram(pszProgramSource, fOptional, pResult);
}

NATRON_NAMESPACE_EXIT

