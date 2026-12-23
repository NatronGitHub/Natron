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

// Tests of the in-memory image cache (the cache used for the images of the nodes):
// - #1129: Cache::removeEntry(entry) removes that entry, not another one with an equal key;
// - #1130: removing the entries of a node keeps the LRU order of the other entries;
// - #2292: removing the entries of a node keeps those of an identical node, which share their hash lists;
// - #2595: the trims under memory pressure (least recently used first, never the images in use, a cap until the
//   pressure is gone, none after a trim that evicted nothing), and the chain from the monitor to the node cache. The
//   eviction order stays plain LRU (#2606 discusses changing it).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <list>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include <QCoreApplication>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Cache.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Image.h"
#include "Engine/ImageKey.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/MemoryPressure.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/ViewIdx.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
typedef Cache<Image> ImageCache;
typedef std::shared_ptr<ImageCache> ImageCachePtr;

// An in-memory cache, like the NodeCache (see AppManager::initializeCaches())
class ImageCacheTest
    : public testing::Test
{
protected:
    virtual void SetUp() OVERRIDE
    {
        _holderA = NatronTest::createNode(PLUGINID_NATRON_DOT);
        ASSERT_TRUE( bool(_holderA) );
        _holderB = NatronTest::createNode(PLUGINID_NATRON_DOT);
        ASSERT_TRUE( bool(_holderB) );
        std::string cacheName = std::string("TestImageCache") + QString::number( QCoreApplication::applicationPid() ).toStdString();
        _cache = std::make_shared<ImageCache>(cacheName, NATRON_CACHE_VERSION, 1024ULL * 1024ULL * 1024ULL, 1.);
    }

    virtual void TearDown() OVERRIDE
    {
        if (_cache) {
            _cache->waitForDeleterThread();
            _cache.reset();
        }
        if (_holderA) {
            _holderA->destroyNode(true, false);
        }
        if (_holderB) {
            _holderB->destroyNode(true, false);
        }
    }

    static ImageKey makeKey(const NodePtr& holder,
                            U64 nodeHash)
    {
        return ImageKey(holder.get(), nodeHash, false, 0., ViewIdx(0), 1., false, false, false);
    }

    // An image of width x width pixels at the mipmap level
    ImagePtr createImage(const ImageKey& key,
                         unsigned int mipmapLevel,
                         double width = 16.) const
    {
        const double s = width * (1 << mipmapLevel);
        ImageParamsPtr params = Image::makeParams(RectD(0., 0., s, s), 1., mipmapLevel, false,
                                                  ImagePlaneDesc::getRGBAComponents(), eImageBitDepthByte,
                                                  eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, eStorageModeRAM);
        ImagePtr image;
        _cache->getOrCreate(key, params, NULL, &image);

        return image;
    }

    bool isInCache(const ImagePtr& image) const
    {
        std::list<ImagePtr> entries;
        _cache->getCopy(&entries);

        return std::find(entries.begin(), entries.end(), image) != entries.end();
    }

    std::list<U64> hashesInCache() const
    {
        std::list<ImagePtr> entries;
        _cache->getCopy(&entries);
        std::list<U64> ret;
        for (std::list<ImagePtr>::iterator it = entries.begin(); it != entries.end(); ++it) {
            ret.push_back( (*it)->getHashKey() );
        }

        return ret;
    }

    std::size_t ramOccupiedBy(const NodePtr& holder) const
    {
        std::size_t ram = 0;
        std::size_t disk = 0;
        _cache->getMemoryStatsForCacheEntryHolder(holder.get(), &ram, &disk);

        return ram;
    }

    NodePtr _holderA, _holderB;
    ImageCachePtr _cache;
};
} // anonymous namespace

// #1129: ImageKey has no mipmap level, so the images of a frame at two mipmap levels have equal keys.
// removeEntry() must remove the given image, not the first image of the bucket with an equal key.
TEST_F(ImageCacheTest, RemoveEntryRemovesThatEntry)
{
    const ImageKey key = makeKey(_holderA, 0x5555555555555555ULL);
    ImagePtr fullScale = createImage(key, 0);
    ImagePtr halfScale = createImage(key, 1);
    ASSERT_TRUE( bool(fullScale) );
    ASSERT_TRUE( bool(halfScale) );
    ASSERT_NE(fullScale, halfScale);
    ASSERT_TRUE( fullScale->getKey() == halfScale->getKey() );
    ASSERT_TRUE( isInCache(fullScale) );
    ASSERT_TRUE( isInCache(halfScale) );

    _cache->removeEntry(halfScale);

    EXPECT_FALSE( isInCache(halfScale) );
    EXPECT_TRUE( isInCache(fullScale) );
}

// #1130: removing the entries of a node (as done on every change of a node hash) must keep the LRU order of the
// entries of the other nodes, so that the least recently used ones are still evicted first.
TEST_F(ImageCacheTest, RemovingEntriesOfANodeKeepsLRUOrder)
{
    const int n = 16;
    std::vector<U64> hashesInLRUOrder;
    for (int i = 0; i < n; ++i) {
        ImagePtr image = createImage(makeKey(_holderB, 0x1000 + i), 0);
        ASSERT_TRUE( bool(image) );
        hashesInLRUOrder.push_back( image->getHashKey() );
        // An image of the other node after each one
        ASSERT_TRUE( bool( createImage(makeKey(_holderA, 0x2000 + i), 0) ) );
    }
    ASSERT_EQ( (std::size_t)(2 * n), hashesInCache().size() );

    // Removes all the entries of _holderA, synchronously
    _cache->removeAllEntriesForHolderPublic(_holderA.get(), true);
    ASSERT_EQ( (std::size_t)n, hashesInCache().size() );

    // The entries of _holderB must be evicted in the order they were created (least recently used first)
    for (int i = 0; i < n; ++i) {
        ASSERT_TRUE( _cache->evictLRUInMemoryEntry() );
        std::list<U64> left = hashesInCache();
        EXPECT_EQ( (std::size_t)(n - i - 1), left.size() );
        EXPECT_TRUE( std::find(left.begin(), left.end(), hashesInLRUOrder[i]) == left.end() ) << "entry " << i << " was not evicted";
    }
}

// #2292: ImageKey hashes don't include the holder, so the images of two identical nodes share a hash list. When a node is
// destroyed, the cache's cleaner thread removes its images: it must remove them wherever they are in the lists, and
// keep those of the identical node, which lives on (it lost them when the list's front entry was the destroyed node's).
TEST_F(ImageCacheTest, RemovingTheEntriesOfADestroyedNodeKeepsThoseOfAnIdenticalNode)
{
    const U64 nodeHash = 0x6666666666666666ULL;
    const U64 otherNodeHash = 0x7777777777777777ULL;
    // One list with the image of _holderA first, one with the image of _holderB first (at another scale, else the
    // second node would get the image of the first one; four widths, so that the sizes tell the images apart)
    ImagePtr imageAFirst = createImage(makeKey(_holderA, nodeHash), 0, 16.);
    ImagePtr imageBSecond = createImage(makeKey(_holderB, nodeHash), 1, 32.);
    ImagePtr imageBFirst = createImage(makeKey(_holderB, otherNodeHash), 0, 64.);
    ImagePtr imageASecond = createImage(makeKey(_holderA, otherNodeHash), 1, 128.);
    ASSERT_TRUE(imageAFirst && imageBSecond && imageBFirst && imageASecond);
    for (const ImagePtr& image : { imageAFirst, imageBSecond, imageBFirst, imageASecond }) {
        image->allocateMemory(); // for their sizes
    }
    ASSERT_EQ( imageAFirst->getHashKey(), imageBSecond->getHashKey() );
    ASSERT_EQ( imageBFirst->getHashKey(), imageASecond->getHashKey() );
    ASSERT_EQ( (std::size_t)4, hashesInCache().size() );
    EXPECT_EQ( imageAFirst->size() + imageASecond->size(), ramOccupiedBy(_holderA) );
    EXPECT_EQ( imageBFirst->size() + imageBSecond->size(), ramOccupiedBy(_holderB) );

    // _holderA is destroyed: its images are removed later, by the cleaner thread (as in Node::destroyNode())
    _cache->removeAllEntriesForHolderPublic(_holderA.get(), false);
    _holderA->destroyNode(true, false);
    _holderA.reset();
    _cache->waitForDeleterThread(); // also waits for the cleaner thread

    EXPECT_TRUE( isInCache(imageBSecond) ) << "the image of the live node, behind one of the destroyed node, was removed";
    EXPECT_TRUE( isInCache(imageBFirst) );
    EXPECT_FALSE( isInCache(imageAFirst) );
    EXPECT_FALSE( isInCache(imageASecond) ) << "the image of the destroyed node, behind one of the live node, was kept";
    EXPECT_EQ( imageBFirst->size() + imageBSecond->size(), ramOccupiedBy(_holderB) );
}

// #2303: the hash of an image doesn't include its node, so a new node identical to a destroyed one (same plug-in,
// parameters and inputs) finds the destroyed node's images in the cache. The removal of the destroyed node's images,
// queued on the cleaner thread, then removed the images that the new node got, which it rendered again. An image that a
// node gets from the cache, with get() or getOrCreate(), is now the node's.
TEST_F(ImageCacheTest, AnImageThatAnIdenticalNodeGotIsKeptWhenTheDestroyedNodeIsCleanedUp)
{
    const U64 lookedUpHash = 0xAAAAAAAAAAAAAAAAULL; // found with get(), as renderRoI() does
    const U64 reusedHash = 0xBBBBBBBBBBBBBBBBULL; // found with getOrCreate()
    const U64 unusedHash = 0xCCCCCCCCCCCCCCCCULL; // not asked for by the new node
    ImagePtr lookedUp = createImage(makeKey(_holderA, lookedUpHash), 0, 16.);
    ImagePtr reused = createImage(makeKey(_holderA, reusedHash), 0, 32.);
    ImagePtr unused = createImage(makeKey(_holderA, unusedHash), 0, 64.);
    ASSERT_TRUE(lookedUp && reused && unused);
    for (const ImagePtr& image : { lookedUp, reused, unused }) {
        image->allocateMemory(); // for their sizes
    }

    // _holderA is destroyed: its images are removed later, by the cleaner thread (as in Node::destroyNode()), which
    // runs only after _holderB, identical, has asked for its images
    _cache->setCleanerThreadPaused(true);
    _cache->removeAllEntriesForHolderPublic(_holderA.get(), false);
    _holderA->destroyNode(true, false);
    _holderA.reset();
    {
        std::list<ImagePtr> found;
        ASSERT_TRUE( _cache->get(makeKey(_holderB, lookedUpHash), &found) );
        ASSERT_EQ( (std::size_t)1, found.size() );
        EXPECT_EQ( lookedUp, found.front() );
        EXPECT_EQ( reused, createImage(makeKey(_holderB, reusedHash), 0, 32.) );
    }
    _cache->setCleanerThreadPaused(false);
    _cache->waitForDeleterThread(); // also waits for the cleaner thread

    EXPECT_TRUE( isInCache(lookedUp) ) << "the image that the new node got with get() was removed with the destroyed node's";
    EXPECT_TRUE( isInCache(reused) ) << "the image that the new node got with getOrCreate() was removed with the destroyed node's";
    EXPECT_FALSE( isInCache(unused) );
    EXPECT_EQ( lookedUp->size() + reused->size(), ramOccupiedBy(_holderB) );
}

// #2222: a node's hash changes twice in a row (its input is connected, then a parameter is set), and the node renders
// with the second hash before the cleaner thread has processed the request queued for the first one. That request must
// keep the images of the node's latest hash: it removed the image just rendered, even while a render used it.
TEST_F(ImageCacheTest, AnOutdatedHashChangeKeepsTheImagesOfTheLatestHash)
{
    const U64 oldHash = 0x1111111111111111ULL;
    const U64 firstHash = 0x8888888888888888ULL;
    const U64 latestHash = 0x9999999999999999ULL;
    ImagePtr oldImage = createImage(makeKey(_holderA, oldHash), 0);
    ImagePtr latestImage = createImage(makeKey(_holderA, latestHash), 0);
    ASSERT_TRUE(oldImage && latestImage);

    // the cleaner thread processes the request of the first hash after the second hash is queued
    _cache->setCleanerThreadPaused(true);
    _cache->removeAllEntriesWithDifferentNodeHashForHolderPublic(_holderA.get(), firstHash);
    _cache->removeAllEntriesWithDifferentNodeHashForHolderPublic(_holderA.get(), latestHash);
    _cache->setCleanerThreadPaused(false);
    _cache->waitForDeleterThread(); // also waits for the cleaner thread

    EXPECT_TRUE( isInCache(latestImage) ) << "the request of an earlier hash of the node removed the image of its latest hash";
    EXPECT_FALSE( isInCache(oldImage) );
    EXPECT_EQ( (std::size_t)1, hashesInCache().size() );
}

// #1350: the deleter and cleaner threads of the cache must be finished before the cache, which owns
// their QThread, is destroyed, else Qt aborts the process with "QThread: Destroyed while thread is
// still running". This happened at exit, in ~AppManager: waitForDeleterThread() returned before
// run() had returned. Destroying a cache without calling waitForDeleterThread() must be safe too.
TEST_F(ImageCacheTest, DestroyCacheWhileItsThreadsRun)
{
    const std::string cacheName = std::string("TestImageCacheThreads") + QString::number( QCoreApplication::applicationPid() ).toStdString();
    for (int i = 0; i < 200; ++i) {
        _cache = std::make_shared<ImageCache>(cacheName, NATRON_CACHE_VERSION, 1024ULL * 1024ULL * 1024ULL, 1.);
        ImagePtr image = createImage(makeKey(_holderA, 0x3000 + i), 0);
        ASSERT_TRUE( bool(image) );
        ASSERT_TRUE( bool( createImage(makeKey(_holderB, 0x4000 + i), 0) ) );
        // Starts the deleter thread
        _cache->removeEntry(image);
        image.reset();
        // Starts the cleaner thread, which gives the entry of _holderB to the deleter thread
        _cache->removeAllEntriesWithDifferentNodeHashForHolderPublic(_holderB.get(), 0);
        if (i % 2 == 0) {
            // As in ~AppManager
            _cache->waitForDeleterThread();
        }
        _cache.reset();
    }
}

// When the system is short of memory, the node cache is trimmed (MemoryPressureMonitor): the least recently used images
// go first
TEST_F(ImageCacheTest, TrimEvictsTheLeastRecentlyUsedFirst)
{
    const int n = 8;
    std::vector<U64> hashes;
    for (int i = 0; i < n; ++i) {
        ImagePtr image = createImage(makeKey(_holderB, 0x5000 + i), 0, 32.);
        ASSERT_TRUE( bool(image) );
        image->allocateMemory();
        hashes.push_back( image->getHashKey() );
    }
    const std::size_t full = _cache->getMemoryCacheSize();
    ASSERT_LT( (std::size_t)0, full );

    _cache->trimInMemoryPortion(0.5);

    const std::list<U64> left = hashesInCache();
    for (int i = 0; i < n; ++i) {
        const bool kept = std::find(left.begin(), left.end(), hashes[i]) != left.end();
        EXPECT_EQ(i >= n / 2, kept) << "image " << i << " of " << n << ", the first one the least recently used";
    }
    EXPECT_EQ( full / 2, _cache->getMemoryCacheSize() );
}

// A trim never evicts an image in use
TEST_F(ImageCacheTest, TrimKeepsTheImagesInUse)
{
    ImagePtr held = createImage(makeKey(_holderB, 0x7000), 0, 32.);
    ASSERT_TRUE( bool(held) );
    held->allocateMemory();
    for (int i = 1; i < 4; ++i) {
        ImagePtr image = createImage(makeKey(_holderB, 0x7000 + i), 0, 32.);
        ASSERT_TRUE( bool(image) );
        image->allocateMemory();
    }

    _cache->trimInMemoryPortion(0.);

    const std::list<U64> left = hashesInCache();
    ASSERT_EQ( (std::size_t)1, left.size() );
    EXPECT_EQ( held->getHashKey(), left.front() );
}

// A trim of an empty cache (a memory pressure signal just after a project load, #2595) sets no cap: a cap at that size
// would stop the cache caching until the pressure is gone
TEST_F(ImageCacheTest, TrimOfAnEmptyCacheSetsNoCap)
{
    _cache->trimInMemoryPortion(0.75);
    const int n = 8;
    std::size_t imageSize = 0;
    for (int i = 0; i < n; ++i) {
        ImagePtr image = createImage(makeKey(_holderB, 0xE000 + i), 0, 32.);
        ASSERT_TRUE( bool(image) );
        image->allocateMemory();
        imageSize = image->size();
    }
    _cache->waitForDeleterThread();
    EXPECT_EQ( (std::size_t)n, hashesInCache().size() );
    EXPECT_EQ(n * imageSize, _cache->getMemoryCacheSize() );
}

// A trim that evicts nothing because all the images are in use (a heavy render under pressure) caps the cache at its
// size: once they are released, the cache doesn't grow until allowGrowth()
TEST_F(ImageCacheTest, TrimOfImagesAllInUseCapsTheCacheAtTheirSize)
{
    const int n = 4;
    std::vector<ImagePtr> held;
    for (int i = 0; i < n; ++i) {
        held.push_back( createImage(makeKey(_holderB, 0xD000 + i), 0, 32.) );
        ASSERT_TRUE( bool(held.back()) );
        held.back()->allocateMemory();
    }
    const std::size_t imageSize = held.back()->size();
    _cache->trimInMemoryPortion(0.5);
    ASSERT_EQ( (std::size_t)n, hashesInCache().size() ) << "an image in use was evicted";
    held.clear();

    for (int i = 0; i < 2 * n; ++i) {
        ImagePtr image = createImage(makeKey(_holderB, 0xD100 + i), 0, 32.);
        ASSERT_TRUE( bool(image) );
        image->allocateMemory();
    }
    _cache->waitForDeleterThread();
    EXPECT_LE( _cache->getMemoryCacheSize(), (n + 1) * imageSize ) << "the cache grew while capped";
}

// After a trim, the cache keeps its trimmed size (it evicts the least recently used images to make room for new ones)
// until allowGrowth(): the system has memory again
TEST_F(ImageCacheTest, TrimCapsTheCacheUntilAllowGrowth)
{
    const int n = 8;
    std::size_t imageSize = 0;
    for (int i = 0; i < n; ++i) {
        ImagePtr image = createImage(makeKey(_holderB, 0x8000 + i), 0, 32.);
        ASSERT_TRUE( bool(image) );
        image->allocateMemory();
        imageSize = image->size();
    }
    _cache->trimInMemoryPortion(0.5);
    const std::size_t cap = _cache->getMemoryCacheSize();
    ASSERT_EQ(n / 2 * imageSize, cap);

    for (int i = 0; i < n; ++i) {
        ImagePtr image = createImage(makeKey(_holderB, 0x9000 + i), 0, 32.);
        ASSERT_TRUE( bool(image) );
        image->allocateMemory();
    }
    _cache->waitForDeleterThread();
    EXPECT_LE( _cache->getMemoryCacheSize(), cap + imageSize ) << "the cache grew while capped";

    _cache->allowGrowth();
    for (int i = 0; i < n; ++i) {
        ImagePtr image = createImage(makeKey(_holderB, 0xA000 + i), 0, 32.);
        ASSERT_TRUE( bool(image) );
        image->allocateMemory();
    }
    _cache->waitForDeleterThread();
    EXPECT_LT( cap + imageSize, _cache->getMemoryCacheSize() ) << "the cache did not grow again";
}

// #2743: a cached image that grows (Image::ensureBounds(), with a bitmap) is counted in the cache's memory with its new
// buffer and its new bitmap, so that the cache's memory comes back to where it was when the image leaves it
TEST_F(ImageCacheTest, GrownImageIsCountedWithItsBitmap)
{
    _cache->waitForDeleterThread();
    const std::size_t baseline = _cache->getMemoryCacheSize();
    ImagePtr image = createImage(makeKey(_holderA, 0x3000), 0);
    ASSERT_TRUE( bool(image) );
    image->allocateMemory();
    ASSERT_TRUE( image->usesBitMap() );
    EXPECT_EQ( baseline + image->size(), _cache->getMemoryCacheSize() );

    ASSERT_TRUE( image->ensureBounds( RectI(0, 0, 64, 48) ) );
    EXPECT_EQ( baseline + image->size(), _cache->getMemoryCacheSize() ) << "the cache did not count the grown bitmap";

    image.reset();
    _cache->removeAllEntriesForHolderPublic(_holderA.get(), true);
    _cache->waitForDeleterThread();
    EXPECT_EQ( baseline, _cache->getMemoryCacheSize() );
}

// #2556: an image that an OfxImage holds (Image::BufferPin) grows as a copy that replaces it in the cache
// (Cache::swapOrInsert()). Two threads that grow it at the same time each make a copy: the second swap keeps the first
// copy, the one that replaced the image, and returns it, instead of adding its own (two entries for one image, rendered
// twice). A copy of the first copy replaces it, and the second swap of the image then returns that one.
TEST_F(ImageCacheTest, SecondSwapOfAPinnedImageKeepsTheFirstCopy)
{
    const ImageKey key = makeKey(_holderA, 0x4000);
    ImagePtr image = createImage(key, 0);
    ASSERT_TRUE( bool(image) );
    image->allocateMemory();
    const U64 hashKey = image->getHashKey();
    const RectI bigger(0, 0, 32, 32);
    ImagePtr copy1;
    ImagePtr copy2;
    {
        const Image::BufferPin pin(image);
        bool pinned = false;
        EXPECT_FALSE( image->ensureBounds(bigger, false, false, &pinned) );
        EXPECT_TRUE(pinned) << "a pinned image grew in place";
        ASSERT_TRUE( image->copyAndResizeIfNeeded(bigger, false, false, &copy1) );
        ASSERT_TRUE( image->copyAndResizeIfNeeded(bigger, false, false, &copy2) );
    }
    EXPECT_EQ( copy1, _cache->swapOrInsert(image, copy1) );
    EXPECT_FALSE( isInCache(image) );
    EXPECT_EQ( copy1, _cache->swapOrInsert(image, copy2) ) << "the second swap did not return the first copy";
    EXPECT_TRUE( isInCache(copy1) );
    EXPECT_FALSE( isInCache(copy2) ) << "two entries for one image";
    {
        const std::list<U64> hashes = hashesInCache();
        EXPECT_EQ( 1, std::count(hashes.begin(), hashes.end(), hashKey) );
    }

    // a copy of the first copy replaces it: a later swap of the image returns the latest copy
    ImagePtr copy3;
    ASSERT_TRUE( copy1->copyAndResizeIfNeeded(RectI(0, 0, 48, 48), false, false, &copy3) );
    EXPECT_EQ( copy3, _cache->swapOrInsert(copy1, copy3) );
    ImagePtr copy4;
    ASSERT_TRUE( image->copyAndResizeIfNeeded(bigger, false, false, &copy4) );
    EXPECT_EQ( copy3, _cache->swapOrInsert(image, copy4) );
    EXPECT_FALSE( isInCache(copy4) );
    {
        const std::list<U64> hashes = hashesInCache();
        EXPECT_EQ( 1, std::count(hashes.begin(), hashes.end(), hashKey) );
    }

    // the image evicted, not replaced: the swap inserts the copy
    ImagePtr other = createImage(makeKey(_holderA, 0x4001), 0);
    ASSERT_TRUE( bool(other) );
    other->allocateMemory();
    _cache->removeEntry(other);
    ImagePtr otherCopy;
    ASSERT_TRUE( other->copyAndResizeIfNeeded(bigger, false, false, &otherCopy) );
    EXPECT_EQ( otherCopy, _cache->swapOrInsert(other, otherCopy) );
    EXPECT_TRUE( isInCache(otherCopy) );

    image.reset();
    _cache->removeAllEntriesForHolderPublic(_holderA.get(), true);
    _cache->waitForDeleterThread();
}

// A shrink reported to the cache larger than its memory count leaves the count at 0, as the destruction of an entry
// does, instead of wrapping it around
TEST_F(ImageCacheTest, ShrinkBelowZeroStopsAtZero)
{
    _cache->waitForDeleterThread();
    const std::size_t count = _cache->getMemoryCacheSize();
    _cache->notifyEntrySizeChanged(count + 100, 0);
    EXPECT_EQ( (std::size_t)0, _cache->getMemoryCacheSize() );
}

// #2595: the chain from the memory pressure monitor to Natron's node cache: a warning trims the node cache to 75 % (on
// the monitor's thread, within a poll period), and the cache grows again once the level is normal. The test empties the
// node cache first and measures all of it
TEST_F(ImageCacheTest, NodeCacheIsTrimmedWhenTheSystemIsShortOfMemory)
{
    NatronTest::ScopedMemoryPressure noPressure(eMemoryPressureLevelNormal);
    if ( !noPressure.isValid() ) {
        NatronTest::skip("the node cache has no memory pressure monitor");

        return;
    }
    std::size_t imageSize = 0;
    const auto fill = [this, &imageSize](U64 firstHash) {
        for (int i = 0; i < 8; ++i) {
            ImageParamsPtr params = Image::makeParams(RectD(0., 0., 64., 64.), 1., 0, false, ImagePlaneDesc::getRGBAComponents(),
                                                      eImageBitDepthByte, eImagePremultiplicationPremultiplied,
                                                      eImageFieldingOrderNone, eStorageModeRAM);
            ImagePtr image;
            appPTR->getImageOrCreate(makeKey(_holderA, firstHash + i), params, &image);
            ASSERT_TRUE( bool(image) );
            image->allocateMemory();
            imageSize = image->size();
        }
    };
    // the images of earlier tests would be evicted first, and a large one would take the trim far below 75 %
    appPTR->clearNodeCache();
    appPTR->waitForCacheThreads();
    fill(0xF000);
    appPTR->waitForCacheThreads();
    const U64 full = appPTR->getCachesTotalMemorySize();
    ASSERT_LT( (U64)0, full );

    const U64 target = (U64)(full * MemoryPressureMonitor::kWarnKeep);
    U64 trimmed = full;
    {
        NatronTest::ScopedMemoryPressure warn(eMemoryPressureLevelWarn);
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while ( (trimmed > target) && (std::chrono::steady_clock::now() < deadline) ) {
            std::this_thread::sleep_for( std::chrono::milliseconds(50) );
            appPTR->waitForCacheThreads();
            trimmed = appPTR->getCachesTotalMemorySize();
        }
    }
    EXPECT_LE(trimmed, target) << "the warning did not trim the node cache to " << MemoryPressureMonitor::kWarnKeep << " of its size";
    EXPECT_LT( (U64)(full * MemoryPressureMonitor::kCriticalKeep), trimmed ) << "the warning trimmed like a critical level";

    // back to normal: leaving the scope restores the previous source, which lifts the cap at once (setSource()), and new
    // images add up again
    appPTR->waitForCacheThreads();
    const U64 before = appPTR->getCachesTotalMemorySize();
    fill(0xF100);
    appPTR->waitForCacheThreads();
    EXPECT_LE(before + 8 * imageSize, appPTR->getCachesTotalMemorySize() ) << "the node cache did not grow again";
}

// The size of an image (Image::size(), which the cache reads to account for its entries) read while another thread
// grows the image (Image::ensureBounds(), which swaps its buffer and bitmap): it reads no buffer or bitmap that the
// other thread is changing (ThreadSanitizer reported such reads), and it only grows. In a normal build this checks only
// that the size grows; the race itself is found by the ThreadSanitizer job, which runs this test.
TEST(CacheEntrySize, SizeReadWhileAnotherThreadGrowsTheImage)
{
    // with a bitmap, as the images in the cache have
    ImagePtr img = std::make_shared<Image>( ImagePlaneDesc::getRGBAComponents(), RectD(0., 0., 16., 16.), RectI(0, 0, 16, 16), 0, 1.,
                                            eImageBitDepthFloat, eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, true );
    const int nSteps = 100;
    std::atomic<bool> grown{false};
    std::thread grower([img, &grown]() {
        for (int i = 1; i <= nSteps; ++i) {
            img->ensureBounds( RectI(0, 0, 16 + 4 * i, 16) );
        }
        grown = true;
    });
    std::size_t previous = 0;
    bool shrank = false;
    while (!grown) {
        const std::size_t current = img->size();
        if (current < previous) {
            shrank = true;
        }
        previous = current;
    }
    grower.join();
    EXPECT_FALSE(shrank) << "the size of the image got smaller while it grew";
    const std::size_t width = 16 + 4 * nSteps;
    // the RGBA float pixels, and one byte of bitmap per pixel
    EXPECT_EQ( width * 16 * 4 * sizeof(float) + width * 16, img->size() );
}
