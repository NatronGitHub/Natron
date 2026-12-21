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

// Regression test: a Read node whose new decoder is not created yet.
//
// When the file of a Read node changes, Node::setEffect() hands the new decoder to the Read node
// (ReadNode::setEmbeddedReader()) before OfxEffectInstance::createOfxImageEffectInstance() gives it
// its OFX context and the rest of Node::load() runs, all on the main thread. The preview thread
// could meanwhile ask the Read node for its region of definition, which called into the decoder
// with no context (an assertion in OfxEffectInstance, a failed action in release builds).
//
// The test builds that state the way OfxHost::createOfxEffect() does, with an OfxEffectInstance
// that never gets createOfxImageEffectInstance(), and asks the Read node for its region of
// definition, frame range, regions of interest and frames needed, on the main thread and on
// another thread. Its twin does the same with the encoder of a Write node.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <limits>
#include <string>
#include <thread>

#include <gtest/gtest.h>

#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/Node.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/ReadNode.h"
#include "Engine/RenderScale.h"
#include "Engine/ViewIdx.h"
#include "Engine/WriteNode.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// not the hash of any cached result
const U64 kUncachedHash = 0x5eed0fdec0de0001ULL;

// A node of the plug-in of node as Node::setEffect() publishes it: an OfxEffectInstance without its OFX instance
// (eContextNone), on a node whose Node::load() has not finished.
NodePtr
makeUncreatedNodeLike(const AppInstancePtr& app,
                      const NodePtr& node)
{
    Plugin* plugin = appPTR->getPluginBinary(QString::fromUtf8( node->getPluginID().c_str() ), -1, -1, false);
    NodePtr uncreated = std::make_shared<Node>( app, NodeCollectionPtr(), plugin );

    uncreated->setEffect( EffectInstancePtr( new OfxEffectInstance(uncreated) ) );

    return uncreated;
}
} // anonymous namespace

TEST(ReadNodeDecoderCreation, DecoderNotCreatedYetIsAbsent)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READOIIO }, "openfx-io") ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    // ReadOIIO decodes .exr files; the file need not exist for the decoder to be created
    const std::string filename = tmpDir.path().toStdString() + "/missing.exr";

    CreateNodeArgs args( PLUGINID_NATRON_READ, app->getProject() );
    args.addParamDefaultValue<std::string>(kOfxImageEffectFileParamName, filename);
    NodePtr readNode = app->createNode(args);
    ASSERT_TRUE( bool(readNode) );
    EffectInstancePtr readEffect = readNode->getEffectInstance();
    ReadNode* read = dynamic_cast<ReadNode*>( readEffect.get() );
    ASSERT_TRUE(read != NULL);
    NodePtr decoder = read->getEmbeddedReader();
    ASSERT_TRUE( bool(decoder) );
    ASSERT_TRUE( decoder->isNodeCreated() );

    NodePtr newDecoder = makeUncreatedNodeLike(app, decoder);
    ASSERT_FALSE( newDecoder->isNodeCreated() );
    ASSERT_FALSE( newDecoder->getEffectInstance()->isEffectCreated() );
    // the missing file sets no message, but start without one: the calls below must set none
    readNode->clearPersistentMessage(false);
    read->setEmbeddedReader(newDecoder);

    // The main thread, which creates the decoder, still sees it; the Read node has no region of
    // definition from it yet, and that is not an error. The other actions reach the decoder, which
    // answers them with their defaults.
    EXPECT_EQ( read->getEmbeddedReader(), newDecoder );
    RectD rod;
    bool isProjectFormat = false;
    EXPECT_EQ( readEffect->getRegionOfDefinition_public(kUncachedHash, 1., RenderScale(), ViewIdx(0), &rod, &isProjectFormat),
               eStatusFailed );
    double mainFirst = 0., mainLast = 0.;
    readEffect->getFrameRange_public(kUncachedHash + 3, &mainFirst, &mainLast, true /*bypasscache*/);
    EXPECT_EQ( mainFirst, (double)std::numeric_limits<int>::min() );
    EXPECT_EQ( mainLast, (double)std::numeric_limits<int>::max() );
    RoIMap rois;
    const RectD window(0., 0., 10., 10.);
    readEffect->getRegionsOfInterest_public(1., RenderScale(), window, window, ViewIdx(0), &rois);
    EXPECT_TRUE( rois.empty() );
    EXPECT_TRUE( readEffect->getFramesNeeded_public(kUncachedHash + 4, 1., ViewIdx(0), 0).empty() );

    // Another thread (here as the preview thread) doesn't see the decoder before it is created.
    NodePtr seenByOtherThread = decoder;
    StatusEnum otherThreadStat = eStatusOK;
    double first = 0., last = 0.;
    std::thread other([&]() {
        seenByOtherThread = read->getEmbeddedReader();
        RectD otherRod;
        bool otherIsProjectFormat = false;
        otherThreadStat = readEffect->getRegionOfDefinition_public(kUncachedHash + 1, 1., RenderScale(), ViewIdx(0), &otherRod,
                                                                   &otherIsProjectFormat);
        readEffect->getFrameRange_public(kUncachedHash + 2, &first, &last, true /*bypasscache*/);
    });
    other.join();
    EXPECT_FALSE( bool(seenByOtherThread) );
    EXPECT_EQ(otherThreadStat, eStatusFailed);
    // the default frame range of a Read node without a decoder
    EXPECT_EQ(first, 1.);
    EXPECT_EQ(last, 1.);
    // a decoder being created is not an error
    EXPECT_FALSE( readNode->hasPersistentMessage() );

    // Leave the Read node with its created decoder, which it destroys with itself.
    read->setEmbeddedReader(decoder);
    newDecoder.reset();
    readNode->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

TEST(ReadNodeDecoderCreation, EncoderNotCreatedYetIsAbsent)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_WRITEOIIO }, "openfx-io") ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );

    CreateNodeArgs args( PLUGINID_NATRON_WRITE, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.addParamDefaultValue<std::string>( kOfxImageEffectFileParamName, tmpDir.path().toStdString() + "/out.####.exr" );
    NodePtr writeNode = app->createNode(args);
    ASSERT_TRUE( bool(writeNode) );
    EffectInstancePtr writeEffect = writeNode->getEffectInstance();
    WriteNode* write = dynamic_cast<WriteNode*>( writeEffect.get() );
    ASSERT_TRUE(write != NULL);
    NodePtr encoder = write->getEmbeddedWriter();
    ASSERT_TRUE( bool(encoder) );
    ASSERT_TRUE( encoder->isNodeCreated() );

    NodePtr newEncoder = makeUncreatedNodeLike(app, encoder);
    ASSERT_FALSE( newEncoder->isNodeCreated() );
    write->setEmbeddedWriter(newEncoder);

    // The main thread sees the encoder, which gives the default frame range.
    EXPECT_EQ( write->getEmbeddedWriter(), newEncoder );
    double mainFirst = 0., mainLast = 0.;
    writeEffect->getFrameRange_public(kUncachedHash + 5, &mainFirst, &mainLast, true /*bypasscache*/);
    EXPECT_EQ( mainFirst, (double)std::numeric_limits<int>::min() );
    EXPECT_EQ( mainLast, (double)std::numeric_limits<int>::max() );

    // Another thread (a render) doesn't see it: the Write node answers without it.
    NodePtr seenByOtherThread = encoder;
    double first = 0., last = 0.;
    bool isVideo = true;
    std::thread other([&]() {
        seenByOtherThread = write->getEmbeddedWriter();
        isVideo = write->isVideoWriter();
        writeEffect->getFrameRange_public(kUncachedHash + 6, &first, &last, true /*bypasscache*/);
    });
    other.join();
    EXPECT_FALSE( bool(seenByOtherThread) );
    EXPECT_FALSE(isVideo);
    // the default frame range of a Write node with no input
    EXPECT_EQ( first, (double)std::numeric_limits<int>::min() );
    EXPECT_EQ( last, (double)std::numeric_limits<int>::max() );

    // Leave the Write node with its created encoder, which it destroys with itself.
    write->setEmbeddedWriter(encoder);
    newEncoder.reset();
    writeNode->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}
