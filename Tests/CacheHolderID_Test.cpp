/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2023 The Natron developers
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

// Tests of the cache IDs of the nodes, which identify the owner of each cache entry:
// - #1848: the asynchronous removal of the cache entries of a destroyed node must not remove those of a node
//   created afterwards with the same name.
// - #1855: two live nodes never share a cache ID, in any group or project of the process, so that the cleanup of
//   one never removes the entries of the other; a project opened again keeps its cache IDs.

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

    // The hash of the node: a request queued for a change of its hash can't remove the entries
    const U64 nodeHash = node->getHashValue();
    const ImageKey imageKey(node.get(), nodeHash, false, 0., ViewIdx(0), 1., false, false);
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
    // The node cache last: creating an entry in any cache evicts entries of the node cache while the free RAM of the
    // system is below the "System RAM to keep free" preference (AppManager::checkCacheFreeMemoryIsGoodEnough())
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
