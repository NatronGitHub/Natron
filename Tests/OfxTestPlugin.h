/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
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

#ifndef NATRON_TESTS_OFXTESTPLUGIN_H
#define NATRON_TESTS_OFXTESTPLUGIN_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <initializer_list>
#include <iostream>
#include <list>
#include <map>
#include <memory>
#include <string>

#include <gtest/gtest.h>

#include <ofxGPURender.h>
#include <ofxhBinary.h>
#include <ofxhImageEffect.h>
#include <ofxhParam.h>

#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/Image.h"
#include "Engine/Node.h"
#include "Engine/OfxClipInstance.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/OfxImageEffectInstance.h"
#include "Engine/OutputEffectInstance.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/TimeLine.h"

#include "TestUtils.h"

// The OFX plug-ins of Tests/OfxTestPlugin/NatronTestPlugin.cpp, built with the tests (see
// Tests/CMakeLists.txt) and loaded by the host like any other OFX plug-in.
#define kNatronTestPluginParamInteract "net.natron.test.ParamInteract"
#define kNatronTestPluginSingleInstance "net.natron.test.SingleInstance"
#define kNatronTestPluginSyncPrivateData "net.natron.test.SyncPrivateData"
#define kNatronTestPluginParams "net.natron.test.Params"
#define kNatronTestPluginGenerator "net.natron.test.Generator"
#define kNatronTestPluginMajors "net.natron.test.Majors" // majors 1 and 2
#define kNatronTestPluginMajorsNotOffered "net.natron.test.MajorsNotOffered" // majors 1 and 2, 2 never offered
#define kNatronTestPluginMultiPAR "net.natron.test.MultiPAR"
#define kNatronTestPluginClipGetImage "net.natron.test.ClipGetImage"
#define kNatronTestPluginInputFetcher "net.natron.test.InputFetcher"
#define kNatronTestPluginSequential "net.natron.test.Sequential"
#define kNatronTestPluginSequentialStatus "net.natron.test.SequentialStatus"
#define kNatronTestPluginTimeBlur "net.natron.test.TimeBlur"
#define kNatronTestPluginGPURenderFailed "net.natron.test.GPURenderFailed"
#define kNatronTestPluginGPUOnlyRenderFailed "net.natron.test.GPUOnlyRenderFailed"
#define kNatronTestPluginGLErrMemory "net.natron.test.GLErrMemory"
#define kNatronTestPluginGLOnlyErrMemory "net.natron.test.GLOnlyErrMemory"
#define kNatronTestPluginGLTextureFailed "net.natron.test.GLTextureFailed"
#define kNatronTestPluginGLOnlyTextureFailed "net.natron.test.GLOnlyTextureFailed"
#define kNatronTestPluginGLTextureFailedInRender "net.natron.test.GLTextureFailedInRender"
#define kNatronTestPluginQuestion "net.natron.test.Question"
#define kNatronTestPluginOverlayV1V2 "net.natron.test.OverlayV1V2"
#define kNatronTestPluginOverlayV2 "net.natron.test.OverlayV2"
#define kNatronTestPluginParamRoD "net.natron.test.ParamRoD"
// Tests/OfxTestPlugin/NatronTestPluginIdentityFrames.cpp: an identity at t + identityOffset that needs the frame neededFrame
#define kNatronTestPluginIdentityFrames "net.natron.test.IdentityFrames"
#define kNatronTestPluginMaskIdentity "net.natron.test.MaskIdentity"
#define kNatronTestPluginMaskIdentityNoTiles "net.natron.test.MaskIdentityNoTiles"
#define kNatronTestPluginInOrder "net.natron.test.InOrder"
#define kNatronTestPluginActionStatus "net.natron.test.ActionStatus"
#define kNatronTestPluginTransformEdges "net.natron.test.TransformEdges"
#define kNatronTestPluginTransformEdgesApplies "net.natron.test.TransformEdgesApplies"
#define kNatronTestPluginTransformEdgesFullSize "net.natron.test.TransformEdgesFullSize"
#define kNatronTestPluginTransformEdgesTiles "net.natron.test.TransformEdgesTiles"
#define kNatronTestPluginEdgeCopy "net.natron.test.EdgeCopy"
#define kNatronTestPluginThreadedFetch "net.natron.test.ThreadedFetch"
#define kNatronTestPluginChoiceRestore "net.natron.test.ChoiceRestore"
// Tests/OfxTestPlugin/NatronTestPluginGLDraw.cpp: two inputs, Source and Other, which must have the same size
#define kNatronTestPluginPairFetcherNoMultiResolution "net.natron.test.PairFetcherNoMultiResolution"
// Tests/OfxTestPlugin/NatronTestPluginOverlayDrag.cpp: its overlay sets its parameters x and y; its render takes
// "delay" milliseconds
#define kNatronTestPluginOverlayDrag "net.natron.test.OverlayDrag"

namespace NatronTestPlugin {
using NatronTest::createNode;

// true if the host loaded the test plug-in and offers it for new nodes (Plugin::isOffered())
inline bool
isAvailable(const char* pluginID)
{
    return NatronTest::isPluginAvailable(pluginID);
}

// A test plug-in was not loaded. The test plug-ins are built with the tests, in NATRON_TESTS_OFX_PLUGIN_DIR,
// which wmain.cpp puts in OFX_PLUGIN_PATH: when they were built, this is a failure (e.g. a plug-in ID that
// changed, or a plug-in that failed to load). The test is skipped only when Tests runs without them.
inline void
reportMissing(const char* pluginID)
{
#ifdef NATRON_TESTS_OFX_PLUGIN_DIR
    if ( QDir( QString::fromUtf8(NATRON_TESTS_OFX_PLUGIN_DIR "/NatronTestPlugin.ofx.bundle") ).exists() ) {
        std::string notOfferedReason;
        NATRON_NAMESPACE::Plugin* plugin = 0;
        try {
            plugin = NATRON_NAMESPACE::appPTR->getPluginBinary(QString::fromUtf8(pluginID), -1, -1, false);
        } catch (...) {
            plugin = 0;
        }
        if ( plugin && !plugin->isOffered(&notOfferedReason) ) {
            ADD_FAILURE() << "test plug-in " << pluginID << " loaded, but not offered: " << notOfferedReason;
        } else {
            ADD_FAILURE() << "test plug-in " << pluginID << " not loaded from " NATRON_TESTS_OFX_PLUGIN_DIR "/NatronTestPlugin.ofx.bundle";
        }

        return;
    }
#endif
    NatronTest::skip(std::string("test plug-in ") + pluginID + " not found (NatronTestPlugin.ofx.bundle, built with the tests)");
}

// false if one of the test plug-ins was not loaded, after reportMissing() on the first missing one (the test
// fails or is skipped); the caller returns
[[nodiscard]] inline bool
requireTestPlugins(std::initializer_list<const char*> pluginIDs)
{
    for (const char * id : pluginIDs) {
        if ( !isAvailable(id) ) {
            reportMissing(id);

            return false;
        }
    }

    return true;
}

// true if the host descriptor says "true" for one of these GPU render support properties
// (kOfxImageEffectPropOpenGLRenderSupported, kOfxImageEffectPropCudaRenderSupported, ...): the descriptor that the
// plug-in scan reads (gImageEffectHost). Natron sets them before the scan, from the devices that can render
// (OfxHost::setProperties()); AppManager::reprobeGPUApi() updates them, and the plug-ins offered.
inline bool
hostSupportsAnyGPUApi(std::initializer_list<const char*> gpuProps)
{
    OFX::Host::ImageEffect::Host* host = OFX::Host::ImageEffect::gImageEffectHost;
    if (!host) {
        return false;
    }
    for (const char * p : gpuProps) {
        const OFX::Host::Property::String* prop = host->getProperties().fetchStringProperty(p);
        if ( prop && (prop->getValue() == "true") ) {
            return true;
        }
    }

    return false;
}

// requireTestPlugins() for a test plug-in that the host offers only if it has one of its GPU APIs: it sets
// kOfxImageEffectPropCPURenderSupported to "false", or kOfxImageEffectPropOpenGLRenderSupported to "needed"
// (OfxHost::canOfferPlugin(), HostSupport's ImageEffect::canRenderOnHost(): "A host SHOULD NOT offer a plug-in that
// sets this property to "false" if none of these GPU APIs is supported by both the host (on its descriptor) and the
// plug-in", ofxGPURender.h). hostHasItsApis says whether the host has one: if not, the plug-in that isn't offered is
// skipped, not a failure.
[[nodiscard]] inline bool
requireGPUOnlyTestPlugin(const char* pluginID,
                         bool hostHasItsApis)
{
    if ( !hostHasItsApis && !isAvailable(pluginID) ) {
        NatronTest::skip(std::string("test plug-in ") + pluginID +
                         " not offered: the host has none of its GPU APIs");

        return false;
    }

    return requireTestPlugins({ pluginID });
}

// requireGPUOnlyTestPlugin() for a part of a test: if the plug-in is not offered, false after NatronTest::skipPart(),
// and the caller skips that part only
[[nodiscard]] inline bool
requireGPUOnlyTestPluginPart(const char* pluginID,
                             bool hostHasItsApis)
{
    if ( !hostHasItsApis && !isAvailable(pluginID) ) {
        NatronTest::skipPart(std::string("test plug-in ") + pluginID +
                             " not offered: the host has none of its GPU APIs");

        return false;
    }

    return requireTestPlugins({ pluginID });
}

// The buffer APIs that net.natron.test.GPUApisNoCPU and GPUApisNoCPUNoGL declare "true"
// (Tests/OfxTestPlugin/NatronTestPluginGPUApis.cpp): OpenCL Buffers (not Images), and Metal buffers and textures or
// CUDA, whichever this build has (the API of the other OSes is never "true" on the host). GPUApisNoCPU also declares
// OpenGL.
#define kNatronTestGPUApisBufferProps kOfxImageEffectPropOpenCLRenderSupported, kOfxImageEffectPropMetalRenderSupported, \
    kOfxImageEffectPropMetalTextureSupported, kOfxImageEffectPropCudaRenderSupported

#ifdef NATRON_TESTS_OFX_PLUGIN_BINARY
// The plug-in binary, which is the library the host loaded (see counter()).
inline OFX::Binary&
binary()
{
    static OFX::Binary binary(NATRON_TESTS_OFX_PLUGIN_BINARY);

    if ( !binary.isLoaded() ) {
        binary.load();
    }

    return binary;
}

#endif

// The value of a counter of the test plug-ins (NatronTestPluginGetCounter() in NatronTestPlugin.cpp),
// or -1 if the plug-in binary can't be loaded. Loading the binary that the host already loaded gives
// the same library, so these are the counters of the plug-ins the host uses.
inline int
counter(const std::string& name)
{
#ifdef NATRON_TESTS_OFX_PLUGIN_BINARY
    typedef int (*GetCounterFunc)(const char*);
    GetCounterFunc getCounter = (GetCounterFunc)binary().findSymbol("NatronTestPluginGetCounter");

    return getCounter ? getCounter( name.c_str() ) : -1;
#else
    (void)name;

    return -1;
#endif
}

// Calls the function setterName of the plug-in binary, which sets the hook that a test plug-in calls once; false if
// the plug-in binary can't be loaded.
inline bool
setHook( const char* setterName,
         void (*hook)() )
{
#ifdef NATRON_TESTS_OFX_PLUGIN_BINARY
    typedef void (*SetHookFunc)( void (*)() );
    SetHookFunc set = (SetHookFunc)binary().findSymbol(setterName);

    if (set) {
        set(hook);
    }

    return set != nullptr;
#else
    (void)setterName;
    (void)hook;

    return false;
#endif
}

// Sets the function that the next kOfxActionDestroyInstance of a GLDraw plug-in calls, once
// (NatronTestPluginSetGLDrawDestroyHook() in NatronTestPluginGLDraw.cpp); false if the plug-in binary can't be loaded.
inline bool
setGLDrawDestroyHook( void (*hook)() )
{
    return setHook("NatronTestPluginSetGLDrawDestroyHook", hook);
}

// Sets the function that the next render of a ClipGetImage plug-in calls once, after it has fetched its images
// (NatronTestPluginSetClipGetImageRenderHook() in NatronTestPlugin.cpp); false if the plug-in binary can't be loaded.
inline bool
setClipGetImageRenderHook( void (*hook)() )
{
    return setHook("NatronTestPluginSetClipGetImageRenderHook", hook);
}

// The OFX parameter instance of a parameter of an OFX node, whose handle (getHandle()) is what the
// plug-in gets from paramGetHandle(), or NULL.
inline OFX::Host::Param::Instance*
ofxParam(const NATRON_NAMESPACE::NodePtr& node,
         const std::string& name)
{
    NATRON_NAMESPACE::OfxEffectInstance* effect = node ? dynamic_cast<NATRON_NAMESPACE::OfxEffectInstance*>( node->getEffectInstance().get() ) : 0;

    return ( effect && effect->effectInstance() ) ? effect->effectInstance()->getParam(name) : 0;
}

// The OFX suites of the host, as the plug-ins get them from fetchSuite().
inline const OfxParameterSuiteV1*
parameterSuite()
{
    return (const OfxParameterSuiteV1*)OFX::Host::Param::GetSuite(1);
}

inline const OfxPropertySuiteV1*
propertySuite()
{
    return (const OfxPropertySuiteV1*)OFX::Host::Property::GetSuite(1);
}

// Set a counter of the test plug-ins (NatronTestPluginSetCounter() in NatronTestPlugin.cpp).
inline void
setCounter(const std::string& name,
           int value)
{
#ifdef NATRON_TESTS_OFX_PLUGIN_BINARY
    typedef void (*SetCounterFunc)(const char*, int);
    SetCounterFunc set = (SetCounterFunc)binary().findSymbol("NatronTestPluginSetCounter");

    if (set) {
        set(name.c_str(), value);
    }
#else
    (void)name;
    (void)value;
#endif
}

// A counter of the test plug-ins set to value while the scope lives, and to 0 again after it, also if an assertion
// fails. For the status of an action of net.natron.test.ActionStatus ("ActionStatus.status.<action>"), 0 is kOfxStatOK.
class CounterScope
{
public:
    CounterScope(const std::string& counter,
                 int value)
        : _counter(counter)
    {
        setCounter(_counter, value);
    }

    CounterScope(const CounterScope&) = delete;
    CounterScope& operator=(const CounterScope&) = delete;

    ~CounterScope()
    {
        setCounter(_counter, 0);
    }

private:
    const std::string _counter;
};

// A test with a node of the net.natron.test.Params plug-in (_node), destroyed after each test. A test
// returns at once if skipped() is true (the plug-in was not loaded: see reportMissing()).
class ParamsNodeTest
    : public ::testing::Test
{
protected:
    NATRON_NAMESPACE::NodePtr _node;

    virtual void SetUp() OVERRIDE
    {
        if ( !isAvailable(kNatronTestPluginParams) ) {
            return;
        }
        NATRON_NAMESPACE::AppInstancePtr app = NATRON_NAMESPACE::appPTR->getTopLevelInstance();
        NATRON_NAMESPACE::CreateNodeArgs args( kNatronTestPluginParams, app->getProject() );
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        _node = app->createNode(args);
    }

    virtual void TearDown() OVERRIDE
    {
        if (_node) {
            _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
            _node.reset();
        }
    }

    bool skipped()
    {
        if (!_node) {
            reportMissing(kNatronTestPluginParams);

            return true;
        }

        return false;
    }
};

// The status of the region-of-definition action of the output of node for the hash, at time, view and the scale
// 1/2^mipmapLevel; the region in rod
inline NATRON_NAMESPACE::StatusEnum
regionOfDefinition(const NATRON_NAMESPACE::NodePtr& node,
                   U64 hash,
                   double time,
                   int view,
                   NATRON_NAMESPACE::RectD* rod,
                   unsigned int mipmapLevel = 0)
{
    NATRON_NAMESPACE_USING

    return node->getEffectInstance()->getRegionOfDefinition_public(hash, time, RenderScale::fromMipmapLevel(mipmapLevel),
                                                                   ViewIdx(view), rod, nullptr);
}

// The region of definition of the output of node at time, view 0 and the scale 1/2^mipmapLevel, or an empty rectangle if
// its action failed
inline NATRON_NAMESPACE::RectD
regionOfDefinition(const NATRON_NAMESPACE::NodePtr& node,
                   double time,
                   unsigned int mipmapLevel = 0)
{
    NATRON_NAMESPACE_USING
    RectD rod;
    const StatusEnum stat = regionOfDefinition(node, node->getHashValue(), time, 0, &rod, mipmapLevel);

    return (stat == eStatusFailed) ? RectD() : rod;
}

// Render the output of node at time, view viewIndex (0 by default) and scale 1, as an interactive render (like the
// preview render of Node::makePreviewImage()). allowGPURendering is passed to renderRoI(). abortInfo, if not null, is
// the abort info of the render, which a test may abort; otherwise the render can't be aborted. window, if not null, is
// the region to render (pixels), instead of the whole region of definition, which the request pass then covers too (as
// the viewer's covers its region of interest). requestPass false renders without a request pass, as an analysis render
// (like the tracker's, TrackerFrameAccessor), where each effect computes its inputs' regions of interest as it renders.
// isFrameRender true renders as a render thread's frame (ParallelRenderArgsSetter): its OpenGL actions may wait for a
// context. mipmapLevel, if not 0, renders at the scale 1/2^mipmapLevel instead (window is then in the pixels of that
// scale). byPassCache true renders anew, instead of taking the image from the cache. Returns the rendered image, or a
// null image if the render failed.
inline NATRON_NAMESPACE::ImagePtr
renderFrame(const NATRON_NAMESPACE::NodePtr& node,
            double time,
            bool allowGPURendering = true,
            NATRON_NAMESPACE::AbortableRenderInfoPtr abortInfo = NATRON_NAMESPACE::AbortableRenderInfoPtr(),
            const NATRON_NAMESPACE::RectI* window = nullptr,
            int viewIndex = 0,
            bool requestPass = true,
            bool isFrameRender = false,
            unsigned int mipmapLevel = 0,
            bool byPassCache = false)
{
    NATRON_NAMESPACE_USING
    EffectInstancePtr effect = node->getEffectInstance();
    const ViewIdx view(viewIndex);
    const RenderScale scale = RenderScale::fromMipmapLevel(mipmapLevel);
    RectD rod;
    bool isProjectFormat;
    StatusEnum stat = effect->getRegionOfDefinition_public(node->getHashValue(), time, scale, view, &rod, &isProjectFormat);

    if ( (stat == eStatusFailed) || rod.isNull() ) {
        return ImagePtr();
    }
    const RectI renderWindow = window ? *window : rod.toPixelEnclosing( mipmapLevel, effect->getAspectRatio(-1) );
    RenderingFlagSetter flagIsRendering(node);
    if (!abortInfo) {
        abortInfo = AbortableRenderInfo::create(false, 0);
    }
    ParallelRenderArgsSetter frameRenderArgs( time, view,
                                              true, // isRenderUserInteraction
                                              false, // isSequential
                                              abortInfo,
                                              node, // tree root
                                              0, // texture index
                                              node->getApp()->getTimeLine().get(),
                                              NodePtr(), // rotoPaint node
                                              !requestPass, // isAnalysis
                                              false, // isDraft
                                              RenderStatsPtr(),
                                              FrameOrderRenderPtr(),
                                              isFrameRender );
    if (requestPass) {
        FrameRequestMap request;
        // the request pass covers the render window, as the viewer's (ViewerInstance::renderViewer_internal())
        const RectD requestRoI = window ? window->toCanonical( mipmapLevel, effect->getAspectRatio(-1), rod ) : rod;
        stat = EffectInstance::computeRequestPass(time, view, mipmapLevel, requestRoI, node, request);
        if (stat == eStatusFailed) {
            return ImagePtr();
        }
        frameRenderArgs.updateNodesRequest(request);
    }

    std::list<ImagePlaneDesc> planes;
    {
        ImagePlaneDesc plane, pairedPlane;
        effect->getMetadataComponents(-1, &plane, &pairedPlane);
        planes.push_back(plane);
    }
    std::unique_ptr<EffectInstance::RenderRoIArgs> renderArgs( new EffectInstance::RenderRoIArgs( time, scale, mipmapLevel, view,
                                                                                                  byPassCache,
                                                                                                  renderWindow, rod, planes,
                                                                                                  effect->getBitDepth(-1),
                                                                                                  false, // calledFromGetImage
                                                                                                  effect.get(),
                                                                                                  eStorageModeRAM, // returnStorage
                                                                                                  time ) ); // callerRenderTime
    renderArgs->allowGPURendering = allowGPURendering;
    std::map<ImagePlaneDesc, ImagePtr> outputPlanes;
    try {
        if ( (effect->renderRoI(*renderArgs, &outputPlanes) != EffectInstance::eRenderRoIRetCodeOk) || outputPlanes.empty() ) {
            return ImagePtr();
        }
    } catch (const std::exception& e) {
        std::cerr << "renderFrame: " << e.what() << std::endl;

        return ImagePtr();
    }

    return outputPlanes.begin()->second;
}

// Render the frame range of output, as a render on disk (AppInstance::startWritersRendering(), which
// blocks in background mode, as in the tests).
inline void
renderSequence(const NATRON_NAMESPACE::NodePtr& output,
               int firstFrame,
               int lastFrame)
{
    NATRON_NAMESPACE_USING
    std::list<AppInstance::RenderWork> works;
    AppInstance::RenderWork w( dynamic_cast<OutputEffectInstance*>( output->getEffectInstance().get() ), firstFrame, lastFrame, 1, false );
    if (w.writer) {
        works.push_back(w);
        output->getApp()->startWritersRendering(false, works);
    }
}

/**
 * @brief The fixture of the GPU render tests, failures included: when a test ends, no OfxImage nor OfxTexture of its
 * renders is left (OfxImageCommon::liveCount() is back to its value when it started). One that is left pins its image
 * (Image::BufferPin) forever: the image stays in the cache, every render that grows it makes a copy, and a texture
 * keeps its context's memory, far from the cause: a reference to a host image that HostSupport, a GPU session or
 * Natron didn't release.
 **/
class NoImageLeftTest
    : public ::testing::Test
{
protected:
    void SetUp() OVERRIDE
    {
        _liveImages = NATRON_NAMESPACE::OfxImageCommon::liveCount();
    }

    void TearDown() OVERRIDE
    {
        EXPECT_EQ( _liveImages, NATRON_NAMESPACE::OfxImageCommon::liveCount() )
                << "an OfxImage or OfxTexture of the test's renders is still alive: its image stays locked";
    }

private:
    int _liveImages = 0;
};
/**
 * @brief What the renders print on stdout, from all the threads, while it lives (gtest's own messages printed meanwhile
 * included). The tests run in background mode, where Node::setPersistentMessage() prints the message ("Persistent
 * message: <node> <type>: <content>") instead of keeping it, so that Node::hasPersistentMessage() is always false there:
 * a test checks the printed messages instead. One at a time (gtest captures stdout once). Each check reads what was
 * printed since the construction, and prints it again, so that it stays in the test's log.
 **/
class PrintedMessages
{
public:
    PrintedMessages()
    {
        testing::internal::CaptureStdout();
    }

    ~PrintedMessages()
    {
        read(false);
    }

    PrintedMessages(const PrintedMessages&) = delete;
    PrintedMessages& operator=(const PrintedMessages&) = delete;

    /// what was printed since the construction
    const std::string& output()
    {
        return read(true);
    }

    /// true if a persistent message was set since the construction, on any node
    bool hasPersistentMessage()
    {
        return output().find("Persistent message: ") != std::string::npos;
    }

    /// true if a persistent message was set since the construction on node (or on its Read or Write node)
    bool hasPersistentMessage(const NATRON_NAMESPACE::NodePtr& node)
    {
        NATRON_NAMESPACE::NodePtr shown = node->getIOContainer();
        if (!shown) {
            shown = node;
        }
        const std::string prefix = "Persistent message: " + shown->getFullyQualifiedName();
        const std::string& printed = output();
        for (std::string::size_type at = printed.find(prefix); at != std::string::npos; at = printed.find(prefix, at + 1) ) {
            const std::string::size_type next = at + prefix.size();
            if ( (next < printed.size()) && (printed[next] == ' ') ) {
                return true;
            }
        }

        return false;
    }

private:
    const std::string& read(bool again)
    {
        if (_capturing) {
            const std::string printed = testing::internal::GetCapturedStdout();
            _output += printed;
            std::cout << printed;
            _capturing = again;
            if (again) {
                testing::internal::CaptureStdout();
            }
        }

        return _output;
    }

    std::string _output;
    bool _capturing = true;
};

} // namespace NatronTestPlugin

#endif // NATRON_TESTS_OFXTESTPLUGIN_H
