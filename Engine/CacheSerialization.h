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

#ifndef Engine_CacheSerialization_h
#define Engine_CacheSerialization_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <iostream>
#include <list>
#include <set>
#include <sstream>
#include <cstddef>
#include <stdexcept>
#include <string>

#include <QDir>
#include <QFileInfo>
#include <QSaveFile>

#include "Global/FStreamsSupport.h"

#if !defined(Q_MOC_RUN) && !defined(SBK_RUN)
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_OFF
// clang-format off
GCC_DIAG_OFF(unused-parameter)
// /opt/local/include/boost/serialization/smart_cast.hpp:254:25: warning: unused parameter 'u' [-Wunused-parameter]
#include <boost/archive/binary_iarchive.hpp>
#include <boost/archive/binary_oarchive.hpp>
#include <boost/serialization/utility.hpp>
#include <boost/serialization/list.hpp>
// /usr/local/include/boost/serialization/shared_ptr.hpp:112:5: warning: unused typedef 'boost_static_assert_typedef_112' [-Wunused-local-typedef]
#include <boost/serialization/shared_ptr.hpp>
#include <boost/serialization/export.hpp>
#include <boost/serialization/split_member.hpp>
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_ON
GCC_DIAG_ON(unused-parameter)
// clang-format on
#endif

#include "Engine/Cache.h"
#include "Engine/ImageSerialization.h"
#include "Engine/ImageParamsSerialization.h"
#include "Engine/FrameEntrySerialization.h"
#include "Engine/FrameParamsSerialization.h"
#include "Engine/EngineFwd.h"

// Note: these classes are used for cache serialization and do not have to maintain backward compatibility
#define SERIALIZED_ENTRY_INTRODUCES_SIZE 2
#define SERIALIZED_ENTRY_VERSION SERIALIZED_ENTRY_INTRODUCES_SIZE

//Beyond that percentage of occupation, the cache will start evicting LRU entries
#define NATRON_CACHE_LIMIT_PERCENT 0.9

///When defined, number of opened files, memory size and disk size of the cache are printed whenever there's activity.
//#define NATRON_DEBUG_CACHE

NATRON_NAMESPACE_ENTER

/*Saves cache to disk as a settings file.
 */
template<typename EntryType>
void
Cache<EntryType>::save(CacheTOC* tableOfContents)
{
    clearInMemoryPortion(false);
    {
        QMutexLocker l(&_lock);     // must be locked

        for (ConstCacheIterator it = _diskCache.begin(); it != _diskCache.end(); ++it) {
            const std::list<EntryTypePtr> & listOfValues  = getValueFromIterator(it);
            for (typename std::list<EntryTypePtr>::const_iterator it2 = listOfValues.begin(); it2 != listOfValues.end(); ++it2) {
                // An entry rendered only in part is not saved: its bitmap is not saved, and a restored entry is
                // marked rendered everywhere (Image::onMemoryAllocated()), so that the pixels never rendered would be
                // shown in the next session. Not in the table of contents, its file is removed by restore().
                if ( (*it2)->isStoredOnDisk() && (*it2)->isComplete() ) {
                    SerializedEntry serialization;
                    serialization.hash = (*it2)->getHashKey();
                    serialization.params = (*it2)->getParams();
                    serialization.key = (*it2)->getKey();
                    // Non-tiled entries are not mapped any more after clearInMemoryPortion(), so their dataSize() is 0
                    serialization.size = _isTiled ? (*it2)->dataSize() : (*it2)->getSizeInBytesFromParams();
                    serialization.filePath = (*it2)->getFilePath();
                    serialization.dataOffsetInFile = (*it2)->getOffsetInFile();

                    (*it2)->syncBackingFile();
                    
                    tableOfContents->push_back(serialization);
#ifdef DEBUG
                    if ( !_isTiled && !CacheAPI::checkFileNameMatchesHash(serialization.filePath, serialization.hash) ) {
                        qDebug() << "WARNING: Cache entry filename is not the same as the serialized hash key";
                    }
#endif
                }
            }
        }
    }
}

/* The restore file is written to a temporary file that replaces it only once it is complete (QSaveFile), so a crash,
   a full disk or another Natron process that writes or reads the same file at the same time (a NatronRenderer next to
   the GUI, see AppManager::isDiskCacheUsedByAnotherProcess()) never sees a truncated or interleaved file. Two
   processes that share the cache still each write their own entries: the last one wins. */
template<typename EntryType>
bool
Cache<EntryType>::writeRestoreFile()
{
    CacheTOC tableOfContents;
    save(&tableOfContents);

    std::ostringstream data;
    try {
        boost::archive::binary_oarchive oArchive(data);
        const unsigned int version = cacheVersion();
        oArchive << version;
        oArchive << tableOfContents;
    } catch (const std::exception & e) {
        std::cerr << "Failed to serialize the table of contents of the cache " << cacheName() << ": " << e.what() << std::endl;

        return false;
    }
    const std::string bytes = data.str();

    const std::string path = getRestoreFilePath();
    QSaveFile file( QString::fromUtf8( path.c_str() ) );
    if ( !file.open(QIODevice::WriteOnly) ||
         ( file.write( bytes.data(), static_cast<qint64>( bytes.size() ) ) != static_cast<qint64>( bytes.size() ) ) ||
         !file.commit() ) {
        std::cerr << "Failed to write " << path << ": " << file.errorString().toStdString() << std::endl;

        return false;
    }

    return true;
}

template<typename EntryType>
RestoreFileStatusEnum
Cache<EntryType>::readRestoreFile(CacheTOC* tableOfContents) const
{
    const std::string path = getRestoreFilePath();
    FStreamsSupport::ifstream ifile;
    // Binary: on Windows, a text-mode read would turn CR-LF into LF and stop at the first 0x1A (#1594)
    FStreamsSupport::open(&ifile, path, std::ios_base::in | std::ios_base::binary);
    if (!ifile) {
        std::cerr << "Failure to open cache restore file at: " << path << std::endl;

        return eRestoreFileStatusNotOpened;
    }
    CacheTOC read;
    try {
        boost::archive::binary_iarchive iArchive(ifile);
        unsigned int version = 0x1; //< default to 1 before NATRON_CACHE_VERSION was introduced
        if (cacheVersion() >= NATRON_CACHE_VERSION) {
            iArchive >> version;
        }
        if ( version != cacheVersion() ) {
            return eRestoreFileStatusOtherVersion;
        }
        iArchive >> read;
    } catch (const std::exception & e) {
        std::cerr << "Exception when reading the table of contents of the cache " << cacheName() << ": " << e.what() << std::endl;

        return eRestoreFileStatusUnreadable;
    }
    tableOfContents->swap(read);

    return eRestoreFileStatusRead;
}

/*Restores the cache from disk.*/
template<typename EntryType>
void
Cache<EntryType>::restore(const CacheTOC & tableOfContents)
{
    ///Make sure the shared_ptrs live in this list and are destroyed not while under the lock
    ///so that the memory freeing (which might be expensive for large images) doesn't happen while under the lock
    std::list<EntryTypePtr> entriesToBeDeleted;

    std::set<QString> usedFilePaths;
    for (typename CacheTOC::const_iterator it =
             tableOfContents.begin(); it != tableOfContents.end(); ++it) {
        if ( it->hash != it->key.getHash() ) {
            /*
             * If this warning is printed this means that the value computed by it->key()
             * is different than the value stored prior to serialiazing this entry. In other words there're
             * 2 possibilities:
             * 1) The key has changed since it has been added to the cache: maybe you forgot to serialize some
             * members of the key or you didn't save them correctly.
             * 2) The hash key computation is unreliable and is depending upon changing or non-deterministic
             * parameters which is wrong.
             */
            qDebug() << "WARNING: serialized hash key different than the restored one";
        }

#ifdef DEBUG
        if ( !_isTiled && !checkFileNameMatchesHash(it->filePath, it->hash) ) {
            qDebug() << "WARNING: Cache entry filename is not the same as the serialized hash key";
        }
#endif

        EntryType* value = NULL;

        try {
            value = new EntryType(it->key, it->params, this);
            std::size_t size;
            if (_isTiled) {
                // Tiles of another size can't be restored (the tile size changed)
                if ( it->size != getTileSizeBytes() ) {
                    delete value;
                    continue;
                }
                size = it->size;
            } else {
                // The size of the file (#1128: older versions saved 0 here)
                size = value->getSizeInBytesFromParams();
            }
            ///This will not put the entry back into RAM, instead we just insert back the entry into the disk cache
            value->restoreMetadataFromFile(size, it->filePath, it->dataOffsetInFile);
        } catch (const std::exception & e) {
            qDebug() << e.what();
            delete value;
            continue;
        }
        const std::string& filePath = value->getFilePath();
        // Compare cleaned absolute paths, as below
        usedFilePaths.insert( QDir::cleanPath( QFileInfo( QString::fromUtf8( filePath.c_str() ) ).absoluteFilePath() ) );
        {
            QMutexLocker locker(&_lock);
            sealEntry(EntryTypePtr(value), false /*inMemory*/);
        }
    }

    // Remove from the cache all files that are not referenced by the table of contents (#1112).
    // Only list files: without QDir::Files, entryList() returns nothing. A tiled cache keeps its files
    // in its folder, a non-tiled cache in the 256 sub-folders 00..ff (see CacheEntryHelper::generateStringFromHash()).
    QStringList folders;
    const QString cachePath = getCachePath();
    if ( isTileCache() ) {
        folders << cachePath;
    } else {
        const char* hexDigits = "0123456789abcdef";
        for (int i = 0; i < 16; ++i) {
            for (int j = 0; j < 16; ++j) {
                const char subFolder[3] = { hexDigits[i], hexDigits[j], 0 };
                folders << cachePath + QLatin1Char('/') + QString::fromUtf8(subFolder);
            }
        }
    }
    for (QStringList::const_iterator itFolder = folders.begin(); itFolder != folders.end(); ++itFolder) {
        QDir cacheFolder(*itFolder);
        const QStringList etr = cacheFolder.entryList(QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot);
        for (QStringList::const_iterator it = etr.begin(); it != etr.end(); ++it) {
            const QString entryFilePath = QDir::cleanPath( cacheFolder.absoluteFilePath(*it) );
            if ( usedFilePaths.find(entryFilePath) == usedFilePaths.end() ) {
                cacheFolder.remove(*it);
            }
        }
    }
} // restore

template<typename EntryType>
struct Cache<EntryType>::SerializedEntry
{
    hash_type hash;
    typename EntryType::key_type key;
    ParamsTypePtr params;
    std::size_t size; //< the data size in bytes
    std::string filePath; //< we need to serialize it as several entries can have the same hash, hence we index them
    std::size_t dataOffsetInFile;

    SerializedEntry()
        : hash(0)
          , key()
          , params()
          , size(0)
          , filePath()
          , dataOffsetInFile(0)
    {
    }

    template<class Archive>
    void serialize(Archive & ar,
                   const unsigned int /*version*/)
    {
        ar & ::boost::serialization::make_nvp("Hash", hash);
        ar & ::boost::serialization::make_nvp("Key", key);
        ar & ::boost::serialization::make_nvp("Params", params);
        ar & ::boost::serialization::make_nvp("Size", size);
        ar & ::boost::serialization::make_nvp("Filename", filePath);
        ar & ::boost::serialization::make_nvp("Offset", dataOffsetInFile);
    }
};

NATRON_NAMESPACE_EXIT


#endif // Engine_CacheSerialization_h
