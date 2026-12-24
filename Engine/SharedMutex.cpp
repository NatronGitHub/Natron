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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "SharedMutex.h"

#ifdef _WIN32

#include <new>

#include <windows.h> // (NOMINMAX: the top-level CMakeLists.txt)

NATRON_NAMESPACE_ENTER

static_assert(sizeof(SRWLOCK) == sizeof(void*) && alignof(SRWLOCK) <= alignof(void*), "SharedMutex::_srwLock holds an SRWLOCK");

static PSRWLOCK
srwLock(unsigned char* storage)
{
    return std::launder( reinterpret_cast<PSRWLOCK>(storage) );
}

SharedMutex::SharedMutex() noexcept
{
    InitializeSRWLock( ::new ( static_cast<void*>(_srwLock) ) SRWLOCK );
}

void
SharedMutex::lock() noexcept
{
    AcquireSRWLockExclusive( srwLock(_srwLock) );
}

bool
SharedMutex::try_lock() noexcept
{
    return TryAcquireSRWLockExclusive( srwLock(_srwLock) ) != 0;
}

void
SharedMutex::unlock() noexcept
{
    ReleaseSRWLockExclusive( srwLock(_srwLock) );
}

void
SharedMutex::lock_shared() noexcept
{
    AcquireSRWLockShared( srwLock(_srwLock) );
}

bool
SharedMutex::try_lock_shared() noexcept
{
    return TryAcquireSRWLockShared( srwLock(_srwLock) ) != 0;
}

void
SharedMutex::unlock_shared() noexcept
{
    ReleaseSRWLockShared( srwLock(_srwLock) );
}

NATRON_NAMESPACE_EXIT

#endif // _WIN32
