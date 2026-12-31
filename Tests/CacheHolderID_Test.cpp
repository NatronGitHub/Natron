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

// Tests of the cache IDs of the nodes, which identify the owner of each cache entry:
// - #1848: the asynchronous removal of the cache entries of a destroyed node must not remove those of a node
//   created afterwards with the same name.
// - #1855: two live nodes never share a cache ID, in any group or project of the process, so that the cleanup of
//   one never removes the entries of the other; a project opened again keeps its cache IDs.
// - #2173: two projects opened one after the other (in one session or in two) don't share cache IDs either: the
//   entries that the disk cache and the viewer cache keep for one are not removed by the other, nor given to it.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <map>
#include <memory>
#include <string>
#include <utility>

#include <gtest/gtest.h>

#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CacheEntryHolder.h"
#include "Engine/CLArgs.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/FrameEntry.h"
#include "Engine/FrameKey.h"
#include "Engine/FrameParams.h"
#include "Engine/Image.h"
#include "Engine/ImageKey.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Project.h"
#include "Engine/TextureRect.h"
#include "Engine/ViewIdx.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// The owner of the cache entries of a destroyed node: the requests of the cleaner threads of the caches only
// carry the cache ID of their holder.
class DestroyedHolder
    : public CacheEntryHolder
{
public:
    explicit DestroyedHolder(const std::string& cacheID)
        : _cacheID(cacheID)
    {
    }

    virtual std::string getCacheID() const OVERRIDE FINAL
    {
        return _cacheID;
    }

private:
    std::string _cacheID;
};

ImageParamsPtr
makeImageParams()
{
    // In RAM, in both image caches: the cleanup only looks at the keys
    return Image::makeParams(RectD(0., 0., 16., 16.), 1., 0, false, ImagePlaneDesc::getRGBAComponents(), eImageBitDepthByte,
                             eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, eStorageModeRAM);
}

class CacheHolderID
    : public testing::Test
{
protected:
    virtual void TearDown() OVERRIDE
    {
        // Also when an assertion failed: the next tests must not see this node or its entries
        if (_node) {
            _node->destroyNode(true, false);
        }
        appPTR->waitForCacheThreads();
    }

    NodePtr _node;
};

// Creates in group a copy of the serialized node, and of the nodes in it, as NodeGraphPrivate::pasteNode() does for
// a paste, a duplicate or Ctrl+G (Group from selection)
NodePtr
pasteNode(const NodeSerializationPtr& serialization,
          const NodeCollectionPtr& group)
{
    CreateNodeArgs args(serialization->getPluginID(), group);
    args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, serialization);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
    NodePtr node = group->getApplication()->createNode(args);
    NodeGroupPtr isGroup = node ? std::dynamic_pointer_cast<NodeGroup>( node->getEffectInstance() ) : NodeGroupPtr();
    if (isGroup) {
        const std::list<NodeSerializationPtr>& children = serialization->getNodesCollection();
        for (std::list<NodeSerializationPtr>::const_iterator it = children.begin(); it != children.end(); ++it) {
            pasteNode(*it, isGroup);
        }
    }

    return node;
}

// The entries of a node in the disk cache and in the viewer cache, the two caches restored in the next session
struct PersistentEntries
{
    ImageKey imageKey;
    FrameKey frameKey;
    ImagePtr image;
    FrameEntryPtr texture;

    explicit PersistentEntries(const NodePtr& node)
        : imageKey( node.get(), node->getHashValue(), false, 0., ViewIdx(0), 1., false, false, false )
        , frameKey( node.get(), 1, node->getHashValue(), 1., 1., (int)eViewerColorSpaceSRGB, (int)eImageBitDepthByte,
                    (int)eDisplayChannelsRGB, ViewIdx(0), TextureRect(0, 0, 16, 16, 1, 1.), 0, "Input1",
                    ImagePlaneDesc::getRGBAComponents(), std::string(), false, false )
    {
    }

    // Puts the entries in the caches
    void create()
    {
        ASSERT_FALSE( appPTR->getImageOrCreate_diskCache(imageKey, makeImageParams(), &image) );
        ASSERT_TRUE( bool(image) );
        image->allocateMemory();
        const RectI bounds(0, 0, 16, 16);
        FrameParamsPtr params = std::make_shared<FrameParams>(bounds, (int)eImageBitDepthByte, bounds, ImagePtr());
        ASSERT_FALSE( appPTR->getTextureOrCreate(frameKey, params, NULL, &texture) );
        ASSERT_TRUE( bool(texture) );
        texture->allocateMemory();
    }

    // The entries that a lookup with these keys finds
    std::list<ImagePtr> images() const
    {
        std::list<ImagePtr> ret;
        appPTR->getImage_diskCache(imageKey, &ret);

        return ret;
    }

    std::list<FrameEntryPtr> textures() const
    {
        std::list<FrameEntryPtr> ret;
        appPTR->getTexture(frameKey, &ret);

        return ret;
    }
};

// A clock that stands still, as within one tick of the clock (about 15.6 ms on Windows), in the past: the creation
// times that the process gives afterwards stay those of the system clock
qint64
stillClock()
{
    return Q_INT64_C(1700000000000); // 2023-11-14
}

// Uses stillClock() for the creation times of the projects until it is destroyed
class StillClockScope
{
public:
    StillClockScope()
        : _previous( Project::setCreationClockForTesting(stillClock) )
    {
    }

    ~StillClockScope()
    {
        Project::setCreationClockForTesting(_previous);
    }

private:
    Project::CreationClock _previous;
};

// Each cache ID of the nodes of the projects, with the first node that has it: a failure names both nodes
void
expectUniqueCacheIDs(const std::list<ProjectPtr>& projects)
{
    std::map<std::string, std::string> owners;
    for (std::list<ProjectPtr>::const_iterator p = projects.begin(); p != projects.end(); ++p) {
        NodesList nodes;
        (*p)->getNodes_recursive(nodes, false);
        for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
            const std::string name = (*p)->getApp()->getAppIDString() + '.' + (*it)->getFullyQualifiedName();
            const std::pair<std::map<std::string, std::string>::iterator, bool> inserted =
                owners.insert( std::make_pair( (*it)->getCacheID(), name ) );
            EXPECT_TRUE(inserted.second) << "cache ID " << (*it)->getCacheID() << " of " << name << " and "
                                         << inserted.first->second;
        }
    }
}
} // anonymous namespace

// #1848: destroying a node queues the removal of its entries from the node cache, the disk cache and the viewer
// cache (Node::destroyNode() -> removeAllImagesFromCache(false)), which the cleaner thread of each cache runs
// later. The request is keyed by the cache ID of the node. A node created afterwards with the same name must get
// another cache ID, so that the request can't remove its entries, however late it runs.
TEST_F(CacheHolderID, CleanupOfDestroyedNodeKeepsEntriesOfNewNodeWithSameName)
{
    // No request left by the previous tests
    appPTR->waitForCacheThreads();

    NodePtr destroyed = NatronTest::createNode(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(destroyed) );
    const std::string scriptName = destroyed->getScriptName();
    const std::string destroyedCacheID = destroyed->getCacheID();
    destroyed->destroyNode(true, false);
    destroyed.reset();

    _node = NatronTest::createNode(PLUGINID_NATRON_DOT);
    const NodePtr& node = _node;
    ASSERT_TRUE( bool(node) );
    // The new node gets the name of the destroyed one
    ASSERT_EQ( scriptName, node->getScriptName() );
    EXPECT_NE( destroyedCacheID, node->getCacheID() );

    // No trim of the node cache, whatever memory the machine has free (MemoryPressureMonitor)
    NatronTest::ScopedMemoryPressure noPressure(eMemoryPressureLevelNormal);
    ASSERT_TRUE( noPressure.isValid() );
    // The hash of the node: a request queued for a change of its hash can't remove the entries
    const U64 nodeHash = node->getHashValue();
    const ImageKey imageKey(node.get(), nodeHash, false, 0., ViewIdx(0), 1., false, false, false);
    {
        ImagePtr image;
        ASSERT_FALSE( appPTR->getImageOrCreate_diskCache(imageKey, makeImageParams(), &image) );
        ASSERT_TRUE( bool(image) );
        image->allocateMemory();
    }
    const RectI bounds(0, 0, 16, 16);
    const FrameKey frameKey(node.get(), 1, nodeHash, 1., 1., (int)eViewerColorSpaceSRGB, (int)eImageBitDepthByte,
                            (int)eDisplayChannelsRGB, ViewIdx(0), TextureRect(0, 0, 16, 16, 1, 1.), 0, "Input1",
                            ImagePlaneDesc::getRGBAComponents(), std::string(), false, false);
    {
        FrameParamsPtr params = std::make_shared<FrameParams>(bounds, (int)eImageBitDepthByte, bounds, ImagePtr());
        FrameEntryPtr texture;
        ASSERT_FALSE( appPTR->getTextureOrCreate(frameKey, params, NULL, &texture) );
        ASSERT_TRUE( bool(texture) );
        texture->allocateMemory();
    }
    {
        ImagePtr image;
        ASSERT_FALSE( appPTR->getImageOrCreate(imageKey, makeImageParams(), &image) );
        ASSERT_TRUE( bool(image) );
        image->allocateMemory();
    }

    // The request queued by destroyNode() may already have run: queue it again, as if the cleaner threads ran it
    // only now. It is the same request: the cache ID of the destroyed node, all its entries.
    const DestroyedHolder destroyedHolder(destroyedCacheID);
    appPTR->removeAllCacheEntriesForHolder(&destroyedHolder, false);
    appPTR->waitForCacheThreads();

    std::list<ImagePtr> images;
    EXPECT_TRUE( appPTR->getImage(imageKey, &images) ) << "node cache, cache ID " << node->getCacheID();
    images.clear();
    EXPECT_TRUE( appPTR->getImage_diskCache(imageKey, &images) ) << "disk cache, cache ID " << node->getCacheID();
    images.clear();
    std::list<FrameEntryPtr> textures;
    EXPECT_TRUE( appPTR->getTexture(frameKey, &textures) ) << "viewer cache, cache ID " << node->getCacheID();
    textures.clear();
}

// #1855: a node pasted into another group keeps its script name, so the serialized cache ID of the original was
// free in that group: the copy got it. Destroying the copy, or a change of its hash, then removed the cache entries
// of the original.
TEST(CacheIDUnique, PasteIntoAnotherGroup)
{
    NatronTest::ProjectResetScope resetProject; // removes the nodes, also when an ASSERT fails
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    NodePtr original = NatronTest::createNode(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(original) );
    NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, NatronTest::GroupInitialNodes::eNone);
    ASSERT_TRUE( bool(groupNode) );
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );

    NodePtr copy = pasteNode(std::make_shared<NodeSerialization>(original), group);
    ASSERT_TRUE( bool(copy) );
    ASSERT_EQ( original->getScriptName(), copy->getScriptName() );
    EXPECT_NE( original->getCacheID(), copy->getCacheID() );
    expectUniqueCacheIDs({ project });
}

// #1855: Ctrl+G (Group from selection) copies the selected nodes into a new Group (see
// GroupFromSelectionCommand::redo()) and keeps the originals for undo. A selected Group is copied with the nodes
// in it, whose serialized cache IDs were free in the new Group.
TEST(CacheIDUnique, GroupFromSelection)
{
    NatronTest::ProjectResetScope resetProject; // removes the nodes, also when an ASSERT fails
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(dot) );
    NodePtr innerGroupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, NatronTest::GroupInitialNodes::eNone);
    ASSERT_TRUE( bool(innerGroupNode) );
    NodeGroupPtr innerGroup = std::dynamic_pointer_cast<NodeGroup>( innerGroupNode->getEffectInstance() );
    ASSERT_TRUE( bool(innerGroup) );
    ASSERT_TRUE( bool( NatronTest::createNode(PLUGINID_NATRON_DOT, innerGroup) ) );

    // The selection is the Dot and the Group with its Dot
    NodePtr newGroupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, NatronTest::GroupInitialNodes::eNone);
    ASSERT_TRUE( bool(newGroupNode) );
    NodeGroupPtr newGroup = std::dynamic_pointer_cast<NodeGroup>( newGroupNode->getEffectInstance() );
    ASSERT_TRUE( bool(newGroup) );
    ASSERT_TRUE( bool( pasteNode(std::make_shared<NodeSerialization>(dot), newGroup) ) );
    ASSERT_TRUE( bool( pasteNode(std::make_shared<NodeSerialization>(innerGroupNode), newGroup) ) );
    ASSERT_EQ( 3u, newGroup->getNodes().size() + innerGroup->getNodes().size() );

    expectUniqueCacheIDs({ project });
}

// #1855: two projects in one process (a second window, the internal project of a Precomp node) have nodes with
// the same fully qualified names, which were their cache IDs.
TEST(CacheIDUnique, TwoProjects)
{
    NatronTest::ProjectResetScope resetProject; // removes the nodes, also when an ASSERT fails
    AppInstancePtr app = appPTR->getTopLevelInstance();
    NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(dot) );
    // a second project: an internal instance, as the one of a Precomp node
    AppInstancePtr app2 = appPTR->newBackgroundInstance(CLArgs(), true);
    ASSERT_TRUE( bool(app2) );
    // Quits the second app when the test ends, also when an ASSERT fails: its nodes would keep their cache IDs
    struct QuitOnExit
    {
        AppInstancePtr app;
        ~QuitOnExit() { app->quitNow(); }
    } quitApp2 = { app2 };
    // the Dot of the second project, and a copy of the Dot of the first one (copied from one window to the other)
    NodePtr dot2;
    {
        CreateNodeArgs args( PLUGINID_NATRON_DOT, app2->getProject() );
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
        dot2 = app2->createNode(args);
    }
    ASSERT_TRUE( bool(dot2) );
    EXPECT_EQ( dot->getFullyQualifiedName(), dot2->getFullyQualifiedName() );
    EXPECT_TRUE( bool( pasteNode(std::make_shared<NodeSerialization>(dot), app2->getProject()) ) );

    expectUniqueCacheIDs({ app->getProject(), app2->getProject() });
}

// #1855: a project opened again in the same process keeps the cache IDs it was saved with, so that its cache
// entries stay valid: closing a project releases the cache IDs of its nodes, and retires none (it removes none of
// their cache entries). It also passed before the fix, which kept no list of the live cache IDs: it guards the
// release of the cache IDs when the project closes.
TEST(CacheIDUnique, ProjectOpenedAgainKeepsItsCacheIDs)
{
    NatronTest::ProjectResetScope resetProject; // removes the nodes, also when an ASSERT fails
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("cacheid.ntp");
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(dot) );
    const std::string scriptName = dot->getScriptName();
    const std::string cacheID = dot->getCacheID();
    ASSERT_FALSE( cacheID.empty() );
    ASSERT_TRUE( project->saveProject(dir, name, 0) );
    dot.reset();

    ASSERT_TRUE( project->loadProject(dir, name) );
    NodePtr loaded = project->getNodeByName(scriptName);
    ASSERT_TRUE( bool(loaded) );
    EXPECT_EQ( cacheID, loaded->getCacheID() );
}

// The nodes that the script of a PyPlug makes get their cache IDs from the names that they have while it runs, those
// of the PyPlug node at its creation. A project load runs the script with the name that the PyPlug node had when it
// was saved: once the PyPlug node was renamed, its nodes got other cache IDs than the saved ones, so their cached
// images were not reused, and the project, loaded and saved again, gave another file (#3111).
TEST(CacheIDUnique, RenamedPyPlugKeepsTheCacheIDsOfItsNodes)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const char* const pyPlugID = "net.natron.test.CacheIDPyPlug";
    const char* const pyPlugModule = "NatronTestCacheIDPyPlug";
    const std::string script = std::string("from NatronEngine import *\n"
                                           "def getPluginID():\n"
                                           "    return '") + pyPlugID + "'\n"
                                           "def getLabel():\n"
                                           "    return 'CacheIDPyPlug'\n"
                                           "def getVersion():\n"
                                           "    return 1\n"
                                           "def createInstance(app, group):\n"
                                           "    dot = app.createNode('" + PLUGINID_NATRON_DOT + "', -1, group)\n"
                                           "    dot.setScriptName('Dot1')\n";
    ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8(pyPlugModule) + QString::fromUtf8(".py"), QByteArray( script.c_str() ) ) );
    NatronTest::ScopedPyPlugTestEnv env( tmpDir.path() );
    ASSERT_TRUE( env.isValid() );
    env.setLoadFromPyFile(true);
    ASSERT_TRUE( env.registerPyPlug(pyPlugID, pyPlugModule) );
    NatronTest::ProjectResetScope resetProject; // before the PyPlug's environment is restored
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    // the PyPlug node renamed after its creation, then a second one made under the first one's old name, whose
    // node may get the first one's saved cache ID when the load runs the script of the second one first
    NodePtr pyPlug = NatronTest::createNode(pyPlugID);
    ASSERT_TRUE( bool(pyPlug) );
    const std::string oldName = pyPlug->getScriptName();
    pyPlug->setScriptName("Renamed");
    NodePtr second = NatronTest::createNode(pyPlugID);
    ASSERT_TRUE( bool(second) );
    EXPECT_EQ( oldName, second->getScriptName() );
    const auto dotOf = [](const NodePtr & node) {
        NodeGroupPtr group = node ? std::dynamic_pointer_cast<NodeGroup>( node->getEffectInstance() ) : NodeGroupPtr();

        return group ? group->getNodeByName("Dot1") : NodePtr();
    };
    ASSERT_TRUE( bool( dotOf(pyPlug) ) && bool( dotOf(second) ) );
    const std::string cacheID = dotOf(pyPlug)->getCacheID();
    const std::string secondCacheID = dotOf(second)->getCacheID();
    ASSERT_FALSE( cacheID.empty() );
    EXPECT_NE(cacheID, secondCacheID);
    const QString name = QString::fromUtf8("pyplug.ntp");
    ASSERT_TRUE( project->saveProject(dir, name, 0) );
    pyPlug.reset();
    second.reset();

    ASSERT_TRUE( project->loadProject(dir, name) );
    const NodePtr loaded = dotOf( project->getNodeByName("Renamed") );
    const NodePtr secondLoaded = dotOf( project->getNodeByName(oldName) );
    ASSERT_TRUE( bool(loaded) && bool(secondLoaded) );
    EXPECT_EQ( cacheID, loaded->getCacheID() );
    EXPECT_EQ( secondCacheID, secondLoaded->getCacheID() );
}

// #2173: the cache IDs were unique within one process only. Two projects with a node of the same name, opened one
// after the other, gave it the same cache ID, also in another session (the disk cache and the viewer cache are
// restored when Natron starts). A change of the node of the second project then removed the entries of the first
// project's node from these caches. The hashes of their images differ (they include the creation time of the
// project), so the second project never finds the first one's images. Viewer nodes exist only with a GUI (a project's
// Viewers are data in background mode, AppInstance::createNodeInternal()), so the test puts a texture of the Dot in
// the viewer cache and removes the textures of the second project's Dot as a change of a Viewer does
// (Node::removeAllImagesFromCacheWithMatchingIDAndDifferentKey()).
TEST(CacheIDUnique, TwoProjectsInSequence)
{
    NatronTest::ProjectResetScope resetProject; // removes the nodes, also when an ASSERT fails
    // No trim of the caches, whatever memory the machine has free (MemoryPressureMonitor)
    NatronTest::ScopedMemoryPressure noPressure(eMemoryPressureLevelNormal);
    ASSERT_TRUE( noPressure.isValid() );
    appPTR->waitForCacheThreads();
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("first.ntp");
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();

    // The first project, saved with the entries of its node in the caches, then closed (the entries stay)
    NodePtr first = NatronTest::createNode(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(first) );
    const std::string scriptName = first->getScriptName();
    const std::string firstCacheID = first->getCacheID();
    PersistentEntries firstEntries(first);
    firstEntries.create();
    if ( HasFatalFailure() ) {
        return;
    }
    ASSERT_TRUE( project->saveProject(dir, name, 0) );
    first.reset();
    project->resetProject();

    // The second project, with the same graph
    NodePtr second = NatronTest::createNode(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(second) );
    ASSERT_EQ( scriptName, second->getScriptName() );
    EXPECT_NE( firstCacheID, second->getCacheID() );
    {
        const PersistentEntries secondEntries(second);
        EXPECT_TRUE( secondEntries.images().empty() ) << "the second project got the image of the first one";
        EXPECT_TRUE( secondEntries.textures().empty() ) << "the second project got the texture of the first one";
    }
    // A change of the node of the second project removes the entries of its node that have another hash: from the
    // disk cache, and from the viewer cache as for a Viewer
    second->incrementKnobsAge();
    appPTR->removeAllTexturesFromCacheWithMatchingIDAndDifferentKey( second.get(), second->getHashValue() );
    appPTR->waitForCacheThreads();
    second.reset();

    // The first project opened again finds the entries of its node
    ASSERT_TRUE( project->loadProject(dir, name) );
    NodePtr loaded = project->getNodeByName(scriptName);
    ASSERT_TRUE( bool(loaded) );
    EXPECT_EQ( firstCacheID, loaded->getCacheID() );
    const PersistentEntries loadedEntries(loaded);
    const std::list<ImagePtr> images = loadedEntries.images();
    EXPECT_EQ( 1u, images.size() ) << "the change of the second project removed the disk cache entry of the first one";
    EXPECT_TRUE( !images.empty() && images.front() == firstEntries.image );
    const std::list<FrameEntryPtr> textures = loadedEntries.textures();
    EXPECT_EQ( 1u, textures.size() ) << "the change of the second project removed the viewer cache entry of the first "
                                        "one";
    EXPECT_TRUE( !textures.empty() && textures.front() == firstEntries.texture );

    // Its entries are removed, also when an EXPECT failed: the next tests must not see them
    appPTR->removeAllCacheEntriesForHolder(loaded.get(), true);
}

// Two projects created (or reset) within one tick of the clock got the same creation time, hence the same cache ID
// prefix and the same hashes for their nodes of the same name: a node of the second project then found the images of
// the node of the first one, and a cache ID that a destroyed node released without retiring. Now each one gets a
// later creation time than the previous one.
TEST(CacheIDUnique, TwoResetsInOneClockTick)
{
    NatronTest::ProjectResetScope resetProject; // removes the nodes, also when an ASSERT fails
    const StillClockScope stillClockScope;
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const std::string firstPrefix = project->getCacheIDPrefix();
    NodePtr first = NatronTest::createNode(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(first) );
    const std::string scriptName = first->getScriptName();
    // The same knobs age for both nodes, as two loads of files that saved it: a new node draws a random one at its
    // first change (Node::advanceKnobsAge()), whose hashes differ anyway
    first->setKnobsAge(1);
    const U64 firstHash = first->getHashValue();
    first.reset();

    project->resetProject();
    EXPECT_NE( firstPrefix, project->getCacheIDPrefix() );
    NodePtr second = NatronTest::createNode(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(second) );
    ASSERT_EQ( scriptName, second->getScriptName() );
    second->setKnobsAge(1);
    EXPECT_NE( firstHash, second->getHashValue() ) << "the second project got the hashes of the first one";
}

// Two processes that create a project in the same ms give them the same creation time, but their cache ID tags
// differ. The disk caches keep the entries of a process for the next one (their restore file names the cache ID of the
// owner of each entry), which may open the project of the other process. The test makes the file of the other process
// from a saved project, with another tag.
TEST(CacheIDUnique, ProjectsOfTwoProcessesInOneMs)
{
    NatronTest::ProjectResetScope resetProject; // removes the nodes, also when an ASSERT fails
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("first.ntp");
    const QString otherName = QString::fromUtf8("other.ntp");
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(dot) );
    const std::string scriptName = dot->getScriptName();
    dot.reset();
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, name, &savedPath, eProjectFileFormatText) );
    const quint32 tag = project->getCacheIDTag();
    const QByteArray tagElement = QString::fromUtf8("<CacheIDTag>%1</CacheIDTag>").arg(tag).toUtf8();
    QByteArray contents = NatronTest::readFile(dir + name);
    ASSERT_EQ( 1, contents.count(tagElement) ) << contents.constData();
    contents.replace( tagElement, QString::fromUtf8("<CacheIDTag>%1</CacheIDTag>").arg(tag ^ 1u).toUtf8() );
    ASSERT_TRUE( NatronTest::writeFile(dir + otherName, contents) );

    ASSERT_TRUE( project->loadProject(dir, name) );
    const qint64 creationTime = project->getProjectCreationTime();
    const std::string prefix = project->getCacheIDPrefix();
    NodePtr loaded = project->getNodeByName(scriptName);
    ASSERT_TRUE( bool(loaded) );
    const U64 hash = loaded->getHashValue();
    loaded.reset();

    ASSERT_TRUE( project->loadProject(dir, otherName) );
    EXPECT_EQ( creationTime, project->getProjectCreationTime() );
    EXPECT_EQ( tag ^ 1u, project->getCacheIDTag() );
    EXPECT_NE( prefix, project->getCacheIDPrefix() );
    NodePtr other = project->getNodeByName(scriptName);
    ASSERT_TRUE( bool(other) );
    EXPECT_EQ( project->getCacheIDPrefix() + scriptName, other->getCacheID() );
    EXPECT_NE( hash, other->getHashValue() ) << "the project of the other process got the hashes of the first one";
}

// #2173: the cache IDs that Natron 2.5 saved have no prefix of the project (they are the fully qualified names of the
// nodes): the nodes get new ones, with the prefix, the same each time the project is opened (2.6 doesn't restore the
// disk caches of 2.5, whose cache version differs). A node copied from another project gets a new one too.
TEST(CacheIDUnique, CacheIDsOfOtherProjectsAreReplaced)
{
#ifdef NATRON_TESTS_DATA_DIR
    const QString dataFile = QString::fromUtf8(NATRON_TESTS_DATA_DIR "/ProjectFileFormat-2.5.ntp");
#else
    const QString dataFile;
#endif
    if ( dataFile.isEmpty() || !QFile::exists(dataFile) ) {
        NatronTest::skip("Tests/data not found");

        return;
    }
    NatronTest::ProjectResetScope resetProject; // removes the nodes, also when an ASSERT fails
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("p.ntp");
    ASSERT_TRUE( QFile::copy( dataFile, dir + name ) );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();

    std::map<std::string, std::string> firstLoad; // fully qualified name -> cache ID
    for (int pass = 0; pass < 2; ++pass) {
        SCOPED_TRACE(pass ? "opened again" : "opened");
        ASSERT_TRUE( project->loadProject(dir, name) );
        const std::string prefix = project->getCacheIDPrefix();
        NodesList nodes;
        project->getNodes_recursive(nodes, false);
        ASSERT_FALSE( nodes.empty() );
        for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
            const std::string fullName = (*it)->getFullyQualifiedName();
            EXPECT_EQ( prefix + fullName, (*it)->getCacheID() );
            if (pass == 0) {
                firstLoad[fullName] = (*it)->getCacheID();
            } else {
                EXPECT_EQ( firstLoad[fullName], (*it)->getCacheID() ) << fullName;
            }
        }
    }

    // A Dot of this project, copied into a new project
    NodePtr dot = project->getNodeByName("Dot1");
    ASSERT_TRUE( bool(dot) );
    const std::string otherProjectCacheID = dot->getCacheID();
    NodeSerializationPtr serialization = std::make_shared<NodeSerialization>(dot);
    dot.reset();
    project->resetProject();
    NodePtr copy = pasteNode(serialization, project);
    ASSERT_TRUE( bool(copy) );
    EXPECT_EQ( project->getCacheIDPrefix() + copy->getFullyQualifiedName(), copy->getCacheID() );
    EXPECT_NE( otherProjectCacheID, copy->getCacheID() );
}
