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


// The OpenFX host descriptor that Natron gives to plug-ins: the API version (OpenFX 1.5) and the
// OFX 1.5 / 1.5.1 host capabilities, which stay "not supported" until Natron implements them.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <iostream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QPointF>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThread>

#include <ofxCore.h>
#include <ofxColour.h>
#include <ofxGPURender.h>
#include <ofxImageEffect.h>
#include <ofxMemory.h>
#include <ofxNatron.h>
#include <ofxParam.h>
#include <ofxParametricParam.h>
#include <ofxhImageEffect.h>
#include <ofxhPropertySuite.h>

#include "Global/GlobalDefines.h"

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/GPURender.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/OfxHost.h"
#include "Engine/OverlaySupport.h"
#include "Engine/Project.h"
#include "Engine/RenderScale.h"
#include "Engine/Settings.h"
#include "Engine/ViewIdx.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
OFX::Host::Property::Set&
hostProps()
{
    // set when AppManager loads the OpenFX plug-ins (the Natron OfxHost)
    assert(OFX::Host::ImageEffect::gImageEffectHost);

    return OFX::Host::ImageEffect::gImageEffectHost->getProperties();
}
}

TEST(OfxHostProperties, APIVersion)
{
    ASSERT_TRUE(OFX::Host::ImageEffect::gImageEffectHost != NULL);
    OFX::Host::Property::Set& props = hostProps();
    ASSERT_EQ( 2, props.getDimension(kOfxPropAPIVersion) );
    EXPECT_EQ( 1, props.getIntProperty(kOfxPropAPIVersion, 0) );
    EXPECT_EQ( 5, props.getIntProperty(kOfxPropAPIVersion, 1) );
}

// Natron renders an effect that asks for it on the GPU only between GPU effects (GPUOnlyInChain_Test.cpp): a plug-in reads
// that the host has the property as a promise of this
TEST(OfxHostProperties, GPUOnlyInChain)
{
    ASSERT_TRUE(OFX::Host::ImageEffect::gImageEffectHost != NULL);
    OFX::Host::Property::Set& props = hostProps();
    ASSERT_EQ( 1, props.getDimension(kNatronOfxImageEffectPropGPUOnlyInChain) );
    EXPECT_EQ( 1, props.getIntProperty(kNatronOfxImageEffectPropGPUOnlyInChain) );
}

TEST(OfxHostProperties, HostIdentity)
{
    ASSERT_TRUE(OFX::Host::ImageEffect::gImageEffectHost != NULL);
    OFX::Host::Property::Set& props = hostProps();
    // OFX 1.5.1: "Image Effect Hosts property kOfxPropType must have the value kOfxTypeImageEffectHost"
    EXPECT_EQ( std::string(kOfxTypeImageEffectHost), props.getStringProperty(kOfxPropType) );
    ASSERT_EQ( 3, props.getDimension(kOfxPropVersion) );
    EXPECT_EQ( NATRON_VERSION_MAJOR, props.getIntProperty(kOfxPropVersion, 0) );
    EXPECT_EQ( NATRON_VERSION_MINOR, props.getIntProperty(kOfxPropVersion, 1) );
    EXPECT_EQ( NATRON_VERSION_REVISION, props.getIntProperty(kOfxPropVersion, 2) );
    EXPECT_EQ( std::string(NATRON_VERSION_STRING), props.getStringProperty(kOfxPropVersionLabel) );
}

// The OFX 1.5 / 1.5.1 opt-ins that Natron doesn't implement yet must say so: a plug-in may only
// use a 1.5 feature if the host property or suite says that the host supports it. Update these
// expectations when one of them is implemented.
TEST(OfxHostProperties, NotYetSupported15Features)
{
    ASSERT_TRUE(OFX::Host::ImageEffect::gImageEffectHost != NULL);
    OFX::Host::Property::Set& props = hostProps();
    EXPECT_EQ( std::string("true"), props.getStringProperty(kOfxImageEffectPropCPURenderSupported) );
    // CUDA (GPURenderCUDA.cpp, Linux and Windows): "true", streams included, when a CUDA device can render
    {
        const GPUApiBackend* cuda = appPTR->getGPUBackend(GPUApi::CUDA);
        const std::string renders = (cuda && cuda->hasUsableDevice()) ? "true" : "false";
        EXPECT_EQ( renders, props.getStringProperty(kOfxImageEffectPropCudaRenderSupported) );
        EXPECT_EQ( renders, props.getStringProperty(kOfxImageEffectPropCudaStreamSupported) );
    }
    // Metal (macOS): both ways of passing images when a Metal device can render, whatever the Preferences
    const GPUApiBackend* metal = appPTR->getGPUBackend(GPUApi::Metal);
    const std::string metalSupported = ( metal && metal->hasUsableDevice() ) ? "true" : "false";
    EXPECT_EQ( metalSupported, props.getStringProperty(kOfxImageEffectPropMetalRenderSupported) );
    EXPECT_EQ( metalSupported, props.getStringProperty(kOfxImageEffectPropMetalTextureSupported) );
    // OpenCL (GPURenderOpenCL.cpp): "true" when an OpenCL device can render (not a CPU device, unless
    // NATRON_OPENCL_ALLOW_CPU_DEVICE=1); OpenCL Images only if OpenCL renders
    {
        const GPUApiBackend* openCL = appPTR->getGPUBackend(GPUApi::OpenCL);
        const bool renders = openCL && openCL->hasUsableDevice();
        EXPECT_EQ( std::string(renders ? "true" : "false"), props.getStringProperty(kOfxImageEffectPropOpenCLRenderSupported) );
        if (!renders) {
            EXPECT_EQ( std::string("false"), props.getStringProperty(kOfxImageEffectPropOpenCLSupported) );
        }
    }
    EXPECT_EQ( std::string(kOfxImageEffectColourManagementNone), props.getStringProperty(kOfxImageEffectPropColourManagementStyle) );
}

// The other host descriptor properties, each against the value that Natron should report by OFX 1.5.1 (ofxCore.h,
// ofxImageEffect.h, ofxParam.h, ofxParametricParam.h, ofxColour.h).
TEST(OfxHostProperties, HostCapabilities)
{
    ASSERT_TRUE(OFX::Host::ImageEffect::gImageEffectHost != NULL);
    OFX::Host::Property::Set& props = hostProps();
    // "1 if the host is a background 'processing only' host, and the effect will never be opened in an interactive
    // session": the Tests binary runs a background application
    ASSERT_TRUE( appPTR->isBackground() );
    EXPECT_EQ( 1, props.getIntProperty(kOfxImageEffectHostPropIsBackground) );
    // overlays and the interacts of custom parameters are drawn (OfxOverlayInteract, CustomParamInteract)
    EXPECT_EQ( 1, props.getIntProperty(kOfxImageEffectPropSupportsOverlays) );
    EXPECT_EQ( 1, props.getIntProperty(kOfxParamHostPropSupportsCustomInteract) );
    // "If set to -1 it implies unlimited number of parameters"
    EXPECT_EQ( -1, props.getIntProperty(kOfxParamHostPropMaxParameters) );
    // "Hosts that do not support paged parameter layout should set this to zero": pages are tabs, not a grid layout
    EXPECT_EQ( 0, props.getIntProperty(kOfxParamHostPropMaxPages) );
    ASSERT_EQ( 2, props.getDimension(kOfxParamHostPropPageRowColumnCount) );
    EXPECT_EQ( 0, props.getIntProperty(kOfxParamHostPropPageRowColumnCount, 0) );
    EXPECT_EQ( 0, props.getIntProperty(kOfxParamHostPropPageRowColumnCount, 1) );
    // the host asks for draft renders (kOfxImageEffectPropRenderQualityDraft in the inArgs of the render actions)
    EXPECT_EQ( 1, props.getIntProperty(kOfxImageEffectPropRenderQualityDraft) );
    // Natron's viewer has its origin at the bottom left, as the canonical coordinates
    EXPECT_EQ( std::string(kOfxHostNativeOriginBottomLeft), props.getStringProperty(kOfxImageEffectHostPropNativeOrigin) );
    // "the appropriate 'root' window handle": a background host has no window
    ASSERT_EQ( 1, props.getDimension(kOfxPropHostOSHandle) );
    EXPECT_TRUE( props.getPointerProperty(kOfxPropHostOSHandle) == nullptr );
    // "the list of native mode configs that are available": none, as the host does no colour management
    // (kOfxImageEffectPropColourManagementStyle is none, NotYetSupported15Features)
    EXPECT_EQ( 0, props.getDimension(kOfxImageEffectPropColourManagementAvailableConfigs) );
}

// The animation of the parameter types that "may animate, depending on the host. Properties exist on the host to check
// this" (ofxParameter.rst): String, Custom (a string knob), Boolean, Choice and StrChoice animate; parametric
// parameters don't (their curves are not animated).
TEST(OfxHostProperties, AnimationFlags)
{
    ASSERT_TRUE(OFX::Host::ImageEffect::gImageEffectHost != NULL);
    OFX::Host::Property::Set& props = hostProps();
    EXPECT_EQ( 1, props.getIntProperty(kOfxParamHostPropSupportsStringAnimation) );
    EXPECT_EQ( 1, props.getIntProperty(kOfxParamHostPropSupportsCustomAnimation) );
    EXPECT_EQ( 1, props.getIntProperty(kOfxParamHostPropSupportsBooleanAnimation) );
    EXPECT_EQ( 1, props.getIntProperty(kOfxParamHostPropSupportsChoiceAnimation) );
    EXPECT_EQ( 1, props.getIntProperty(kOfxParamHostPropSupportsStrChoiceAnimation) );
    EXPECT_EQ( 0, props.getIntProperty(kOfxParamHostPropSupportsParametricAnimation) );
}

// The host's kOfxImageEffectPropSupportedPixelDepths and kOfxImageEffectPropSupportedContexts: the image depths of
// Natron (no half float), and the contexts that it advertises (it also instantiates Reader, Writer and Paint
// plug-ins without advertising them: OfxHost::getSupportedContexts(); advertising Reader and Writer makes some
// plug-ins fail in their load action).
TEST(OfxHostProperties, SupportedPixelDepthsAndContexts)
{
    ASSERT_TRUE(OFX::Host::ImageEffect::gImageEffectHost != NULL);
    OFX::Host::Property::Set& props = hostProps();
    std::vector<std::string> depths;
    for (int i = 0; i < props.getDimension(kOfxImageEffectPropSupportedPixelDepths); ++i) {
        depths.push_back( props.getStringProperty(kOfxImageEffectPropSupportedPixelDepths, i) );
    }
    EXPECT_EQ( std::vector<std::string>({ kOfxBitDepthFloat, kOfxBitDepthShort, kOfxBitDepthByte }), depths );
    std::vector<std::string> contexts;
    for (int i = 0; i < props.getDimension(kOfxImageEffectPropSupportedContexts); ++i) {
        contexts.push_back( props.getStringProperty(kOfxImageEffectPropSupportedContexts, i) );
    }
    EXPECT_EQ( std::vector<std::string>({ kOfxImageEffectContextGenerator, kOfxImageEffectContextFilter,
                                          kOfxImageEffectContextGeneral, kOfxImageEffectContextTransition }), contexts );
}

// fetchSuite: "NULL if the API is unknown (either the api or the version requested), pointer to the relevant API if
// it was found" (ofxCore.h). The memory suite, version 1, is there; versions that don't exist and unknown suites
// give NULL.
TEST(OfxHostProperties, FetchSuite)
{
    ASSERT_TRUE(OFX::Host::ImageEffect::gImageEffectHost != NULL);
    ::OfxHost* handle = OFX::Host::ImageEffect::gImageEffectHost->getHandle();
    ASSERT_TRUE(handle != NULL);
    const OfxMemorySuiteV1* memory = static_cast<const OfxMemorySuiteV1*>( handle->fetchSuite(handle->host, kOfxMemorySuite, 1) );
    ASSERT_TRUE(memory != NULL);
    void* data = NULL;
    EXPECT_EQ( kOfxStatOK, memory->memoryAlloc(NULL, 16, &data) );
    EXPECT_TRUE(data != NULL);
    EXPECT_EQ( kOfxStatOK, memory->memoryFree(data) );
    const char* const suites[] = {
        kOfxMemorySuite, kOfxPropertySuite, kOfxParameterSuite, kOfxImageEffectSuite, kOfxParametricParameterSuite
    };
    for (const std::string suite : suites) {
        EXPECT_TRUE( handle->fetchSuite( handle->host, suite.c_str(), 0 ) == nullptr ) << suite;
        EXPECT_TRUE( handle->fetchSuite( handle->host, suite.c_str(), 99 ) == nullptr ) << suite;
        EXPECT_TRUE( handle->fetchSuite( handle->host, suite.c_str(), -1 ) == nullptr ) << suite;
    }
    EXPECT_TRUE( handle->fetchSuite(handle->host, "OfxNoSuchSuite", 1) == NULL );
}

// kOfxImageEffectPropSetableFrameRate is 1, and the output frame rate that a plug-in sets in
// getClipPreferences is the node's frame rate, which downstream nodes get by default. Natron doesn't
// remap the frame range for it: a plug-in that changes the number of frames does it with getTimeDomain
// (#1107). The openfx-io readers set their file's frame rate, and openfx-misc Deinterlace and NoOp
// only offer their frame-rate options when this is 1.
TEST(OfxHostProperties, SetableFrameRate)
{
    ASSERT_TRUE(OFX::Host::ImageEffect::gImageEffectHost != NULL);
    OFX::Host::Property::Set& props = hostProps();
    EXPECT_EQ( 1, props.getIntProperty(kOfxImageEffectPropSetableFrameRate) );

    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginGenerator) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginGenerator);

        return;
    }
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginMultiPAR) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginMultiPAR);

        return;
    }
    NodePtr generator = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
    NodePtr filter = NatronTestPlugin::createNode(kNatronTestPluginMultiPAR);
    ASSERT_TRUE( generator && filter );
    const double projectFPS = generator->getApp()->getProjectFrameRate();
    // the plug-in doesn't set it: the project frame rate
    EXPECT_EQ( projectFPS, generator->getEffectInstance()->getFrameRate() );
    ASSERT_TRUE( filter->getApp()->getProject()->connectNodes(0, generator, filter) );

    const double fps = projectFPS * 2.;
    KnobDouble* fpsKnob = dynamic_cast<KnobDouble*>( generator->getKnobByName("fps").get() );
    ASSERT_TRUE(fpsKnob != NULL);
    fpsKnob->setValue(fps);
    EXPECT_EQ( fps, generator->getEffectInstance()->getFrameRate() );
    // a node downstream gets it as its default output frame rate
    EXPECT_EQ( fps, filter->getEffectInstance()->getFrameRate() );

    filter->destroyNode(true, false);
    generator->destroyNode(true, false);
}

// The host's kOfxImageEffectPropSupportedComponents: each value "must be one of" the components (ofxImageEffect.h).
// With the "RGB components support" preference off, Natron left an empty string where RGB was (#1913). The test sets
// the preference off and on, describes the host again (OfxHost::setProperties()) each time, and restores it.
TEST(OfxHostProperties, SupportedComponentsWithoutRGB)
{
    KnobBoolPtr rgbSupport = std::dynamic_pointer_cast<KnobBool>( appPTR->getCurrentSettings()->getKnobByName("rgbSupport") );
    ASSERT_TRUE( bool(rgbSupport) );
    NATRON_NAMESPACE::OfxHost* host = const_cast<NATRON_NAMESPACE::OfxHost*>( appPTR->getOFXHost() );
    ASSERT_TRUE(host != nullptr);
    // restores the preference, and the host properties, however the test ends
    struct RestoreRGBSupport
    {
        KnobBoolPtr knob;
        NATRON_NAMESPACE::OfxHost* host;
        bool saved;
        ~RestoreRGBSupport()
        {
            knob->setValue(saved);
            host->setProperties();
        }
    } restore{ rgbSupport, host, rgbSupport->getValue() };
    for (bool rgb : { false, true }) {
        SCOPED_TRACE(rgb);
        rgbSupport->setValue(rgb);
        host->setProperties();
        const int n = hostProps().getDimension(kOfxImageEffectPropSupportedComponents);
        EXPECT_GE(n, 2);
        bool hasRGB = false;
        for (int i = 0; i < n; ++i) {
            const std::string& c = hostProps().getStringProperty(kOfxImageEffectPropSupportedComponents, i);
            EXPECT_FALSE( c.empty() ) << i;
            hasRGB = hasRGB || (c == kOfxImageComponentRGB);
        }
        EXPECT_EQ(rgb, hasRGB);
    }
}

namespace {
// make <dir>/<name>.ofx.bundle/Contents/MacOS/<name>.ofx (empty) and its Info.plist, and return the binary path
std::string
makeBundle(const QString& dir, const QString& name, const char* bundleIdentifier)
{
    const QString bundle = dir + QLatin1Char('/') + name + QString::fromUtf8(".ofx.bundle");
    QDir().mkpath( bundle + QString::fromUtf8("/Contents/MacOS") );
    if (bundleIdentifier) {
        QFile plist( bundle + QString::fromUtf8("/Contents/Info.plist") );
        if ( plist.open(QIODevice::WriteOnly) ) {
            plist.write("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\">\n<dict>\n"
                        "\t<key>CFBundleExecutable</key>\n\t<string>x.ofx</string>\n"
                        "\t<key>CFBundleIdentifier</key>\n\t<string>");
            plist.write(bundleIdentifier);
            plist.write("</string>\n</dict>\n</plist>\n");
        }
    }

    return ( bundle + QString::fromUtf8("/Contents/MacOS/") + name + QString::fromUtf8(".ofx") ).toStdString();
}
}

TEST(OfxHostProperties, BundleIdentifier)
{
    QTemporaryDir tmp;
    ASSERT_TRUE( tmp.isValid() );
    EXPECT_EQ( std::string("com.example.Foo"), NATRON_NAMESPACE::OfxHost::getBundleIdentifier( makeBundle(tmp.path(), QString::fromUtf8("Foo"), "com.example.Foo") ) );
    EXPECT_EQ( std::string(), NATRON_NAMESPACE::OfxHost::getBundleIdentifier( makeBundle(tmp.path(), QString::fromUtf8("NoPlist"), NULL) ) );
    EXPECT_EQ( std::string(), NATRON_NAMESPACE::OfxHost::getBundleIdentifier("/not/a/bundle/Foo.ofx") );
    // HostSupport builds the paths with "\\" on Windows (DIRSEP), after a directory of OFX_PLUGIN_PATH
    // that may use "/"
    makeBundle(tmp.path(), QString::fromUtf8("Win"), "com.example.Win");
    const std::string winPath = ( tmp.path() + QString::fromUtf8("/Win.ofx.bundle\\Contents\\Win64\\Win.ofx") ).toStdString();
    EXPECT_EQ( std::string("com.example.Win"), NATRON_NAMESPACE::OfxHost::getBundleIdentifier(winPath) );
}

// The host name goes in the plug-in cache version, which HostSupport writes unescaped in an XML
// attribute: a host name with '"', '<' or '&' must not make the cache unreadable.
TEST(OfxHostProperties, PluginCacheVersion)
{
    const std::string v = NATRON_NAMESPACE::OfxHost::getPluginCacheVersion("My \"<host>\" & co");
    EXPECT_EQ( std::string::npos, v.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-") ) << v;
    EXPECT_EQ( v, NATRON_NAMESPACE::OfxHost::getPluginCacheVersion("My \"<host>\" & co") );
    EXPECT_NE( v, NATRON_NAMESPACE::OfxHost::getPluginCacheVersion("fr.inria.Natron") );
}

// OfxSetHost (OFX 1.5) is called with the host before any plug-in of the binary is known: the host
// name it sees follows the binary's bundle identifier (see getHostNameProxy() in OfxHost.cpp), not
// the plug-in that was loaded before.
TEST(OfxHostProperties, HostNameAtOfxSetHost)
{
    ASSERT_TRUE(OFX::Host::ImageEffect::gImageEffectHost != NULL);
    OFX::Host::ImageEffect::Host* host = OFX::Host::ImageEffect::gImageEffectHost;
    OFX::Host::Property::Set& props = hostProps();
    QTemporaryDir tmp;
    ASSERT_TRUE( tmp.isValid() );
    const std::string nuke = appPTR->getCurrentSettings()->getKnownHostName(Settings::eKnownHostNameNuke);
    const std::string natron = appPTR->getCurrentSettings()->getHostName();

    // a plug-in that was being loaded, from another binary (e.g. the last one of the scan)
    host->loadingStatus(true, "com.absoft.neatvideo4", 4, 0);
    EXPECT_EQ( nuke, props.getStringProperty(kOfxPropName) );
    host->loadingBinary( makeBundle(tmp.path(), QString::fromUtf8("Other"), "org.example.Other") );
    EXPECT_EQ( natron, props.getStringProperty(kOfxPropName) );
    // a Neat Video binary: the Nuke host name, as for its plug-ins
    host->loadingBinary( makeBundle(tmp.path(), QString::fromUtf8("NeatVideo"), "com.absoft.neatvideo5") );
    EXPECT_EQ( nuke, props.getStringProperty(kOfxPropName) );
    // the next plug-in being loaded replaces the binary
    host->loadingStatus(true, "org.example.Plugin", 1, 0);
    EXPECT_EQ( natron, props.getStringProperty(kOfxPropName) );
    // a binary with no bundle identifier: Natron's host name, not that of the plug-in loaded before
    host->loadingStatus(true, "com.absoft.neatvideo4", 4, 0);
    EXPECT_EQ( nuke, props.getStringProperty(kOfxPropName) );
    host->loadingBinary( makeBundle(tmp.path(), QString::fromUtf8("NoPlist2"), NULL) );
    EXPECT_EQ( natron, props.getStringProperty(kOfxPropName) );
    // the loading state is only that of the thread that loads the plug-ins: another thread (e.g. a
    // render thread) doesn't see it, and doesn't race with it
    host->loadingStatus(true, "com.absoft.neatvideo4", 4, 0);
    std::string otherThreadName;
    QThread* other = QThread::create([&props, &otherThreadName]() {
        otherThreadName = props.getStringProperty(kOfxPropName);
    });
    other->start();
    EXPECT_TRUE( other->wait() );
    delete other;
    EXPECT_EQ( natron, otherThreadName );
    EXPECT_EQ( nuke, props.getStringProperty(kOfxPropName) );
    host->loadingStatus(false, "", 0, 0);
}

namespace {
// create and destroy a node of a test plug-in, so that its binary is loaded and the plug-in is
// described, even if it was only known from the plug-in cache
bool
createTestNode(const char* pluginID)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    if (!app) {
        return false;
    }
    CreateNodeArgs args( pluginID, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    NodePtr node = app->createNode(args);
    if (!node) {
        return false;
    }
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);

    return true;
}
}

// OFX 1.5 (ofxCore.h): "The order of calls is then: 1) OfxSetHost, 2) OfxGetNumberOfPlugins, 3)
// OfxGetPlugin". The test plug-in binary exports OfxSetHost. Natron keeps the scanned binaries loaded
// (OfxHost::keepPluginsLoadedAfterScan()), so the binary is loaded once, and OfxSetHost is called once,
// at the scan or, if the binary was only known from the plug-in cache, at the first use of one of its
// plug-ins. Its host sees API version 1.5.
TEST(OfxHostProperties, OfxSetHostOncePerBinary)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParamInteract) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginParamInteract);

        return;
    }
    // two plug-ins of the same binary
    ASSERT_TRUE( createTestNode(kNatronTestPluginParamInteract) );
    ASSERT_TRUE( createTestNode(kNatronTestPluginSingleInstance) );
    EXPECT_EQ( 1, NatronTestPlugin::counter("Binary.setHost") );
    EXPECT_EQ( 1, NatronTestPlugin::counter("Binary.setHostBeforeGetNumberOfPlugins") );
    // Each plug-in handle calls OfxGetNumberOfPlugins, then OfxGetPlugin at the cached index (it checks
    // that the cache isn't stale, NatronGitHub/openfx#318); the scan calls OfxGetPlugin for every index.
    // With NATRON_TESTS_KEEP_OFX_CACHE (TestsOfxCache in Tests/CMakeLists.txt), one OfxGetPlugin per
    // OfxGetNumberOfPlugins proves that the binary was not scanned: its plug-ins came from the cache, and
    // it was loaded at their first use.
    EXPECT_LE( 1, NatronTestPlugin::counter("Binary.getNumberOfPlugins") );
    if ( qgetenv("NATRON_TESTS_KEEP_OFX_CACHE").isEmpty() ) {
        EXPECT_LT( NatronTestPlugin::counter("Binary.getNumberOfPlugins"), NatronTestPlugin::counter("Binary.getPlugin") );
    } else {
        EXPECT_EQ( NatronTestPlugin::counter("Binary.getNumberOfPlugins"), NatronTestPlugin::counter("Binary.getPlugin") );
    }
    EXPECT_EQ( 1, NatronTestPlugin::counter("Binary.setHostAPIVersion0") );
    EXPECT_EQ( 5, NatronTestPlugin::counter("Binary.setHostAPIVersion1") );
}

// clipGetHandle() is "not a valid call in any of the describe actions": HostSupport used the descriptor
// as an instance (#1366). It must return kOfxStatErrBadHandle and set the clip to NULL.
TEST(OfxHostProperties, ClipGetHandleInDescribe)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParamInteract) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginParamInteract);

        return;
    }
    // describes the plug-in in its context, if no other test did
    ASSERT_TRUE( createTestNode(kNatronTestPluginParamInteract) );
    EXPECT_LE( 1, NatronTestPlugin::counter("ParamInteract.describeClipGetHandleBadHandle") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("ParamInteract.describeClipGetHandleOtherStatus") );
    EXPECT_LE( 1, NatronTestPlugin::counter("ParamInteract.describeClipGetHandleNull") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("ParamInteract.describeClipGetHandleNotNull") );
}

// The host descriptor properties are read only for plug-ins ("Properties on the Image Effect Host",
// ofxPropertiesByObject.rst), and HostSupport's private host pointer, which fetchSuite() dereferences
// for every plug-in, can never be written by a plug-in (#1367).
TEST(OfxHostProperties, HostPropertiesReadOnly)
{
    ASSERT_TRUE(OFX::Host::ImageEffect::gImageEffectHost != NULL);
    OFX::Host::Property::Set& set = hostProps();
    ::OfxHost* handle = OFX::Host::ImageEffect::gImageEffectHost->getHandle();
    ASSERT_TRUE(handle != NULL);
    const OfxPropertySuiteV1* props = (const OfxPropertySuiteV1*)handle->fetchSuite(handle->host, kOfxPropertySuite, 1);
    ASSERT_TRUE(props != NULL);

    const char* const readOnly[] = {
        kOfxPropAPIVersion, kOfxPropType, kOfxPropName, kOfxPropLabel, kOfxPropVersion, kOfxPropVersionLabel
    };
    for (std::size_t i = 0; i < sizeof(readOnly) / sizeof(readOnly[0]); ++i) {
        OFX::Host::Property::Property* p = set.fetchProperty(readOnly[i]);
        ASSERT_TRUE(p != NULL) << readOnly[i];
        EXPECT_TRUE( p->getPluginReadOnly() ) << readOnly[i];
    }

    // the private host pointer: refused whatever the policy (Natron uses ePluginReadOnlyWarn)
    EXPECT_EQ( kOfxStatErrValue, props->propSetPointer(handle->host, kOfxHostSupportHostPointer, 0, (void*)&props) );
    EXPECT_EQ( kOfxStatErrValue, props->propReset(handle->host, kOfxHostSupportHostPointer) );
    EXPECT_TRUE( handle->fetchSuite(handle->host, kOfxPropertySuite, 1) == props );

    // with the enforce policy, a plug-in can't rename the host
    const std::string label = set.getStringProperty(kOfxPropLabel);
    OFX::Host::Property::PluginReadOnlyPolicyEnum policy = OFX::Host::Property::getPluginReadOnlyPolicy();
    OFX::Host::Property::setPluginReadOnlyPolicy(OFX::Host::Property::ePluginReadOnlyEnforce);
    EXPECT_EQ( kOfxStatErrValue, props->propSetString(handle->host, kOfxPropLabel, 0, "x") );
    OFX::Host::Property::setPluginReadOnlyPolicy(policy);
    EXPECT_EQ( label, set.getStringProperty(kOfxPropLabel) );
}

// The host name that a plug-in sees depends on the effect whose action is running on the thread
// (getHostNameProxy() in OfxHost.cpp). When an action returns, the host must go back to the action
// that called it on the same thread, if any, and to no effect at all after the outermost action:
// it used to keep the effect whose action returned last, and read its plug-in at the next host-name
// query, even after the effect was destroyed (#1497).
TEST(OfxHostProperties, ActionCallerStack)
{
    const NATRON_NAMESPACE::OfxHost* ofxHost = appPTR->getOFXHost();
    ASSERT_TRUE(ofxHost != NULL);
    NATRON_NAMESPACE::OfxHost::OfxHostDataTLSPtr tls = ofxHost->getTLSData();
    ASSERT_TRUE(tls != NULL);
    ASSERT_TRUE(tls->effectCallingMainEntry() == NULL);

    // only compared, never dereferenced
    char outerStorage, innerStorage;
    OfxImageEffectInstance* outer = reinterpret_cast<OfxImageEffectInstance*>(&outerStorage);
    OfxImageEffectInstance* inner = reinterpret_cast<OfxImageEffectInstance*>(&innerStorage);

    appPTR->setThreadAsActionCaller(outer, true);
    EXPECT_TRUE(tls->effectCallingMainEntry() == outer);
    // e.g. the render of an upstream effect, from clipGetImage in the action of outer
    appPTR->setThreadAsActionCaller(inner, true);
    EXPECT_TRUE(tls->effectCallingMainEntry() == inner);
    appPTR->setThreadAsActionCaller(inner, false);
    EXPECT_TRUE(tls->effectCallingMainEntry() == outer);
    appPTR->setThreadAsActionCaller(outer, false);
    EXPECT_TRUE(tls->effectCallingMainEntry() == NULL);
    EXPECT_EQ( 0, ofxHost->multiThreadIsSpawnedThread() );
}

// Create and destroy a node: no action is running any more, so the host-name query, outside actions,
// must not read the destroyed effect (#1497: it was a use after free).
TEST(OfxHostProperties, HostNameAfterEffectDestroyed)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParamInteract) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginParamInteract);

        return;
    }
    ASSERT_TRUE( createTestNode(kNatronTestPluginParamInteract) );
    NATRON_NAMESPACE::OfxHost::OfxHostDataTLSPtr tls = appPTR->getOFXHost()->getTLSData();
    ASSERT_TRUE(tls != NULL);
    EXPECT_TRUE(tls->effectCallingMainEntry() == NULL);
    EXPECT_EQ( appPTR->getCurrentSettings()->getHostName(), hostProps().getStringProperty(kOfxPropName) );
}

// Tests/OfxTestPlugin/NatronTestPluginHostName.cpp: its ID gets the Nuke host name (getHostNameProxy())
#define kNatronTestPluginHostName "com.digitalfilmtools.NatronTestHostName"

// A plug-in gets its own host name (here, Nuke's) in the actions of its overlay interact, which don't go
// through the effect's mainEntry(), and in the thread functions of the multithread suite, in spawned threads
// as in the calling thread (#1497). Outside actions, it is Natron's.
TEST(OfxHostProperties, HostNameInInteractAndThreads)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginHostName) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginHostName);

        return;
    }
    const std::string nuke = appPTR->getCurrentSettings()->getKnownHostName(Settings::eKnownHostNameNuke);
    const std::string natron = appPTR->getCurrentSettings()->getHostName();
    ASSERT_NE(nuke, natron);
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    const std::string createInstance = "HostName.createInstance.name.";
    const int createInstanceNuke = NatronTestPlugin::counter(createInstance + nuke);
    CreateNodeArgs args( kNatronTestPluginHostName, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    NodePtr node = app->createNode(args);
    ASSERT_TRUE( bool(node) );
    // in an effect action: if this fails, the plug-in ID no longer gets the Nuke host name (getHostNameProxy())
    ASSERT_EQ( createInstanceNuke + 1, NatronTestPlugin::counter(createInstance + nuke) );
    EffectInstancePtr effect = node->getEffectInstance();
    ASSERT_TRUE( effect->hasOverlay() );
    NatronTest::MockViewport viewport(800., 600.);
    effect->setCurrentViewportForOverlays_public(&viewport);

    const std::string penDown = "HostName.penDown.name.";
    const std::string threaded = "HostName.threaded.name.";
    const std::string sequential = "HostName.sequential.name.";
    // both multiThread() paths: the thread pool (where the last thread function runs in the calling thread) and one
    // new thread per thread function (OfxThread)
    const bool oldUseThreadPool = appPTR->getUseThreadPool();
    for (int useThreadPool = 1; useThreadPool >= 0; --useThreadPool) {
        SCOPED_TRACE(useThreadPool ? "thread pool" : "new threads");
        appPTR->setUseThreadPool( (bool)useThreadPool );
        const int penDownNuke = NatronTestPlugin::counter(penDown + nuke);
        const int penDownNatron = NatronTestPlugin::counter(penDown + natron);
        const int threadedNuke = NatronTestPlugin::counter(threaded + nuke);
        const int threadedNatron = NatronTestPlugin::counter(threaded + natron);
        const int sequentialNuke = NatronTestPlugin::counter(sequential + nuke);
        const int sequentialNatron = NatronTestPlugin::counter(sequential + natron);
        const int failed = NatronTestPlugin::counter("HostName.multiThread.failed");
        const int spawned = NatronTestPlugin::counter("HostName.threaded.spawned");
        const int otherThread = NatronTestPlugin::counter("HostName.threaded.otherThread");
        const int numCPUs = NatronTestPlugin::counter("HostName.multiThread.numCPUs");
        ignore_result( effect->onOverlayPenDown_public( 1., RenderScale(), ViewIdx(0), QPointF(10., 20.), QPointF(0., 0.), 1., 0., ePenTypeLMB, KeyboardModifiers() ) );
        EXPECT_EQ( failed, NatronTestPlugin::counter("HostName.multiThread.failed") );
        EXPECT_EQ( penDownNuke + 1, NatronTestPlugin::counter(penDown + nuke) );
        EXPECT_EQ( penDownNatron, NatronTestPlugin::counter(penDown + natron) );
        // 2 thread functions (one after the other in the calling thread if only one CPU is used)
        EXPECT_EQ( threadedNuke + 2, NatronTestPlugin::counter(threaded + nuke) );
        EXPECT_EQ( threadedNatron, NatronTestPlugin::counter(threaded + natron) );
        EXPECT_EQ( sequentialNuke + 1, NatronTestPlugin::counter(sequential + nuke) );
        EXPECT_EQ( sequentialNatron, NatronTestPlugin::counter(sequential + natron) );
        // the thread functions are spawned threads for the suite (also when they run in the calling thread)
        EXPECT_EQ( spawned + 2, NatronTestPlugin::counter("HostName.threaded.spawned") );
        // with more than one CPU for the multithread suite and new threads, they ran in other threads than the
        // calling one: their host name came from the calling thread
        const int callNumCPUs = NatronTestPlugin::counter("HostName.multiThread.numCPUs") - numCPUs;
        if ( !useThreadPool && (callNumCPUs > 1) ) {
            EXPECT_EQ( otherThread + 2, NatronTestPlugin::counter("HostName.threaded.otherThread") );
        } else if ( !useThreadPool ) {
            std::cerr << "OfxHostProperties.HostNameInInteractAndThreads: one CPU for the multithread suite, spawned threads not tested." << std::endl;
        }
    }
    appPTR->setUseThreadPool(oldUseThreadPool);

    effect->setCurrentViewportForOverlays_public(NULL);
    effect.reset();
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    NATRON_NAMESPACE::OfxHost::OfxHostDataTLSPtr tls = appPTR->getOFXHost()->getTLSData();
    EXPECT_TRUE(tls->effectCallingMainEntry() == NULL);
    EXPECT_EQ( natron, hostProps().getStringProperty(kOfxPropName) );
}
