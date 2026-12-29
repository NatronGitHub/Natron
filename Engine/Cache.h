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

#ifndef NATRON_ENGINE_ABSTRACTCACHE_H
#define NATRON_ENGINE_ABSTRACTCACHE_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <vector>
#include <sstream> // stringstream
#include <fstream>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <set>
#include <cstddef>
#include <utility>
#include <algorithm> // min, max, find
#include <limits>
#include <string>
#include <stdexcept>

#include "Global/GlobalDefines.h"
#include "Global/StrUtils.h"

GCC_DIAG_OFF(deprecated)
#include <QMutex>
#include <QThread>
#include <QWaitCondition>
#include <QMutexLocker>
#include <QObject>
#include <QBuffer>
#include <QRunnable>
GCC_DIAG_ON(deprecated)

#include "Engine/AppManager.h" //for access to settings
#include "Engine/CacheEntry.h"
#include "Engine/ImageLocker.h"
#include "Engine/LRUHashTable.h"
#include "Engine/MemoryInfo.h" // getSystemTotalRAM
#include "Engine/Settings.h"
#include "Engine/StandardPaths.h"

#include "Engine/EngineFwd.h"

//Beyond that percentage of occupation, the cache will start evicting LRU entries
#define NATRON_CACHE_LIMIT_PERCENT 0.9

#define NATRON_TILE_CACHE_FILE_SIZE_BYTES 2000000000

///When defined, number of opened files, memory size and disk size of the cache are printed whenever there's activity.
//#define NATRON_DEBUG_CACHE

NATRON_NAMESPACE_ENTER

// What Cache::readRestoreFile() found
enum RestoreFileStatusEnum
{
    eRestoreFileStatusRead, // the table of contents was read
    eRestoreFileStatusNotOpened, // the file could not be opened
    eRestoreFileStatusOtherVersion, // the file is that of another cache version
    eRestoreFileStatusUnreadable, // the file is truncated or corrupt
};

/**
 * @brief The point of this thread is to delete the content of the list in a separate thread so the thread calling
 * get() doesn't wait for all the entries to be deleted (which can be expensive for large images)
 **/
template <typename T>
class DeleterThread
    : public QThread
{
    // protects _entriesQueue (_entriesQueueNotEmptyCond); taken after mustQuitMutex, never before it
    mutable QMutex _entriesQueueMutex;
    std::list<std::shared_ptr<T> >_entriesQueue;
    QWaitCondition _entriesQueueNotEmptyCond;
    CacheAPI* cache;
    // protects mustQuit (mustQuitCond); taken before _entriesQueueMutex
    QMutex mustQuitMutex;
    QWaitCondition mustQuitCond;
    bool mustQuit;

public:

    DeleterThread(CacheAPI* cache)
        : QThread()
        , _entriesQueueMutex()
        , _entriesQueue()
        , _entriesQueueNotEmptyCond()
        , cache(cache)
        , mustQuitMutex()
        , mustQuitCond()
        , mustQuit(false)
    {
        setObjectName( QString::fromUtf8("CacheDeleter") );
    }

    virtual ~DeleterThread()
    {
    }

    void appendToQueue(const std::list<std::shared_ptr<T> > & entriesToDelete)
    {
        if ( entriesToDelete.empty() ) {
            return;
        }

        {
            QMutexLocker k(&_entriesQueueMutex);
            _entriesQueue.insert( _entriesQueue.begin(), entriesToDelete.begin(), entriesToDelete.end() );
        }
        if ( !isRunning() ) {
            start();
        } else {
            QMutexLocker k(&_entriesQueueMutex);
            _entriesQueueNotEmptyCond.wakeOne();
        }
    }

    void quitThread()
    {
        if ( !isRunning() ) {
            return;
        }
        {
            QMutexLocker k(&mustQuitMutex);
            assert(!mustQuit);
            mustQuit = true;

            {
                QMutexLocker k2(&_entriesQueueMutex);
                _entriesQueue.push_back( std::shared_ptr<T>() );
                _entriesQueueNotEmptyCond.wakeOne();
            }
            while (mustQuit) {
                mustQuitCond.wait(k.mutex());
            }
        }
        // run() has reset mustQuit but may not have returned yet: wait until the thread is
        // finished, so that the QThread can be destroyed (else Qt aborts with "QThread:
        // Destroyed while thread is still running").
        wait();
    }

    bool isWorking() const
    {
        QMutexLocker k(&_entriesQueueMutex);

        return !_entriesQueue.empty();
    }

private:

    virtual void run() OVERRIDE FINAL
    {
        for (;; ) {
            bool quit;
            {
                QMutexLocker k(&mustQuitMutex);
                quit = mustQuit;
            }

            {
                std::shared_ptr<T> front;
                {
                    QMutexLocker k(&_entriesQueueMutex);
                    if ( quit && _entriesQueue.empty() ) {
                        k.unlock();
                        QMutexLocker k2(&mustQuitMutex);
                        assert(mustQuit);
                        mustQuit = false;
                        mustQuitCond.wakeOne();

                        return;
                    }
                    while ( _entriesQueue.empty() ) {
                        _entriesQueueNotEmptyCond.wait(k.mutex());
                    }

                    assert( !_entriesQueue.empty() );
                    front = _entriesQueue.front();
                    _entriesQueue.pop_front();
                }
                if (front) {
                    front->scheduleForDestruction();
                }
            } // front. After this scope, the image is guaranteed to be freed
            cache->notifyMemoryDeallocated();
        }
    }
};


/**
 * @brief The point of this thread is to remove entries that we are sure are no longer needed
 * e.g: they may have a hash that can no longer be produced
 **/
class CacheCleanerThread
    : public QThread
{
    // protects _requestsQueues, _pendingHashes and _paused (_requestsQueueNotEmptyCond). Taken after Cache::_lock
    // (latestNodeHash()) and after mustQuitMutex, never before them
    mutable QMutex _requestQueueMutex;
    struct CleanRequest
    {
        std::string holderID;
        U64 nodeHash = 0;
        bool removeAll = false; // quitThread() queues a default-initialized request
    };

    // The latest node hash queued for a holder, while a request of the holder (not removeAll) is queued or being
    // processed. A node's hash often changes several times in a row (its input is connected, then a parameter is set),
    // and the node may render with its latest hash before the earlier requests are processed: a request removes the
    // entries without the latest hash, not those without the hash it was queued with, which would remove the images
    // just rendered (#2222). A holder has at most one such request queued, which does the work of all of them.
    struct PendingHash
    {
        U64 latest = 0;
        bool queued = false; // a request of the holder is in _requestsQueues, not only being processed
    };

    std::list<CleanRequest> _requestsQueues;
    std::map<std::string, PendingHash> _pendingHashes;
    bool _paused;
    QWaitCondition _requestsQueueNotEmptyCond;
    CacheAPI* cache;
    // protects mustQuit (mustQuitCond); taken before _requestQueueMutex
    QMutex mustQuitMutex;
    QWaitCondition mustQuitCond;
    bool mustQuit;

public:

    CacheCleanerThread(CacheAPI* cache)
        : QThread()
        , _requestQueueMutex()
        , _requestsQueues()
        , _pendingHashes()
        , _paused(false)
        , _requestsQueueNotEmptyCond()
        , cache(cache)
        , mustQuitMutex()
        , mustQuitCond()
        , mustQuit(false)
    {
        setObjectName( QString::fromUtf8("CacheCleaner") );
    }

    virtual ~CacheCleanerThread()
    {
    }

    void appendToQueue(const std::string & holderID,
                       U64 nodeHash,
                       bool removeAll)
    {
        {
            QMutexLocker k(&_requestQueueMutex);
            if (!removeAll) {
                PendingHash& pending = _pendingHashes[holderID];
                pending.latest = nodeHash;
                if (pending.queued) {
                    return;
                }
                pending.queued = true;
            }
            CleanRequest r;
            r.holderID = holderID;
            r.nodeHash = nodeHash;
            r.removeAll = removeAll;
            _requestsQueues.push_back(r);
        }
        if ( !isRunning() ) {
            start();
        } else {
            QMutexLocker k(&_requestQueueMutex);
            _requestsQueueNotEmptyCond.wakeOne();
        }
    }

    void quitThread()
    {
        {
            QMutexLocker k(&_requestQueueMutex);
            _paused = false;
        }
        if ( !isRunning() ) {
            return;
        }
        {
            QMutexLocker k(&mustQuitMutex);
            assert(!mustQuit);
            mustQuit = true;

            {
                QMutexLocker k2(&_requestQueueMutex);
                CleanRequest r;
                _requestsQueues.push_back(r);
                _requestsQueueNotEmptyCond.wakeOne();
            }
            while (mustQuit) {
                mustQuitCond.wait(k.mutex());
            }
        }
        // as in DeleterThread::quitThread(): wait until run() has returned
        wait();
    }

    bool isWorking() const
    {
        QMutexLocker k(&_requestQueueMutex);

        return !_requestsQueues.empty();
    }

    /// For the tests: while paused, the thread takes no request from the queue. quitThread() resumes it.
    void setPaused(bool paused)
    {
        QMutexLocker k(&_requestQueueMutex);

        _paused = paused;
        if (!paused) {
            _requestsQueueNotEmptyCond.wakeOne();
        }
    }

    /// The latest node hash queued for the holder, or nodeHash if no request of the holder is queued or being processed
    U64 latestNodeHash(const std::string & holderID,
                       U64 nodeHash) const
    {
        QMutexLocker k(&_requestQueueMutex);
        const std::map<std::string, PendingHash>::const_iterator it = _pendingHashes.find(holderID);

        return it == _pendingHashes.end() ? nodeHash : it->second.latest;
    }

private:

    virtual void run() OVERRIDE FINAL
    {
        for (;; ) {
            bool quit;
            {
                QMutexLocker k(&mustQuitMutex);
                quit = mustQuit;
            }

            {
                CleanRequest front;
                {
                    QMutexLocker k(&_requestQueueMutex);
                    if ( quit && _requestsQueues.empty() ) {
                        k.unlock();
                        QMutexLocker k2(&mustQuitMutex);
                        assert(mustQuit);
                        mustQuit = false;
                        mustQuitCond.wakeOne();

                        return;
                    }
                    while ( _requestsQueues.empty() || _paused ) {
                        _requestsQueueNotEmptyCond.wait(k.mutex());
                    }

                    assert( !_requestsQueues.empty() );
                    front = _requestsQueues.front();
                    _requestsQueues.pop_front();
                    if (!front.removeAll) {
                        const std::map<std::string, PendingHash>::iterator it = _pendingHashes.find(front.holderID);
                        if ( it != _pendingHashes.end() ) {
                            it->second.queued = false;
                        }
                    }
                }
                cache->removeAllEntriesWithDifferentNodeHashForHolderPrivate(front.holderID, front.nodeHash, front.removeAll);
                if (!front.removeAll) {
                    QMutexLocker k(&_requestQueueMutex);
                    const std::map<std::string, PendingHash>::iterator it = _pendingHashes.find(front.holderID);
                    // unless a request of the holder was queued while this one was processed
                    if ( (it != _pendingHashes.end()) && !it->second.queued ) {
                        _pendingHashes.erase(it);
                    }
                }
            }
        }
    }
};


class CacheSignalEmitter
    : public QObject
{
    Q_OBJECT

public:
    CacheSignalEmitter()
    {
    }

    ~CacheSignalEmitter()
    {
    }

    void emitSignalClearedInMemoryPortion()
    {
        Q_EMIT clearedInMemoryPortion();
    }

    void emitClearedDiskPortion()
    {
        Q_EMIT clearedDiskPortion();
    }

    void emitAddedEntry(SequenceTime time)
    {
        Q_EMIT addedEntry(time);
    }

    void emitRemovedEntry(SequenceTime time,
                          int storage)
    {
        Q_EMIT removedEntry(time, storage);
    }

    void emitEntryStorageChanged(SequenceTime time,
                                 int oldStorage,
                                 int newStorage)
    {
        Q_EMIT entryStorageChanged(time, oldStorage, newStorage);
    }

Q_SIGNALS:

    void clearedInMemoryPortion();

    void clearedDiskPortion();

    void addedEntry(SequenceTime);
    void removedEntry(SequenceTime, int);
    void entryStorageChanged(SequenceTime, int, int);
};


/*
 * ValueType must be derived of CacheEntryHelper
 */
template<typename EntryType>
class Cache
    : public CacheAPI
{
    friend class CacheCleanerThread;
public:

    typedef typename EntryType::hash_type hash_type;
    typedef typename EntryType::data_t data_t;
    typedef typename EntryType::key_t key_t;
    typedef typename EntryType::param_t param_t;
    typedef std::shared_ptr<param_t> ParamsTypePtr;
    typedef std::shared_ptr<EntryType> EntryTypePtr;

    struct SerializedEntry;

    typedef std::list<SerializedEntry> CacheTOC;

public:
    typedef LRUHashTable<hash_type, EntryTypePtr> CacheContainer;
    typedef typename CacheContainer::iterator CacheIterator;
    typedef typename CacheContainer::const_iterator ConstCacheIterator;
    static std::list<EntryTypePtr> &  getValueFromIterator(CacheIterator it)
    {
        return it->second;
    }
    static const std::list<EntryTypePtr> &  getValueFromIterator(ConstCacheIterator it)
    {
        return it->second;
    }

private:


    std::size_t _maximumInMemorySize;     // the maximum size of the in-memory portion of the cache.(in % of the maximum cache size)
    std::size_t _maximumCacheSize;     // maximum size allowed for the cache
    std::size_t _memoryPressureCap;     // the maximum in-memory size while the system is short of memory, set by trimInMemoryPortion() (none: SIZE_MAX)

    /*mutable because we need to change modify it in the sealEntryInternal function which
         is called by an external object that have a const ref to the cache.
     */
    mutable std::size_t _memoryCacheSize;     // current size of the cache in bytes
    mutable std::size_t _diskCacheSize;
    // protects _memoryCacheSize, _diskCacheSize, _maximumInMemorySize, _maximumCacheSize and _memoryPressureCap
    // (_memoryFullCondition); a leaf among the cache's locks: taken after _lock, never before it
    mutable QMutex _sizeLock;
    // protects _memoryCache, _diskCache and _replacedEntries. Lock order: _getLock, then _lock, then _sizeLock,
    // _tileCacheMutex or CacheCleanerThread's _requestQueueMutex
    mutable QMutex _lock;
    // keeps get() and getOrCreate() from running at the same time; taken before _lock
    mutable QMutex _getLock;


    /*These 2 are mutable because we need to modify the LRU list even
         when we call get() and we want this function to be const.*/
    mutable CacheContainer _memoryCache;
    mutable CacheContainer _diskCache;
    // the entries that swapOrInsert() replaced, while they live (an OfxImage holds them, #2556), and their
    // replacement, protected by _lock
    std::list<std::pair<std::weak_ptr<EntryType>, std::weak_ptr<EntryType> > > _replacedEntries;
    const std::string _cacheName;
    const unsigned int _version;

    /*mutable because it doesn't hold any data, it just emits signals but signals cannot
         be const somehow .*/
    mutable CacheSignalEmitterPtr _signalEmitter;

    ///Store the system physical total RAM in a member
    std::size_t _maxPhysicalRAM;
    bool _tearingDown;
    mutable DeleterThread<EntryType> _deleterThread;
    mutable QWaitCondition _memoryFullCondition; //< protected by _sizeLock
    mutable CacheCleanerThread _cleanerThread;

    // If tiled, the cache will consist only of a few large files that each contain tiles of the same size.
    // This is useful to cache chunks of data that always have the same size.
    // _tileCacheMutex protects _isTiled and _tileByteSize (setTiled()), _cacheFiles and the tiles allocated in them,
    // _nextAvailableCacheFile(Index), _clearingCache and _nextCacheFileIndex; taken after _lock, never before it
    mutable QMutex _tileCacheMutex;
    bool _isTiled;
    std::size_t _tileByteSize;

    // True when clearing the cache, protected by _tileCacheMutex
    bool _clearingCache;

    // Used when the cache is tiled
    std::set<TileCacheFilePtr> _cacheFiles;

    // When set these are used for fast search of a free tile
    TileCacheFileWPtr _nextAvailableCacheFile;
    int _nextAvailableCacheFileIndex;

    // Index used to name the next tile cache file, protected by _tileCacheMutex.
    // It only increases, so that a new file never reuses the name of an existing one.
    int _nextCacheFileIndex;
public:


    Cache(const std::string & cacheName,
          unsigned int version,
          U64 maximumCacheSize,      // total size
          double maximumInMemoryPercentage //how much should live in RAM
          )
        : CacheAPI()
        , _maximumInMemorySize(maximumCacheSize * maximumInMemoryPercentage)
        , _maximumCacheSize(maximumCacheSize)
        , _memoryPressureCap( std::numeric_limits<std::size_t>::max() )
        , _memoryCacheSize(0)
        , _diskCacheSize(0)
        , _sizeLock()
        , _lock()
        , _getLock()
        , _memoryCache()
        , _diskCache()
        , _cacheName(cacheName)
        , _version(version)
        , _signalEmitter()
        , _maxPhysicalRAM( getSystemTotalRAM() )
        , _tearingDown(false)
        , _deleterThread(this)
        , _memoryFullCondition()
        , _cleanerThread(this)
        , _tileCacheMutex()
        , _isTiled(false)
        , _tileByteSize(0)
        , _clearingCache(false)
        , _cacheFiles()
        , _nextAvailableCacheFile()
        , _nextAvailableCacheFileIndex(-1)
        , _nextCacheFileIndex(0)
    {
        _signalEmitter = std::make_shared<CacheSignalEmitter>();
    }

    virtual ~Cache()
    {
        // The threads must be finished before their QThread is destroyed (else Qt aborts with
        // "QThread: Destroyed while thread is still running"), and before the containers are
        // cleared, since they use them. They also take _lock, so do this before locking it.
        waitForDeleterThread();

        QMutexLocker locker(&_lock);

        _tearingDown = true;
        _memoryCache.clear();
        _diskCache.clear();
    }

    virtual bool isTileCache() const OVERRIDE FINAL
    {
        QMutexLocker k(&_tileCacheMutex);
        return _isTiled;
    }

    virtual std::size_t getTileSizeBytes() const OVERRIDE FINAL
    {
        QMutexLocker k(&_tileCacheMutex);
        return _tileByteSize;
    }

    /**
     * @brief Set the cache to be in tile mode.
     * If tiled, the cache will consist only of a few large files that each contain tiles of the same size.
     * This is useful to cache chunks of data that always have the same size.
     **/
    void setTiled(bool tiled, std::size_t tileByteSize)
    {
        QMutexLocker k(&_tileCacheMutex);
        if (tileByteSize != _tileByteSize) {
            // Tiles of the previous size can no longer be allocated (see allocTile()).
            // Delete the files that have no tile in use. The files that still have tiles used by
            // live entries are kept, so that these entries remain valid, and they are deleted
            // when their last tile is freed (see freeTile()).
            for (std::set<TileCacheFilePtr>::iterator it = _cacheFiles.begin(); it != _cacheFiles.end();) {
                if ( !(*it)->hasUsedTiles() ) {
                    try {
                        (*it)->file->remove();
                    } catch (const std::exception& e) {
                        qDebug() << "Cache: could not delete an unused tile file:" << e.what();
                    }
                    _cacheFiles.erase(it++);
                } else {
                    ++it;
                }
            }
            _nextAvailableCacheFile.reset();
            _nextAvailableCacheFileIndex = -1;
        }
        _isTiled = tiled;
        _tileByteSize = tileByteSize;
    }


    void waitForDeleterThread()
    {
        // The cleaner thread first: it gives the entries that it removes to the deleter thread,
        // which would start again if it was quit first.
        _cleanerThread.quitThread();
        _deleterThread.quitThread();
    }

    /// For the tests: while paused, the cleaner thread processes no request (waitForDeleterThread() resumes it)
    void setCleanerThreadPaused(bool paused)
    {
        _cleanerThread.setPaused(paused);
    }

    /**
     * @brief Look-up the cache for an entry whose key matches the params.
     * @param params The key identifying the entry we're looking for.
     * @param [out] params A pointer to the params that go along the returnValue.
     * They do not help to identify they entry, rather
     * this class can be used to cache other parameters along with the value_type.
     * @param [out] returnValue The returnValue, contains the cache entry if the return value
     * of the function is true, otherwise the pointer is left untouched.
     * @returns True if the cache successfully found an entry matching the params.
     * False otherwise.
     **/
    bool get(const typename EntryType::key_type & key,
             std::list<EntryTypePtr>* returnValue) const
    {
        ///Be atomic, so it cannot be created by another thread in the meantime
        QMutexLocker getlocker(&_getLock);

        ///lock the cache before reading it.
        QMutexLocker locker(&_lock);

        std::list<EntryTypePtr> entries;
        if ( !getInternal(key, &entries) ) {
            return false;
        }
        // The caller may use any of them (e.g. downscale a finer one)
        for (typename std::list<EntryTypePtr>::const_iterator it = entries.begin(); it != entries.end(); ++it) {
            giveToHolderOfKey(*it, key);
        }
        returnValue->splice(returnValue->end(), entries);

        return true;
    } // get

private:



    virtual TileCacheFilePtr getTileCacheFile(const std::string& filepath, std::size_t dataOffset) OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        QMutexLocker k(&_tileCacheMutex);
        assert(_isTiled);
        if (!_isTiled) {
            throw std::logic_error("allocTile() but cache is not tiled!");
        }
        for (std::set<TileCacheFilePtr>::iterator it = _cacheFiles.begin(); it != _cacheFiles.end(); ++it) {
            if ((*it)->file->path() == filepath) {
                std::size_t index = dataOffset / (*it)->tileByteSize;

                // The dataOffset should be a multiple of the tile size, and the tile
                // must not be used by another entry (this could happen with a cache
                // written by an older version, where two files could share a name).
                if ( (*it)->tileByteSize * index != dataOffset ||
                     index >= (*it)->usedTiles.size() ||
                     (*it)->usedTiles[index] ) {
                    return TileCacheFilePtr();
                }
                (*it)->usedTiles[index] = true;
                // The tile was written by a previous session, so it has disk space
                (*it)->reservedTiles[index] = true;
                return *it;
            }
        }
        if (!fileExists(filepath)) {
            return TileCacheFilePtr();
        } else {
            std::size_t nTilesPerFile = std::floor( ( (double)NATRON_TILE_CACHE_FILE_SIZE_BYTES ) / _tileByteSize );
            std::size_t index = dataOffset / _tileByteSize;

            // The dataOffset should be a multiple of the tile size
            if (_tileByteSize * index != dataOffset || index >= nTilesPerFile) {
                return TileCacheFilePtr();
            }
            TileCacheFilePtr ret = std::make_shared<TileCacheFile>();
            ret->file = std::make_shared<MemoryFile>(filepath, MemoryFile::eFileOpenModeEnumIfExistsKeepElseFail);
            ret->tileByteSize = _tileByteSize;
            // Make sure that all tiles of the file are mapped, since any of them may be handed out by allocTile()
            std::size_t cacheFileSize = nTilesPerFile * _tileByteSize;
            if (ret->file->size() < cacheFileSize) {
                ret->file->resize(cacheFileSize);
            }
            ret->usedTiles.resize(nTilesPerFile, false);
            ret->usedTiles[index] = true;
            ret->reservedTiles.resize(nTilesPerFile, false);
            ret->reservedTiles[index] = true;
            _cacheFiles.insert(ret);
            return ret;

        }

    }

    /**
     * @brief Relevant only for tiled caches. This will allocate the memory required for a tile in the cache and lock it.
     * Note that the calling entry should have exactly the size of a tile in the cache.
     * In return, a pointer to a memory file is returned and the output parameter dataOffset will be set to the offset - in bytes - where the
     * contiguous memory block for this tile begin relative to the start of the data of the memory file.
     * This function may throw exceptions in case of failure.
     * To retrieve the exact pointer of the block of memory for this tile use tileFile->file->data() + dataOffset
     **/
    virtual TileCacheFilePtr allocTile(std::size_t *dataOffset) OVERRIDE FINAL
    {

        QMutexLocker k(&_tileCacheMutex);

        assert(_isTiled);
        if (!_isTiled) {
            throw std::logic_error("allocTile() but cache is not tiled!");
        }
        // First, search for a file with available space.
        // If not found create one
        TileCacheFilePtr foundAvailableFile;
        int foundTileIndex = -1;
        {
            foundAvailableFile = _nextAvailableCacheFile.lock();
            if (_nextAvailableCacheFileIndex != -1 && foundAvailableFile &&
                foundAvailableFile->tileByteSize == _tileByteSize &&
                _nextAvailableCacheFileIndex < (int)foundAvailableFile->usedTiles.size() &&
                !foundAvailableFile->usedTiles[_nextAvailableCacheFileIndex]) {
                foundTileIndex = _nextAvailableCacheFileIndex;
                *dataOffset = foundTileIndex * _tileByteSize;
                _nextAvailableCacheFileIndex = -1;
                _nextAvailableCacheFile.reset();
            } else {
                foundTileIndex = -1;
                foundAvailableFile.reset();
                _nextAvailableCacheFileIndex = -1;
                _nextAvailableCacheFile.reset();
            }
        }
        if (foundTileIndex == -1) {
            for (std::set<TileCacheFilePtr>::iterator it = _cacheFiles.begin(); it != _cacheFiles.end(); ++it) {
                // Files with tiles of another size (the tile size changed) are only kept
                // until their last tile is freed: never allocate in them.
                if ( (*it)->tileByteSize != _tileByteSize ) {
                    continue;
                }
                for (std::size_t i = 0; i < (*it)->usedTiles.size(); ++i) {
                    if (!(*it)->usedTiles[i])  {
                        foundTileIndex = i;
                        *dataOffset = i * _tileByteSize;
                        break;
                    }
                }
                if (foundTileIndex != -1) {
                    foundAvailableFile = *it;
                    break;
                }
            }
        }

        if (!foundAvailableFile) {
            // Create a file if all space is taken
            foundAvailableFile = std::make_shared<TileCacheFile>();
            foundAvailableFile->tileByteSize = _tileByteSize;
            // Pick a name that is not used by any file of the cache nor by any file on disk:
            // reopening an existing file would hand out tiles that are still used by
            // other entries. The number of files cannot be used as an index, since
            // there may be gaps in the numbering (files are removed individually).
            // The file is created exclusively, so it fails if the file exists.
            std::string cachePath = getCachePath().toStdString();
            for (;;) {
                std::stringstream cacheFilePathSs;
                cacheFilePathSs << cachePath << "/CachePart" << _nextCacheFileIndex;
                ++_nextCacheFileIndex;
                std::string cacheFilePath = cacheFilePathSs.str();
                bool nameUsed = false;
                for (std::set<TileCacheFilePtr>::iterator it = _cacheFiles.begin(); it != _cacheFiles.end(); ++it) {
                    if ( (*it)->file->path() == cacheFilePath ) {
                        nameUsed = true;
                        break;
                    }
                }
                if ( nameUsed || fileExists(cacheFilePath) ) {
                    continue;
                }
                // This throws if the file could not be created; allocateTileCache() then falls back on RAM
                foundAvailableFile->file = std::make_shared<MemoryFile>(cacheFilePath, MemoryFile::eFileOpenModeEnumIfExistsFailElseCreate);
                break;
            }

            std::size_t nTilesPerFile = std::floor(((double)NATRON_TILE_CACHE_FILE_SIZE_BYTES) / _tileByteSize);
            std::size_t cacheFileSize = nTilesPerFile * _tileByteSize;
            try {
                foundAvailableFile->file->resize(cacheFileSize);
            } catch (...) {
                // e.g. disk full: don't leave an unlisted file behind
                try {
                    foundAvailableFile->file->remove();
                } catch (...) {
                }
                throw;
            }
            foundAvailableFile->usedTiles.resize(nTilesPerFile, false);
            foundAvailableFile->reservedTiles.resize(nTilesPerFile, false);
            *dataOffset = 0;
            foundTileIndex = 0;
            _cacheFiles.insert(foundAvailableFile);
            _nextAvailableCacheFile = foundAvailableFile;
            _nextAvailableCacheFileIndex = 1;
        }

        // Mark the tile as used before unlocking: no other thread can then get it, and the file is not removed
        foundAvailableFile->usedTiles[foundTileIndex] = true;
        if (foundAvailableFile->reservedTiles[foundTileIndex]) {
            return foundAvailableFile;
        }

        // Allocate the disk space of the tile now, the first time it is used: the tile files are sparse, and if the
        // disk is full, writing to the mapping would crash (#192). This may write the tile (see MemoryFile::reserve()),
        // so don't block the other threads meanwhile.
        const std::size_t tileOffset = *dataOffset;
        const std::size_t tileByteSize = _tileByteSize;
        bool reserved = true;
        k.unlock();
        try {
            foundAvailableFile->file->reserve(tileOffset, tileByteSize);
        } catch (const std::exception& e) {
            qDebug() << "Cache:" << e.what();
            reserved = false;
        }
        k.relock();
        if (reserved) {
            foundAvailableFile->reservedTiles[foundTileIndex] = true;

            return foundAvailableFile;
        }
        foundAvailableFile->usedTiles[foundTileIndex] = false;
        if ( !foundAvailableFile->hasUsedTiles() ) {
            // Don't keep an empty file that may take disk space
            _cacheFiles.erase(foundAvailableFile);
            if (_nextAvailableCacheFile.lock() == foundAvailableFile) {
                _nextAvailableCacheFile.reset();
                _nextAvailableCacheFileIndex = -1;
            }
            try {
                foundAvailableFile->file->remove();
            } catch (...) {
            }
        }
        // allocateTileCache() then falls back on RAM
        throw std::runtime_error("Cache: could not allocate the disk space of a tile");
    }

            /**
             * @brief Free a tile from the cache that was previously allocated with allocTile. It will be made available again for other entries.
             **/
    virtual void freeTile(const TileCacheFilePtr& file, std::size_t dataOffset) OVERRIDE FINAL
    {
        QMutexLocker k(&_tileCacheMutex);

        assert(_isTiled);
        if (!_isTiled) {
            throw std::logic_error("allocTile() but cache is not tiled!");
        }
        std::set<TileCacheFilePtr>::iterator foundTileFile = _cacheFiles.find(file);
        assert(foundTileFile != _cacheFiles.end());
        if (foundTileFile == _cacheFiles.end()) {
            return;
        }
        // Use the tile size of the file, which may differ from the current tile size of the cache
        const std::size_t fileTileByteSize = (*foundTileFile)->tileByteSize;
        int index = dataOffset / fileTileByteSize;

        // The dataOffset should be a multiple of the tile size
        assert(fileTileByteSize * index == dataOffset);
        assert(index >= 0 && index < (int)(*foundTileFile)->usedTiles.size());
        assert((*foundTileFile)->usedTiles[index]);
        if ( index < 0 || index >= (int)(*foundTileFile)->usedTiles.size() ) {
            return;
        }
        (*foundTileFile)->usedTiles[index] = false;

        if (fileTileByteSize != _tileByteSize) {
            // The tile size changed since this file was created: its tiles can not be reused.
            // Delete the file once none of its tiles is used anymore.
            if ( !(*foundTileFile)->hasUsedTiles() ) {
                try {
                    (*foundTileFile)->file->remove();
                } catch (const std::exception& e) {
                    qDebug() << "Cache: could not delete an old tile file:" << e.what();
                }
                _cacheFiles.erase(foundTileFile);
            }

            return;
        }

        // If the file does not have any tile associated, remove it
        // A use_count of 2 means that the tile file is only referenced by the cache itself and the entry calling
        // the freeTile() function, hence once its freed, no tile should be using it anymore
        if ((*foundTileFile).use_count() <= 2) {
            // Do not remove the file except if we are clearing the cache
            if (_clearingCache) {
                (*foundTileFile)->file->remove();
                _cacheFiles.erase(foundTileFile);
            } else {
                // Invalidate this portion of the cache
                (*foundTileFile)->file->flush(MemoryFile::eFlushTypeInvalidate, (*foundTileFile)->file->data() + dataOffset, fileTileByteSize);
            }
        } else {
            _nextAvailableCacheFile = *foundTileFile;
            _nextAvailableCacheFileIndex = index;
        }
    }


    void createInternal(const typename EntryType::key_type & key,
                        const ParamsTypePtr & params,
                        ImageLockerHelper<EntryType>* entryLocker,
                        EntryTypePtr* returnValue) const
    {
        //_lock must not be taken here

        ///Just in case, we don't allow more than X files to be removed at once.
        int safeCounter = 0;
        ///If too many files are opened, fall-back on RAM storage.
        while (!_isTiled && appPTR->isNCacheFilesOpenedCapped() && safeCounter < 1000) {
#ifdef NATRON_DEBUG_CACHE
            qDebug() << "Reached maximum cache files opened limit,clearing last recently used one...";
#endif
            if ( !evictLRUDiskEntry() ) {
                break;
            }
            ++safeCounter;
        }

        U64 memoryCacheSize, maximumInMemorySize;
        {
            QMutexLocker k(&_sizeLock);
            memoryCacheSize = _memoryCacheSize;
            maximumInMemorySize = getEffectiveMaximumInMemorySize();
        }
        {
            QMutexLocker locker(&_lock);
            std::list<EntryTypePtr> entriesToBeDeleted;
            double occupationPercentage = (double)memoryCacheSize / maximumInMemorySize;
            ///While the current cache size can't fit the new entry, erase the last recently used entries.
            ///(The memory pressure cap, set by trimInMemoryPortion(), lowers the maximum while the system is short of memory.)
            while (occupationPercentage > NATRON_CACHE_LIMIT_PERCENT) {
                std::list<EntryTypePtr> deleted;
                if ( !tryEvictInMemoryEntry(deleted) ) {
                    break;
                }

                for (typename std::list<EntryTypePtr>::iterator it = deleted.begin(); it != deleted.end(); ++it) {
                    entriesToBeDeleted.push_back(*it);
                    memoryCacheSize -= (*it)->size();
                }

                occupationPercentage = (double)memoryCacheSize / maximumInMemorySize;
            }

            if ( !entriesToBeDeleted.empty() ) {
                ///Launch a separate thread whose function will be to delete all the entries to be deleted
                _deleterThread.appendToQueue(entriesToBeDeleted);

                ///Clearing the list here will not delete the objects pointing to by the shared_ptr's because we made a copy
                ///that the separate thread will delete
                entriesToBeDeleted.clear();
            }
        }
        {
            //If _maximumcacheSize == 0 we don't return 1 otherwise we would cause a deadlock
            QMutexLocker k(&_sizeLock);
            double occupationPercentage =  _maximumCacheSize == 0 ? 0.99 : (double)_memoryCacheSize / _maximumCacheSize;

            //_memoryCacheSize member will get updated while images are being destroyed by the parallel thread.
            //we wait for cache memory occupation to be < 100% to be sure we don't hit swap here
            while ( occupationPercentage >= 1. && _deleterThread.isWorking() ) {
                _memoryFullCondition.wait(k.mutex());
                occupationPercentage =  _maximumCacheSize == 0 ? 0.99 : (double)_memoryCacheSize / _maximumCacheSize;
            }
        }
        if (_isTiled) {

            QMutexLocker locker(&_lock);
            // For tiled caches, we insert directly into the disk cache, so make sure there is room for it
            std::list<EntryTypePtr> entriesToBeDeleted;
            U64 diskCacheSize, maximumDiskCacheSize;
            {
                QMutexLocker k(&_sizeLock);
                diskCacheSize = _diskCacheSize;
                maximumDiskCacheSize = std::max( (std::size_t)1, _maximumCacheSize - _maximumInMemorySize );
            }
            double diskPercentage = (double)diskCacheSize / maximumDiskCacheSize;
            while (diskPercentage >= NATRON_CACHE_LIMIT_PERCENT) {
                std::list<EntryTypePtr> deleted;
                if ( !tryEvictDiskEntry(deleted) ) {
                    break;
                }

                for (typename std::list<EntryTypePtr>::iterator it = deleted.begin(); it != deleted.end(); ++it) {
                    diskCacheSize -= (*it)->size();
                    entriesToBeDeleted.push_back(*it);
                }
                diskPercentage = (double)diskCacheSize / maximumDiskCacheSize;
            }
            if ( !entriesToBeDeleted.empty() ) {
                ///Launch a separate thread whose function will be to delete all the entries to be deleted
                _deleterThread.appendToQueue(entriesToBeDeleted);

                ///Clearing the list here will not delete the objects pointing to by the shared_ptr's because we made a copy
                ///that the separate thread will delete
                entriesToBeDeleted.clear();
            }

        }
        {
            QMutexLocker locker(&_lock);

            try {
                returnValue->reset( new EntryType(key, params, this ) );

                ///Don't call allocateMemory() here because we're still under the lock and we might force tons of threads to wait unnecesserarily
            } catch (const std::bad_alloc & e) {
                *returnValue = EntryTypePtr();
            }

            // For a tiled cache, entries normally have the cache's tile size. A render that started before a change of
            // the tile size (see setTiled()) may still create an entry of the previous size: allocateTileCache() then
            // gives the tile back and stores the entry in RAM if it does not fit (#1126).

            if (*returnValue) {

                // If there is a lock, lock it before exposing the entry to other threads
                if (entryLocker) {
                    entryLocker->lock(*returnValue);
                }
                sealEntry(*returnValue, _isTiled ? false : true);
            }
        }
    } // createInternal

public:

    /**
     * @brief Replaces entryToBeEvicted by newEntry in the cache, or inserts newEntry if entryToBeEvicted is no longer
     * there. When another call already replaced entryToBeEvicted (two threads that grow the same image, which an
     * OfxImage holds, each with a copy, #2556), its replacement stays, and newEntry is not inserted: one entry per
     * image. Returns the entry that the cache holds for entryToBeEvicted: newEntry, or the replacement that another
     * call made, which the caller uses in its place.
     **/
    EntryTypePtr swapOrInsert(const EntryTypePtr& entryToBeEvicted,
                              const EntryTypePtr& newEntry)
    {
        QMutexLocker locker(&_lock);

        // forget the replaced entries that are gone: nobody can pass them here any more
        for (auto it = _replacedEntries.begin(); it != _replacedEntries.end(); ) {
            if ( it->first.expired() ) {
                it = _replacedEntries.erase(it);
            } else {
                ++it;
            }
        }
        EntryTypePtr replaced = entryToBeEvicted;
        while ( !eraseFromCache_locked(replaced) ) {
            // not (or no longer) in the cache: replaced by another call, or evicted
            EntryTypePtr replacement;
            for (const auto& r : _replacedEntries) {
                if (r.first.lock() == replaced) {
                    replacement = r.second.lock();
                    break;
                }
            }
            if (!replacement) {
                break;
            }
            if ( isInCache_locked(replacement) ) {
                return replacement;
            }
            replaced = replacement;
        }

        typename EntryType::hash_type hash = newEntry->getHashKey();
        CacheIterator memoryCached = _memoryCache(hash);
        if ( memoryCached != _memoryCache.end() ) {
            getValueFromIterator(memoryCached).push_back(newEntry);
        } else {
            _memoryCache.insert(hash, newEntry);
        }
        _replacedEntries.emplace_back(entryToBeEvicted, newEntry);
        if (replaced != entryToBeEvicted) {
            _replacedEntries.emplace_back(replaced, newEntry);
        }

        return newEntry;
    }

private:

    /// Under _lock: removes entry from the memory or the disk cache, and returns true if it was there
    bool eraseFromCache_locked(const EntryTypePtr& entry)
    {
        typename EntryType::hash_type hash = entry->getHashKey();
        for (CacheContainer * container : { &_memoryCache, &_diskCache }) {
            CacheIterator cached = (*container)(hash);
            if ( cached != container->end() ) {
                std::list<EntryTypePtr> & ret = getValueFromIterator(cached);
                for (typename std::list<EntryTypePtr>::iterator it = ret.begin(); it != ret.end(); ++it) {
                    if (*it == entry) {
                        ret.erase(it);
                        if ( ret.empty() ) {
                            container->erase(cached);
                        }

                        return true;
                    }
                }
            }
        }

        return false;
    }

    /// Under _lock: true if entry is in the memory or the disk cache
    bool isInCache_locked(const EntryTypePtr& entry)
    {
        typename EntryType::hash_type hash = entry->getHashKey();
        for (CacheContainer * container : { &_memoryCache, &_diskCache }) {
            CacheIterator cached = (*container)(hash);
            if ( cached != container->end() ) {
                const std::list<EntryTypePtr> & ret = getValueFromIterator(cached);
                if ( std::find(ret.begin(), ret.end(), entry) != ret.end() ) {
                    return true;
                }
            }
        }

        return false;
    }

public:

    /**
     * @brief Look-up the cache for an entry whose key matches the 'key' and 'params'.
     * Unlike get(...) this function creates a new entry if it couldn't be found.
     * Note that this function also takes extra parameters which go along the value_type
     * and will be cached. These parameters aren't taken into account for the computation of
     * the hash key. It is a safe place to cache any extra data that is relative to an entry,
     * but doesn't make it an identifier of that entry. The base class just adds the necessary
     * info for the cache to be able to instantiate a new entry (that is the cost and the elements count).
     *
     * @param key The key identifying the entry we're looking for.
     *
     * @param params The non unique parameters. They do not help to identify they entry, rather
     * this class can be used to cache other parameters along with the value_type.
     *
     * @param imageLocker A pointer to an ImageLockerHelperBase which will lock the image if it was freshly
     * created so that you can call allocateMemory() safely without another thread accessing it.
     *
     * @param [out] returnValue The returnValue, contains the cache entry.
     * Internally the allocation of the new entry might fail on the requested device,
     * e.g: if you ask for an entry with a large cost, the cache will try to put the
     * entry on disk to preserve it, but if the allocation failed it will fallback
     * on RAM instead.
     *
     * Either way the returnValue parameter can never be NULL.
     * @returns True if the cache successfully found an entry matching the key.
     * False otherwise.
     **/
    bool getOrCreate(const typename EntryType::key_type & key,
                     const ParamsTypePtr & params,
                     ImageLockerHelper<EntryType>* locker,
                     EntryTypePtr* returnValue) const
    {
        ///Make sure the shared_ptrs live in this list and are destroyed not while under the lock
        ///so that the memory freeing (which might be expensive for large images) doesn't happen while under the lock

        {
            ///Be atomic, so it cannot be created by another thread in the meantime
            QMutexLocker getlocker(&_getLock);
            std::list<EntryTypePtr> entries;
            {
                QMutexLocker locker(&_lock);
                if ( getInternal(key, &entries) ) {
                    for (typename std::list<EntryTypePtr>::iterator it = entries.begin(); it != entries.end(); ++it) {
                        if (*(*it)->getParams() == *params) {
                            giveToHolderOfKey(*it, key);
                            *returnValue = *it;

                            return true;
                        }
                    }
                }
            }

            createInternal(key, params, locker, returnValue);

            return false;
        } // getlocker
    }

    /**
     * @brief Clears entirely the disk portion and memory portion.
     **/
    void clear()
    {
        {
            QMutexLocker k(&_tileCacheMutex);
            _clearingCache = true;
        }
        clearDiskPortion();


        if (_signalEmitter) {
            ///block signals otherwise the we would be spammed of notifications
            _signalEmitter->blockSignals(true);
        }
        QMutexLocker locker(&_lock);
        std::pair<hash_type, EntryTypePtr> evictedFromMemory = _memoryCache.evict();
        while (evictedFromMemory.second) {
            if ( !_isTiled && evictedFromMemory.second->isStoredOnDisk() ) {
                evictedFromMemory.second->removeAnyBackingFile();
            }
            evictedFromMemory = _memoryCache.evict();
        }

        if (_signalEmitter) {
            _signalEmitter->blockSignals(false);
            _signalEmitter->emitSignalClearedInMemoryPortion();
        }

        {
            QMutexLocker k(&_tileCacheMutex);
            _clearingCache = false;
        }
    }

    /**
     * @brief Clears all entries on disk that are not actively being used somewhere else in the application.
     * Any entry being used by the application will be left in the cache.
     **/
    void clearDiskPortion()
    {
        if (_signalEmitter) {
            ///block signals otherwise the we would be spammed of notifications
            _signalEmitter->blockSignals(true);
        }
        QMutexLocker locker(&_lock);

        /// An entry which has a use_count greater than 1 is not removable:
        /// The backing file must not be removed because it might be read/written to
        /// at the same time. The best we can do is just let it here in the cache.
        std::pair<hash_type, EntryTypePtr> evictedFromDisk = _diskCache.evict();
        //if the cache couldn't evict that means all entries are used somewhere and we shall not remove them!
        //we'll let the user of these entries purge the extra entries left in the cache later on
        while (evictedFromDisk.second) {
            if (!_isTiled) {
                evictedFromDisk.second->removeAnyBackingFile();
            }
            evictedFromDisk = _diskCache.evict();
        }


        _signalEmitter->blockSignals(false);
        _signalEmitter->emitClearedDiskPortion();
    }

    /**
     * @brief Clears the memory portion and moves it to the disk portion if possible
     **/
    void clearInMemoryPortion(bool emitSignals = true)
    {
        if (_signalEmitter) {
            ///block signals otherwise the we would be spammed of notifications
            _signalEmitter->blockSignals(true);
        }
        QMutexLocker locker(&_lock);
        std::pair<hash_type, EntryTypePtr> evictedFromMemory = _memoryCache.evict();
        while (evictedFromMemory.second) {
            // Move back the entry on disk if it can be store on disk
            // For tiled caches, the tile is sharing the same file with other entries
            // so we cannot close it, just remove the entry
            if ( evictedFromMemory.second->isStoredOnDisk() && !_isTiled) {
                evictedFromMemory.second->deallocate();
                /*insert it back into the disk portion */

                U64 diskCacheSize, maximumCacheSize;
                {
                    QMutexLocker k(&_sizeLock);
                    diskCacheSize = _diskCacheSize;
                    maximumCacheSize = _maximumCacheSize;
                }

                /*before that we need to clear the disk cache if it exceeds the maximum size allowed*/
                // size() is 0 (plus the bitmap) once the file is unmapped: use the size of the file
                while (diskCacheSize + evictedFromMemory.second->getSizeInBytesFromParams() >= maximumCacheSize) {
                    {
                        std::pair<hash_type, EntryTypePtr> evictedFromDisk = _diskCache.evict();
                        //if the cache couldn't evict that means all entries are used somewhere and we shall not remove them!
                        //we'll let the user of these entries purge the extra entries left in the cache later on
                        if (!evictedFromDisk.second) {
                            break;
                        }
                        ///Erase the file from the disk if we reach the limit.
                        evictedFromDisk.second->removeAnyBackingFile();
                    }
                    {
                        QMutexLocker k(&_sizeLock);
                        diskCacheSize = _diskCacheSize;
                        maximumCacheSize = _maximumCacheSize;
                    }
                }

                /*update the disk cache size*/
                CacheIterator existingDiskCacheEntry = _diskCache( evictedFromMemory.second->getHashKey() );
                /*if the entry doesn't exist on the disk cache,make a new list and insert it*/
                if ( existingDiskCacheEntry == _diskCache.end() ) {
                    _diskCache.insert(evictedFromMemory.second->getHashKey(), evictedFromMemory.second);
                } else {
                    // Append to the existing list: other entries may have the same hash (e.g. other mipmap
                    // levels), and dropping this one would orphan its file (#1128)
                    getValueFromIterator(existingDiskCacheEntry).push_back(evictedFromMemory.second);
                }
            }

            evictedFromMemory = _memoryCache.evict();
        }

        _signalEmitter->blockSignals(false);
        if (emitSignals) {
            _signalEmitter->emitSignalClearedInMemoryPortion();
        }
    } // clearInMemoryPortion

    void clearExceedingEntries()
    {
        ///Make sure the shared_ptrs live in this list and are destroyed not while under the lock
        ///so that the memory freeing (which might be expensive for large images) doesn't happen while under the lock
        std::list<EntryTypePtr> entriesToBeDeleted;

        {
            QMutexLocker locker(&_lock);
            U64 memoryCacheSize, maximumInMemorySize;
            {
                QMutexLocker k(&_sizeLock);
                memoryCacheSize = _memoryCacheSize;
                maximumInMemorySize = getEffectiveMaximumInMemorySize();
            }
            double occupationPercentage = (double)memoryCacheSize / maximumInMemorySize;
            while (occupationPercentage >= NATRON_CACHE_LIMIT_PERCENT) {
                std::list<EntryTypePtr> deleted;
                if ( !tryEvictInMemoryEntry(deleted) ) {
                    break;
                }

                for (typename std::list<EntryTypePtr>::iterator it = deleted.begin(); it != deleted.end(); ++it) {
                    if ( !(*it)->isStoredOnDisk() ) {
                        memoryCacheSize -= (*it)->size();
                    }
                    entriesToBeDeleted.push_back(*it);
                }
                occupationPercentage = (double)memoryCacheSize / maximumInMemorySize;
            }

            U64 diskCacheSize, maximumDiskCacheSize;
            {
                QMutexLocker k(&_sizeLock);
                diskCacheSize = _diskCacheSize;
                maximumDiskCacheSize = std::max( (std::size_t)1, _maximumCacheSize - _maximumInMemorySize );
            }
            double diskPercentage = (double)diskCacheSize / maximumDiskCacheSize;
            while (diskPercentage >= NATRON_CACHE_LIMIT_PERCENT) {
                std::list<EntryTypePtr> deleted;
                if ( !tryEvictDiskEntry(deleted) ) {
                    break;
                }

                for (typename std::list<EntryTypePtr>::iterator it = deleted.begin(); it != deleted.end(); ++it) {
                    diskCacheSize -= (*it)->size();
                    entriesToBeDeleted.push_back(*it);
                }
                diskPercentage = (double)diskCacheSize / maximumDiskCacheSize;
            }
            

        }
    }

    /**
     * @brief Get a copy of the cache at the moment it gets the lock for reading.
     * Returning this function, the caller can assume the entries will not be removed
     * from the cache because their use_count is > 1
     **/
    void getCopy(std::list<EntryTypePtr>* copy) const
    {
        QMutexLocker locker(&_lock);

        for (CacheIterator it = _memoryCache.begin(); it != _memoryCache.end(); ++it) {
            const std::list<EntryTypePtr> & entries = getValueFromIterator(it);
            copy->insert( copy->end(), entries.begin(), entries.end() );
        }
        for (CacheIterator it = _diskCache.begin(); it != _diskCache.end(); ++it) {
            const std::list<EntryTypePtr> & entries = getValueFromIterator(it);
            copy->insert( copy->end(), entries.begin(), entries.end() );
        }
    }

    /**
     * @brief Removes the last recently used entry from the in-memory cache.
     * This is expensive since it takes the lock. Returns false
     * if there's nothing left to evict.
     **/
    bool evictLRUInMemoryEntry() const
    {
        ///Make sure the shared_ptrs live in this list and are destroyed not while under the lock
        ///so that the memory freeing (which might be expensive for large images) doesn't happen while under the lock
        std::list<EntryTypePtr> entriesToBeDeleted;
        bool ret;
        {
            QMutexLocker locker(&_lock);
            ret = tryEvictInMemoryEntry(entriesToBeDeleted);
        }

        return ret;
    }

    /**
     * @brief Removes the last recently used entry from the disk cache.
     * This is expensive since it takes the lock. Returns false
     * if there's nothing left to evict.
     **/
    bool evictLRUDiskEntry() const
    {

        QMutexLocker locker(&_lock);
        std::list<EntryTypePtr> entriesToBeDeleted;
        return tryEvictDiskEntry(entriesToBeDeleted);
    }

    /**
     * @brief To be called by a CacheEntry whenever it's size changes.
     * This way the cache can keep track of the real memory footprint.
     **/
    virtual void notifyEntrySizeChanged(std::size_t oldSize,
                                        std::size_t newSize) const OVERRIDE FINAL
    {
        ///The entry has notified it's memory layout has changed, it must have been due to an action from the cache
        QMutexLocker k(&_sizeLock);

        ///This function can only be called for RAM buffers or while a memory mapped file is mapped into the RAM, so
        ///we just have to modify the RAM size.

        ///Avoid overflows, _memoryCacheSize may not always fallback to 0
        qint64 diff = (qint64)newSize - (qint64)oldSize;

        if (diff < 0) {
            _memoryCacheSize = -diff > (qint64)_memoryCacheSize ? 0 : _memoryCacheSize - (std::size_t)(-diff);
        } else {
            _memoryCacheSize += diff;
        }
#ifdef NATRON_DEBUG_CACHE
        qDebug() << cacheName().c_str() << " memory size: " << printAsRAM(_memoryCacheSize);
#endif
    }

    /**
     * @brief To be called by a CacheEntry on allocation.
     **/
    virtual void notifyEntryAllocated(double time,
                                      std::size_t size,
                                      StorageModeEnum storage) const OVERRIDE FINAL
    {
        ///The entry has notified it's memory layout has changed, it must have been due to an action from the cache, hence the
        ///lock should already be taken.
        QMutexLocker k(&_sizeLock);

        if (storage == eStorageModeDisk) {
            if (_isTiled) {
                // For tile caches, we do not control which portion of the cache is in memory, so just keep track of the disk portion
                _diskCacheSize += size;
            } else {
                _memoryCacheSize += size;
                appPTR->increaseNCacheFilesOpened();
            }
        } else {
            _memoryCacheSize += size;
        }

        _signalEmitter->emitAddedEntry(time);


#ifdef NATRON_DEBUG_CACHE
        qDebug() << cacheName().c_str() << " memory size: " << printAsRAM(_memoryCacheSize);
#endif
    }

    /**
     * @brief To be called by a CacheEntry on destruction.
     **/
    virtual void notifyEntryDestroyed(double time,
                                      std::size_t size,
                                      StorageModeEnum storage) const OVERRIDE FINAL
    {
        QMutexLocker k(&_sizeLock);

        if (storage == eStorageModeRAM) {
            _memoryCacheSize = size > _memoryCacheSize ? 0 : _memoryCacheSize - size;
#ifdef NATRON_DEBUG_CACHE
            qDebug() << cacheName().c_str() << " memory size: " << printAsRAM(_memoryCacheSize);
#endif
        } else if (storage == eStorageModeDisk) {
            _diskCacheSize = size > _diskCacheSize ? 0 : _diskCacheSize - size;
#ifdef NATRON_DEBUG_CACHE
            qDebug() << cacheName().c_str() << " disk size: " << printAsRAM(_diskCacheSize);
#endif
        }


        _signalEmitter->emitRemovedEntry(time, (int)storage);
    }

    virtual void notifyMemoryDeallocated() const OVERRIDE FINAL
    {
        QMutexLocker k(&_sizeLock);

        _memoryFullCondition.wakeAll();
    }

    /**
     * @brief To be called whenever an entry is deallocated from memory and put back on disk or whenever
     * it is reallocated in the RAM.
     **/
    virtual void notifyEntryStorageChanged(StorageModeEnum oldStorage,
                                           StorageModeEnum newStorage,
                                           double time,
                                           std::size_t size) const OVERRIDE FINAL
    {
        assert(!_isTiled);

        if (_tearingDown) {
            return;
        }
        QMutexLocker k(&_sizeLock);

        assert(oldStorage != newStorage);
        assert(newStorage != eStorageModeNone);
        if (oldStorage == eStorageModeRAM) {
            _memoryCacheSize = size > _memoryCacheSize ? 0 : _memoryCacheSize - size;
            _diskCacheSize += size;
#ifdef NATRON_DEBUG_CACHE
            qDebug() << cacheName().c_str() << " memory size: " << printAsRAM(_memoryCacheSize);
            qDebug() << cacheName().c_str() << " disk size: " << printAsRAM(_diskCacheSize);
#endif
            ///We switched from RAM to DISK that means the MemoryFile object has been destroyed hence the file has been closed.
            appPTR->decreaseNCacheFilesOpened();
        } else if (oldStorage == eStorageModeDisk) {
            _memoryCacheSize += size;
            _diskCacheSize = size > _diskCacheSize ? 0 : _diskCacheSize - size;
#ifdef NATRON_DEBUG_CACHE
            qDebug() << cacheName().c_str() << " memory size: " << printAsRAM(_memoryCacheSize);
            qDebug() << cacheName().c_str() << " disk size: " << printAsRAM(_diskCacheSize);
#endif
            ///We switched from DISK to RAM that means the MemoryFile object has been created and the file opened
            appPTR->increaseNCacheFilesOpened();
        } else {
            if (newStorage == eStorageModeRAM) {
                _memoryCacheSize += size;
            } else if (newStorage == eStorageModeDisk) {
                _diskCacheSize += size;
            }
        }

        _signalEmitter->emitEntryStorageChanged(time, (int)oldStorage, (int)newStorage);
    }

    virtual void backingFileClosed() const OVERRIDE FINAL
    {
        assert(!_isTiled);
        appPTR->decreaseNCacheFilesOpened();
    }

    // const data member: no need to take the lock
    const std::string & cacheName() const
    {
        return _cacheName;
    }

    /*Returns the cache version as a string. This is
         used to know whether a cache is still valid when
         restoring*/
    // const data member: no need to take the lock
    unsigned int cacheVersion() const
    {
        return _version;
    }

    /*Returns the name of the cache with its path preprended*/
    QString getCachePath() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        QString cacheFolderName( appPTR->getDiskCacheLocation() );
        StrUtils::ensureLastPathSeparator(cacheFolderName);

        cacheFolderName.append( QString::fromUtf8( cacheName().c_str() ) );

        return cacheFolderName;
    }

    std::string getRestoreFilePath() const
    {
        QString newCachePath( getCachePath() );
        StrUtils::ensureLastPathSeparator(newCachePath);

        newCachePath.append( QString::fromUtf8("restoreFile." NATRON_CACHE_FILE_EXT) );

        return newCachePath.toStdString();
    }

    void setMaximumCacheSize(U64 newSize)
    {
        QMutexLocker k(&_sizeLock);

        _maximumCacheSize = newSize;
    }

    void setMaximumInMemorySize(double percentage)
    {
        QMutexLocker k(&_sizeLock);

        _maximumInMemorySize = _maximumCacheSize * percentage;
    }

    std::size_t getMaximumSize() const
    {
        QMutexLocker k(&_sizeLock);

        return _maximumCacheSize;
    }

    std::size_t getMaximumMemorySize() const
    {
        QMutexLocker k(&_sizeLock);

        return _maximumInMemorySize;
    }

    /**
     * @brief Trims the in-memory portion to keepFraction of its size, the least recently used entries first, and caps it
     * there until allowGrowth() (the system is short of memory: see MemoryPressureMonitor). Entries in use are never
     * evicted (the cap is then what is left, above the target). An evicted entry with a backing file goes to the disk
     * portion, as in clearExceedingEntries(). A trim of an empty in-memory portion sets no cap: a cap at 0 would stop it
     * caching.
     **/
    void trimInMemoryPortion(double keepFraction)
    {
        ///Make sure the shared_ptrs live in this list and are destroyed not while under the lock
        std::list<EntryTypePtr> entriesToBeDeleted;
        {
            QMutexLocker locker(&_lock);
            U64 memoryCacheSize;
            {
                QMutexLocker k(&_sizeLock);
                memoryCacheSize = _memoryCacheSize;
            }
            const bool empty = (memoryCacheSize == 0);
            const U64 target = (U64)(memoryCacheSize * keepFraction);
            while (memoryCacheSize > target) {
                std::list<EntryTypePtr> deleted;
                if ( !tryEvictInMemoryEntry(deleted) ) {
                    break;
                }
                for (typename std::list<EntryTypePtr>::iterator it = deleted.begin(); it != deleted.end(); ++it) {
                    if ( !(*it)->isStoredOnDisk() ) {
                        memoryCacheSize = (*it)->size() > memoryCacheSize ? 0 : memoryCacheSize - (*it)->size();
                    }
                    entriesToBeDeleted.push_back(*it);
                }
            }
            if (!empty) {
                // what is left if entries in use stopped the trim above the target
                QMutexLocker k(&_sizeLock);
                _memoryPressureCap = std::min( _memoryPressureCap, (std::size_t)std::max(target, memoryCacheSize) );
            }
        }
    }

    // Removes the cap of trimInMemoryPortion(): the system has memory again
    void allowGrowth()
    {
        QMutexLocker k(&_sizeLock);

        _memoryPressureCap = std::numeric_limits<std::size_t>::max();
    }

    std::size_t getMemoryCacheSize() const
    {
        QMutexLocker k(&_sizeLock);

        return _memoryCacheSize;
    }

    std::size_t getDiskCacheSize() const
    {
        QMutexLocker k(&_sizeLock);

        return _diskCacheSize;
    }

    CacheSignalEmitterPtr activateSignalEmitter() const
    {
        return _signalEmitter;
    }

    /** @brief This function can be called to remove a specific entry from the cache. For example a frame
     * that has had its render aborted but already belong to the cache.
     **/
    void removeEntry(EntryTypePtr entry)
    {
        ///early return if entry is NULL
        if (!entry) {
            return;
        }
        std::list<EntryTypePtr> toRemove;

        {
            QMutexLocker l(&_lock);
            // The entry may be in the disk portion even if other entries of its hash are in the memory portion
            // (e.g. other mipmap levels), so look in both
            if ( !removeEntryFromContainer(_memoryCache, entry, &toRemove) ) {
                removeEntryFromContainer(_diskCache, entry, &toRemove);
            }
        } // QMutexLocker l(&_lock);
        if ( !toRemove.empty() ) {
            _deleterThread.appendToQueue(toRemove);

            ///Clearing the list here will not delete the objects pointing to by the shared_ptr's because we made a copy
            ///that the separate thread will delete
            toRemove.clear();
        }
    } // removeEntry

private:
    /**
     * @brief Removes the entry from the container and appends it to toRemove. Returns false if it is not in the container.
     * _lock must be locked.
     **/
    static bool removeEntryFromContainer(CacheContainer& container,
                                         const EntryTypePtr& entry,
                                         std::list<EntryTypePtr>* toRemove)
    {
        CacheIterator existingEntry = container( entry->getHashKey() );
        if ( existingEntry == container.end() ) {
            return false;
        }
        std::list<EntryTypePtr> & ret = getValueFromIterator(existingEntry);
        bool found = false;
        for (typename std::list<EntryTypePtr>::iterator it = ret.begin(); it != ret.end(); ++it) {
            // Compare the entries, not their keys: several entries may have equal keys,
            // e.g. the images of a frame at several mipmap levels (#1129)
            if (*it == entry) {
                toRemove->push_back(*it);
                ret.erase(it);
                found = true;
                break;
            }
        }
        if ( ret.empty() ) {
            container.erase(existingEntry);
        }

        return found;
    }

public:

    void removeEntry(U64 hash)
    {
        std::list<EntryTypePtr> toRemove;
        {
            QMutexLocker l(&_lock);
            CacheIterator existingEntry = _memoryCache( hash);
            if ( existingEntry != _memoryCache.end() ) {
                std::list<EntryTypePtr> & ret = getValueFromIterator(existingEntry);
                for (typename std::list<EntryTypePtr>::iterator it = ret.begin(); it != ret.end(); ++it) {
                    toRemove.push_back(*it);
                }
                _memoryCache.erase(existingEntry);
            } else {
                existingEntry = _diskCache( hash );
                if ( existingEntry != _diskCache.end() ) {
                    std::list<EntryTypePtr> & ret = getValueFromIterator(existingEntry);
                    for (typename std::list<EntryTypePtr>::iterator it = ret.begin(); it != ret.end(); ++it) {
                        toRemove.push_back(*it);
                    }
                    _diskCache.erase(existingEntry);
                }
            }
        } // QMutexLocker l(&_lock);

        if ( !toRemove.empty() ) {
            _deleterThread.appendToQueue(toRemove);

            ///Clearing the list here will not delete the objects pointing to by the shared_ptr's because we made a copy
            ///that the separate thread will delete
            toRemove.clear();
        }
    }

    /*Saves cache to disk as a settings file.
     */
    void save(CacheTOC* tableOfContents);

    /* Writes the table of contents to getRestoreFilePath(), atomically (#1594, see CacheSerialization.h).
       Returns false, leaving the previous file untouched, if it could not be written. It may be called concurrently
       (Cache::_lock guards the entries read by save(), each call writes its own temporary file): the last
       complete write wins. */
    bool writeRestoreFile();

    /* Reads the table of contents that writeRestoreFile() wrote (#1815). tableOfContents is filled only if
       eRestoreFileStatusRead is returned. */
    RestoreFileStatusEnum readRestoreFile(CacheTOC* tableOfContents) const;


    /*Restores the cache from disk. Must not be called if another process uses the cache
       (see AppManager::isDiskCacheUsedByAnotherProcess()): the files that are not in the table of contents are deleted.*/
    void restore(const CacheTOC & tableOfContents);


    void removeAllEntriesWithDifferentNodeHashForHolderPublic(const CacheEntryHolder* holder,
                                                              U64 nodeHash)
    {
        _cleanerThread.appendToQueue(holder->getCacheID(), nodeHash, false);
    }

    void removeAllEntriesForHolderPublic(const CacheEntryHolder* holder,
                                         bool blocking)
    {
        if (blocking) {
            removeAllEntriesWithDifferentNodeHashForHolderPrivate(holder->getCacheID(), 0, true);
        } else {
            _cleanerThread.appendToQueue(holder->getCacheID(), 0, true);
        }
    }

    /**
     * @brief Synchronously removes from the cache the entries of the holder at the given time (e.g. the textures
     * of a frame of a viewer). The order of the other entries is kept.
     **/
    void removeAllEntriesForHolderAtTime(const CacheEntryHolder* holder,
                                         double time)
    {
        const std::string holderID = holder->getCacheID();
        std::list<EntryTypePtr> toDelete;
        {
            QMutexLocker locker(&_lock);
            const auto isRemoved = [&holderID, time](const EntryTypePtr& entry) {
                return entry->getKey().hasCacheHolderID(holderID) && entry->getTime() == time;
            };
            removeEntriesIf(_memoryCache, isRemoved, &toDelete);
            removeEntriesIf(_diskCache, isRemoved, &toDelete);
        }
        if ( !toDelete.empty() ) {
            _deleterThread.appendToQueue(toDelete);
        }
    }

    void getMemoryStatsForCacheEntryHolder(const CacheEntryHolder* holder,
                                           std::size_t* ramOccupied,
                                           std::size_t* diskOccupied) const
    {
        *ramOccupied = 0;
        *diskOccupied = 0;

        std::string holderID = holder->getCacheID();
        QMutexLocker locker(&_lock);

        *ramOccupied = occupiedBy(_memoryCache, holderID);
        *diskOccupied = occupiedBy(_diskCache, holderID);
    }

private:

    virtual void removeAllEntriesWithDifferentNodeHashForHolderPrivate(const std::string & holderID,
                                                                       U64 nodeHash,
                                                                       bool removeAll) OVERRIDE FINAL
    {
        std::list<EntryTypePtr> toDelete;
        {
            QMutexLocker locker(&_lock);

            // The hash of a request of the cleaner thread may be outdated: the node may have rendered with a newer
            // one, queued since (see CacheCleanerThread::PendingHash). It is read with _lock locked: a node's new hash
            // is queued right after it changes, on the main thread, before a render started after the change can add
            // its images, which it does with _lock locked.
            if (!removeAll) {
                nodeHash = _cleanerThread.latestNodeHash(holderID, nodeHash);
            }
            // Erase the entries in place, which keeps the LRU order of the others (#1130). This is called on every
            // change of a node hash.
            removeEntriesOfHolder(_memoryCache, holderID, nodeHash, removeAll, &toDelete);
            removeEntriesOfHolder(_diskCache, holderID, nodeHash, removeAll, &toDelete);
        } // QMutexLocker locker(&_lock);

        if ( !toDelete.empty() ) {
            _deleterThread.appendToQueue(toDelete);

            ///Clearing the list here will not delete the objects pointing to by the shared_ptr's because we made a copy
            ///that the separate thread will delete
            toDelete.clear();
        }
    } // removeAllEntriesWithDifferentNodeHashForHolderPrivate

    /**
     * @brief Remove from the container, and append to toDelete, the entries of the holder with a different
     * nodeHash (or all of them if removeAll is true). _lock must be locked.
     **/
    static void removeEntriesOfHolder(CacheContainer& container,
                                      const std::string & holderID,
                                      U64 nodeHash,
                                      bool removeAll,
                                      std::list<EntryTypePtr>* toDelete)
    {
        removeEntriesIf(container, [&holderID, nodeHash, removeAll](const EntryTypePtr& entry) {
            return entry->getKey().hasCacheHolderID(holderID) &&
                   (removeAll || entry->getKey().getTreeVersion() != nodeHash);
        }, toDelete);
    }

    /**
     * @brief Remove from the container, and append to toDelete, the entries for which isRemoved(entry) is true, and
     * the lists left empty. The order of the other entries is kept. _lock must be locked.
     *
     * Each entry is checked: the entries of a list have the same hash, but the hash does not include the holder, so
     * the images of two identical nodes share a list (#2292).
     **/
    template <typename Predicate>
    static void removeEntriesIf(CacheContainer& container,
                                Predicate isRemoved,
                                std::list<EntryTypePtr>* toDelete)
    {
        for (CacheIterator it = container.begin(); it != container.end();) {
            std::list<EntryTypePtr> & entries = getValueFromIterator(it);
            for (typename std::list<EntryTypePtr>::iterator entry = entries.begin(); entry != entries.end();) {
                if ( isRemoved(*entry) ) {
                    toDelete->push_back(*entry);
                    entry = entries.erase(entry);
                } else {
                    ++entry;
                }
            }
            if ( entries.empty() ) {
                // Erasing an element only invalidates the iterators to that element
                CacheIterator next = it;
                ++next;
                container.erase(it);
                it = next;
            } else {
                ++it;
            }
        }
    }

    /// The size of the entries of the holder in the container (see removeEntriesIf() for why each entry). _lock must be
    /// locked.
    static std::size_t occupiedBy(const CacheContainer& container,
                                  const std::string & holderID)
    {
        std::size_t occupied = 0;
        for (ConstCacheIterator it = container.begin(); it != container.end(); ++it) {
            const std::list<EntryTypePtr> & entries = getValueFromIterator(it);
            for (typename std::list<EntryTypePtr>::const_iterator entry = entries.begin(); entry != entries.end(); ++entry) {
                if ( (*entry)->getKey().hasCacheHolderID(holderID) ) {
                    occupied += (*entry)->size();
                }
            }
        }

        return occupied;
    }

    /**
     * @brief A holder uses an entry that it found with its key: the entry is now the holder's. Keys are equal without
     * their holders, so the entry may be that of another holder, e.g. a destroyed node identical to a new one (same
     * plug-in, parameters and inputs): the removal of the destroyed node's entries, queued on the cleaner thread,
     * would remove the entry that the new node uses (#2303). _lock must be locked, as when the cleaner thread removes
     * the entries of a holder: the entry is either removed before the lookup, which then misses it, or moved to the
     * new holder before the removal, which then keeps it.
     **/
    static void giveToHolderOfKey(const EntryTypePtr& entry,
                                  const typename EntryType::key_type & key)
    {
        const std::string holderID = key.getCacheHolderID();
        if ( !holderID.empty() && !entry->getKey().hasCacheHolderID(holderID) ) {
            entry->setCacheHolderID(holderID);
        }
    }

    bool getInternal(const typename EntryType::key_type & key,
                     std::list<EntryTypePtr>* returnValue) const
    {
        ///Private should be locked
        assert( !_lock.tryLock() );

        // There may be several entries with the key, e.g. the mipmap levels of an image (the key has no level), some
        // of them in the memory portion and others in the disk portion: return them all, so that the caller can pick
        // the one it needs.
        bool found = false;

        ///find a matching value in the internal memory container
        CacheIterator memoryCached = _memoryCache( key.getHash() );

        if ( memoryCached != _memoryCache.end() ) {
            ///we found something with a matching hash key. There may be several entries linked to
            ///this key, we need to find one with matching params
            std::list<EntryTypePtr> & ret = getValueFromIterator(memoryCached);
            for (typename std::list<EntryTypePtr>::const_iterator it = ret.begin(); it != ret.end(); ++it) {
                if ( (*it)->getKey() == key ) {
                    returnValue->push_back(*it);
                    found = true;

                    ///Q_EMIT the added signal otherwise when first reading something that's already cached
                    ///the timeline wouldn't update
                    if (_signalEmitter) {
                        _signalEmitter->emitAddedEntry( key.getTime() );
                    }
                }
            }
        }

        ///then in the disk cache internal container
        CacheIterator diskCached = _diskCache( key.getHash() );
        if ( diskCached == _diskCache.end() ) {
            return found;
        }

        // The entries of the disk portion with the key. Unless the cache is tiled, they leave the disk portion first,
        // and are put back into the memory portion after: the eviction below changes the disk portion.
        std::list<EntryTypePtr> onDisk;
        {
            std::list<EntryTypePtr> & ret = getValueFromIterator(diskCached);
            for (typename std::list<EntryTypePtr>::iterator it = ret.begin(); it != ret.end(); ) {
                if ( (*it)->getKey() == key ) {
                    onDisk.push_back(*it);
                    if (!_isTiled) {
                        // Only remove the list of the hash if it is empty: it may contain other entries with the same
                        // hash (#1128).
                        it = ret.erase(it);
                        continue;
                    }
                }
                ++it;
            }
            if ( !_isTiled && ret.empty() ) {
                _diskCache.erase(diskCached);
            }
        }

        bool reOpened = false;
        for (typename std::list<EntryTypePtr>::iterator it = onDisk.begin(); it != onDisk.end(); ++it) {
            /*re-open the mapping to the RAM and put the entry back into the memoryCache.*/
            if (!_isTiled) {
                try {
                    (*it)->reOpenFileMapping();
                } catch (const std::exception & e) {
                    qDebug() << "Error while reopening cache file: " << e.what();
                    continue; // it has left the cache
                } catch (...) {
                    qDebug() << "Error while reopening cache file";
                    continue; // it has left the cache
                }

                //put it back into the RAM
                _memoryCache.insert( (*it)->getHashKey(), *it );
                reOpened = true;
            }

            returnValue->push_back(*it);
            found = true;
            ///Q_EMIT the added signal otherwise when first reading something that's already cached
            ///the timeline wouldn't update
            if (_signalEmitter) {
                _signalEmitter->emitAddedEntry( key.getTime() );
            }
        }

        if (reOpened) {
            U64 memoryCacheSize, maximumInMemorySize;
            {
                QMutexLocker k(&_sizeLock);
                memoryCacheSize = _memoryCacheSize;
                maximumInMemorySize = _maximumInMemorySize;
            }
            std::list<EntryTypePtr> entriesToBeDeleted;

            // now move extra entries of the memory portion back to disk, so that it doesn't exceed the RAM limit.
            // The entries returned are not evicted: returnValue holds them.
            while (memoryCacheSize > maximumInMemorySize) {
                if ( !tryEvictInMemoryEntry(entriesToBeDeleted) ) {
                    break;
                }

                {
                    QMutexLocker k(&_sizeLock);
                    memoryCacheSize = _memoryCacheSize;
                    maximumInMemorySize = _maximumInMemorySize;
                }
            }
        }

        return found;
    } // getInternal

    /** @brief Inserts into the cache an entry that was previously allocated by the createInternal()
     * function. This is called directly by createInternal() if the allocation was successful
     **/
    void sealEntry(const EntryTypePtr & entry,
                   bool inMemory) const
    {
        assert( !_lock.tryLock() );   // must be locked
        typename EntryType::hash_type hash = entry->getHashKey();

        if (inMemory) {
            /*if the entry doesn't exist on the memory cache,make a new list and insert it*/
            CacheIterator existingEntry = _memoryCache(hash);
            if ( existingEntry == _memoryCache.end() ) {
                _memoryCache.insert(hash, entry);
            } else {
                /*append to the existing list*/
                getValueFromIterator(existingEntry).push_back(entry);
            }
        } else {
            CacheIterator existingEntry = _diskCache(hash);
            if ( existingEntry == _diskCache.end() ) {
                _diskCache.insert(hash, entry);
            } else {
                /*append to the existing list*/
                getValueFromIterator(existingEntry).push_back(entry);
            }
        }
    }

    // the maximum size of the in-memory portion, lowered by the memory pressure cap; _sizeLock must be taken
    std::size_t getEffectiveMaximumInMemorySize() const
    {
        return std::max( (std::size_t)1, std::min(_maximumInMemorySize, _memoryPressureCap) );
    }

    bool tryEvictInMemoryEntry(std::list<EntryTypePtr> & entriesToBeDeleted) const
    {
        assert( !_lock.tryLock() );
        std::pair<hash_type, EntryTypePtr> evicted = _memoryCache.evict();
        //if the cache couldn't evict that means all entries are used somewhere and we shall not remove them!
        //we'll let the user of these entries purge the extra entries left in the cache later on
        if (!evicted.second) {
            return false;
        }

        // If it is stored on disk, remove it from memory
        // If the cache is tiled, the entry is sharing the same file with other entries so we cannot close the file.
        // Just deallocate it
        if ( !evicted.second->isStoredOnDisk()) {
            entriesToBeDeleted.push_back(evicted.second);
        } else {

            assert(evicted.second.use_count() == 1);

            ///This is EXPENSIVE! it calls msync
            evicted.second->deallocate();

            /*insert it back into the disk portion */

            U64 diskCacheSize, maximumCacheSize, maximumInMemorySize;
            {
                QMutexLocker k(&_sizeLock);
                diskCacheSize = _diskCacheSize;
                maximumInMemorySize = _maximumInMemorySize;
                maximumCacheSize = _maximumCacheSize;
            }

            /*before that we need to clear the disk cache if it exceeds the maximum size allowed*/
            // size() is 0 (plus the bitmap) once the file is unmapped: use the size of the file
            while ( ( diskCacheSize  + evicted.second->getSizeInBytesFromParams() ) >= (maximumCacheSize - maximumInMemorySize) ) {
                std::pair<hash_type, EntryTypePtr> evictedFromDisk = _diskCache.evict();
                //if the cache couldn't evict that means all entries are used somewhere and we shall not remove them!
                //we'll let the user of these entries purge the extra entries left in the cache later on
                if (!evictedFromDisk.second) {
                    break;
                }

                ///Erase the file from the disk if we reach the limit.
                evictedFromDisk.second->removeAnyBackingFile();

                entriesToBeDeleted.push_back(evictedFromDisk.second);

                {
                    QMutexLocker k(&_sizeLock);
                    maximumInMemorySize = _maximumInMemorySize;
                    maximumCacheSize = _maximumCacheSize;
                }

                //The entry is not yet deleted for real since it's done in a separate thread when this function
                ///size() will return 0 at this point, we have to recompute it
                std::size_t fsize = evictedFromDisk.second->getElementsCountFromParams();
                diskCacheSize -= fsize;
            }

            CacheIterator existingDiskCacheEntry = _diskCache(evicted.first);
            /*if the entry doesn't exist on the disk cache,make a new list and insert it*/
            if ( existingDiskCacheEntry == _diskCache.end() ) {
                _diskCache.insert(evicted.first, evicted.second);
            } else {   /*append to the existing list*/
                getValueFromIterator(existingDiskCacheEntry).push_back(evicted.second);
            }
        } // if (!evicted.second->isStoredOnDisk())

        return true;
    } // tryEvictEntry

    bool tryEvictDiskEntry(std::list<EntryTypePtr> & entriesToBeDeleted) const
    {

        assert( !_lock.tryLock() );
        std::pair<hash_type, EntryTypePtr> evicted = _diskCache.evict();
        //if the cache couldn't evict that means all entries are used somewhere and we shall not remove them!
        //we'll let the user of these entries purge the extra entries left in the cache later on
        if (!evicted.second) {
            return false;
        }
        if (!_isTiled) {
            // Erase the file from the disk if we reach the limit.
            evicted.second->removeAnyBackingFile();
        }
        entriesToBeDeleted.push_back(evicted.second);
        return true;
    }

};

NATRON_NAMESPACE_EXIT


#endif /*NATRON_ENGINE_ABSTRACTCACHE_H_ */
