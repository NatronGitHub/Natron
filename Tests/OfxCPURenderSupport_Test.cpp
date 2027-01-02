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


// A plug-in that supports OpenGL render but sets kOfxImageEffectPropCPURenderSupported (OFX 1.5.1) to
// "false" can only render with OpenGL: Natron must treat it like an OpenGL render support of "needed".
// One that sets it to "false" on its instance only (its descriptor can render on the CPU) never renders on the CPU
// either: "A host SHOULD render a plug-in that sets this property to "false" only with a GPU API that the plug-in sets
// to "true" or "needed" [...], never with images in CPU memory" (ofxGPURender.h).
// The plug-ins that Natron doesn't offer for new nodes (Plugin::isOffered()): which ones, their project nodes, the
// documentation, and the versions, readers and writers that the lookups pick.
// The placeholder of a node of a plug-in that is installed, but not offered or left out by the scan, says why, with the
// GPU APIs that it needs (#2739), instead of "not installed".

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <ofxGPURender.h>
#include <ofxhPropertySuite.h>

#include <QtCore/QByteArray>
#include <QtCore/QFileInfo>
#include <QtCore/QString>
#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/GPURender.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/NodeGroup.h"
#include "Engine/DocumentationGroups.h"
#include "Engine/Node.h"
#include "Engine/OfxHost.h"
#include "Engine/PlaceholderNode.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/KnobTypes.h"
#include "Engine/Settings.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

// Tests/OfxTestPlugin/NatronTestPluginCPURenderSupport.cpp
#define kNatronTestPluginCPUFalseOnInstance "net.natron.test.CPUFalseOnInstance"
#define kNatronTestPluginCPUFalseOnInstanceGL "net.natron.test.CPUFalseOnInstanceGL"
#define kNatronTestPluginCPUFalseOnInstanceGLAttachFails "net.natron.test.CPUFalseOnInstanceGLAttachFails"

NATRON_NAMESPACE_USING

namespace {
// The property, as HostSupport declares it on every image effect descriptor (and so on every instance).
const OFX::Host::Property::PropSpec effectProps[] = {
    { kOfxImageEffectPropCPURenderSupported, OFX::Host::Property::eString, 1, false, "true" },
    OFX::Host::Property::propSpecEnd
};

PluginOpenGLRenderSupport
apply(PluginOpenGLRenderSupport openGLSupport,
      const char* cpuRenderSupported)
{
    OFX::Host::Property::Set props(effectProps);

    if (cpuRenderSupported) {
        props.setStringProperty(kOfxImageEffectPropCPURenderSupported, cpuRenderSupported);
    }

    return NATRON_NAMESPACE::OfxHost::applyCPURenderSupport(openGLSupport, props);
}

// CPU "false", and only the GPU API that Natron doesn't build on this OS: never offered, on any host
const char* const kGPUApisOtherOSOnly = "net.natron.test.GPUApisOtherOSOnly";
// that API
#ifdef __APPLE__
const char* const kOtherOSApi = "CUDA";
#else
const char* const kOtherOSApi = "Metal";
#endif

Plugin*
pluginOf(const char* pluginID,
         int majorVersion = -1)
{
    try {
        return appPTR->getPluginBinary(QString::fromUtf8(pluginID), majorVersion, -1, false);
    } catch (const std::exception&) {
        return 0;
    }
}

// every version of pluginID but except (the shared plug-ins may have other versions of the test plug-ins' IDs)
std::vector<Plugin*>
versionsOf(const char* pluginID,
           const Plugin* except = 0)
{
    std::vector<Plugin*> versions;
    const PluginsMap& plugins = appPTR->getPluginsList();
    PluginsMap::const_iterator found = plugins.find(pluginID);

    if ( found != plugins.end() ) {
        for (Plugin * plugin : found->second) {
            if (plugin != except) {
                versions.push_back(plugin);
            }
        }
    }

    return versions;
}

// Marks plug-ins as not offered for the scope (as a re-probe does), and restores them
class NotOfferedScope
{
public:
    NotOfferedScope() = default;
    NotOfferedScope(const NotOfferedScope&) = delete;
    NotOfferedScope& operator=(const NotOfferedScope&) = delete;

    ~NotOfferedScope()
    {
        for (Plugin * plugin : _plugins) {
            plugin->setOffered(true, std::string());
        }
    }

    void add(Plugin* plugin)
    {
        if ( plugin && plugin->setOffered(false, "not offered by the test") ) {
            _plugins.push_back(plugin);
        }
    }

    void add(const std::vector<Plugin*>& plugins)
    {
        for (Plugin * plugin : plugins) {
            add(plugin);
        }
    }

private:
    std::vector<Plugin*> _plugins;
};
}

// The default ("true", what every plug-in written before OFX 1.5.1 gets) changes nothing.
TEST(OfxCPURenderSupport, Default)
{
    EXPECT_EQ( ePluginOpenGLRenderSupportNone, apply(ePluginOpenGLRenderSupportNone, NULL) );
    EXPECT_EQ( ePluginOpenGLRenderSupportYes, apply(ePluginOpenGLRenderSupportYes, NULL) );
    EXPECT_EQ( ePluginOpenGLRenderSupportNeeded, apply(ePluginOpenGLRenderSupportNeeded, NULL) );
    EXPECT_EQ( ePluginOpenGLRenderSupportYes, apply(ePluginOpenGLRenderSupportYes, "true") );
}

TEST(OfxCPURenderSupport, NoCPURender)
{
    // OpenGL is the only way left
    EXPECT_EQ( ePluginOpenGLRenderSupportNeeded, apply(ePluginOpenGLRenderSupportYes, "false") );
    EXPECT_EQ( ePluginOpenGLRenderSupportNeeded, apply(ePluginOpenGLRenderSupportNeeded, "false") );
    // no OpenGL either (e.g. a CUDA-, Metal- or OpenCL-only plug-in): Natron has no GPU API to offer
    EXPECT_EQ( ePluginOpenGLRenderSupportNone, apply(ePluginOpenGLRenderSupportNone, "false") );
}

// Natron offers a test plug-in that can't render on the CPU (OfxHost::canOfferPlugin(), the rule of HostSupport's plug-in
// scan, ImageEffect::canRenderOnHost())
// (kOfxImageEffectPropCPURenderSupported "false", or OpenGL "needed") if, and only if, the host descriptor supports
// one of its GPU APIs: the rule that lets the GPU tests skip such a plug-in instead of failing
// (NatronTestPlugin::requireGPUOnlyTestPlugin()). The ones that can render on the CPU are always offered. Tests checks
// it with the machine's devices, TestsOpenGLSoftware with a software OpenGL renderer, TestsCUDAFake with the fake CUDA
// driver. The plug-ins that are not offered are registered all the same (a re-probe may offer them:
// CUDARender.ReprobeChangesThePluginsOffered).
TEST(OfxCPURenderSupport, ScanOffersGPUOnlyPluginsWithTheirAPIs)
{
    if ( !NatronTestPlugin::requireTestPlugins({ "net.natron.test.GPUApis", kNatronTestPluginGPURenderFailed }) ) {
        return;
    }
    const bool openGL = NatronTestPlugin::hostSupportsAnyGPUApi({ kOfxImageEffectPropOpenGLRenderSupported });
    const bool buffers = NatronTestPlugin::hostSupportsAnyGPUApi({ kNatronTestGPUApisBufferProps });
    const bool cuda = NatronTestPlugin::hostSupportsAnyGPUApi({ kOfxImageEffectPropCudaRenderSupported });
    const struct
    {
        const char* id;
        bool offered;
    } plugins[] = {
        // OpenGL "true" and CPU "false"
        { kNatronTestPluginGPUOnlyRenderFailed, openGL },
        { kNatronTestPluginGLOnlyErrMemory, openGL },
        { kNatronTestPluginGLOnlyTextureFailed, openGL },
        // OpenGL "needed"
        { "net.natron.test.GLDrawNeeded", openGL },
        { "net.natron.test.GLAttachFailedNeeded", openGL },
        { "net.natron.test.GLAttachFailedNeededCPU", openGL },
        // CPU "false", with OpenGL and the buffer APIs, or the buffer APIs only
        { "net.natron.test.GPUApisNoCPU", openGL || buffers },
        { "net.natron.test.GPUApisNoCPUNoGL", buffers },
        { "net.natron.test.GPUApisNoCPUTiles", buffers },
        // CPU "false", CUDA only (it declares it only where Natron has CUDA: Linux and Windows)
        { "net.natron.test.GPUApisCUDAOnly", cuda },
        // CPU "false", only the buffer API that Natron doesn't build on this OS
        { kGPUApisOtherOSOnly, false },
    };
    for (const auto& p : plugins) {
        EXPECT_EQ( p.offered, NatronTestPlugin::isAvailable(p.id) ) << p.id << " (host OpenGL " << openGL
                                                                    << ", buffer APIs " << buffers << ")";
        const Plugin* plugin = appPTR->getPluginBinary(QString::fromUtf8(p.id), -1, -1, false);
        EXPECT_TRUE(plugin) << p.id << " is registered";
        if (plugin) {
            EXPECT_EQ( p.offered, plugin->getIsUserCreatable() ) << p.id << " is in the plug-in menus";
            EXPECT_EQ( p.offered, NatronTest::notOfferedReason(*plugin).empty() ) << p.id << ": " << NatronTest::notOfferedReason(*plugin);
        }
    }
}

// A project (.ntp or Python) that has a node of a plug-in that Natron doesn't offer (here one that can't render on the
// CPU and declares only a GPU API that Natron doesn't build on this OS) loads it as the real node, not a placeholder, with no missing
// plug-in. The node is disabled from the load on, with an error message that says why, before any render (#2800): it
// passes its input through (it has none here: it renders nothing), and it never renders on the CPU ("a host SHOULD
// render a plug-in that sets this property to "false" only with a GPU API that the plug-in supports, never with images
// in CPU memory", ofxGPURender.h). It failed to render instead, with its message set by the failed render only.
// Outside a load, it gets no new node, and a placeholder for one (a pasted Group's child) says why; the documentation
// still makes its node, out of the project, as DocumentationGroups lists it.
TEST(OfxCPURenderSupport, ProjectNodeOfAPluginNotOfferedIsDisabled)
{
    if ( !NatronTestPlugin::requireTestPlugins({ "net.natron.test.GPUApis" }) ) {
        return;
    }
    const Plugin* plugin = pluginOf(kGPUApisOtherOSOnly);
    ASSERT_TRUE(plugin) << kGPUApisOtherOSOnly << " is registered";
    ASSERT_FALSE( plugin->isOffered() );
    {
        // the GPU API that it needs, rather than its properties (#2739)
        const std::string reason = PlaceholderNode::getMissingPluginReason(kGPUApisOtherOSOnly, 1, 0).toStdString();
        EXPECT_NE( std::string::npos, reason.find("is not offered on this host: it can't render on the CPU, and it needs " + std::string(kOtherOSApi) + ",") )
                << reason;
    }

    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    NatronTest::ProjectResetScope resetProject;

    // no new node in the project
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    NodePtr refused = NatronTest::createNode(kGPUApisOtherOSOnly);
    std::string output = testing::internal::GetCapturedStdout();
    output += testing::internal::GetCapturedStderr();
    EXPECT_FALSE(refused) << "no new node";
    EXPECT_NE( std::string::npos, output.find("Cannot create a node of") ) << output;

    // the documentation's node, out of the project (AppInstance::exportDocs(), DocumentationManager)
    EXPECT_TRUE( DocumentationGroups::isDocumented(plugin) );
    {
        CreateNodeArgs args( kGPUApisOtherOSOnly, NodeCollectionPtr() );
        args.setProperty(kCreateNodeArgsPropNoNodeGUI, true);
        args.setProperty(kCreateNodeArgsPropOutOfProject, true);
        args.setProperty(kCreateNodeArgsPropSilent, true);
        NodePtr doc = app->createNode(args);
        EXPECT_TRUE(doc) << "the documentation makes the page that it lists";
        if (doc) {
            doc->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        }
    }

    // a project with a node of GPUApis, which becomes one of the plug-in that is not offered, saved as .ntp and in
    // Python format (whose script creates the node with app.createNode(), see AppInstance::createNodeInternal())
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    for (const ProjectFileFormatEnum format : { eProjectFileFormatText, eProjectFileFormatPython }) {
        const bool python = (format == eProjectFileFormatPython);
        SCOPED_TRACE(python ? "Python project" : ".ntp project");
        const QString name = QString::fromUtf8(python ? "notoffered.py" : "notoffered.ntp");
        {
            NodePtr node = NatronTest::createNode("net.natron.test.GPUApis");
            ASSERT_TRUE(node);
            node->setScriptName("NotOffered");
            QString savedPath;
            ASSERT_TRUE( project->saveProject(dir, name, &savedPath, format) );
        }
        const QByteArray idTag = python ? QByteArray("\"net.natron.test.GPUApis\"") :
                                 QByteArray("<Plugin_id>net.natron.test.GPUApis</Plugin_id>");
        const QByteArray otherTag = python ? QByteArray("\"") + kGPUApisOtherOSOnly + "\"" :
                                    QByteArray("<Plugin_id>") + kGPUApisOtherOSOnly + "</Plugin_id>";
        QByteArray contents = NatronTest::readFile(dir + name);
        const int id = contents.indexOf(idTag);
        ASSERT_GE(id, 0) << contents.constData();
        contents.replace(id, idTag.size(), otherTag);
        ASSERT_EQ( -1, contents.indexOf(idTag) ) << "one node";
        ASSERT_TRUE( NatronTest::writeFile(dir + name, contents) );
        project->resetProject();

        testing::internal::CaptureStdout();
        testing::internal::CaptureStderr();
        // no placeholder allowed: the plug-in isn't missing
        const bool loaded = project->loadProject(dir, name, false, true, eMissingPluginsActionFail);
        output = testing::internal::GetCapturedStdout();
        output += testing::internal::GetCapturedStderr();
        ASSERT_TRUE(loaded) << output;
        EXPECT_EQ( std::string::npos, output.find("Cannot create a node of") ) << output;
        NodePtr node = project->getNodeByName("NotOffered");
        ASSERT_TRUE(node) << output;
        EXPECT_FALSE( dynamic_cast<PlaceholderNode*>( node->getEffectInstance().get() ) ) << "the real node";
        EXPECT_EQ( std::string(kGPUApisOtherOSOnly), node->getPluginID() );
        EXPECT_TRUE( node->isNodeDisabled() );
        QString message;
        int type = 0;
        node->getPersistentMessage(&message, &type, false);
        EXPECT_EQ( (int)eMessageTypeError, type );
        EXPECT_NE( std::string::npos, message.toStdString().find("This node is disabled, and passes its input through: the plug-in ") ) << message.toStdString();
        EXPECT_NE( std::string::npos, message.toStdString().find("is not offered on this host: it can't render on the CPU, and it needs " + std::string(kOtherOSApi) + ",") )
                << message.toStdString();

        const int cpuRenders = NatronTestPlugin::counter("GPUApisOtherOSOnly.CPU");
        testing::internal::CaptureStdout();
        const bool rendered = bool( NatronTestPlugin::renderFrame(node, 1.) );
        output = testing::internal::GetCapturedStdout();
        EXPECT_FALSE(rendered) << "disabled, with no input";
        EXPECT_EQ( std::string::npos, output.find("cannot render on the CPU") ) << output;
        EXPECT_EQ( cpuRenders, NatronTestPlugin::counter("GPUApisOtherOSOnly.CPU") ) << "never on the CPU";
        node.reset();
        project->resetProject();
    }
}

// A node whose plug-in stops being offered (a re-probe that found no device for the GPU API that it needs; here the
// test marks it, and refreshes the node) is disabled, and passes its input through; when the plug-in is offered again
// (AppManager::refreshOfferedPlugins(), which a re-probe calls), it renders again, unless the user disabled it
// meanwhile, and its message is gone. The nodes downstream render the new output each time (the hash of the node
// changed, as for a change of its Disable parameter). Before #2800, its renders failed, with an error, until a device
// was found again.
TEST(OfxCPURenderSupport, NodeOfAPluginNoLongerOfferedIsDisabledUntilItIsOfferedAgain)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    Plugin* plugin = pluginOf(kNatronTestPluginGenerator);
    ASSERT_TRUE(plugin);
    ASSERT_TRUE( plugin->isOffered() );
    NatronTest::ProjectResetScope resetProject;
    NodePtr generator = NatronTest::createNode(kNatronTestPluginGenerator);
    NodePtr downstream = NatronTest::createNode(PLUGINID_NATRON_DOT);
    ASSERT_TRUE(generator && downstream);
    ASSERT_TRUE( downstream->connectInput(generator, 0) );
    ASSERT_TRUE( bool( NatronTestPlugin::renderFrame(downstream, 1.) ) );

    const auto messageOf = [](const NodePtr& node) {
        QString message;
        int type = 0;
        node->getPersistentMessage(&message, &type, false);

        return message.toStdString();
    };
    for (const bool userDisabled : { false, true }) {
        SCOPED_TRACE(userDisabled ? "disabled by the user meanwhile" : "enabled by the user");
        {
            NotOfferedScope notOffered;
            notOffered.add(plugin);
            ASSERT_FALSE( plugin->isOffered() );
            EXPECT_TRUE( generator->refreshPluginAvailability() );
            EXPECT_TRUE( generator->isPluginUnavailable() );
            EXPECT_TRUE( generator->isNodeDisabled() );
            EXPECT_NE( std::string::npos, messageOf(generator).find("is not offered on this host: not offered by the test") ) << messageOf(generator);
            EXPECT_FALSE( bool( NatronTestPlugin::renderFrame(downstream, 1.) ) ) << "the Generator passes its (missing) input through";
            if (userDisabled) {
                generator->setNodeDisabled(true);
            }
            // a re-probe: it can render on the CPU, it is offered again, and its nodes are refreshed
            appPTR->refreshOfferedPlugins();
            ASSERT_TRUE( plugin->isOffered() );
        }
        EXPECT_FALSE( generator->isPluginUnavailable() );
        EXPECT_EQ( std::string(), messageOf(generator) );
        EXPECT_EQ( userDisabled, generator->isNodeDisabled() );
        EXPECT_EQ( !userDisabled, bool( NatronTestPlugin::renderFrame(downstream, 1.) ) );
        EXPECT_FALSE( generator->refreshPluginAvailability() ) << "no change";
    }
}

// A node loaded while its plug-in is not offered passes its input through: it and the nodes downstream don't have
// the hashes that they have in a session where it renders, although the project saves the same knobs ages, so that
// they don't share cached images (the caches are restored from disk at start-up). A second load in the same state
// gives the same hashes (#2800).
TEST(OfxCPURenderSupport, NodeLoadedWhileItsPluginIsNotOfferedHasAnotherHash)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    Plugin* plugin = pluginOf(kNatronTestPluginGenerator);
    ASSERT_TRUE(plugin);
    ASSERT_TRUE( plugin->isOffered() );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    NatronTest::ProjectResetScope resetProject;
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("hash.ntp");
    {
        NodePtr generator = NatronTest::createNode(kNatronTestPluginGenerator);
        NodePtr downstream = NatronTest::createNode(PLUGINID_NATRON_DOT);
        ASSERT_TRUE(generator && downstream);
        generator->setScriptName("Generator");
        downstream->setScriptName("Downstream");
        ASSERT_TRUE( downstream->connectInput(generator, 0) );
        QString savedPath;
        ASSERT_TRUE( project->saveProject(dir, name, &savedPath, eProjectFileFormatText) );
    }
    // the hashes of the Generator and of the Dot after a load, with the plug-in offered or not
    const auto loadHashes = [&](bool offered) {
        std::pair<U64, U64> hashes(0, 0);
        project->resetProject();
        NotOfferedScope notOffered;
        if (!offered) {
            notOffered.add(plugin);
        }
        testing::internal::CaptureStdout();
        testing::internal::CaptureStderr();
        const bool loaded = project->loadProject(dir, name, false, true, eMissingPluginsActionFail);
        std::string output = testing::internal::GetCapturedStdout();
        output += testing::internal::GetCapturedStderr();
        EXPECT_TRUE(loaded) << output;
        NodePtr generator = project->getNodeByName("Generator");
        NodePtr downstream = project->getNodeByName("Downstream");
        EXPECT_TRUE(generator && downstream) << output;
        if (generator && downstream) {
            EXPECT_EQ( !offered, generator->isPluginUnavailable() );
            hashes = std::make_pair( generator->getHashValue(), downstream->getHashValue() );
        }
        project->resetProject();

        return hashes;
    };
    const std::pair<U64, U64> renders = loadHashes(true);
    const std::pair<U64, U64> unavailable = loadHashes(false);
    EXPECT_EQ( renders, loadHashes(true) ) << "the same hashes in the same state";
    EXPECT_EQ( unavailable, loadHashes(false) ) << "the same hashes in the same state";
    EXPECT_NE( renders.first, unavailable.first ) << "the Generator";
    EXPECT_NE( renders.second, unavailable.second ) << "the node downstream";
}

// The version that a node gets without a version (app.createNode("X"), a node shortcut) or with a major version that
// doesn't exist is an offered one: here ReadCDR 90.0 when 91.0 (and any other version) isn't offered. A major version that exists is kept,
// offered or not (a project's node).
TEST(OfxCPURenderSupport, NewNodesGetAnOfferedVersion)
{
    if ( !NatronTestPlugin::requireTestPlugins({ PLUGINID_OFX_READCDR }) ) {
        return;
    }
    Plugin* v90 = pluginOf(PLUGINID_OFX_READCDR, 90);
    Plugin* v91 = pluginOf(PLUGINID_OFX_READCDR, 91);
    ASSERT_TRUE(v90 && v91);
    ASSERT_EQ( 90, v90->getMajorVersion() );
    ASSERT_EQ( 91, v91->getMajorVersion() );
    EXPECT_EQ( v91, pluginOf(PLUGINID_OFX_READCDR) ) << "the highest version";

    NotOfferedScope notOffered;
    notOffered.add( versionsOf(PLUGINID_OFX_READCDR, v90) );
    EXPECT_EQ( v90, pluginOf(PLUGINID_OFX_READCDR) ) << "the highest offered version";
    EXPECT_EQ( v90, pluginOf(PLUGINID_OFX_READCDR, 95) ) << "no such major: the highest offered version";
    EXPECT_EQ( v90, pluginOf(PLUGINID_OFX_READCDR, 90) );
    EXPECT_EQ( v91, pluginOf(PLUGINID_OFX_READCDR, 91) ) << "the major version asked for, offered or not";
    notOffered.add(v90);
    EXPECT_EQ( v91, pluginOf(PLUGINID_OFX_READCDR) ) << "none is offered: the highest version";
}

// The readers and writers of a format (the Read and Write nodes' decoders and encoders) are the offered ones, which
// follow the re-probes: here ReadCDR and WritePFM, the only plug-ins of the "natrontestversion" files, when none of
// their versions is offered, and when one is (the maps of the formats are made at startup, with every reader and
// writer).
TEST(OfxCPURenderSupport, ReadersAndWritersAreTheOfferedOnes)
{
    if ( !NatronTestPlugin::requireTestPlugins({ PLUGINID_OFX_READCDR, PLUGINID_OFX_WRITEPFM }) ) {
        return;
    }
    const std::string format("natrontestversion");
    ASSERT_EQ( std::string(PLUGINID_OFX_READCDR), appPTR->getReaderPluginIDForFileType(format) );
    ASSERT_EQ( std::string(PLUGINID_OFX_WRITEPFM), appPTR->getWriterPluginIDForFileType(format) );
    {
        NotOfferedScope notOffered;
        notOffered.add( versionsOf( PLUGINID_OFX_READCDR, pluginOf(PLUGINID_OFX_READCDR, 90) ) );
        notOffered.add( versionsOf( PLUGINID_OFX_WRITEPFM, pluginOf(PLUGINID_OFX_WRITEPFM, 90) ) );
        EXPECT_EQ( std::string(PLUGINID_OFX_READCDR), appPTR->getReaderPluginIDForFileType(format) ) << "version 90 is offered";
        EXPECT_EQ( std::string(PLUGINID_OFX_WRITEPFM), appPTR->getWriterPluginIDForFileType(format) ) << "version 90 is offered";
        notOffered.add( pluginOf(PLUGINID_OFX_READCDR, 90) );
        notOffered.add( pluginOf(PLUGINID_OFX_WRITEPFM, 90) );
        EXPECT_EQ( std::string(), appPTR->getReaderPluginIDForFileType(format) );
        EXPECT_EQ( std::string(), appPTR->getWriterPluginIDForFileType(format) );
        IOPluginSetForFormat readers, writers;
        appPTR->getReadersForFormat(format, &readers);
        appPTR->getWritersForFormat(format, &writers);
        EXPECT_TRUE( readers.empty() );
        EXPECT_TRUE( writers.empty() );
    }
    EXPECT_EQ( std::string(PLUGINID_OFX_READCDR), appPTR->getReaderPluginIDForFileType(format) ) << "offered again";
    IOPluginSetForFormat readers;
    appPTR->getReadersForFormat(format, &readers);
    EXPECT_EQ( 1u, readers.size() );
}

// AppManager::findBestPluginVersion(), on the versions of its comment, (1,0) (1,2) (3,1) (3,4) (4,2), and (2,0) (2,1);
// AppManager::choosePluginVersion(), when some of them aren't offered: a new node gets an offered version, a project's
// node keeps its major version with its highest minor
TEST(PluginVersions, BestAndChosenVersion)
{
    const auto make = [](int major, int minor) {
        return std::unique_ptr<Plugin>( new Plugin( 0, QString(), QString::fromUtf8("net.natron.test.Versions"), QString::fromUtf8("Versions"),
                                                    QString(), QStringList(), QStringList(), 0, major, minor, false, false, false ) );
    };
    std::unique_ptr<Plugin> v10 = make(1, 0), v12 = make(1, 2), v31 = make(3, 1), v34 = make(3, 4), v42 = make(4, 2);
    PluginVersionsOrdered versions = { v10.get(), v12.get(), v31.get(), v34.get(), v42.get() };
    EXPECT_EQ( v12.get(), AppManager::findBestPluginVersion(versions, 1, false) );
    EXPECT_EQ( v34.get(), AppManager::findBestPluginVersion(versions, 2, false) ) << "the highest minor of the closest major above";
    EXPECT_EQ( v34.get(), AppManager::findBestPluginVersion(versions, 3, false) );
    EXPECT_EQ( v42.get(), AppManager::findBestPluginVersion(versions, 6, false) );
    EXPECT_EQ( v42.get(), AppManager::findBestPluginVersion(versions, -1, false) );
    EXPECT_EQ( v12.get(), AppManager::findBestPluginVersion(versions, 0, false) );
    std::unique_ptr<Plugin> v20 = make(2, 0), v21 = make(2, 1);
    EXPECT_EQ( v21.get(), AppManager::findBestPluginVersion(PluginVersionsOrdered{ v20.get(), v21.get() }, 0, false) );

    // (3,4) and (4,2) are not offered
    v34->setOffered(false, "not offered by the test");
    v42->setOffered(false, "not offered by the test");
    EXPECT_EQ( v31.get(), AppManager::findBestPluginVersion(versions, 2, true) );
    EXPECT_EQ( v31.get(), AppManager::findBestPluginVersion(versions, -1, true) );
    EXPECT_EQ( v31.get(), AppManager::choosePluginVersion(versions, -1, true) ) << "the highest offered version";
    EXPECT_EQ( v31.get(), AppManager::choosePluginVersion(versions, 3, true) ) << "a new node: the offered minor of the major";
    EXPECT_EQ( v34.get(), AppManager::choosePluginVersion(versions, 3, false) ) << "a project's node: the highest minor of its major";
    EXPECT_EQ( v42.get(), AppManager::choosePluginVersion(versions, 4, true) ) << "the major asked for, offered or not";
    EXPECT_EQ( v31.get(), AppManager::choosePluginVersion(versions, 6, true) ) << "no such major: the best offered version";
    EXPECT_EQ( v31.get(), AppManager::choosePluginVersion(versions, 2, false) );
    for (Plugin * p : versions) {
        p->setOffered(false, "not offered by the test");
    }
    EXPECT_EQ( nullptr, AppManager::findBestPluginVersion(versions, -1, true) );
    EXPECT_EQ( v42.get(), AppManager::choosePluginVersion(versions, -1, true) ) << "none is offered: the highest version";
    EXPECT_EQ( v34.get(), AppManager::choosePluginVersion(versions, 2, true) );
}

namespace {
// A PyPlug or a toolset of the tests (moduleName.py in dir, on the Python path, removed with the scope), whose
// createInstance() creates a node of kGPUApisOtherOSOnly; registered plug-ins can't be removed: the scope
// deactivates it
struct NotOfferedPyPlugScope
{
    Plugin* plugin = nullptr;
    std::string pathDir, moduleName;

    NotOfferedPyPlugScope(const QTemporaryDir& tmpDir,
                          const char* pyPlugID,
                          const char* label,
                          bool toolset)
    {
        const QString dir = tmpDir.path() + QLatin1Char('/');
        const QString module = QString::fromUtf8("NatronTest") + QString::fromUtf8(label);
        const std::string script = std::string("from NatronEngine import *\n"
                                               "def getPluginID():\n"
                                               "    return '") + pyPlugID + "'\n"
                                               "def getLabel():\n"
                                               "    return '" + label + "'\n"
                                               "def getVersion():\n"
                                               "    return 1\n"
                                               "def createInstance(app, group):\n"
                                               "    n = app.createNode('" + kGPUApisOtherOSOnly + "', -1, group if group else app)\n"
                                               "    if n:\n"
                                               "        n.setScriptName('" + label + "Node')\n";
        if ( !NatronTest::writeFile( dir + module + QString::fromUtf8(".py"), QByteArray( script.c_str() ) ) ) {
            ADD_FAILURE() << "cannot write the module";

            return;
        }
        std::string err, output;
        pathDir = tmpDir.path().toStdString();
        moduleName = module.toStdString();
        // importlib.invalidate_caches(): the module may be written in the same clock tick as the previous import from
        // this directory (the import system caches its listing)
        EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import importlib\nimportlib.invalidate_caches()\n"
                                                                                      "import sys\nsys.path.insert(0, r'" + pathDir + "')\n"
                                                                                      // imported, as AppManager::loadPythonGroups() does
                                                                                      "import " + moduleName + "\n", &err, &output) ) << err;
        plugin = appPTR->registerPlugin( dir, QStringList() << QString::fromUtf8("Other") << QString::fromUtf8("Test"),
                                         QString::fromUtf8(pyPlugID), QString::fromUtf8(label), QString(), QStringList(),
                                         false, false, 0, false, 1, 0, false, true ); // replaces that of a previous run
        if (plugin) {
            plugin->setPythonModule(dir + module);
            plugin->setToolsetScript(toolset);
        }
    }

    NotOfferedPyPlugScope(const NotOfferedPyPlugScope&) = delete;
    NotOfferedPyPlugScope& operator=(const NotOfferedPyPlugScope&) = delete;

    // a destructor must not throw (C.36, C.37)
    ~NotOfferedPyPlugScope()
    {
        if (plugin) {
            plugin->setActivated(false);
        }
        std::string err, output;
        if ( !pathDir.empty() &&
             !NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\n"
                                                                               "sys.path.remove(r'" + pathDir + "')\n"
                                                                               "sys.modules.pop('" + moduleName + "', None)\n", &err, &output) ) {
            ADD_FAILURE() << err;
        }
    }
};
} // anonymous namespace

// The nodes that a PyPlug's createInstance() creates keep their plug-in, offered or not, as a project's do; a
// toolset, and a script run as the command-line script or --onload (AppInstance::loadPythonScript()), get no new
// node of a plug-in that isn't offered, as any other Python creation.
TEST(OfxCPURenderSupport, PyPlugKeepsItsNodesButScriptsAndToolsetsAreRefused)
{
    if ( !NatronTestPlugin::requireTestPlugins({ "net.natron.test.GPUApis" }) ) {
        return;
    }
    const Plugin* notOffered = pluginOf(kGPUApisOtherOSOnly);
    ASSERT_TRUE(notOffered);
    ASSERT_FALSE( notOffered->isOffered() );
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    NatronTest::ProjectResetScope resetProject;
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );

    {
        NotOfferedPyPlugScope pyPlug(tmpDir, "net.natron.test.NotOfferedPyPlug", "NotOfferedPyPlug", false);
        ASSERT_TRUE(pyPlug.plugin);
        NatronTest::NodeScope nodes;
        testing::internal::CaptureStdout();
        testing::internal::CaptureStderr();
        NodePtr pyPlugNode = nodes.add( NatronTest::createNode("net.natron.test.NotOfferedPyPlug") );
        std::string output = testing::internal::GetCapturedStdout();
        output += testing::internal::GetCapturedStderr();
        ASSERT_TRUE(pyPlugNode) << output;
        NodeGroup* group = pyPlugNode->isEffectGroup();
        ASSERT_TRUE(group);
        NodePtr inner = group->getNodeByName("NotOfferedPyPlugNode");
        ASSERT_TRUE(inner) << "the PyPlug keeps its node: " << output;
        EXPECT_EQ( std::string(kGPUApisOtherOSOnly), inner->getPluginID() );
    }
    {
        NotOfferedPyPlugScope toolset(tmpDir, "net.natron.test.NotOfferedToolset", "NotOfferedToolset", true);
        ASSERT_TRUE(toolset.plugin);
        testing::internal::CaptureStdout();
        testing::internal::CaptureStderr();
        NatronTest::createNode("net.natron.test.NotOfferedToolset");
        std::string output = testing::internal::GetCapturedStdout();
        output += testing::internal::GetCapturedStderr();
        EXPECT_FALSE( project->getNodeByName("NotOfferedToolsetNode") ) << "a toolset makes no new node of it";
        EXPECT_NE( std::string::npos, output.find("Cannot create a node of") ) << output;
    }
    {
        const QString path = tmpDir.path() + QString::fromUtf8("/NatronTestNotOfferedScript.py");
        const std::string script = std::string("def createInstance(app, group):\n"
                                               "    n = app.createNode('") + kGPUApisOtherOSOnly + "')\n"
                                               "    if n:\n"
                                               "        n.setScriptName('NotOfferedScriptNode')\n";
        ASSERT_TRUE( NatronTest::writeFile( path, QByteArray( script.c_str() ) ) );
        // The import system caches the directory listing, which a file written in the same clock tick as the previous
        // import from this directory (the toolset's, above) may not be in: the import of the script then fails. It
        // failed on Windows, whose file times follow a clock tick of about 16 ms.
        std::string err, out;
        ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import importlib\nimportlib.invalidate_caches()\n", &err, 0) ) << err;
        testing::internal::CaptureStdout();
        testing::internal::CaptureStderr();
        const bool loaded = app->loadPythonScript( QFileInfo(path) );
        std::string output = testing::internal::GetCapturedStdout();
        output += testing::internal::GetCapturedStderr();
        EXPECT_TRUE(loaded) << output;
        EXPECT_FALSE( project->getNodeByName("NotOfferedScriptNode") ) << "a script makes no new node of it";
        EXPECT_NE( std::string::npos, output.find("Cannot create a node of") ) << output;
        EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\n"
                                                                                      "while r'" + tmpDir.path().toStdString() + "' in sys.path:\n"
                                                                                      "    sys.path.remove(r'" + tmpDir.path().toStdString() + "')\n"
                                                                                      "sys.modules.pop('NatronTestNotOfferedScript', None)\n", &err, &out) ) << err;
    }
    project->resetProject();
}

namespace {
// The premise of the tests below: the descriptor of node's plug-in can render on the CPU, its instance can't.
void
checkCPUFalseOnInstanceOnly(const NodePtr& node)
{
    EXPECT_TRUE( node->getPlugin()->isCPURenderSupported() ) << "the descriptor says CPU \"true\"";
    EXPECT_FALSE( node->getEffectInstance()->canRenderOnCPU() ) << "the instance says CPU \"false\"";
}

// Render a frame of node (of a plug-in of NatronTestPluginCPURenderSupport.cpp named name), and check that the
// render failed without calling the plug-in, and printed a message that contains expectedMessage and the node's
// label (in background mode, the persistent message goes to stdout). Destroys the node.
void
checkDoesNotRender(const NodePtr& node,
                   const std::string& name,
                   const std::string& expectedMessage)
{
    const int renders = NatronTestPlugin::counter(name + ".renders");
    testing::internal::CaptureStdout();
    const ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
    const std::string output = testing::internal::GetCapturedStdout();
    EXPECT_FALSE( bool(image) ) << "the plug-in was rendered on the CPU";
    EXPECT_EQ( renders, NatronTestPlugin::counter(name + ".renders") );
    EXPECT_NE( std::string::npos, output.find(expectedMessage) ) << output;
    EXPECT_NE( std::string::npos, output.find( node->getLabel() ) ) << output;

    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// Create a node of CPUFalseOnInstanceGL, which needs OpenGL (its instance's CPU "false" with OpenGL "true") while
// every switch allows OpenGL (OpenGL rendering is enabled in the Preferences).
NodePtr
createCPUFalseOnInstanceGLNode(const char* pluginID = kNatronTestPluginCPUFalseOnInstanceGL)
{
    NodePtr node = NatronTest::createNode(pluginID);
    if (node) {
        checkCPUFalseOnInstanceOnly(node);
        EXPECT_EQ( ePluginOpenGLRenderSupportNeeded, node->getCurrentOpenGLRenderSupport() );
    }

    return node;
}

const char kNoGPUApiMessage[] = "cannot render on the CPU, and none of the GPU APIs it supports can render in this build.";
const char kOpenGLDisabledMessage[] = "cannot render on the CPU, and OpenGL rendering is disabled or not available for it";
} // anonymous namespace

// kOfxImageEffectPropCPURenderSupported "false" set by the instance only, with OpenGL "false": the plug-in's descriptor
// can render on the CPU, so the render must check the instance (EffectInstance::canRenderOnCPU()).
TEST(OfxCPURenderSupport, NoCPUOnInstanceDoesNotRender)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginCPUFalseOnInstance }) ) {
        return;
    }
    NodePtr node = NatronTest::createNode(kNatronTestPluginCPUFalseOnInstance);
    ASSERT_TRUE( bool(node) );
    checkCPUFalseOnInstanceOnly(node);
    EXPECT_EQ( ePluginOpenGLRenderSupportNone, node->getCurrentOpenGLRenderSupport() );
    checkDoesNotRender(node, "CPUFalseOnInstance", kNoGPUApiMessage);
}

// The same, with OpenGL "true" and not in the GPU API order of Preferences > GPU Rendering, or GPU rendering disabled there,
// NatronRenderer's default (or not available): its node says so. No OpenGL renderer needed. Where OpenGL isn't available and
// another GPU API is (the fake CUDA driver of TestsCUDAFake, Metal, OpenCL), the project allows GPU rendering
// (Project::isGPURenderingEnabledInProject()) and the instance "needs" OpenGL (OfxHost::applyCPURenderSupport()): its
// render failed without a message, as if all the OpenGL contexts were taken.
TEST(OfxCPURenderSupport, NoCPUOnInstancePreferencesOpenGLDisabledDoesNotRender)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginCPUFalseOnInstanceGL }) ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering disabler(Settings::eEnableOpenGLDisabled);
    std::unique_ptr<NatronTest::ScopedGPURendering> otherApi;
    for (GPUApi api : { GPUApi::CUDA, GPUApi::Metal, GPUApi::OpenCL }) {
        const GPUApiBackend* backend = appPTR->getGPUBackend(api);
        if ( backend && backend->hasUsableDevice() ) {
            otherApi.reset( new NatronTest::ScopedGPURendering(Settings::eEnableOpenGLEnabled, api) );
            break;
        }
    }
    NodePtr node = NatronTest::createNode(kNatronTestPluginCPUFalseOnInstanceGL);
    ASSERT_TRUE( bool(node) );
    checkCPUFalseOnInstanceOnly(node);
    EXPECT_EQ( ePluginOpenGLRenderSupportNone, node->getCurrentOpenGLRenderSupport() );
    const bool available = appPTR->hasOpenGLForRequirements(eOpenGLRequirementsTypeRendering);
    // (where OpenGL isn't available, to add it would not help)
    checkDoesNotRender(node, "CPUFalseOnInstanceGL", available ?
                       "cannot render on the CPU, and the GPU API Order of Preferences > GPU Rendering has no GPU API that it supports: add OpenGL." :
                       "needs OpenGL rendering, which is not available: ");

    // OpenGL in the order, and GPU rendering disabled, or OpenGL not available
    KnobChoicePtr gpuRendering = std::dynamic_pointer_cast<KnobChoice>( appPTR->getCurrentSettings()->getKnobByName("enableGPURendering") );
    KnobStringPtr order = std::dynamic_pointer_cast<KnobString>( appPTR->getCurrentSettings()->getKnobByName(kGPUApiOrderKnobName) );
    ASSERT_TRUE(gpuRendering && order);
    order->setValue( GPUApiList::defaultList() );
    gpuRendering->setValue( available ? (int)Settings::eEnableOpenGLDisabled : (int)Settings::eEnableOpenGLEnabled );
    node = NatronTest::createNode(kNatronTestPluginCPUFalseOnInstanceGL);
    ASSERT_TRUE( bool(node) );
    EXPECT_EQ( (!available && otherApi) ? ePluginOpenGLRenderSupportNeeded : ePluginOpenGLRenderSupportNone, node->getCurrentOpenGLRenderSupport() );
    // Node::getOpenGLRenderUnavailableMessage()
    const char* expected = available ? "needs OpenGL rendering, which is disabled: see Preferences > GPU Rendering" :
                           "needs OpenGL rendering, which is not available: ";
    checkDoesNotRender(node, "CPUFalseOnInstanceGL", expected);
}

// The same, with OpenGL disabled on the node (its "GPU Rendering" parameter): it doesn't render on the CPU instead.
// (With OpenGL rendering enabled in the Preferences, so that the node's parameter is the only reason.)
TEST(OfxCPURenderSupport, NoCPUOnInstanceOpenGLDisabledDoesNotRender)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginCPUFalseOnInstanceGL }) || !NatronTest::requireOpenGLRendering() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler(Settings::eEnableOpenGLEnabled);
    NodePtr node = createCPUFalseOnInstanceGLNode();
    ASSERT_TRUE( bool(node) );
    KnobChoicePtr gpuRendering = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("enableGPURendering") );
    ASSERT_TRUE( bool(gpuRendering) );
    gpuRendering->setValue(1); // Disabled
    EXPECT_EQ( ePluginOpenGLRenderSupportNone, node->getCurrentOpenGLRenderSupport() );
    checkDoesNotRender(node, "CPUFalseOnInstanceGL", kOpenGLDisabledMessage);
}

// The same, with OpenGL disabled for the project (Project Settings > GPU Rendering) instead of the node.
TEST(OfxCPURenderSupport, NoCPUOnInstanceProjectOpenGLDisabledDoesNotRender)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginCPUFalseOnInstanceGL }) || !NatronTest::requireOpenGLRendering() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler(Settings::eEnableOpenGLEnabled);
    NodePtr node = createCPUFalseOnInstanceGLNode();
    ASSERT_TRUE( bool(node) );
    KnobChoicePtr gpuRendering = std::dynamic_pointer_cast<KnobChoice>( node->getApp()->getProject()->getKnobByName("gpuRendering") );
    ASSERT_TRUE( bool(gpuRendering) );
    struct ProjectGPURenderingRestorer
    {
        KnobChoicePtr knob;
        int value;
        ~ProjectGPURenderingRestorer() { knob->setValue(value); }
    } restorer = { gpuRendering, gpuRendering->getValue() };
    gpuRendering->setValue(1); // Disabled
    EXPECT_EQ( ePluginOpenGLRenderSupportNone, node->getCurrentOpenGLRenderSupport() );
    checkDoesNotRender(node, "CPUFalseOnInstanceGL", kOpenGLDisabledMessage);
}

// The same, with OpenGL removed from the GPU API order of the plug-in (Preferences > Plug-ins) after the node was
// created: the render reads it each time, no restart.
TEST(OfxCPURenderSupport, NoCPUOnInstancePluginOpenGLDisabledDoesNotRender)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginCPUFalseOnInstanceGL }) || !NatronTest::requireOpenGLRendering() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler(Settings::eEnableOpenGLEnabled);
    NodePtr node = createCPUFalseOnInstanceGLNode();
    ASSERT_TRUE( bool(node) );
    NatronTest::ScopedPluginGPUApi off(kNatronTestPluginCPUFalseOnInstanceGL, GPUApi::OpenGL, false);
    EXPECT_EQ( ePluginOpenGLRenderSupportNone, node->getCurrentOpenGLRenderSupport() );
    // (Node::getGPUApisNotInOrderMessage())
    checkDoesNotRender(node, "CPUFalseOnInstanceGL", "cannot render on the CPU, and the GPU API order of the plug-in (Preferences > Plug-ins) has no GPU API that it supports: add OpenGL.");
}

// The same, with OpenGL below the CPU in the GPU API order: it renders with OpenGL, as the CPU, which only its instance
// refuses, is skipped.
TEST(OfxCPURenderSupport, NoCPUOnInstanceOpenGLBelowTheCPURenders)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginCPUFalseOnInstanceGL }) || !NatronTest::requireOpenGLRendering() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler(Settings::eEnableOpenGLEnabled);
    NodePtr node = createCPUFalseOnInstanceGLNode();
    ASSERT_TRUE( bool(node) );
    KnobStringPtr order = std::dynamic_pointer_cast<KnobString>( node->getKnobByName(kGPUApiOrderKnobName) );
    ASSERT_TRUE( bool(order) );
    order->setValue("CPU,OpenGL");
    EXPECT_EQ( ePluginOpenGLRenderSupportNeeded, node->getCurrentOpenGLRenderSupport() );
    EXPECT_TRUE( bool( NatronTestPlugin::renderFrame(node, 1.) ) );
    EXPECT_FALSE( node->hasPersistentMessage() );
}

// The same, whose OpenGL context fails to attach: the render fails without calling the plug-in, says so, and says so
// again in the next render, after its message was cleared (the node no longer tries OpenGL then, and can't render on
// the CPU either).
TEST(OfxCPURenderSupport, NoCPUOnInstanceOpenGLAttachFailedDoesNotRender)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginCPUFalseOnInstanceGLAttachFails }) || !NatronTest::requireOpenGLRendering() ) {
        return;
    }
    NatronTest::ScopedOpenGLRendering enabler(Settings::eEnableOpenGLEnabled);
    NodePtr node = createCPUFalseOnInstanceGLNode(kNatronTestPluginCPUFalseOnInstanceGLAttachFails);
    ASSERT_TRUE( bool(node) );
    const char kAttachFailedMessage[] = "needs OpenGL rendering, but it failed to attach the OpenGL context.";
    const int attach = NatronTestPlugin::counter("CPUFalseOnInstanceGLAttachFails.attach");
    const int renders = NatronTestPlugin::counter("CPUFalseOnInstanceGLAttachFails.renders");
    const NatronTest::ScopedGPURenderLog log;
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    EXPECT_FALSE( bool( NatronTestPlugin::renderFrame(node, 1.) ) );
    const std::string err = testing::internal::GetCapturedStderr();
    const std::string output = testing::internal::GetCapturedStdout();
    // (NATRON_GPU_RENDER_LOG=1)
    EXPECT_NE( std::string::npos, err.find("OpenGL render failed: " + node->getScriptName_mt_safe() +
                                           " frame 1, next: none (this plug-in cannot render on the CPU)\n") ) << err;
    EXPECT_EQ( attach + 1, NatronTestPlugin::counter("CPUFalseOnInstanceGLAttachFails.attach") );
    EXPECT_EQ( renders, NatronTestPlugin::counter("CPUFalseOnInstanceGLAttachFails.renders") );
    EXPECT_NE( std::string::npos, output.find(kAttachFailedMessage) ) << output;
    EXPECT_EQ( ePluginOpenGLRenderSupportNone, node->getCurrentOpenGLRenderSupport() );

    node->clearPersistentMessage(false /*recurse*/);
    checkDoesNotRender(node, "CPUFalseOnInstanceGLAttachFails", kAttachFailedMessage);
    EXPECT_EQ( attach + 1, NatronTestPlugin::counter("CPUFalseOnInstanceGLAttachFails.attach") ) << "OpenGL is not tried again";
}

// Regression test for #2739 (https://github.com/NatronGitHub/Natron/issues/2739): the placeholder of a node of a plug-in
// that the scan left out (here one that refuses to be described, as a plug-in that needs a GPU API that the host lacks
// may do) said "is not installed". It says that the plug-in is installed, with its version (also for a project of
// another major version), why it is not loaded, and the GPU APIs of this build that this host has no device of (not
// those that this build doesn't have). A plug-in that is not installed keeps "not installed".
TEST(OfxCPURenderSupport, PlaceholderOfAPluginLeftOutSaysWhy)
{
    const char* const describeRefused = "net.natron.test.GPUApisDescribeRefused";
    if ( !NatronTestPlugin::requireTestPlugins({ "net.natron.test.GPUApis" }) ) {
        return;
    }
    EXPECT_FALSE( pluginOf(describeRefused) ) << describeRefused << " is left out by the scan";
    // the APIs that the message names
    std::string missing;
    for (GPUApi api : gpuApis()) {
        const GPUApiBackend* backend = appPTR->getGPUBackend(api);
        const bool lacks = (api == GPUApi::OpenGL) ? !appPTR->hasOpenGLForRequirements(eOpenGLRequirementsTypeRendering) :
                           ( backend && !backend->hasUsableDevice() );
        if (lacks) {
            missing += std::string( missing.empty() ? "" : ", " ) + gpuApiName(api);
        }
    }
    // the saved version, and another major version of it
    for (int major : { 1, 2 }) {
        const std::string reason = PlaceholderNode::getMissingPluginReason(describeRefused, major, 0).toStdString();
        EXPECT_NE( std::string::npos, reason.find("version 1.0 is installed, but it is not loaded: it refused to load on this host") )
                << reason;
        EXPECT_EQ( std::string::npos, reason.find("not installed") ) << reason;
        EXPECT_EQ( std::string::npos, reason.find(kOtherOSApi) ) << "this build has no " << kOtherOSApi << ": " << reason;
        EXPECT_EQ( missing.empty(), reason.find("it may need ") == std::string::npos ) << "this host lacks: " << missing << "; " << reason;
    }

    const std::string notInstalled = PlaceholderNode::getMissingPluginReason("net.natron.test.NoSuchPlugin", 1, 0).toStdString();
    EXPECT_NE( std::string::npos, notInstalled.find("is not installed") ) << notInstalled;
}
