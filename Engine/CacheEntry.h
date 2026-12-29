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

#ifndef CACHEENTRY_H
#define CACHEENTRY_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <iostream>
#include <cassert>
#include <cstdio> // for std::remove
#include <cstring> // for std::memcpy
#include <new> // for std::bad_alloc
#include <stdexcept>
#include <vector>
#ifndef _WIN32
#include <fstream>
#endif
#include <sstream> // stringstream
#include <algorithm>
#include <atomic>
#include <utility>

#ifdef __NATRON_WIN32__
#include <windows.h>
#endif

#include <QFile>
#include <QMutex>
#include <QReadWriteLock>
#include <QDir>
#include <QDebug>

#ifdef DEBUG
#include <SequenceParsing.h> // for removePath
#endif

#include "Global/GLIncludes.h" // GL_TEXTURE_2D: the texture target of CacheEntryStorageInfo, serialized
#include "Engine/Hash64.h"
#include "Engine/CacheEntryHolder.h"
#include "Engine/MemoryFile.h"
#include "Engine/NonKeyParams.h"
#include "Engine/EngineFwd.h"
#include "Global/GlobalDefines.h"
#include "Global/StrUtils.h"

NATRON_NAMESPACE_ENTER

/////////////////////////////////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////BUFFER////////////////////////////////////////////////////

template <typename T>
class RamBuffer
{
    T* data;
    U64 count;

public:

    RamBuffer()
        : data(0)
        , count(0)
    {
    }

    T* getData()
    {
        return data;
    }

    const T* getData() const
    {
        return data;
    }

    void swap(RamBuffer& other)
    {
        std::swap(data, other.data);
        std::swap(count, other.count);
    }

    U64 size() const
    {
        return count;
    }

    void resize(U64 size)
    {
        if (size == 0) {
            return;
        }
        count = size;
        if (data) {
            free(data);
            data = 0;
        }
        if (count == 0) {
            return;
        }
        data = (T*)malloc( size * sizeof(T) );
        if (!data) {
            // no data: size() must be 0 (PluginMemory::getPtr() asserts it, freeMem() would unregister it)
            count = 0;
            throw std::bad_alloc();
        }
    }

    void clear()
    {
        count = 0;
        if (data) {
            free(data);
            data = 0;
        }
    }

    ~RamBuffer()
    {
        if (data) {
            free(data);
            data = 0;
        }
    }
};

// This is a cache file with a fixed size that is a multiple of the tileByteSize.
// A bitset represents the allocated tiles in the file.
// A value of true means that a tile is used by a cache entry.
// tileByteSize is the size of the tiles of this file. It is set when the file is
// created and never changes afterwards, so it can be read without locking. It may differ
// from the current tile size of the cache if the tile size was changed while some
// entries were still using tiles of this file.
class TileCacheFile
{
public:
    TileCacheFile()
        : file()
        , usedTiles()
        , reservedTiles()
        , tileByteSize(0)
    {
    }

    bool hasUsedTiles() const
    {
        return std::find(usedTiles.begin(), usedTiles.end(), true) != usedTiles.end();
    }

    MemoryFilePtr file;
    std::vector<bool> usedTiles;
    // Tiles whose disk space was allocated (see MemoryFile::reserve()), so that it is done only once per tile
    std::vector<bool> reservedTiles;
    std::size_t tileByteSize;
};

typedef TileCacheFilePtr TileCacheFilePtr;

/**
 * @brief Defines the API of the Cache as seen by the cache entries
 **/
class CacheAPI
{
public:
    virtual ~CacheAPI() {}

    /**
     * @brief Returns the path to the cache location on disk
     **/
    virtual QString getCachePath() const = 0;

    /**
     * @brief Return true if the cache is tiled
     **/
    virtual bool isTileCache() const = 0;

    /**
     * @brief Returns the number of bytes occupied by a tile in the cache
     **/
    virtual std::size_t getTileSizeBytes() const = 0;

    /**
     * @brief To be called by a CacheEntry whenever it's size is changed.
     * This way the cache can keep track of the real memory footprint.
     **/
    virtual void notifyEntrySizeChanged(size_t oldSize, size_t newSize) const = 0;

    /**
     * @brief To be called by a CacheEntry on allocation.
     **/
    virtual void notifyEntryAllocated(double time, size_t size, StorageModeEnum storage) const = 0;

    /**
     * @brief To be called by a CacheEntry on destruction.
     **/
    virtual void notifyEntryDestroyed(double time, size_t size, StorageModeEnum storage) const = 0;

    /**
     * @brief Called by the Cache deleter thread to wake up sleeping threads that were attempting to create a new image
     **/
    virtual void notifyMemoryDeallocated() const = 0;

    /**
     * @brief To be called when a backing file has been closed
     **/
    virtual void backingFileClosed() const = 0;

    /**
     * @brief To be called whenever an entry is deallocated from memory and put back on disk or whenever
     * it is reallocated in the RAM.
     **/
    virtual void notifyEntryStorageChanged(StorageModeEnum oldStorage, StorageModeEnum newStorage,
                                           double time, size_t size) const = 0;

    /**
     * @brief Remove from the cache all entries that matches the holderID and have a different nodeHash than the given one.
     * @param removeAll If true, remove even entries that match the nodeHash
     **/
    virtual void removeAllEntriesWithDifferentNodeHashForHolderPrivate(const std::string& holderID, U64 nodeHash, bool removeAll) = 0;

    /**
     * @brief Relevant only for tiled caches. This will allocate the memory required for a tile in the cache and lock it.
     * Note that the calling entry should have exactly the size of a tile in the cache.
     * In return, a pointer to a memory file is returned and the output parameter dataOffset will be set to the offset - in bytes - where the
     * contiguous memory block for this tile begin relative to the start of the data of the memory file.
     * This function may throw exceptions in case of failure.
     * To retrieve the exact pointer of the block of memory for this tile use tileFile->file->data() + dataOffset
     **/
    virtual TileCacheFilePtr allocTile(std::size_t *dataOffset) = 0;

    /**
     * @brief Return a pointer to the tile cache file from its filepath
     **/
    virtual TileCacheFilePtr getTileCacheFile(const std::string& filepath,std::size_t dataOffset) = 0;

    /**
     * @brief Free a tile from the cache that was previously allocated with allocTile. It will be made available again for other entries.
     **/
    virtual void freeTile(const TileCacheFilePtr& file, std::size_t dataOffset) = 0;

#ifdef DEBUG
    static bool checkFileNameMatchesHash(const std::string &originalFileName,
                                         U64 hash)
    {
        std::string filename = originalFileName;
        std::string path = SequenceParsing::removePath(filename);
        //remove extension from filename
        {
            size_t lastdot = filename.find_last_of('.');
            if (lastdot != std::string::npos) {
                filename.erase(lastdot, std::string::npos);
            }
        }

        //remove index if it has one
        {
            std::size_t foundSep = filename.find_last_of('_');
            if (foundSep != std::string::npos) {
                filename.erase(foundSep, std::string::npos);
            }
        }
        QString hashKeyStr = QString::fromUtf8( filename.c_str() );

        //prepend the 2 digits of the containing directory
        {
            if (path.size() > 0) {
                if ( (path[path.size() - 1] == '\\') || (path[path.size() - 1] == '/') ) {
                    path.erase(path.size() - 1, 1);
                }

                std::size_t foundSep = path.find_last_of('/');
                if (foundSep == std::string::npos) {
                    foundSep = path.find_last_of('\\');
                }
                assert(foundSep != std::string::npos);
                std::string enclosingDirName = path.substr(foundSep + 1, std::string::npos);
                hashKeyStr.prepend( QString::fromUtf8( enclosingDirName.c_str() ) );
            }
        }
        U64 hashKey = hashKeyStr.toULongLong(0, 16); //< to hex (base 16)

        if (hashKey == hash) {
            return true;
        } else {
            return false;
        }
    }
    
#endif

    static bool fileExists(const std::string& filename)
    {
#ifdef _WIN32
        WIN32_FIND_DATAW FindFileData;
        std::wstring wpath = StrUtils::utf8_to_utf16 (filename);
        HANDLE handle = FindFirstFileW(wpath.c_str(), &FindFileData);
        if (handle != INVALID_HANDLE_VALUE) {
            FindClose(handle);

            return true;
        }

        return false;
#else
        // on Unix platforms passing in UTF-8 works
        std::ifstream fs( filename.c_str() );

        return fs.is_open() && fs.good();
#endif
    }
};

class AbstractCacheEntryBase
{
public:

    AbstractCacheEntryBase()
    {

    }

    virtual ~AbstractCacheEntryBase()
    {

    }

    virtual TileCacheFilePtr allocTile(std::size_t *dataOffset) = 0;
    virtual void freeTile(const TileCacheFilePtr& file, std::size_t dataOffset) = 0;
    virtual TileCacheFilePtr getTileCacheFile(const std::string& filepath, std::size_t dataOffset) = 0;
    virtual std::size_t getCacheTileSizeBytes() const = 0;

    virtual size_t size() const = 0;
    virtual double getTime() const = 0;
    virtual U64 getElementsCountFromParams() const = 0;

    virtual void syncBackingFile() const = 0;

protected:

    AbstractCacheEntryBase(const AbstractCacheEntryBase&) = delete;

    AbstractCacheEntryBase& operator=(const AbstractCacheEntryBase&) = delete;
};


/** @brief Abstract interface for cache entries.
 * KeyType must inherit KeyHelper
 **/
template<typename KeyType>
class AbstractCacheEntry : public AbstractCacheEntryBase
{
public:

    typedef typename KeyType::hash_type hash_type;
    typedef KeyType key_type;

    AbstractCacheEntry()
    : AbstractCacheEntryBase()
    {
    };

    virtual ~AbstractCacheEntry()
    {
    }

    virtual const KeyType & getKey() const = 0;
    virtual hash_type getHashKey() const = 0;


};

/** @brief Buffer represents  an internal buffer that can be allocated on different devices.
 * For now the class is simple and can only be either on disk using mmap or in RAM using malloc.
 * The cost parameter given to the allocate() function is a hint that the Buffer classes uses
 * to select a device to use. By default -1 means it should not allocate any memory,
 * 0 means RAM and >= 1 means the data will be stored on disk using mmap. We could see this
 * scheme evolve in the future with other storage devices such as OpenGL textures, Cuda buffers,
 * ... etc
 *
 * Thread safety : This class is not thread-safe but is used ONLY by the CacheEntryHelper class
 * which is itself manipulated by the Cache which is thread-safe.
 *
 * Maybe should we move this class as an internal class of CacheEntryHelper to prevent elsewhere
 * usages.
 **/
template<typename DataType>
class Buffer
{
public:


    Buffer()
        : _path()
        , _buffer()
        , _backingFile()
        , _entry(0)
        , _cacheFile()
        , _cacheFileDataOffset(0)
        , _storageMode(eStorageModeRAM)
    {
    }

    ~Buffer()
    {
        deallocate();
    }

    void allocateRAM(U64 count)
    {
        if ( _buffer && (_buffer->size() > 0) ) {
            return;
        }
        _storageMode = eStorageModeRAM;
        if (!_buffer) {
            _buffer.reset( new RamBuffer<DataType>() );
        }
        _buffer->resize(count);
    }

    void allocateMMAP(U64 count,
                      const std::string& path)
    {
        assert( _path.empty() );
        if (_backingFile) {
            return;
        }
        _storageMode = eStorageModeDisk;
        _path = path;
        try {
            _backingFile.reset( new MemoryFile(_path, MemoryFile::eFileOpenModeEnumIfExistsKeepElseCreate) );
            if ( !path.empty() && (count != 0) ) {
                //if the backing file has already the good size and we just wanted to re-open the mapping
                _backingFile->resize(count);
                // Allocate the disk space now: if the disk is full, writing to the mapping would crash (#192)
                _backingFile->reserve(0, count);
            }
        } catch (const std::exception & r) {
            qDebug() << r.what();
            // if creating the file mapping failed (e.g. the disk is full), just call allocate again, but this time on RAM!
            if (_backingFile) {
                try {
                    _backingFile->remove();
                } catch (...) {
                }
                _backingFile.reset();
            }
            _path.clear();
            allocateRAM(count);

            return;
        }

        assert(_backingFile);
    }

    void allocateTileCache(AbstractCacheEntryBase* entry)
    {
        _storageMode = eStorageModeDisk;
        _entry = entry;
        try {
            _cacheFile = entry->allocTile(&_cacheFileDataOffset);
            if (entry->getElementsCountFromParams() * sizeof(DataType) > _cacheFile->tileByteSize) {
                // The tile size of the cache changed after this entry was created
                // (e.g. the viewer tile size or depth setting changed during a render):
                // the data would not fit in the tile, so fall back on RAM storage.
                entry->freeTile(_cacheFile, _cacheFileDataOffset);
                _cacheFile.reset();
                throw std::length_error("Cache entry does not fit in a tile");
            }
            _path = _cacheFile->file->path();
        } catch (...) {
            allocateRAM(entry->getElementsCountFromParams());
        }
    }

    /**
     * @brief Beware this is not really a "swap" as other do not get the infos from this Buffer.
     **/
    void swap(Buffer& other)
    {
        if (_storageMode == eStorageModeRAM) {
            if (other._storageMode == eStorageModeRAM) {
                if (other._buffer) {
                    if (!_buffer) {
                        _buffer.reset( new RamBuffer<DataType>() );
                    }
                    _buffer.swap(other._buffer);
                }
            } else {
                if (!_buffer) {
                    _buffer.reset( new RamBuffer<DataType>() );
                }
                _buffer->resize( other._backingFile->size() / sizeof(DataType) );
                const char* src = other._backingFile->data();
                char* dst = (char*)_buffer->getData();
                std::memcpy( dst, src, other._backingFile->size() );
            }
        } else if (_storageMode == eStorageModeDisk) {
            if (other._storageMode == eStorageModeDisk) {
                assert(_backingFile);
                _backingFile.swap(other._backingFile);
                _path = other._path;
            } else {
                // The data stays in the file, grown to the size of other (Image::ensureBounds(), #2901), with its disk
                // space allocated before it is written, as in allocateMMAP() (#192). If that fails (the disk is full),
                // the file is mapped again at its former size, with its data (the caller keeps its bounds).
                const std::size_t oldBytes = _backingFile->size();
                const std::size_t bytes = other._buffer->size() * sizeof(DataType);
                try {
                    _backingFile->resize(bytes);
                    _backingFile->reserve(0, bytes);
                } catch (const std::exception& e) {
                    qDebug() << e.what();
                    try {
                        _backingFile->resize(oldBytes);
                    } catch (const std::exception& e2) {
                        qDebug() << e2.what();
                    }
                    throw std::bad_alloc();
                }
                assert( _backingFile->data() );
                const char* src = (const char*)other._buffer->getData();
                char* dst = (char*)_backingFile->data();
                std::memcpy(dst, src, bytes);
            }
        }
    }

    const std::string& getFilePath() const
    {
        return _path;
    }

    std::size_t getOffsetInFile() const
    {
        return _cacheFileDataOffset;
    }

    void reOpenFileMapping() const
    {
        assert(!_backingFile && _storageMode == eStorageModeDisk);
        try{
            _backingFile.reset( new MemoryFile(_path, MemoryFile::eFileOpenModeEnumIfExistsKeepElseCreate) );
        } catch (const std::exception & e) {
            _backingFile.reset();
            throw std::bad_alloc();
        }
    }

    // tileCacheFile: the file of the tile cache that holds the data at dataOffset, null if the cache is not tiled
    void restoreBufferFromFile(const std::string & path, std::size_t dataOffset, AbstractCacheEntryBase* entry,
                               const TileCacheFilePtr& tileCacheFile)
    {
        _entry = entry;
        if (tileCacheFile) {
            _cacheFile = tileCacheFile;
            _cacheFileDataOffset = dataOffset;
        }
        _path = path;
        _storageMode = eStorageModeDisk;
    }

    void deallocate()
    {
        if (_storageMode == eStorageModeRAM) {
            if (_buffer) {
                _buffer->clear();
            }
        } else if (_storageMode == eStorageModeDisk) {
            if (_backingFile) {
                bool flushOk = _backingFile->flush(MemoryFile::eFlushTypeAsync, 0, 0);
                _backingFile.reset();
                if (!flushOk) {
                    throw std::runtime_error("Failed to flush RAM data to backing file.");
                }
            } else if (_cacheFile) {
                assert(_entry);
                _entry->freeTile(_cacheFile, _cacheFileDataOffset);
                _cacheFile.reset();
            }
        }
    }

    void syncBackingFile() const
    {
        if (_backingFile) {
            _backingFile->flush(MemoryFile::eFlushTypeAsync, 0, 0);
        } else if (_cacheFile && _entry) {
            _cacheFile->file->flush(MemoryFile::eFlushTypeAsync, _cacheFile->file->data() + _cacheFileDataOffset, _cacheFile->tileByteSize);
        }
    }

    bool removeAnyBackingFile() const
    {
        if (_storageMode == eStorageModeDisk && !_cacheFile) {
            if (_backingFile) {
                _backingFile->remove();
                _backingFile.reset();

                return true;
            } else {
                int ret_code = std::remove( _path.c_str() );
                Q_UNUSED(ret_code);

                return false;
            }
        }

        return false;
    }

    /**
     * @brief Returns the size of the buffer in bytes.
     **/
    size_t size() const
    {
        if (_storageMode == eStorageModeRAM) {
            return _buffer ? _buffer->size() * sizeof(DataType) : 0;
        } else if (_storageMode == eStorageModeDisk) {
            if (_backingFile) {
                return _backingFile->size();
            } else if (_cacheFile) {
                // Use the tile size of the file, which may differ from the current tile size of the cache
                return _cacheFile->tileByteSize;
            } else {
                return 0;
            }
        }

        return 0;
    }

    bool isAllocated() const
    {
        return (_buffer && _buffer->size() > 0) || ( _backingFile && _backingFile->data() ) || _cacheFile;
    }

    DataType* writable()
    {
        if (_storageMode == eStorageModeDisk) {
            if (_backingFile) {
                return (DataType*)_backingFile->data();
            } else if (_cacheFile) {
                return (DataType*)(_cacheFile->file->data() + _cacheFileDataOffset);
            } else {
                return NULL;
            }
        } else if (_storageMode == eStorageModeRAM) {
            return _buffer ? _buffer->getData() : NULL;
        } else {
            // Other storage modes don't provide direct access to RAM handle
            return NULL;
        }
    }

    const DataType* readable() const
    {
        if (_storageMode == eStorageModeDisk) {
            if (_backingFile) {
                return (const DataType*)_backingFile->data();
            } else if (_cacheFile) {
                return (const DataType*)(_cacheFile->file->data() + _cacheFileDataOffset);
            } else {
                return 0;
            }
        } else if (_storageMode == eStorageModeRAM) {
            return _buffer ? _buffer->getData() : NULL;
        } else {
            // Other storage modes don't provide direct access to RAM handle
            return NULL;
        }
    }

    StorageModeEnum getStorageMode() const
    {
        return _storageMode;
    }

private:

    std::string _path;
    std::unique_ptr<RamBuffer<DataType> > _buffer;

    /*mutable so the reOpenFileMapping function can reopen the mapped file. It doesn't
       change the underlying data*/
    mutable std::unique_ptr<MemoryFile> _backingFile;

    // Set if the cache is a tile cache
    AbstractCacheEntryBase* _entry;
    TileCacheFilePtr _cacheFile;
    std::size_t _cacheFileDataOffset;

    StorageModeEnum _storageMode;
};

/////////////////////////////////////////////////////////////////////////////////////////////////////////
//////////////////////////////////////////CACHE ENTRY////////////////////////////////////////////////////




/** @brief Implements AbstractCacheEntry. This class represents a combinaison of
 * a set of metadata called 'Key' and a buffer.
 *
 **/

template <typename DataType, typename KeyType, typename ParamsType>
class CacheEntryHelper
    : public AbstractCacheEntry<KeyType>
{
public:

    typedef DataType data_t;
    typedef KeyType key_t;
    typedef ParamsType param_t;
    typedef std::shared_ptr<ParamsType> ParamsTypePtr;

    /**
     * @brief Ctor
     * the cache entry needs to be set afterwards using setCacheEntry()
     **/
    CacheEntryHelper()
        : _key()
        , _params()
        , _data()
        , _cache()
        , _entryLock(QReadWriteLock::Recursive)
        , _dataSize(0)
        , _removeBackingFileBeforeDestruction(false)
        , _backingFileRemoved(false)
    {
    }

    /**
     * @brief Allocates a new cache entry. This function does not allocate the memory required by the entry,
     * the storage will not be available until allocateMemory(...) has been called.
     * @param params The key associated to this cache entry, this is the object containing all the parameters.
     * @param cache The cache managing this entry. Can be NULL when the entry has been allocated outside the cache
     **/
    CacheEntryHelper(const KeyType & key,
                     const ParamsTypePtr & params,
                     const CacheAPI* cache)
        : _key(key)
        , _params(params)
        , _data()
        , _cache(cache)
        , _entryLock(QReadWriteLock::Recursive)
        , _dataSize(0)
        , _removeBackingFileBeforeDestruction(false)
        , _backingFileRemoved(false)
    {
    }

    virtual ~CacheEntryHelper()
    {
        if (_removeBackingFileBeforeDestruction) {
            removeAnyBackingFile();
        }
        deallocate();
    }

    const CacheAPI* getCacheAPI() const
    {
        return _cache;
    }

    void setCacheEntry(const KeyType & key,
                       const ParamsTypePtr & params,
                       const CacheAPI* cache)
    {
        assert(!_params && _cache == NULL);
        _key = key;
        _params = params;
        _cache = cache;
    }

    void setKey(const KeyType& key) {
        _key = key;
    }

    /**
     * @brief Allocates the memory required by the cache entry. It allocates enough memory to contain at least the
     * memory specified by the key.
     * WARNING: This function throws a std::bad_alloc if the allocation fails.
     *
     **/
    void allocateMemory()
    {
        const CacheEntryStorageInfo& storageInfo = _params->getStorageInfo();

        if (storageInfo.mode == eStorageModeNone) {
            return;
        }


        StorageModeEnum storage;
        {
            {
                QReadLocker k(&_entryLock);
                if ( _data.isAllocated() ) {
                    return;
                }
            }
            QWriteLocker k(&_entryLock);
            if ( _data.isAllocated() ) {
                return;
            }
            allocate();
            dataSizeChanged();
            onMemoryAllocated(false);
            // May differ from storageInfo.mode: if the file could not be created, the data is in RAM
            storage = _data.getStorageMode();
        }

        if (_cache) {
            _cache->notifyEntryAllocated( getTime(), sizeForCacheAccounting(storage), storage );
        }
    }

    /**
     * @brief To be called for disk-cached entries when restoring them from a file.
     **/
    void restoreMetadataFromFile(std::size_t size, const std::string& filePath, std::size_t dataOffset)
    {
        const CacheEntryStorageInfo& storageInfo = _params->getStorageInfo();

        if ( !_cache || (storageInfo.mode != eStorageModeDisk) ) {
            return;
        }

        {
            QWriteLocker k(&_entryLock);

            restoreBufferFromFile(filePath, dataOffset);
            dataSizeChanged();

            onMemoryAllocated(true);
        }

        if (_cache) {
            if (_cache->isTileCache()) {
                _cache->notifyEntryAllocated(getTime(), size, eStorageModeDisk);
            } else {
                _cache->notifyEntryStorageChanged(eStorageModeNone, eStorageModeDisk, getTime(), size);
            }
        }
    }

    /**
     * @brief Called right away once the buffer is allocated. Used in debug mode to initialize image with a default color.
     * @param diskRestoration If true, this is called by restoreMetadataFromFile() and the memory is in fact not allocated, this should
     * just restore meta-data
     **/
    virtual void onMemoryAllocated(bool /*diskRestoration*/)
    {
    }

    /**
     * @brief Whether the data of the entry is complete, so that it can be saved to be restored in another session
     * (Cache::save()). A restored entry is complete (see Image::onMemoryAllocated()).
     **/
    virtual bool isComplete() const
    {
        return true;
    }

    const KeyType & getKey() const OVERRIDE FINAL
    {
        return _key;
    }

    /// Gives the entry to another holder: only the Cache does it, with its lock locked (see Cache::giveToHolderOfKey())
    void setCacheHolderID(const std::string& holderID)
    {
        _key.setCacheHolderID(holderID);
    }

    const std::string& getFilePath() const
    {
        return _data.getFilePath();
    }

    typename AbstractCacheEntry<KeyType>::hash_type getHashKey() const OVERRIDE FINAL
    {
        return _key.getHash();
    }

    std::string generateStringFromHash(const std::string & path,
                                       U64 hashKey) const
    {
        std::string name(path);

        if ( path.empty() ) {
            QDir subfolder( QString::fromUtf8( path.c_str() ) );
            if ( !subfolder.exists() ) {
                std::cout << "(" << std::hex <<
                    this << ") " <<   "Something is wrong in cache... couldn't find : " << path << std::endl;
                throw std::invalid_argument(path);
            }
        }
        QString hashKeyStr = QString::number(hashKey, 16); //< hex is base 16
        for (int i = 0; i < 2; ++i) {
            if ( i >= hashKeyStr.size() ) {
                break;
            }
            name.push_back( hashKeyStr[i].toLatin1() );
        }
        name.append("/");
        int i = 2;
        while ( i < hashKeyStr.size() ) {
            name.push_back( hashKeyStr[i].toLatin1() );
            ++i;
        }

        name.append("." NATRON_CACHE_FILE_EXT);

        return name;
    }

    /** @brief This function is called by the get() function of the Cache when the entry is
     * living only in the disk portion of the cache. No locking is required here because the
     * caller is already preventing other threads to call this function.
     **/
    void reOpenFileMapping() const
    {
        if (_cache && _cache->isTileCache()) {
            return;
        }
        {
            QWriteLocker k(&_entryLock);
            _data.reOpenFileMapping();
            dataSizeChanged();
        }
        if (_cache) {
            _cache->notifyEntryStorageChanged( eStorageModeDisk, eStorageModeRAM, getTime(), sizeForCacheAccounting(eStorageModeDisk) );
        }
    }

    /**
     * @brief Can be called several times without harm
     **/
    void deallocate()
    {
        // The storage of the data, which may differ from the storage in the params (see allocateMemory())
        const StorageModeEnum storage = _data.getStorageMode();
        const std::size_t sz = sizeForCacheAccounting(storage);
        bool dataAllocated;
        double time = getTime();
        {
            QWriteLocker k(&_entryLock);
            dataAllocated = _data.isAllocated();
            _data.deallocate();
            dataSizeChanged();
        }

        if (_cache && dataAllocated) {
            if (storage == eStorageModeDisk) {
                if (_cache->isTileCache()) {
                    _cache->notifyEntryDestroyed(time, sz, eStorageModeDisk);
                } else {
                    _cache->notifyEntryStorageChanged( eStorageModeRAM, eStorageModeDisk, time, sz );
                }
            } else if (storage == eStorageModeRAM) {
                _cache->notifyEntryDestroyed(time, sz, storage);
            }
        }
    }

    /**
     * @brief Returns the size of the cache entry in bytes. This is made virtual
     * so derived class could add any extra size related to a buffer it may have (@see Image::size())
     *
     * WARNING: When overloading this, make sure you call then the deallocate() function in your destructor right prior
     * anything else is destroyed, to make sure the good amount of memory to be destroyed is notified to the cache.
     **/
    virtual size_t size() const OVERRIDE
    {
        return dataSize();
    }

    /**
     * @brief Returns the size of the buffer in bytes.
     **/
    size_t dataSize() const
    {
        return _dataSize.load();
    }

    std::size_t getOffsetInFile() const
    {
        return _data.getOffsetInFile();
    }


    bool isStoredOnDisk() const
    {
        return _data.getStorageMode() == eStorageModeDisk;
    }

    bool isAllocated() const
    {
        QReadLocker k(&_entryLock);

        return _data.isAllocated();
    }

    virtual void syncBackingFile() const OVERRIDE FINAL
    {
        QWriteLocker k(&_entryLock);
        return _data.syncBackingFile();
    }

    /**
     * @brief An entry stored on disk is effectively destroyed when its backing file is removed.
     **/
    void removeAnyBackingFile() const
    {
        // Only for an entry stored in a file: its size was added to the cache sizes. Entries that fell back on RAM
        // (the file could not be created) have no path.
        if ( !isStoredOnDisk() || _cache->isTileCache() || getFilePath().empty() ) {
            return;
        }

        bool isAlloc;
        bool hasRemovedFile;
        {
            QWriteLocker k(&_entryLock);
            // The cache calls this when it evicts the entry, and the destructor calls it again if the entry was
            // scheduled for destruction: only remove the file and subtract its size once (#1128).
            if (_backingFileRemoved) {
                return;
            }
            _backingFileRemoved = true;
            isAlloc = _data.isAllocated();
            hasRemovedFile = _data.removeAnyBackingFile();
            dataSizeChanged();
        }

        if (hasRemovedFile) {
            _cache->backingFileClosed();
        }
        ///size() will return 0 at this point if the file is not mapped, use the size of the file
        _cache->notifyEntryDestroyed(getTime(), sizeForCacheAccounting(eStorageModeDisk), isAlloc ? eStorageModeRAM : eStorageModeDisk);
    }

    /**
     * @brief To be called when an entry is going to be removed from the cache entirely.
     **/
    void scheduleForDestruction()
    {
        QWriteLocker k(&_entryLock);

        _removeBackingFileBeforeDestruction = true;
    }

    virtual double getTime() const OVERRIDE FINAL
    {
        return _key.getTime();
    }

    ParamsTypePtr getParams() const WARN_UNUSED_RETURN
    {
        return _params;
    }

    std::size_t getSizeInBytesFromParams() const
    {
        return getElementsCountFromParams() * sizeof(DataType);
    }

    virtual U64 getElementsCountFromParams() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        const CacheEntryStorageInfo& info = _params->getStorageInfo();

        return info.dataTypeSize * info.numComponents * info.bounds.area();
    }

    virtual std::size_t getCacheTileSizeBytes() const OVERRIDE FINAL
    {
        assert(_cache);
        return _cache->getTileSizeBytes();
    }

protected:

    /// The cache counts this entry by the data size of its params, not by size() (sizeForCacheAccounting()): its
    /// data is in a file of a non-tiled cache. The bitmap of an Image is then not counted.
    bool isCountedByParams() const
    {
        return isCountedByParams( _data.getStorageMode() );
    }

    /// the same, for data stored in storage
    bool isCountedByParams(StorageModeEnum storage) const
    {
        return (storage == eStorageModeDisk) && _cache && !_cache->isTileCache();
    }

    void swapBuffer(CacheEntryHelper<DataType, KeyType, ParamsType>& other)
    {
        size_t oldSize = size();

        _data.swap(other._data);
        dataSizeChanged();
        other.dataSizeChanged();
        if (_cache) {
            _cache->notifyEntrySizeChanged( oldSize, size() );
        }
    }

private:

    // to be called under the write lock, after each change of _data, or before the entry is shared (the other side of
    // a swapBuffer(), which only its caller sees)
    void dataSizeChanged() const
    {
        _dataSize.store( _data.size() );
    }

    /**
     * @brief The size of the entry as counted by the cache in its memory and disk sizes, for data stored in the given storage.
     * For a file of a non-tiled cache, this is the size of the file, computed from the params because the file is
     * not mapped (and size() is 0) while the entry is in the disk portion of the cache: the same amount is then
     * added and subtracted whatever the state of the entry (#1128).
     **/
    std::size_t sizeForCacheAccounting(StorageModeEnum storage) const
    {
        return isCountedByParams(storage) ? getSizeInBytesFromParams() : size();
    }

    virtual TileCacheFilePtr allocTile(std::size_t *dataOffset) OVERRIDE FINAL
    {
        assert(_cache);
        return const_cast<CacheAPI*>(_cache)->allocTile(dataOffset);
    }

    virtual void freeTile(const TileCacheFilePtr& file, std::size_t dataOffset) OVERRIDE FINAL
    {
        assert(_cache);
        const_cast<CacheAPI*>(_cache)->freeTile(file,dataOffset);
    }

    virtual TileCacheFilePtr getTileCacheFile(const std::string& filepath, std::size_t dataOffset) OVERRIDE FINAL
    {
        assert(_cache);
        return const_cast<CacheAPI*>(_cache)->getTileCacheFile(filepath, dataOffset);
    }



    /** @brief This function is called in allocateMeory(...) and before the object is exposed
     * to other threads. Hence this function doesn't need locking mechanism at all.
     * We must ensure that this function is called ONLY by allocateMemory(), that's why
     * it is private.
     **/
    void allocate()
    {
        CacheEntryStorageInfo& info = _params->getStorageInfo();

        // _cache should be non-NULL for eStorageModeDisk
        if (info.mode == eStorageModeDisk && _cache) {
            if (_cache && _cache->isTileCache()) {
                _data.allocateTileCache(this);
            } else {
                std::string fileName;

                typename AbstractCacheEntry<KeyType>::hash_type hashKey = getHashKey();

                assert(_cache);
                std::string cachePath = _cache->getCachePath().toStdString();
                cachePath += '/';

                try {
                    fileName = generateStringFromHash(cachePath, hashKey);
                } catch (const std::invalid_argument & e) {
                    std::cout << "Path is empty but required for disk caching: " << e.what() << std::endl;

                    return;
                }

                assert( !fileName.empty() );
                //Check if the filename already exists, if so append a 0-based index after the hash (separated by a '_')
                //and try again
                int index = 0;
                if ( CacheAPI::fileExists(fileName) ) {
                    fileName.insert(fileName.size() - 4, "_0");
                }
                while ( CacheAPI::fileExists(fileName) ) {
                    ++index;
                    std::stringstream ss;
                    ss << index;
                    fileName.replace( fileName.size() - 1, std::string::npos, ss.str() );
                }
#ifdef DEBUG
                if ( !CacheAPI::checkFileNameMatchesHash(fileName, hashKey) ) {
                    qDebug() << "WARNING: Cache entry filename is not the same as the serialized hash key";
                }
#endif
                U64 count = getElementsCountFromParams();
                _data.allocateMMAP(count, fileName);
            }
        } else if (info.mode == eStorageModeRAM) {
            U64 count = getElementsCountFromParams();
            _data.allocateRAM(count);
        }
    }

    /** @brief This function is called in allocateMeory() and before the object is exposed
     * to other threads. Hence this function doesn't need locking mechanism at all.
     * We must ensure that this function is called ONLY by allocateMemory(), that's why
     * it is private.
     **/
    void restoreBufferFromFile(const std::string & path, std::size_t offset)
    {

        bool isTileCache = _cache && _cache->isTileCache();
        if (!isTileCache && !CacheAPI::fileExists(path) ) {
            throw std::runtime_error("Cache restore, no such file: " + path);
        }
        TileCacheFilePtr tileCacheFile;
        if (isTileCache) {
            // the getTileCacheFile() of this class (final), not a virtual call through the Buffer's entry: gcc 13
            // devirtualized that one speculatively to the override of another entry type that shares the Buffer
            // (FrameEntry's, in Cache<Image>::restore()), and warned (-Warray-bounds) that it read that type from an
            // Image (#2771)
            tileCacheFile = getTileCacheFile(path, offset);
            if (!tileCacheFile) {
                throw std::runtime_error("Unexisting file " + path);
            }
        }
        _data.restoreBufferFromFile(path, offset, this, tileCacheFile);
    }

protected:

    friend class Buffer<DataType>;

    KeyType _key;
    ParamsTypePtr _params;
    Buffer<DataType> _data;
    const CacheAPI* _cache;
    // The entry's lock (Image::ReadAccess, Image::WriteAccess): protects _data, its allocation and backing file, and
    // _removeBackingFileBeforeDestruction and _backingFileRemoved (an Image's pixels, bounds and bitmap too). Held only
    // around Natron's own reads and writes, never across plug-in code (an OfxImage pins the buffer instead). A copy
    // between two images takes the destination's for writing, then the source's for reading
    mutable QReadWriteLock _entryLock;
    // The size of _data in bytes, set under the write lock wherever _data changes, so that dataSize() reads it without
    // a lock: the cache reads it while other threads change _data, and the thread that holds the write lock (e.g.
    // swapBuffer()) can't take the read lock, even with QReadWriteLock::Recursive
    mutable std::atomic<std::size_t> _dataSize;
    bool _removeBackingFileBeforeDestruction;
    mutable bool _backingFileRemoved; // protected by _entryLock
};

NATRON_NAMESPACE_EXIT

#endif // CACHEENTRY_H
