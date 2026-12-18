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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "MemoryFile.h"

#ifdef __NATRON_WIN32__
# include <windows.h>
#else // unix
      //# include <errno.h>
#include <fcntl.h>
#include <sys/mman.h>      // mmap, munmap.
#include <sys/stat.h>
#include <sys/statvfs.h>   // fstatvfs
#include <sys/types.h>     // struct stat.
#include <unistd.h>        // sysconf.
#include <cstring>
#include <cerrno>
#include <cstdio>
#endif
#include <algorithm> // min
#include <sstream> // stringstream
#include <iostream>
#include <cassert>
#include <stdexcept>

#include "Global/GlobalDefines.h"
#include "Global/StrUtils.h"

#define MIN_FILE_SIZE 4096

NATRON_NAMESPACE_ENTER

struct MemoryFilePrivate
{
    std::string path; //< filepath of the backing file
    char* data; //< pointer to the beginning of the mapped file
    size_t size; //< the effective size of the file
#if defined(__NATRON_UNIX__)
    int file_handle; //< unix file handle
#elif defined(__NATRON_WIN32__)
    HANDLE file_handle; //< windows file handle
    HANDLE file_mapping_handle; //< windows memory mapped handle
#else
#error Only Unix or Windows systems can use memory-mapped files.
#endif

    MemoryFilePrivate(const std::string & filepath)
        : path(filepath)
        , data(0)
        , size(0)
#if defined(__NATRON_UNIX__)
        , file_handle(-1)
#elif defined(__NATRON_WIN32__)
        , file_handle(INVALID_HANDLE_VALUE)
        , file_mapping_handle(0)
#endif
    {
    }

    void openInternal(MemoryFile::FileOpenModeEnum open_mode);

    // Unmaps the file and closes its handle. Throws if the mapping couldn't be removed (the handle is closed anyway).
    void closeMapping(bool drop_pages);

    bool isOpen() const;
};

MemoryFile::MemoryFile()
    : _imp( new MemoryFilePrivate( std::string() ) )
{
}

MemoryFile::MemoryFile(const std::string & filepath,
                       FileOpenModeEnum open_mode)
    : _imp( new MemoryFilePrivate(filepath) )
{
    _imp->openInternal(open_mode);
}

MemoryFile::MemoryFile(const std::string & filepath,
                       size_t size,
                       FileOpenModeEnum open_mode)
    : _imp( new MemoryFilePrivate(filepath) )
{
    try {
        _imp->openInternal(open_mode);
        resize(size);
    } catch (...) {
        if ( _imp->isOpen() ) {
            try {
                _imp->closeMapping(false);
            } catch (const std::exception & e) {
                std::cerr << e.what() << std::endl;
            }
        }
        throw;
    }
}

void
MemoryFile::open(const std::string & filepath,
                 FileOpenModeEnum open_mode)
{
    if (!_imp->path.empty() || _imp->data) {
        return;
    }
    _imp->path = filepath;
    _imp->openInternal(open_mode);
}

void
MemoryFilePrivate::openInternal(MemoryFile::FileOpenModeEnum open_mode)
{
#if defined(__NATRON_UNIX__)
    /*********************************************************
     ********************************************************

       CHOOSING FILE OPEN MODE
     ********************************************************
     *********************************************************/
    int posix_open_mode = O_RDWR;
    switch (open_mode) {
    case MemoryFile::eFileOpenModeEnumIfExistsFailElseCreate:
        posix_open_mode |= O_EXCL | O_CREAT;
        break;
    case MemoryFile::eFileOpenModeEnumIfExistsKeepElseFail:
        break;
    case MemoryFile::eFileOpenModeEnumIfExistsKeepElseCreate:
        posix_open_mode |= O_CREAT;
        break;
    case MemoryFile::eFileOpenModeEnumIfExistsTruncateElseFail:
        posix_open_mode |= O_TRUNC;
        break;
    case MemoryFile::eFileOpenModeEnumIfExistsTruncateElseCreate:
        posix_open_mode |= O_TRUNC | O_CREAT;
        break;
    default:

        return;
    }

    /*********************************************************
     ********************************************************

       OPENING THE FILE WITH RIGHT PERMISSIONS:
       - R/W user
       - R Group
       - R Other
     ********************************************************
     *********************************************************/
    file_handle = ::open(path.c_str(), posix_open_mode, S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);
    if (file_handle == -1) {
        std::stringstream ss;
        ss << "MemoryFile EXC : Failed to open \"" << path << "\": " << std::strerror(errno) << " (" << errno << ")";
        throw std::runtime_error( ss.str() );
    }

    /*********************************************************
     ********************************************************

       GET FILE SIZE
     ********************************************************
     *********************************************************/
    struct stat sbuf;
    if (::fstat(file_handle, &sbuf) == -1) {
        std::stringstream ss;
        ss << "MemoryFile EXC : Failed to get file info \"" << path << "\": " << std::strerror(errno) << " (" << errno << ")";
        ::close(file_handle);
        file_handle = -1;
        throw std::runtime_error( ss.str() );
    }

    /*********************************************************
     ********************************************************

       IF FILE IS NOT EMPTY,  MMAP IT
     ********************************************************
     *********************************************************/
    if (sbuf.st_size > 0) {
        data = static_cast<char*>( ::mmap(
                                       0, sbuf.st_size, PROT_READ | PROT_WRITE, MAP_SHARED, file_handle, 0) );
        if (data == MAP_FAILED) {
            data = 0;
            std::stringstream ss;
            ss << "MemoryFile EXC : Failed to create mapping for \"" << path << "\": " << std::strerror(errno) << " (" << errno << ")";
            ::close(file_handle);
            file_handle = -1;
            throw std::runtime_error( ss.str() );
        } else {
            size = sbuf.st_size;
        }
    }
#elif defined(__NATRON_WIN32__)

    /*********************************************************
     ********************************************************

       CHOOSING FILE OPEN MODE
     ********************************************************
     *********************************************************/
    int windows_open_mode;
    switch (open_mode) {
    case MemoryFile::eFileOpenModeEnumIfExistsFailElseCreate:
        windows_open_mode = CREATE_NEW;
        break;
    case MemoryFile::eFileOpenModeEnumIfExistsKeepElseFail:
        windows_open_mode = OPEN_EXISTING;
        break;
    case MemoryFile::eFileOpenModeEnumIfExistsKeepElseCreate:
        windows_open_mode = OPEN_ALWAYS;
        break;
    case MemoryFile::eFileOpenModeEnumIfExistsTruncateElseFail:
        windows_open_mode = TRUNCATE_EXISTING;
        break;
    case MemoryFile::eFileOpenModeEnumIfExistsTruncateElseCreate:
        windows_open_mode = CREATE_ALWAYS;
        break;
    default:
        std::string str("MemoryFile EXC : Invalid open mode. ");
        str.append(path);
        throw std::runtime_error(str);

        return;
    }

    /*********************************************************
     ********************************************************

       OPENING THE FILE WITH RIGHT PERMISSIONS:
       - R/W
     ********************************************************
     *********************************************************/
    std::wstring wpath = StrUtils::utf8_to_utf16(path);
    file_handle = ::CreateFileW(wpath.c_str(), GENERIC_READ | GENERIC_WRITE,
                                0, 0, windows_open_mode, FILE_ATTRIBUTE_NORMAL, 0);


    if (file_handle == INVALID_HANDLE_VALUE) {
        std::string winError = StrUtils::GetLastErrorAsString();
        std::string str("MemoryFile EXC : Failed to open file ");
        str.append(path);
        str.append(winError);
        throw std::runtime_error(str);
    }

    /*********************************************************
     ********************************************************

       GET FILE SIZE
     ********************************************************
     *********************************************************/
    size_t fileSize = ::GetFileSize(file_handle, 0);

    /*********************************************************
     ********************************************************

       IF FILE IS NOT EMPTY,  MMAP IT
     ********************************************************
     *********************************************************/
    if (fileSize > 0) {
        file_mapping_handle = ::CreateFileMapping(file_handle, 0, PAGE_READWRITE, 0, 0, 0);
        data = static_cast<char*>( ::MapViewOfFile(file_mapping_handle, FILE_MAP_WRITE, 0, 0, 0) );
        if (data) {
            size = fileSize;
        } else {
            if (file_mapping_handle) {
                ::CloseHandle(file_mapping_handle);
                file_mapping_handle = 0;
            }
            ::CloseHandle(file_handle);
            file_handle = INVALID_HANDLE_VALUE;
            throw std::runtime_error("MemoryFile EXC : Failed to create mapping.");
        }
    }

#endif // if defined(__NATRON_UNIX__)
} // openInternal

char*
MemoryFile::data() const
{
    return _imp->data;
}

size_t
MemoryFile::size() const
{
    return _imp->size;
}

std::string
MemoryFile::path() const
{
    return _imp->path;
}

void
MemoryFile::resize(size_t new_size)
{
#if defined(__NATRON_UNIX__)
    if (_imp->data) {
        if (::munmap(_imp->data, _imp->size) < 0) {
            std::stringstream ss;
            ss << "MemoryFile EXC : Failed to unmap \"" << _imp->path << "\": " << std::strerror(errno) << " (" << errno << ")";
            throw std::runtime_error( ss.str() );
        }
        _imp->data = 0;
    }
    if (::ftruncate(_imp->file_handle, new_size) < 0) {
        const int error = errno;
        // The file kept its size: map it again, so that data() doesn't point at a range that is no longer mapped,
        // which a later munmap() would remove from under whatever got mapped there since (#3033)
        if (_imp->size > 0) {
            void* remapped = ::mmap(0, _imp->size, PROT_READ | PROT_WRITE, MAP_SHARED, _imp->file_handle, 0);
            if (remapped == MAP_FAILED) {
                _imp->size = 0;
            } else {
                _imp->data = static_cast<char*>(remapped);
            }
        }
        std::stringstream ss;
        ss << "MemoryFile EXC : Failed to truncate the file \"" << _imp->path << "\": " << std::strerror(error) << " (" << error << ")";
        throw std::runtime_error( ss.str() );
    }
    _imp->data = static_cast<char*>( ::mmap(
                                         0, new_size, PROT_READ | PROT_WRITE, MAP_SHARED, _imp->file_handle, 0) );
    if (_imp->data == MAP_FAILED) {
        _imp->data = 0;
        _imp->size = 0;
        std::stringstream ss;
        ss << "MemoryFile EXC : Failed to create mapping of \"" << _imp->path << "\": " << std::strerror(errno) << " (" << errno << ")";
        throw std::runtime_error( ss.str() );
    }

#elif defined(__NATRON_WIN32__)
    if (_imp->data) {
        ::UnmapViewOfFile(_imp->data);
        _imp->data = 0;
    }
    if (_imp->file_mapping_handle) {
        ::CloseHandle(_imp->file_mapping_handle);
    }
    _imp->file_mapping_handle = ::CreateFileMapping(
        _imp->file_handle, 0, PAGE_READWRITE, 0, new_size, 0);
    if (_imp->file_mapping_handle) {
        _imp->data = static_cast<char*>( ::MapViewOfFile(
                                             _imp->file_mapping_handle, FILE_MAP_WRITE, 0, 0, 0) );
    }
#endif

    if (!_imp->data) {
        _imp->size = 0;
        throw std::bad_alloc();
    }
    _imp->size = new_size;
}

#if defined(__NATRON_UNIX__)
// Allocates the disk blocks of [offset, offset + length) of a file. Returns 0 or an errno value.
//
// - Linux and FreeBSD: posix_fallocate(). glibc emulates it by writing when the file system doesn't support it, so
//   the fallback below is only used with musl, or on file systems such as ZFS that return EINVAL.
// - macOS has no posix_fallocate(): the blocks are allocated by writing zeroes, so the files of the DiskCache node are
//   written twice (the tiles of the viewer cache only once per tile, see Cache::allocTile()). F_PREALLOCATE can't be
//   used: it allocates from the physical end of the file, and on APFS the blocks it allocates for a file that was
//   already extended by ftruncate() don't back its data (writing the data then allocates as many other blocks).
// - Writing zeroes doesn't allocate anything on file systems that compress data or detect zeroes (ZFS or btrfs with
//   compression store them as holes): the disk may then still get full while the mapping is written.
static int
allocateFileBlocks(int fd,
                   off_t offset,
                   off_t length)
{
    // Note: lseek(SEEK_HOLE) can't tell whether this is needed: APFS reports no hole in a file that is mapped.
#if defined(__linux__) || defined(__FreeBSD__)
    int rc;
    do {
        rc = ::posix_fallocate(fd, offset, length);
    } while (rc == EINTR);
    if ( (rc != EINVAL) && (rc != EOPNOTSUPP) && (rc != ENOSYS) ) {
        return rc;
    }
    // Not supported by the file system: write zeroes instead
#endif
    // Writing allocates the blocks.
    // Don't write if it would leave less than kMinFreeBytes on the disk: if the disk gets full, the zeroes already written
    // can't be given back (APFS can't even delete a file or punch a hole when it is full).
    const unsigned long long kMinFreeBytes = 64ULL * 1024 * 1024;
    struct statvfs fsStat;
    if ( (::fstatvfs(fd, &fsStat) == 0) && (fsStat.f_blocks > 0) &&
         ( (unsigned long long)fsStat.f_bavail * fsStat.f_frsize < (unsigned long long)length + kMinFreeBytes ) ) {
        return ENOSPC;
    }
    static const char zeroes[65536] = { 0 };
    while (length > 0) {
        ssize_t n = ::pwrite( fd, zeroes, (size_t)std::min( (off_t)sizeof(zeroes), length ), offset );
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }

            return errno;
        }
        offset += n;
        length -= n;
    }

    return 0;
}
#endif

void
MemoryFile::reserve(size_t offset,
                    size_t length)
{
#if defined(__NATRON_UNIX__)
    if ( (length == 0) || (_imp->file_handle < 0) ) {
        return;
    }
    int rc = allocateFileBlocks(_imp->file_handle, (off_t)offset, (off_t)length);
    if (rc != 0) {
        std::stringstream ss;
        ss << "MemoryFile EXC : Failed to allocate " << length << " bytes of disk space for \"" << _imp->path << "\": " << std::strerror(rc) << " (" << rc << ")";
        throw std::runtime_error( ss.str() );
    }
#else
    // On Windows, resize() extends the file with CreateFileMapping(), which allocates the disk space or fails
    Q_UNUSED(offset);
    Q_UNUSED(length);
#endif
}

void
MemoryFilePrivate::closeMapping(bool drop_pages)
{
#if defined(__NATRON_UNIX__)
    if (drop_pages && data) {
        int rc;
#ifdef MS_KILLPAGES
        // Mac OS X always returns an error with MADV_FREE,
        // so we'll use msync(MS_KILLPAGES) instead.
        rc = msync(data, size, MS_KILLPAGES);
        //if( rc ) return ERR_MEM_STR_NUM("drop_pages(MS_KILLPAGES) failed", rc);
#else
# ifdef MADV_FREE
        rc = madvise(data, size, MADV_FREE);
        //if( rc ) return ERR_MEM_STR_NUM("drop_pages(MADV_FREE) failed", rc);
# else
#  ifdef POSIX_MADV_DONTNEED
        // we just hope that DONTNEED will actually free
        // the pages...
        rc = posix_madvise(data, size, POSIX_MADV_DONTNEED);
        //if( rc ) return ERR_MEM_STR_NUM("drop_pages(POSIX_MADV_DONTNEED) failed", rc);
#  else
        rc = madvise(data, size, MADV_DONTNEED);
        //if( rc ) return ERR_MEM_STR_NUM("drop_pages(MADV_DONTNEED) failed", rc);
        // end if POSIX_MADV_DONTNEED
#  endif
        // end if MADV_FREE
# endif
        // end if MS_KILLPAGES
#endif
        Q_UNUSED(rc);
    }
    const int unmapped = data ? ::munmap(data, size) : 0;
    const int error = errno;
    data = 0;
    size = 0;
    if (file_handle >= 0) {
        ::close(file_handle);
        file_handle = -1;
    }
    if (unmapped != 0) {
        std::stringstream ss;
        ss << "MemoryFile EXC : Failed to unmap \"" << path << "\": " << std::strerror(error) << " (" << error << ")";
        throw std::runtime_error( ss.str() );
    }
#elif defined(__NATRON_WIN32__)
    Q_UNUSED(drop_pages);
    const bool unmapped = data ? (::UnmapViewOfFile(data) != 0) : true;
    data = 0;
    size = 0;
    if (file_mapping_handle) {
        ::CloseHandle(file_mapping_handle);
        file_mapping_handle = 0;
    }
    if (file_handle != INVALID_HANDLE_VALUE) {
        ::CloseHandle(file_handle);
        file_handle = INVALID_HANDLE_VALUE;
    }
    if (!unmapped) {
        throw std::runtime_error("Failed to unmap the mapped file");
    }
#endif
}

bool
MemoryFilePrivate::isOpen() const
{
#if defined(__NATRON_UNIX__)
    return file_handle >= 0;
#elif defined(__NATRON_WIN32__)
    return file_handle != INVALID_HANDLE_VALUE;
#endif
}

bool
MemoryFile::flush(FlushTypeEnum type, void* data, std::size_t size)
{
    void* ptr = data ? data : _imp->data;
    std::size_t n = data ? size : _imp->size;
#if defined(__NATRON_UNIX__)
    switch (type) {
        case eFlushTypeAsync:
            return ::msync(ptr, n, MS_ASYNC) == 0;
        case eFlushTypeSync:
            return ::msync(ptr, n, MS_SYNC) == 0;
        case eFlushTypeInvalidate:
            return ::msync(ptr, n, MS_INVALIDATE) == 0;
        default:
            break;
    }
#elif defined(__NATRON_WIN32__)
    switch (type) {
        case eFlushTypeSync: {
            bool ret =  (bool)::FlushViewOfFile(ptr, n) != 0;
            if (ret) {
                ret = (bool)::FlushFileBuffers(_imp->file_handle);
            }
            return ret;
        } break;
        case eFlushTypeAsync:
            return (bool)::FlushViewOfFile(ptr, n) != 0;
        case eFlushTypeInvalidate:
            return true;
            break;
    }
#endif
    return false;
}

MemoryFile::~MemoryFile()
{
    // an open file without a mapping (an empty file, or a failed resize()) still has its handle to close
    if ( _imp->data || _imp->isOpen() ) {
        try {
            if (_imp->data) {
                flush(eFlushTypeInvalidate, NULL, 0);
            }
            _imp->closeMapping(false);
        } catch (const std::exception & e) {
            std::cerr << e.what() << std::endl;
        }
    }
}

void
MemoryFile::remove()
{
    if ( !_imp->path.empty() ) {
        if ( _imp->data || _imp->isOpen() ) {
            _imp->closeMapping(true);
        }
        int ok = ::remove( _imp->path.c_str() );
        Q_UNUSED(ok);
        _imp->path.clear();
        _imp->data = 0;
    }
}

NATRON_NAMESPACE_EXIT

