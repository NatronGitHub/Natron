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

// Tests of the bookkeeping of the non-tiled disk cache (the cache used by the DiskCache node):
// - #1112: the restore cleanup removes the files that are not in the table of contents;
// - #1128: the size of the cache is counted correctly, and a cache hit does not drop the other entries of the hash;
// - #1265, #2276: --cache-dir takes precedence over NATRON_DISK_CACHE_PATH, which takes precedence over the "Disk cache
//   path" preference; outside of the default folder, the cache version is in a file of the folder;
// - #192: the disk space of the cache files is allocated before they are written;
// - the unreferenced files are not deleted while another Natron process uses the cache.
// - #1594: the table of contents is replaced atomically, so a reader never sees a partial one.
// - #1815: the table of contents is read back as it was written.
// - #1812: the frame range of a DiskCache node follows the project range.
// - #2595: an image rendered only in part is not restored as rendered.
// - #2595: a lookup returns every mipmap level of the key, from the memory and disk portions.
// - #2901: an image stored on disk that grows stays on disk, and is counted once; when its file can't grow (a full
//   disk), the render fails and the image keeps its bounds and pixels.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"
#include "Global/GlobalDefines.h"

#include <atomic>
#include <chrono>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <iostream>
#include <list>
#include <memory>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#ifndef _WIN32
#include <fcntl.h> // open
#include <sys/file.h> // flock
#include <sys/mman.h> // msync
#include <sys/resource.h> // setrlimit
#include <sys/stat.h> // stat
#include <unistd.h> // close
#endif

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QDateTime>
#include <QFileInfo>
#include <QStorageInfo>
#include <QSysInfo>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Cache.h"
#include "Engine/CacheSerialization.h"
#include "Engine/CLArgs.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/FrameEntry.h"
#include "Engine/FrameKey.h"
#include "Engine/FrameParams.h"
#include "Engine/Image.h"
#include "Engine/ImageKey.h"
#include "Engine/KnobTypes.h"
#include "Engine/KnobFile.h"
#include "Engine/MemoryFile.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/Settings.h"
#include "Engine/TextureRect.h"
#include "Engine/ViewIdx.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
typedef Cache<Image> ImageCache;
typedef std::shared_ptr<ImageCache> ImageCachePtr;

// A 16x16 RGBA 8-bit image: 1024 bytes of data
const std::size_t kImageBytes = 16 * 16 * 4;

// The folder of a cache, with the 256 sub-folders 00..ff of a non-tiled cache (see AppManagerPrivate::cleanUpCacheDiskStructure)
void
createCacheFolder(const QString& cachePath)
{
    QDir cacheFolder(cachePath);
    cacheFolder.removeRecursively();
    QDir().mkpath(cachePath);
    const char* hex = "0123456789abcdef";
    for (int i = 0; i < 16; ++i) {
        for (int j = 0; j < 16; ++j) {
            const char name[3] = { hex[i], hex[j], 0 };
            cacheFolder.mkdir( QString::fromUtf8(name) );
        }
    }
}

void
createFile(const QString& path)
{
    QFile f(path);
    if ( f.open(QIODevice::WriteOnly) ) {
        f.write("orphan");
    }
}

// A non-tiled cache whose entries are stored on disk, like the DiskCache (see AppManager::initializeCaches())
class DiskCacheTest
    : public testing::Test
{
protected:
    virtual void SetUp() OVERRIDE
    {
        _holder = NatronTest::createNode(PLUGINID_NATRON_DOT);
        ASSERT_TRUE( bool(_holder) );
        _cacheName = std::string("TestDiskCache") + QString::number( QCoreApplication::applicationPid() ).toStdString();
        _cache = makeCache();
        createCacheFolder( _cache->getCachePath() );
    }

    virtual void TearDown() OVERRIDE
    {
        QString cachePath;
        if (_cache) {
            cachePath = _cache->getCachePath();
            _cache->waitForDeleterThread();
            _cache.reset();
        }
        if ( !cachePath.isEmpty() ) {
            QDir(cachePath).removeRecursively();
        }
        if (_holder) {
            _holder->destroyNode(true, false);
        }
    }

    ImageCachePtr makeCache() const
    {
        return std::make_shared<ImageCache>(_cacheName, NATRON_CACHE_VERSION, 1024ULL * 1024ULL * 1024ULL, 0.);
    }

    ImageKey makeKey(U64 nodeHash) const
    {
        return ImageKey(_holder.get(), nodeHash, false, 0., ViewIdx(0), 1., false, false, false);
    }

    // Creates an image stored on disk in the cache, rendered (in whole, or only renderedPart of it), and moves it to
    // the disk portion of the cache
    void createImageOnDisk(const ImageCachePtr& cache,
                           const ImageKey& key,
                           unsigned int mipmapLevel,
                           const RectI& renderedPart = RectI()) const
    {
        // The rod is 16x16 pixels at the given mipmap level
        const double s = 16. * (1 << mipmapLevel);
        ImageParamsPtr params = Image::makeParams(RectD(0., 0., s, s), 1., mipmapLevel, false,
                                                  ImagePlaneDesc::getRGBAComponents(), eImageBitDepthByte,
                                                  eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, eStorageModeDisk);
        ImagePtr image;
        cache->getOrCreate(key, params, NULL, &image);
        ASSERT_TRUE( bool(image) );
        image->allocateMemory();
        ASSERT_TRUE( image->isStoredOnDisk() );
        image->markForRendered( renderedPart.isNull() ? image->getBounds() : renderedPart );
        image.reset();
        // Unmaps the file and moves the entry to the disk portion
        cache->clearInMemoryPortion(false);
    }

    std::list<ImagePtr> allEntries(const ImageCachePtr& cache) const
    {
        std::list<ImagePtr> entries;
        cache->getCopy(&entries);

        return entries;
    }

    NodePtr _holder;
    std::string _cacheName;
    ImageCachePtr _cache;
};
} // anonymous namespace

// #1112: when the cache is restored, the files that are not referenced by the table of contents are removed,
// in every sub-folder (including those whose name contains a letter), and the referenced files are kept.
TEST_F(DiskCacheTest, RestoreRemovesUnreferencedFiles)
{
    const ImageKey key = makeKey(0x123456789abcdefULL);
    createImageOnDisk(_cache, key, 0);
    std::list<ImagePtr> entries = allEntries(_cache);
    ASSERT_EQ( 1U, entries.size() );
    const QString usedFile = QString::fromUtf8( entries.front()->getFilePath().c_str() );
    entries.clear();
    ASSERT_TRUE( QFile::exists(usedFile) );

    const QString cachePath = _cache->getCachePath();
    const QStringList orphans = QStringList()
                                << cachePath + QString::fromUtf8("/00/orphan." NATRON_CACHE_FILE_EXT)
                                << cachePath + QString::fromUtf8("/0f/orphan." NATRON_CACHE_FILE_EXT)
                                << cachePath + QString::fromUtf8("/a0/orphan." NATRON_CACHE_FILE_EXT)
                                << cachePath + QString::fromUtf8("/ff/orphan." NATRON_CACHE_FILE_EXT);
    Q_FOREACH(const QString &orphan, orphans) {
        createFile(orphan);
        ASSERT_TRUE( QFile::exists(orphan) );
    }

    ImageCache::CacheTOC toc;
    _cache->save(&toc);
    ASSERT_EQ( 1U, toc.size() );
    _cache.reset(); // as when Natron quits

    _cache = makeCache();
    _cache->restore(toc);

    Q_FOREACH(const QString &orphan, orphans) {
        EXPECT_FALSE( QFile::exists(orphan) ) << orphan.toStdString();
    }
    EXPECT_TRUE( QFile::exists(usedFile) );
    EXPECT_EQ( 1U, allEntries(_cache).size() );
}

// #1128: the restored entries count in the size of the disk cache.
TEST_F(DiskCacheTest, RestoredEntriesCountInDiskSize)
{
    createImageOnDisk( _cache, makeKey(0x1111111111111111ULL), 0 );
    createImageOnDisk( _cache, makeKey(0x2222222222222222ULL), 0 );
    EXPECT_EQ(2 * kImageBytes, _cache->getDiskCacheSize());

    ImageCache::CacheTOC toc;
    _cache->save(&toc);
    ASSERT_EQ( 2U, toc.size() );
    _cache.reset();

    _cache = makeCache();
    _cache->restore(toc);
    EXPECT_EQ( 2U, allEntries(_cache).size() );
    EXPECT_EQ(2 * kImageBytes, _cache->getDiskCacheSize());
}

// The bitmap of an image (which of its pixels are rendered) is not saved, and a restored image is marked
// rendered everywhere: an image rendered only in part (an aborted render, a render of part of the RoD) is not saved,
// so that its pixels never rendered are not shown as rendered in the next session (#2595). A complete image is
// restored.
TEST_F(DiskCacheTest, ImageRenderedInPartIsNotRestored)
{
    const ImageKey completeKey = makeKey(0x1111111111111111ULL);
    const ImageKey partKey = makeKey(0x2222222222222222ULL);
    createImageOnDisk(_cache, completeKey, 0);
    createImageOnDisk( _cache, partKey, 0, RectI(0, 0, 16, 8) );
    ASSERT_EQ( 2U, allEntries(_cache).size() );

    ImageCache::CacheTOC toc;
    _cache->save(&toc);
    ASSERT_EQ( 1U, toc.size() );
    EXPECT_EQ( completeKey.getTreeVersion(), toc.front().key.getTreeVersion() );
    _cache.reset();

    _cache = makeCache();
    _cache->restore(toc);
    const std::list<ImagePtr> entries = allEntries(_cache);
    ASSERT_EQ( 1U, entries.size() );
    EXPECT_TRUE( entries.front()->isComplete() );
    std::list<ImagePtr> images;
    EXPECT_FALSE( _cache->get(partKey, &images) );
}

// #1128: removing the backing file of an entry subtracts its size once, even if it is called again when the entry
// is destroyed (entries evicted to make room are deleted by the deleter thread, which removes the file again).
TEST_F(DiskCacheTest, RemovingBackingFileSubtractsSizeOnce)
{
    createImageOnDisk( _cache, makeKey(0x1111111111111111ULL), 0 );
    createImageOnDisk( _cache, makeKey(0x2222222222222222ULL), 0 );
    ASSERT_EQ(2 * kImageBytes, _cache->getDiskCacheSize());

    std::list<ImagePtr> entries = allEntries(_cache);
    ASSERT_EQ( 2U, entries.size() );
    entries.front()->removeAnyBackingFile();
    EXPECT_EQ(kImageBytes, _cache->getDiskCacheSize());
    entries.front()->removeAnyBackingFile();
    EXPECT_EQ(kImageBytes, _cache->getDiskCacheSize());
}

// #1128: an entry moved from the disk portion to the memory portion by a cache hit counts its size once, and
// evicting it again moves it back.
TEST_F(DiskCacheTest, DiskHitAccounting)
{
    const ImageKey key = makeKey(0x3333333333333333ULL);
    createImageOnDisk(_cache, key, 0);
    ASSERT_EQ(kImageBytes, _cache->getDiskCacheSize());
    ASSERT_EQ(0U, _cache->getMemoryCacheSize());
    {
        std::list<ImagePtr> found;
        ASSERT_TRUE( _cache->get(key, &found) );
        ASSERT_EQ( 1U, found.size() );
        EXPECT_EQ(0U, _cache->getDiskCacheSize());
        EXPECT_EQ(kImageBytes, _cache->getMemoryCacheSize());
    }
    _cache->clearInMemoryPortion(false);
    EXPECT_EQ(kImageBytes, _cache->getDiskCacheSize());
    EXPECT_EQ(0U, _cache->getMemoryCacheSize());
}

// #1128: ImageKey has no mipmap level, so the images of a frame at several mipmap levels have the same hash and
// are in the same bucket. A cache hit on one of them must not drop the others from the cache.
TEST_F(DiskCacheTest, DiskHitKeepsEntriesWithTheSameHash)
{
    const ImageKey key = makeKey(0x4444444444444444ULL);
    createImageOnDisk(_cache, key, 0);
    createImageOnDisk(_cache, key, 1);
    std::list<ImagePtr> entries = allEntries(_cache);
    ASSERT_EQ( 2U, entries.size() );
    std::list<std::string> files;
    for (std::list<ImagePtr>::iterator it = entries.begin(); it != entries.end(); ++it) {
        files.push_back( (*it)->getFilePath() );
    }
    entries.clear();

    {
        std::list<ImagePtr> found;
        ASSERT_TRUE( _cache->get(key, &found) );
        ASSERT_FALSE( found.empty() );
    }
    EXPECT_EQ( 2U, allEntries(_cache).size() );

    // Both entries are still known to the cache, so clearing it removes both files
    _cache->clear();
    for (std::list<std::string>::iterator it = files.begin(); it != files.end(); ++it) {
        EXPECT_FALSE( QFile::exists( QString::fromUtf8( it->c_str() ) ) ) << *it;
    }
}

// ImageKey has no mipmap level, so the images of a frame at several mipmap levels have the same key. A lookup returns
// all of them, those of the memory portion and those of the disk portion (where a restored session has them all), so
// that a DiskCache node finds the level it needs, or a finer one to downscale, and does not create a level that the
// cache has (#2595).
TEST_F(DiskCacheTest, LookupReturnsEveryLevelOfTheKey)
{
    const ImageKey key = makeKey(0x5555555555555555ULL);
    createImageOnDisk(_cache, key, 0);
    createImageOnDisk(_cache, key, 1);
    ASSERT_EQ(0U, _cache->getMemoryCacheSize());
    {
        // both in the disk portion
        std::list<ImagePtr> found;
        ASSERT_TRUE( _cache->get(key, &found) );
        std::set<unsigned int> levels;
        for (const ImagePtr& image : found) {
            levels.insert( image->getMipmapLevel() );
        }
        EXPECT_EQ( (std::set<unsigned int> { 0, 1 }), levels );
        EXPECT_EQ(0U, _cache->getDiskCacheSize());
        EXPECT_EQ(2 * kImageBytes, _cache->getMemoryCacheSize());
    }
    _cache->clearInMemoryPortion(false);
    ASSERT_EQ(2 * kImageBytes, _cache->getDiskCacheSize());

    // level 2 in the memory portion, levels 0 and 1 in the disk portion: the former lookup returned the match in
    // memory only, so it missed level 1 on disk and created it again
    const ImageParamsPtr level1Params = Image::makeParams(RectD(0., 0., 32., 32.), 1., 1, false,
                                                          ImagePlaneDesc::getRGBAComponents(), eImageBitDepthByte,
                                                          eImagePremultiplicationPremultiplied, eImageFieldingOrderNone,
                                                          eStorageModeDisk);
    const ImageParamsPtr level2Params = Image::makeParams(RectD(0., 0., 64., 64.), 1., 2, false,
                                                          ImagePlaneDesc::getRGBAComponents(), eImageBitDepthByte,
                                                          eImagePremultiplicationPremultiplied, eImageFieldingOrderNone,
                                                          eStorageModeDisk);
    ImagePtr level2;
    ASSERT_FALSE( _cache->getOrCreate(key, level2Params, NULL, &level2) );
    ASSERT_TRUE( bool(level2) );
    level2->allocateMemory();
    // the lookup for level 2 (not cached) moved levels 0 and 1 into the memory portion: back to disk, level 2 (held
    // here) stays in memory
    _cache->clearInMemoryPortion(false);
    ASSERT_EQ(2 * kImageBytes, _cache->getDiskCacheSize());
    ASSERT_EQ(kImageBytes, _cache->getMemoryCacheSize());
    // the level-1 image is the one of the disk portion, not a new one
    ImagePtr level1;
    EXPECT_TRUE( _cache->getOrCreate(key, level1Params, NULL, &level1) );
    ASSERT_TRUE( bool(level1) );
    EXPECT_EQ( 1U, level1->getMipmapLevel() );
    level1.reset();
    level2.reset();
    EXPECT_EQ( 3U, allEntries(_cache).size() );
}

// #2901: an image stored on disk that grows (Image::ensureBounds(): another render needs more of it) stays on disk, in
// its file grown to the new bounds, with its pixels. The cache counts its file by its params, without the bitmap: the
// memory size comes back to 0 when it is moved to the disk portion, which then counts the new size. Before, the growth
// of the bitmap was added to the memory size and never subtracted.
TEST_F(DiskCacheTest, GrownImageStaysOnDisk)
{
    const ImageKey key = makeKey(0x6666666666666666ULL);
    const ImageParamsPtr params = Image::makeParams(RectD(0., 0., 32., 24.), RectI(0, 0, 16, 16), 1., 0, false,
                                                    ImagePlaneDesc::getRGBAComponents(), eImageBitDepthByte,
                                                    eImagePremultiplicationPremultiplied, eImageFieldingOrderNone,
                                                    eStorageModeDisk);
    const RectI grown(0, 0, 32, 24);
    const std::size_t grownBytes = 32 * 24 * 4;
    std::string file;
    {
        ImagePtr image;
        _cache->getOrCreate(key, params, NULL, &image);
        ASSERT_TRUE( bool(image) );
        image->allocateMemory();
        ASSERT_TRUE( image->isStoredOnDisk() );
        ASSERT_EQ(kImageBytes, _cache->getMemoryCacheSize());
        {
            Image::WriteAccess w( image.get() );
            for (int y = 0; y < 16; ++y) {
                for (int x = 0; x < 16; ++x) {
                    unsigned char* pix = w.pixelAt(x, y);
                    for (int c = 0; c < 4; ++c) {
                        pix[c] = (unsigned char)(x + 16 * y + c);
                    }
                }
            }
        }
        image->markForRendered( image->getBounds() );
        file = image->getFilePath();
        ASSERT_FALSE( file.empty() );

        ASSERT_TRUE( image->ensureBounds(grown, true) );
        EXPECT_TRUE( image->isStoredOnDisk() );
        EXPECT_EQ( file, image->getFilePath() );
        EXPECT_EQ( (qint64)grownBytes, QFileInfo( QString::fromUtf8( file.c_str() ) ).size() );
        EXPECT_EQ(grownBytes, _cache->getMemoryCacheSize());
        Image::ReadAccess r( image.get() );
        EXPECT_EQ( 5 + 16 * 7 + 2, (int)r.pixelAt(5, 7)[2] ) << "a pixel of the former bounds";
        EXPECT_EQ( 0, (int)r.pixelAt(20, 20)[3] ) << "a pixel of the grown part";
    }
    _cache->clearInMemoryPortion(false);
    EXPECT_EQ(0U, _cache->getMemoryCacheSize());
    EXPECT_EQ(grownBytes, _cache->getDiskCacheSize());

    // read back from the file
    std::list<ImagePtr> found;
    ASSERT_TRUE( _cache->get(key, &found) );
    ASSERT_EQ( 1U, found.size() );
    const ImagePtr image = found.front();
    EXPECT_EQ( grown, image->getBounds() );
    EXPECT_EQ(grownBytes, _cache->getMemoryCacheSize());
    EXPECT_EQ(0U, _cache->getDiskCacheSize());
    Image::ReadAccess r( image.get() );
    EXPECT_EQ( 5 + 16 * 7 + 2, (int)r.pixelAt(5, 7)[2] ) << "a pixel of the former bounds, read from the file";
}

#ifndef _WIN32
namespace {
// the file size limit of the process (RLIMIT_FSIZE) set to bytes while it lives, with SIGXFSZ ignored (a write past the
// limit then fails with EFBIG instead of killing the process); both are restored when it goes
class FileSizeLimit
{
public:
    explicit FileSizeLimit(rlim_t bytes)
    {
        if (::getrlimit(RLIMIT_FSIZE, &_saved) != 0) {
            _error = std::strerror(errno);

            return;
        }
        _savedHandler = std::signal(SIGXFSZ, SIG_IGN);
        struct rlimit limit = _saved;
        limit.rlim_cur = bytes;
        if (::setrlimit(RLIMIT_FSIZE, &limit) != 0) {
            _error = std::strerror(errno);
            std::signal(SIGXFSZ, _savedHandler);

            return;
        }
        _set = true;
    }

    ~FileSizeLimit()
    {
        if (_set) {
            ::setrlimit(RLIMIT_FSIZE, &_saved);
            std::signal(SIGXFSZ, _savedHandler);
        }
    }

    FileSizeLimit(const FileSizeLimit&) = delete;
    FileSizeLimit& operator=(const FileSizeLimit&) = delete;

    bool isSet() const { return _set; }
    const std::string& error() const { return _error; }

private:
    struct rlimit _saved;
    void (*_savedHandler)(int) = SIG_DFL;
    bool _set = false;
    std::string _error;
};
} // anon namespace

// #2901: when the file of an image stored on disk can't grow (a full disk; here the file size limit of the process,
// RLIMIT_FSIZE, which makes ftruncate() fail with EFBIG), ensureBounds() fails the render with std::bad_alloc, and the
// image keeps its bounds, its pixels, its file and its count in the cache
TEST_F(DiskCacheTest, GrownImageOnAFullDiskKeepsItsBounds)
{
    const ImageKey key = makeKey(0x7777777777777777ULL);
    const ImageParamsPtr params = Image::makeParams(RectD(0., 0., 32., 24.), RectI(0, 0, 16, 16), 1., 0, false,
                                                    ImagePlaneDesc::getRGBAComponents(), eImageBitDepthByte,
                                                    eImagePremultiplicationPremultiplied, eImageFieldingOrderNone,
                                                    eStorageModeDisk);
    const RectI bounds(0, 0, 16, 16);
    ImagePtr image;
    _cache->getOrCreate(key, params, NULL, &image);
    ASSERT_TRUE( bool(image) );
    image->allocateMemory();
    ASSERT_TRUE( image->isStoredOnDisk() );
    {
        Image::WriteAccess w( image.get() );
        for (int y = 0; y < 16; ++y) {
            for (int x = 0; x < 16; ++x) {
                unsigned char* pix = w.pixelAt(x, y);
                for (int c = 0; c < 4; ++c) {
                    pix[c] = (unsigned char)(x + 16 * y + c);
                }
            }
        }
    }
    image->markForRendered(bounds);
    const QString file = QString::fromUtf8( image->getFilePath().c_str() );
    ASSERT_EQ( (qint64)kImageBytes, QFileInfo(file).size() );
    const std::size_t memorySize = _cache->getMemoryCacheSize();

    {
        // the limit is process-wide: set just around the call (a file of another thread can't grow past 2 kB
        // meanwhile), and restored with the SIGXFSZ handler however the block ends, so that the next tests of the
        // process write their files as usual
        FileSizeLimit limit(2 * kImageBytes);
        if ( !limit.isSet() ) {
            NatronTest::skip("RLIMIT_FSIZE can't be set: " + limit.error());

            return;
        }
        // (an ASSERT: after another exception, the file may be left unmapped, and reading the image would crash)
        ASSERT_THROW(image->ensureBounds(RectI(0, 0, 32, 24), true), std::bad_alloc) << "the file can't grow";
    }
    EXPECT_EQ( bounds, image->getBounds() );
    EXPECT_TRUE( image->isStoredOnDisk() );
    EXPECT_EQ( file, QString::fromUtf8( image->getFilePath().c_str() ) );
    EXPECT_EQ( (qint64)kImageBytes, QFileInfo(file).size() ) << "the file got its former size back";
    EXPECT_EQ( memorySize, _cache->getMemoryCacheSize() );
    Image::ReadAccess r( image.get() );
    EXPECT_EQ( 5 + 16 * 7 + 2, (int)r.pixelAt(5, 7)[2] ) << "a pixel kept";
    EXPECT_EQ( (15 + 16 * 15 + 3) % 256, (int)r.pixelAt(15, 15)[3] ) << "the last pixel kept";
}
#endif // !_WIN32

// #1265, #2276: the --cache-dir option takes precedence over NATRON_DISK_CACHE_PATH, which takes precedence over the
// "Disk cache path" preference (see their documentation); a folder of the variable or of the preference that can't be
// created is skipped. The Tests binary
// runs with --cache-dir (see wmain.cpp): changing the environment variable or the preference does not move its caches.
TEST(DiskCacheLocation, OptionOverridesEnvironmentVariableOverridesPreference)
{
    const QString base = QDir::tempPath() + QString::fromUtf8("/NatronTest1265-%1").arg( QCoreApplication::applicationPid() );
    const QString optionPath = base + QString::fromUtf8("/option");
    const QString envPath = base + QString::fromUtf8("/env");
    const QString prefPath = base + QString::fromUtf8("/pref");
    const QString defaultPath = base + QString::fromUtf8("/default");
    // a folder below a file can't be created
    const QString notAFolder = base + QString::fromUtf8("/file");
    QDir().mkpath(base);
    {
        QFile f(notAFolder);
        ASSERT_TRUE( f.open(QIODevice::WriteOnly) );
    }
    const QString impossible = notAFolder + QString::fromUtf8("/cache");
    const QString none;

    EXPECT_EQ( optionPath, AppManager::chooseDiskCacheLocation(optionPath, envPath, prefPath, defaultPath) );
    EXPECT_EQ( envPath, AppManager::chooseDiskCacheLocation(none, envPath, prefPath, defaultPath) );
    EXPECT_EQ( prefPath, AppManager::chooseDiskCacheLocation(none, none, prefPath, defaultPath) );
    EXPECT_EQ( defaultPath, AppManager::chooseDiskCacheLocation(none, none, none, defaultPath) );
    // a folder of the environment variable or of the preference that can't be created is skipped
    EXPECT_EQ( prefPath, AppManager::chooseDiskCacheLocation(none, impossible, prefPath, defaultPath) );
    EXPECT_EQ( defaultPath, AppManager::chooseDiskCacheLocation(none, impossible, impossible, defaultPath) );
    // the folder of --cache-dir is never skipped: Natron doesn't start if it can't be created (run_cache_dir_test.py)
    EXPECT_EQ( impossible, AppManager::chooseDiskCacheLocation(impossible, envPath, prefPath, defaultPath) );
    // the chosen folders of the variable and of the preference were created (the one of --cache-dir is created by
    // AppManager::loadFromArgs())
    EXPECT_FALSE( QDir(optionPath).exists() );
    EXPECT_TRUE( QDir(envPath).exists() );
    EXPECT_TRUE( QDir(prefPath).exists() );

    // this process: the --cache-dir folder, whatever the environment variable and the preference say
    const QByteArray oldEnv = qgetenv(NATRON_DISK_CACHE_PATH_ENV_VAR);
    const QString oldLocation = appPTR->getDiskCacheLocation();
    KnobPathPtr prefKnob = std::dynamic_pointer_cast<KnobPath>( appPTR->getCurrentSettings()->getKnobByName("diskCachePath") );
    ASSERT_TRUE( bool(prefKnob) );
    const std::string oldPref = prefKnob->getValue();
    qputenv( NATRON_DISK_CACHE_PATH_ENV_VAR, envPath.toUtf8() );
    prefKnob->setValue( prefPath.toStdString() ); // refreshes the location
    // setting the preference leaves the environment variable alone (#1265)
    EXPECT_EQ( envPath.toStdString(), std::string( qgetenv(NATRON_DISK_CACHE_PATH_ENV_VAR).constData() ) );
    appPTR->refreshDiskCacheLocation();
    EXPECT_EQ( oldLocation.toStdString(), appPTR->getDiskCacheLocation().toStdString() );
    EXPECT_FALSE( appPTR->isDefaultDiskCacheLocation() );

    // Restore the previous state
    prefKnob->setValue(oldPref);
    if ( oldEnv.isEmpty() ) {
        qunsetenv(NATRON_DISK_CACHE_PATH_ENV_VAR);
    } else {
        qputenv(NATRON_DISK_CACHE_PATH_ENV_VAR, oldEnv);
    }
    appPTR->refreshDiskCacheLocation();
    EXPECT_EQ( oldLocation.toStdString(), appPTR->getDiskCacheLocation().toStdString() );
    QDir(base).removeRecursively();
}

// #2276: the cache version of a folder other than the default one is in a file of that folder, not in the user's
// preferences (where a test run made an installed Natron of another cache version clear its disk caches): the
// previous version is read from it (the current one without a file, as for a folder of an earlier Natron, whose
// restore files have their own version; 0 for an unreadable file), and the current one is written.
TEST(DiskCacheLocation, CacheVersionFileOfTheFolder)
{
    const QString folder = QDir::tempPath() + QString::fromUtf8("/NatronTest2276-%1").arg( QCoreApplication::applicationPid() );
    QDir(folder).removeRecursively();
    ASSERT_TRUE( QDir().mkpath(folder) );
    const QString path = folder + QString::fromUtf8("/" kNatronCacheVersionFileName);

    EXPECT_EQ( NATRON_CACHE_VERSION, AppManager::exchangeCacheVersionInFolder(folder) ); // no file: the caches are kept
    ASSERT_TRUE( QFile::exists(path) );
    EXPECT_EQ( NATRON_CACHE_VERSION, AppManager::exchangeCacheVersionInFolder(folder) );
    {
        QFile f(path);
        ASSERT_TRUE( f.open(QIODevice::WriteOnly) );
        f.write("not a version\n");
    }
    EXPECT_EQ( 0, AppManager::exchangeCacheVersionInFolder(folder) );
    {
        QFile f(path);
        ASSERT_TRUE( f.open(QIODevice::WriteOnly) );
        f.write( QByteArray::number(NATRON_CACHE_VERSION + 1) );
    }
    EXPECT_EQ( NATRON_CACHE_VERSION + 1, AppManager::exchangeCacheVersionInFolder(folder) );
    QFile f(path);
    ASSERT_TRUE( f.open(QIODevice::ReadOnly) );
    EXPECT_EQ( QByteArray::number(NATRON_CACHE_VERSION), f.readAll().trimmed() );
    f.close();

    // this process (--cache-dir, see wmain.cpp) has recorded its version in its folder
    QFile own( appPTR->getDiskCacheLocation() + QString::fromUtf8("/" kNatronCacheVersionFileName) );
    ASSERT_TRUE( own.open(QIODevice::ReadOnly) );
    EXPECT_EQ( QByteArray::number(NATRON_CACHE_VERSION), own.readAll().trimmed() );
    QDir(folder).removeRecursively();
}

// #2276: the default folder keeps its cache version in the preferences: it is recognized through a symbolic link, and
// with another case where the file system ignores it (macOS, Windows), or it would get a version file
TEST(DiskCacheLocation, SameFolder)
{
    const QString base = QDir::tempPath() + QString::fromUtf8("/NatronTest2276-same-%1").arg( QCoreApplication::applicationPid() );
    const QString folder = base + QString::fromUtf8("/Folder");
    const QString other = base + QString::fromUtf8("/other");
    ASSERT_TRUE( QDir().mkpath(folder) );
    ASSERT_TRUE( QDir().mkpath(other) );
    EXPECT_TRUE( AppManager::isSameFolder(folder, folder + QString::fromUtf8("/")) );
    EXPECT_TRUE( AppManager::isSameFolder(folder, other + QString::fromUtf8("/../Folder")) );
    EXPECT_FALSE( AppManager::isSameFolder(folder, other) );
    // folders that don't exist: compared by their paths
    EXPECT_TRUE( AppManager::isSameFolder( base + QString::fromUtf8("/none"), base + QString::fromUtf8("/x/../none") ) );
    EXPECT_FALSE( AppManager::isSameFolder( base + QString::fromUtf8("/none"), base + QString::fromUtf8("/none2") ) );
#ifndef _WIN32
    const QString link = base + QString::fromUtf8("/link");
    ASSERT_TRUE( QFile::link(folder, link) );
    EXPECT_TRUE( AppManager::isSameFolder(folder, link) );
    EXPECT_FALSE( AppManager::isSameFolder(other, link) );
#endif
    const QString otherCase = base + QString::fromUtf8("/FOLDER");
    if ( QFileInfo::exists(otherCase) ) { // a case-insensitive file system
        EXPECT_TRUE( AppManager::isSameFolder(folder, otherCase) );
    }
    QDir(base).removeRecursively();
}

// #2276: --cache-dir <folder> is parsed, made absolute, and needs a folder
TEST(DiskCacheLocation, CacheDirOption)
{
    const QString natron = QString::fromUtf8("Natron");
    EXPECT_TRUE( CLArgs(QStringList() << natron << QString::fromUtf8("--no-settings"), false).getCacheDir().isEmpty() );
    const QString folder = QDir::tempPath() + QString::fromUtf8("/NatronTest2276-option");
    CLArgs cl(QStringList() << natron << QString::fromUtf8("--cache-dir") << folder << QString::fromUtf8("--no-settings"), false);
    EXPECT_FALSE( cl.getError() );
    EXPECT_EQ( QFileInfo(folder).absoluteFilePath(), cl.getCacheDir() );
    EXPECT_TRUE( cl.isLoadedUsingDefaultSettings() );
    CLArgs relative(QStringList() << natron << QString::fromUtf8("--cache-dir") << QString::fromUtf8("rel/cache"), false);
    EXPECT_EQ( QDir::current().absoluteFilePath( QString::fromUtf8("rel/cache") ), relative.getCacheDir() );
    // without a folder
    EXPECT_TRUE( bool( CLArgs(QStringList() << natron << QString::fromUtf8("--cache-dir"), false).getError() ) );
    const QStringList noFolder = QStringList() << natron << QString::fromUtf8("--cache-dir") << QString::fromUtf8("--no-settings");
    EXPECT_TRUE( bool( CLArgs(noFolder, false).getError() ) );
}

// #192: resize() creates a sparse file on Unix, reserve() allocates its disk space so that writing to it is safe.
TEST(MemoryFileTest, ReserveAllocatesDiskSpace)
{
    const std::string path = ( QDir::tempPath() + QString::fromUtf8("/NatronTest192-%1").arg( QCoreApplication::applicationPid() ) ).toStdString();
    const std::size_t size = 1024 * 1024;
    MemoryFile f(path, MemoryFile::eFileOpenModeEnumIfExistsTruncateElseCreate);
    f.resize(size);
    EXPECT_NO_THROW( f.reserve(0, size) );
    EXPECT_NO_THROW( f.reserve(size / 2, size / 4) ); // already allocated
    ASSERT_TRUE( f.data() != NULL );
#ifndef _WIN32
    struct stat st;
    ASSERT_EQ( 0, ::stat(path.c_str(), &st) );
    EXPECT_GE( (unsigned long long)st.st_blocks * 512ULL, (unsigned long long)size );
#endif
    std::memset(f.data(), 1, size);
    EXPECT_EQ(1, f.data()[size - 1]);
    EXPECT_TRUE( f.flush(MemoryFile::eFlushTypeSync, NULL, 0) );
#ifndef _WIN32
    // The reserved blocks are those of the data (they back the start of the file), not more blocks
    ASSERT_EQ( 0, ::stat(path.c_str(), &st) );
    EXPECT_LT( (unsigned long long)st.st_blocks * 512ULL, 2ULL * size );
#endif
    f.remove();
}

// #192: when the disk is full, reserve() throws, instead of letting the writes to the mapping crash Natron (SIGBUS).
// Needs a small volume, e.g. on macOS a 32 MB disk image:
//   hdiutil create -size 32m -fs APFS -volname NatronTest /tmp/small.dmg
//   hdiutil attach -nobrowse -mountpoint /tmp/small /tmp/small.dmg
//   NATRON_TEST_SMALL_VOLUME=/tmp/small Tests --gtest_filter=MemoryFileTest.*
// or on Linux a 32 MB tmpfs (as the Linux jobs of ci.yml and tsan.yml):
//   sudo mount -t tmpfs -o size=32m,mode=1777 natron-small-volume /mnt/small
TEST(MemoryFileTest, ReserveFailsWhenTheDiskIsFull)
{
    const QString dir = QString::fromUtf8( qgetenv("NATRON_TEST_SMALL_VOLUME") );
    if ( dir.isEmpty() ) {
        NatronTest::skip("set NATRON_TEST_SMALL_VOLUME to a directory on a small volume");

        return;
    }
    const qint64 available = QStorageInfo(dir).bytesAvailable();
    if ( (available <= 0) || ( available > 512LL * 1024 * 1024 ) ) {
        NatronTest::skip("NATRON_TEST_SMALL_VOLUME must have less than 512 MB free");

        return;
    }
    const std::string path = ( dir + QString::fromUtf8("/NatronTest192-%1").arg( QCoreApplication::applicationPid() ) ).toStdString();
    // More than the free space
    const std::size_t size = (std::size_t)available + 64 * 1024 * 1024;
    MemoryFile f(path, MemoryFile::eFileOpenModeEnumIfExistsTruncateElseCreate);
    try {
        f.resize(size);
    } catch (const std::exception& e) {
        // A file system without sparse files (e.g. HFS+) already fails here, which is fine
        std::cerr << "resize() failed: " << e.what() << std::endl;
        f.remove();

        return;
    }
    EXPECT_THROW( f.reserve(0, size), std::runtime_error );
    // reserve() must not have filled the disk: on a full APFS volume, a file can't even be deleted
    f.remove();
    EXPECT_FALSE( QFile::exists( QString::fromUtf8( path.c_str() ) ) );
}

#ifndef _WIN32
// #3033: a resize() that fails because the file can't grow (a full disk; here the file size limit of the process, as in
// DiskCacheTest.GrownImageOnAFullDiskKeepsItsBounds) leaves the file mapped at its former size: data() used to point at
// a range that was no longer mapped, which a later munmap() would remove from under another mapping
TEST(MemoryFileTest, FailedResizeKeepsTheMapping)
{
    const std::string path = ( QDir::tempPath() + QString::fromUtf8("/NatronTest3033-%1").arg( QCoreApplication::applicationPid() ) ).toStdString();
    const std::size_t size = 16 * 1024;
    MemoryFile f(path, MemoryFile::eFileOpenModeEnumIfExistsTruncateElseCreate);
    f.resize(size);
    ASSERT_TRUE( f.data() != NULL );
    std::memset(f.data(), 7, size);
    {
        FileSizeLimit limit(2 * size);
        if ( !limit.isSet() ) {
            f.remove();
            NatronTest::skip("RLIMIT_FSIZE can't be set: " + limit.error());

            return;
        }
        EXPECT_THROW(f.resize(4 * size), std::runtime_error) << "the file can't grow";
    }
    EXPECT_EQ( size, f.size() );
    ASSERT_TRUE( f.data() != NULL );
    // msync() fails with ENOMEM on a range that is not mapped (an ASSERT: reading it would crash)
    ASSERT_EQ( 0, ::msync(f.data(), f.size(), MS_ASYNC) ) << "data() is mapped: " << std::strerror(errno);
    EXPECT_EQ( 7, (int)f.data()[size - 1] ) << "the data is kept";
    f.remove();
}

// #3033: the file of a MemoryFile without a mapping (an empty file, or after a failed mapping) is closed by the
// destructor; it used to stay open
TEST(MemoryFileTest, FileWithoutMappingIsClosed)
{
    const std::string path = ( QDir::tempPath() + QString::fromUtf8("/NatronTest3033-%1").arg( QCoreApplication::applicationPid() ) ).toStdString();
    // open() gives the lowest free file descriptor: the one that the MemoryFile gets, if no other thread opens a file
    const int before = ::open("/dev/null", O_RDONLY);
    ASSERT_GE(before, 0);
    ::close(before);
    {
        MemoryFile f(path, MemoryFile::eFileOpenModeEnumIfExistsTruncateElseCreate);
        EXPECT_TRUE( f.data() == NULL ) << "an empty file has no mapping";
    }
    const int after = ::open("/dev/null", O_RDONLY);
    ASSERT_GE(after, 0);
    ::close(after);
    EXPECT_EQ(before, after) << "the file of the MemoryFile is closed";
    QFile::remove( QString::fromUtf8( path.c_str() ) );
}
#endif // !_WIN32

// #1594: the restore file (the table of contents) used to be truncated and rewritten in place on every project save,
// so another Natron process restoring it (or a crash during the write) could see an empty or partial file.
// Here a thread reads it while the cache rewrites it: every read must be a complete table of contents.
TEST_F(DiskCacheTest, RestoreFileIsReplacedAtomically)
{
    const int nEntries = 50;
    for (int i = 0; i < nEntries; ++i) {
        createImageOnDisk( _cache, makeKey(0x1000000000000000ULL + i), 0 );
    }
    ASSERT_EQ( (std::size_t)nEntries, allEntries(_cache).size() );
    ASSERT_TRUE( _cache->writeRestoreFile() );
    const QString restoreFilePath = QString::fromUtf8( _cache->getRestoreFilePath().c_str() );

    std::atomic<bool> writing(true);
    int reads = 0;
    int badReads = 0;
    std::string firstError;
    std::thread reader([&]() {
        while ( writing.load() ) {
            QFile f(restoreFilePath);
            // On Windows, the file may be missing or locked while it is replaced
            if ( !f.open(QIODevice::ReadOnly) ) {
                std::this_thread::yield();
                continue;
            }
            const QByteArray bytes = f.readAll();
            f.close();
            // let the writer replace the file (on Windows, it can't while the file is open)
            std::this_thread::yield();
            ++reads;
            std::istringstream data( std::string( bytes.constData(), bytes.size() ) );
            ImageCache::CacheTOC toc;
            try {
                boost::archive::binary_iarchive iArchive(data);
                unsigned int version = 0;
                iArchive >> version;
                iArchive >> toc;
                if (toc.size() != (std::size_t)nEntries) {
                    throw std::runtime_error("wrong number of entries");
                }
            } catch (const std::exception& e) {
                if (badReads == 0) {
                    firstError = std::string(e.what()) + " (" + std::to_string( bytes.size() ) + " bytes)";
                }
                ++badReads;
            }
        }
    });
    int writes = 0;
    for (int i = 0; i < 100; ++i) {
        // On Windows, replacing the file fails while the reader has it open: the previous file is kept
        if ( _cache->writeRestoreFile() ) {
            ++writes;
        }
    }
    writing = false;
    reader.join();

    EXPECT_GT(writes, 0);
    EXPECT_GT(reads, 0);
    EXPECT_EQ(0, badReads) << "out of " << reads << " reads; first error: " << firstError;
    // No temporary file is left next to it
    const QStringList files = QDir( _cache->getCachePath() ).entryList(QDir::Files | QDir::Hidden);
    EXPECT_EQ( QStringList() << QFileInfo(restoreFilePath).fileName(), files );
}

// #1815: Cache::readRestoreFile() reads back the table of contents that Cache::writeRestoreFile() wrote, also when
// it contains the bytes that a text-mode read changes on Windows: CR-LF (0x0D 0x0A) becomes LF, and 0x1A ends the
// file (#1594). A file of another cache version, or a truncated one, is reported as such.
TEST_F(DiskCacheTest, RestoreFileRoundTrip)
{
    // The node hashes are serialized as they are, so the file contains these bytes
    const U64 hashes[] = { 0x0D0A0D0A0D0A0D0AULL, 0x1A1A1A1A1A1A1A1AULL, 0x0A0D1A0D0A1A0D0AULL };
    for (U64 hash : hashes) {
        createImageOnDisk( _cache, makeKey(hash), 0 );
    }
    // A lookup makes the first entry the most recently used one: the LRU order is now hashes[1], hashes[2], hashes[0]
    {
        std::list<ImagePtr> found;
        ASSERT_TRUE( _cache->get(makeKey(hashes[0]), &found) );
    }
    _cache->clearInMemoryPortion(false);
    const std::vector<U64> lruOrder = { hashes[1], hashes[2], hashes[0] };
    ASSERT_TRUE( _cache->writeRestoreFile() );
    QFile file( QString::fromUtf8( _cache->getRestoreFilePath().c_str() ) );
    ASSERT_TRUE( file.open(QIODevice::ReadOnly) );
    const QByteArray bytes = file.readAll();
    file.close();
    ASSERT_TRUE( bytes.contains("\r\n") );
    ASSERT_TRUE( bytes.contains('\x1a') );

    ImageCache::CacheTOC toc;
    ASSERT_EQ( eRestoreFileStatusRead, _cache->readRestoreFile(&toc) );
    std::vector<U64> readHashes;
    for (ImageCache::CacheTOC::const_iterator it = toc.begin(); it != toc.end(); ++it) {
        readHashes.push_back( it->key.getTreeVersion() );
    }
    EXPECT_EQ(lruOrder, readHashes) << "the table of contents goes from the least to the most recently used entry";

    // The entries are restored from it, and keep their LRU order
    _cache.reset();
    _cache = makeCache();
    _cache->restore(toc);
    EXPECT_EQ( toc.size(), allEntries(_cache).size() );
    {
        ASSERT_TRUE( _cache->writeRestoreFile() );
        ImageCache::CacheTOC restoredToc;
        ASSERT_EQ( eRestoreFileStatusRead, _cache->readRestoreFile(&restoredToc) );
        std::vector<U64> restoredHashes;
        for (ImageCache::CacheTOC::const_iterator it = restoredToc.begin(); it != restoredToc.end(); ++it) {
            restoredHashes.push_back( it->key.getTreeVersion() );
        }
        EXPECT_EQ(lruOrder, restoredHashes) << "a restored cache keeps the LRU order";
    }

    // A cache of another version doesn't read it
    {
        const ImageCache otherVersion(_cacheName, NATRON_CACHE_VERSION + 1, 1024ULL * 1024ULL, 0.);
        ImageCache::CacheTOC otherToc;
        EXPECT_EQ( eRestoreFileStatusOtherVersion, otherVersion.readRestoreFile(&otherToc) );
        EXPECT_TRUE( otherToc.empty() );
    }

    // A truncated file
    ASSERT_TRUE( file.open(QIODevice::WriteOnly | QIODevice::Truncate) );
    file.write( bytes.left(bytes.size() / 2) );
    file.close();
    ImageCache::CacheTOC truncatedToc;
    EXPECT_EQ( eRestoreFileStatusUnreadable, _cache->readRestoreFile(&truncatedToc) );
    EXPECT_TRUE( truncatedToc.empty() );
}

// #1112: the restore cleanup of a tiled cache (the viewer cache) removes the files of its folder that are not
// referenced by the table of contents, and keeps the tile files that are.
TEST_F(DiskCacheTest, TiledRestoreRemovesUnreferencedFiles)
{
    typedef Cache<FrameEntry> TileCache;
    const std::string name = _cacheName + "Tiled";
    const RectI bounds(0, 0, 16, 16);
    const std::size_t tileBytes = 16 * 16 * 4;
    std::shared_ptr<TileCache> cache = std::make_shared<TileCache>(name, NATRON_CACHE_VERSION, 1024ULL * 1024ULL * 1024ULL, 0.);
    cache->setTiled(true, tileBytes);
    const QString cachePath = cache->getCachePath();
    QDir(cachePath).removeRecursively();
    QDir().mkpath(cachePath);

    FrameKey key(_holder.get(), 1, 0x9999999999999999ULL, 1., 1., (int)eViewerColorSpaceSRGB, (int)eImageBitDepthByte,
                 (int)eDisplayChannelsRGB, ViewIdx(0), TextureRect(0, 0, 16, 16, 1, 1.), 0, "Input1",
                 ImagePlaneDesc::getRGBAComponents(), std::string(), false, false);
    QString usedFile;
    {
        FrameParamsPtr params = std::make_shared<FrameParams>(bounds, (int)eImageBitDepthByte, bounds, ImagePtr());
        FrameEntryPtr entry;
        cache->getOrCreate(key, params, NULL, &entry);
        ASSERT_TRUE( bool(entry) );
        entry->allocateMemory();
        ASSERT_TRUE( entry->isStoredOnDisk() );
        usedFile = QString::fromUtf8( entry->getFilePath().c_str() );
    }
    ASSERT_TRUE( QFile::exists(usedFile) );
    const QStringList orphans = QStringList()
                                << cachePath + QString::fromUtf8("/CachePart99")
                                << cachePath + QString::fromUtf8("/stray.txt");
    Q_FOREACH(const QString &orphan, orphans) {
        createFile(orphan);
    }

    TileCache::CacheTOC toc;
    cache->save(&toc);
    ASSERT_EQ( 1U, toc.size() );
    cache->waitForDeleterThread();
    cache.reset();

    cache = std::make_shared<TileCache>(name, NATRON_CACHE_VERSION, 1024ULL * 1024ULL * 1024ULL, 0.);
    cache->setTiled(true, tileBytes);
    cache->restore(toc);
    Q_FOREACH(const QString &orphan, orphans) {
        EXPECT_FALSE( QFile::exists(orphan) ) << orphan.toStdString();
    }
    EXPECT_TRUE( QFile::exists(usedFile) );
    {
        std::list<FrameEntryPtr> found;
        EXPECT_TRUE( cache->get(key, &found) );
    }
    cache->waitForDeleterThread();
    cache.reset();
    QDir(cachePath).removeRecursively();
}

// Each process keeps a file locked in <disk cache location>/Instances: the file of another running process means
// that the caches are shared (and they are then not restored nor wiped), and the file of a process that is gone is
// removed. On a local file system the lock is trusted whatever the host name (it changes with the network on macOS);
// on a network file system (not tested here), the files of other hosts are in use until they are 2 hours old.
TEST(DiskCacheLocation, DetectsOtherProcesses)
{
    if ( appPTR->isDiskCacheUsedByAnotherProcess() ) {
        NatronTest::skip("another Natron process uses the disk cache location");

        return;
    }
    const QString folder = appPTR->getDiskCacheLocation() + QString::fromUtf8("/Instances");
    ASSERT_TRUE( QDir(folder).exists() );
    // Files of other processes (simulated in this process: the lock of another open file conflicts), with the
    // current name format, from this host and from another host, and with the format of earlier builds
    const QStringList names = QStringList()
                              << QSysInfo::machineHostName() + QString::fromUtf8("@1-00000000-0000-0000-0000-000000000001.lock")
                              << QString::fromUtf8("other-host.invalid@1-00000000-0000-0000-0000-000000000002.lock")
                              << QString::fromUtf8("other-host.invalid-1.lock");
    Q_FOREACH(const QString &name, names) {
        const QString otherPath = folder + QLatin1Char('/') + name;
        {
            QFile other(otherPath);
            ASSERT_TRUE( other.open(QIODevice::ReadWrite) );
#ifndef _WIN32
            ASSERT_EQ( 0, ::flock(other.handle(), LOCK_EX | LOCK_NB) );
#endif
            EXPECT_TRUE( appPTR->isDiskCacheUsedByAnotherProcess() ) << name.toStdString();
            EXPECT_TRUE( QFile::exists(otherPath) ) << name.toStdString();
        } // closing the file releases the lock, as when the process exits
        EXPECT_FALSE( appPTR->isDiskCacheUsedByAnotherProcess() ) << name.toStdString();
        EXPECT_FALSE( QFile::exists(otherPath) ) << name.toStdString(); // the stale file was removed
    }

    // While another process uses the caches, wiping them doesn't delete the cache folders
    const QString otherPath = folder + QLatin1Char('/') + names.front();
    const QString marker = appPTR->getDiskCacheLocation() + QString::fromUtf8("/DiskCache/ab/NatronTest-other-process." NATRON_CACHE_FILE_EXT);
    QDir().mkpath( QFileInfo(marker).absolutePath() );
    createFile(marker);
    {
        QFile other(otherPath);
        ASSERT_TRUE( other.open(QIODevice::ReadWrite) );
#ifndef _WIN32
        ASSERT_EQ( 0, ::flock(other.handle(), LOCK_EX | LOCK_NB) );
#endif
        EXPECT_FALSE( appPTR->wipeAndCreateDiskCacheStructure() );
        EXPECT_TRUE( QFile::exists(marker) );
    }
    EXPECT_TRUE( appPTR->wipeAndCreateDiskCacheStructure() );
    EXPECT_FALSE( QFile::exists(marker) );
}

// On a network file system, the other hosts consider the file of this process stale if it isn't touched. It is touched
// by a thread, since NatronRenderer and the background renders never run an event loop: check that it happens
// without one (this test doesn't run any).
TEST(DiskCacheLocation, InstanceFileIsTouchedWithoutEventLoop)
{
    const QString folder = appPTR->getDiskCacheLocation() + QString::fromUtf8("/Instances");
    const QStringList own = QDir(folder).entryList(QStringList() << QString::fromUtf8("*@%1-*.lock").arg( QCoreApplication::applicationPid() ), QDir::Files);
    ASSERT_EQ( 1, own.size() );
    const QString path = folder + QLatin1Char('/') + own.front();
    {
        QFile f(path);
        ASSERT_TRUE( f.open(QIODevice::ReadWrite) );
        ASSERT_TRUE( f.setFileTime(QDateTime(QDate(2000, 1, 1), QTime(0, 0)), QFileDevice::FileModificationTime) );
    }
    ASSERT_GT( QFileInfo(path).lastModified().secsTo( QDateTime::currentDateTime() ), 3600LL );

    appPTR->setDiskCacheInstanceFileTouchInterval(20);
    bool touched = false;
    for (int i = 0; i < 100 && !touched; ++i) {
        std::this_thread::sleep_for( std::chrono::milliseconds(20) );
        touched = QFileInfo(path).lastModified().secsTo( QDateTime::currentDateTime() ) < 60;
    }
    appPTR->setDiskCacheInstanceFileTouchInterval(10 * 60 * 1000);
    EXPECT_TRUE(touched);
}

// #1812: the frame range of a DiskCache node set to "Project frame range" follows the project's. The frame range of a
// node is cached under its hash, which doesn't depend on the project range, so the old range was returned.
TEST(DiskCacheNode, ProjectFrameRangeFollowsTheProject)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    CreateNodeArgs args(PLUGINID_NATRON_DISKCACHE, project);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    NodePtr node = app->createNode(args);
    ASSERT_TRUE( bool(node) );
    KnobIntPtr projectRange = std::dynamic_pointer_cast<KnobInt>( project->getKnobByName("frameRange") );
    ASSERT_TRUE( bool(projectRange) );
    // Restores the project range and destroys the node, also when an assertion fails
    struct Restore
    {
        NodePtr node;
        KnobIntPtr range;
        int first, last;

        ~Restore()
        {
            range->setValue(first, ViewSpec::all(), 0);
            range->setValue(last, ViewSpec::all(), 1);
            node->destroyNode(true, false);
        }
    } restore = { node, projectRange, projectRange->getValue(0), projectRange->getValue(1) };

    KnobChoicePtr frameRange = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("frameRange") );
    ASSERT_TRUE( bool(frameRange) );
    frameRange->setValue(1); // Project frame range

    EffectInstancePtr effect = node->getEffectInstance();
    projectRange->setValue(1, ViewSpec::all(), 0);
    projectRange->setValue(10, ViewSpec::all(), 1);
    double first = 0., last = 0.;
    effect->getFrameRange_public(effect->getHash(), &first, &last);
    EXPECT_EQ(1., first);
    EXPECT_EQ(10., last);

    projectRange->setValue(5, ViewSpec::all(), 0);
    projectRange->setValue(20, ViewSpec::all(), 1);
    effect->getFrameRange_public(effect->getHash(), &first, &last);
    EXPECT_EQ(5., first);
    EXPECT_EQ(20., last);
}
