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

// Pasted nodes and the nodes of a new PyPlug instance are created and connected as one node tree
// (CreatingNodeTreeFlag_RAII), during which the hashes are not computed after each connection. They were not computed
// when the tree was complete either (#1847): a node kept the hash it had before its inputs were connected, so that
// after a disconnection its hash didn't change, and the images cached while it was connected were used.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <string>

#include <gtest/gtest.h>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/Format.h"
#include "Engine/ImageKey.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
bool
canRunTest()
{
    return NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginMultiPAR });
}

// A copy of node made from its serialization, as NodeGraphPrivate::pasteNode() makes it
NodePtr
pasteNode(const NodePtr& node)
{
    const NodeSerializationPtr serialization = std::make_shared<NodeSerialization>(node);
    AppInstancePtr app = node->getApp();
    CreateNodeArgs args( serialization->getPluginID(), app->getProject() );

    args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, serialization);
    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, serialization->getPluginMajorVersion(), 0);
    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, serialization->getPluginMinorVersion(), 1);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);

    return app->createNode(args);
}

// A region of definition, for the failure messages
std::string
toString(const RectD& rod)
{
    return "(" + std::to_string(rod.x1) + ", " + std::to_string(rod.y1) + ", " + std::to_string(rod.x2) + ", " +
           std::to_string(rod.y2) + ")";
}

// true if the image cache has an image of node at time 1, view 0, under hash (the key of a render of renderFrame()).
// A node without outputs caches its image only with its "forceCaching" parameter on (Node::shouldCacheOutput()).
bool
hasCachedImage(const NodePtr& node,
               U64 hash)
{
    for (bool frameVaryingOrAnimated : { false, true }) {
        std::list<ImagePtr> images;
        const ImageKey key(node.get(), hash, frameVaryingOrAnimated, 1., ViewIdx(0), 1.,
                           false /*draftMode*/, false /*fullScaleWithDownscaleInputs*/, false /*thumbnail*/);
        if ( appPTR->getImage(key, &images) && !images.empty() ) {
            return true;
        }
    }

    return false;
}

// Renders filter (whose forceCaching parameter is on), connected to generator, then disconnects it: its hash must
// change, so that the image cached while it was connected is not its image any more, and it must render nothing.
void
checkDisconnectionChangesHash(const NodePtr& generator,
                              const NodePtr& filter)
{
    ASSERT_EQ( generator, filter->getInput(0) );
    // connected, the filter has a region of definition, else the checks after the disconnection could not fail
    RectD connectedRoD;
    ASSERT_EQ( eStatusOK, NatronTestPlugin::regionOfDefinition(filter, filter->getHashValue(), 1., 0, &connectedRoD) );
    ASSERT_FALSE( connectedRoD.isNull() );
    EXPECT_TRUE( bool( NatronTestPlugin::renderFrame(filter, 1.) ) );
    const U64 connectedHash = filter->getHashValue();
    // the render cached its image, else the check of the cache after the disconnection could not fail
    ASSERT_TRUE( hasCachedImage(filter, connectedHash) ) << "the connected render cached no image";

    ASSERT_TRUE( Project::disconnectNodes(generator, filter) );
    EXPECT_NE( connectedHash, filter->getHashValue() ) << "the hash is the one the node had before its input was connected";
    // the image cached while the filter was connected is not found under its hash (#1847)
    EXPECT_FALSE( hasCachedImage( filter, filter->getHashValue() ) ) << "the image cached while the node was connected is its image (#1847)";
    // Without its Source, the filter has the project window as its region of definition, as a node with no input.
    // MultiPAR is a general-context effect with the default RoD, which for that context is "the union of the RoDs of
    // all the connected non optional input clips and the 'Source' input clip (if it exists and it is connected) at the
    // given time; if none is connected, then it is the project window" (ofxImageEffect.h,
    // kOfxImageEffectActionGetRegionOfDefinition). The project window is also the region of the generator unless it is
    // wide, so the region doesn't always show which hash was used. "Any clip that is not optional will always be
    // connected during a render action" (kOfxImageClipPropConnected): the render fails without calling the plug-in.
    RectD rod;
    const StatusEnum stat = NatronTestPlugin::regionOfDefinition(filter, filter->getHashValue(), 1., 0, &rod);
    EXPECT_EQ(eStatusOK, stat);
    Format format;
    filter->getApp()->getProject()->getProjectDefaultFormat(&format);
    EXPECT_EQ( RectD(format.x1, format.y1, format.x2, format.y2), rod ) << "the region of definition without its Source is " << toString(rod);
    const int rendersBefore = NatronTestPlugin::counter("MultiPAR.render");
    const bool rendered = bool( NatronTestPlugin::renderFrame(filter, 1.) );
    const int renders = NatronTestPlugin::counter("MultiPAR.render") - rendersBefore;
    EXPECT_FALSE(rendered) << ( (renders == 0) ? "the image cached while the node was connected was used (#1847)"
                                : "the filter rendered an image without its Source" );
    EXPECT_EQ(0, renders) << "the filter was rendered without its Source";
}
} // anon namespace

// Paste a Generator and a filter connected to it, as NodeGraphPrivate::pasteNodesInternal() does: the nodes are
// created from their serializations, then connected, as one node tree.
TEST(NodeTreeHash, PastedNodes)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("NodeTreeHash");
    NatronTest::NodeScope scope;
    AppInstancePtr app = appPTR->getTopLevelInstance();
    const NodePtr generator = scope.create(kNatronTestPluginGenerator);
    const NodePtr filter = scope.create(kNatronTestPluginMultiPAR);
    ASSERT_TRUE(generator && filter);
    // its image is cached (see checkDisconnectionChangesHash()): the pasted copy has it too
    const KnobBoolPtr forceCaching = std::dynamic_pointer_cast<KnobBool>( filter->getKnobByName("forceCaching") );
    ASSERT_TRUE(forceCaching);
    forceCaching->setValue(true);
    ASSERT_TRUE( smallProject.project->connectNodes(0, generator, filter) );

    NodePtr pastedGenerator, pastedFilter;
    {
        CreatingNodeTreeFlag_RAII createNodeTree(app);
        pastedGenerator = scope.add( pasteNode(generator) );
        pastedFilter = scope.add( pasteNode(filter) );
        ASSERT_TRUE(pastedGenerator && pastedFilter);
        ASSERT_TRUE( NodeCollection::connectNodes(0, pastedGenerator, pastedFilter) );
    }
    smallProject.project->forceComputeInputDependentDataOnAllTrees();

    checkDisconnectionChangesHash(pastedGenerator, pastedFilter);
}

// A PyPlug whose instance has a Generator and a filter connected to it: they are created and connected by
// createInstance(), as one node tree. The Generator is wide, so that the RoD of the connected filter is not the project
// window, the RoD of the disconnected one: the RoD that createInstance() asks for once the filter is connected is
// cached under the hash that the filter had before, and gets it again when it is disconnected; it must not be used
// then (#1847: the actions cache of the nodes of the tree is cleared when their hashes are computed).
TEST(NodeTreeHash, PyPlugInstance)
{
    if ( !canRunTest() ) {
        return;
    }
    const NatronTest::SmallProjectScope smallProject("NodeTreeHash");
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const char* const pyPlugID = "net.natron.test.NodeTreeHashPyPlug";
    const QString moduleName = QString::fromUtf8("NatronTestNodeTreeHashPyPlug");
    const std::string script = std::string("from NatronEngine import *\n"
                                           "def getPluginID():\n"
                                           "    return '") + pyPlugID + "'\n"
                               "def getLabel():\n"
                               "    return 'NodeTreeHashPyPlug'\n"
                               "def getVersion():\n"
                               "    return 1\n"
                               "def createInstance(app, group):\n"
                               "    gen = app.createNode('" kNatronTestPluginGenerator "', -1, group)\n"
                               "    gen.setScriptName('gen')\n"
                               "    gen.getParam('wide').set(True)\n"
                               "    f = app.createNode('" kNatronTestPluginMultiPAR "', -1, group)\n"
                               "    f.setScriptName('filter')\n"
                               // its image is cached (see checkDisconnectionChangesHash())
                               "    f.getParam('forceCaching').setValue(True)\n"
                               "    f.connectInput(0, gen)\n"
                               // cached under the hash of the filter before its input was connected
                               "    f.getRegionOfDefinition(1, 0)\n"
                               "    out = app.createNode('" + PLUGINID_NATRON_OUTPUT + "', -1, group)\n"
                               "    out.connectInput(0, f)\n";
    {
        QFile file( dir + moduleName + QString::fromUtf8(".py") );
        ASSERT_TRUE( file.open(QIODevice::WriteOnly | QIODevice::Truncate) );
        ASSERT_EQ( (qint64)script.size(), file.write( script.c_str(), (qint64)script.size() ) );
    }
    const std::string pathDir = tmpDir.path().toStdString();
    std::string err, output;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\nsys.path.insert(0, r'" + pathDir + "')\n", &err, &output) ) << err;
    Plugin* plugin = appPTR->registerPlugin( dir, QStringList() << QString::fromUtf8("Other") << QString::fromUtf8("Test"),
                                             QString::fromUtf8(pyPlugID), QString::fromUtf8("NodeTreeHashPyPlug"), QString(), QStringList(),
                                             false, false, 0, false, 1, 0, false, true ); // replaces that of a previous run
    ASSERT_TRUE(plugin);
    plugin->setPythonModule(dir + moduleName);

    {
        NatronTest::NodeScope scope;
        const NodePtr pyPlug = scope.add( NatronTest::createNode(pyPlugID) );
        ASSERT_TRUE( bool(pyPlug) );
        NodeGroup* group = pyPlug->isEffectGroup();
        ASSERT_TRUE(group);
        const NodePtr generator = group->getNodeByName("gen");
        const NodePtr filter = group->getNodeByName("filter");
        ASSERT_TRUE(generator && filter);

        // the RoD of the connected filter is not the project window, which checkDisconnectionChangesHash() requires
        // after the disconnection, else the RoD cached by createInstance() could not show there
        RectD connectedRoD;
        ASSERT_EQ( eStatusOK, NatronTestPlugin::regionOfDefinition(filter, filter->getHashValue(), 1., 0, &connectedRoD) );
        Format format;
        smallProject.project->getProjectDefaultFormat(&format);
        ASSERT_FALSE( RectD(format.x1, format.y1, format.x2, format.y2) == connectedRoD )
            << "the RoD of the filter connected to the wide Generator is the project window " << toString(connectedRoD);
        checkDisconnectionChangesHash(generator, filter);
    }

    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\n"
                                                                "sys.path.remove(r'" + pathDir + "')\n"
                                                                "sys.modules.pop('" + moduleName.toStdString() + "', None)\n", &err, &output) ) << err;
}
