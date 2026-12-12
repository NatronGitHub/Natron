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

#ifndef Engine_TLSHolderImpl_h
#define Engine_TLSHolderImpl_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include "TLSHolder.h"

#include <iostream>

#include "Engine/AppManager.h"
#include "Engine/DebuggerBacktrace.h"
#include "Engine/EffectInstance.h"

NATRON_NAMESPACE_ENTER

template <typename T>
void
TLSHolder<T>::copyTLS(const QThread* fromThread,
                      const QThread* toThread) const
{
    Q_UNUSED(fromThread);
    Q_UNUSED(toThread);
}

template <typename T>
bool
TLSHolder<T>::canCleanupPerThreadData(const QThread* curThread) const
{
    std::shared_lock<std::shared_mutex> k(perThreadDataMutex);

    if ( perThreadData.empty() ) {
        return true; // cleanup would return true
    }
    typename ThreadDataMap::iterator found = perThreadData.find(curThread);
    if ( found != perThreadData.end() ) {
        return true; // cleanup would do something
    }

    return false;
}

template <typename T>
TLSHolderBase::CleanupResult
TLSHolder<T>::cleanupPerThreadData(const QThread* curThread) const
{
    CleanupResult ret;
    std::unique_lock<std::shared_mutex> k(perThreadDataMutex);

    typename ThreadDataMap::iterator found = perThreadData.find(curThread);
    if ( found != perThreadData.end() ) {
        // not destroyed here, under perThreadDataMutex (see CleanupResult)
        ret.removedData = std::move(found->second.value);
        perThreadData.erase(found);
    }
    ret.holderEmpty = perThreadData.empty();

    return ret;
}

template <typename T>
std::shared_ptr<T>
TLSHolder<T>::getTLSData() const
{
    QThread* curThread  = QThread::currentThread();
    std::shared_ptr<T> ret;

    //Attempt to find an object in the map. It will be there if we already called getOrCreateTLSData() for this thread
    {
        std::shared_lock<std::shared_mutex> k(perThreadDataMutex);
        const ThreadDataMap& perThreadDataCRef = perThreadData; // take a const ref, since it's a read lock
        typename ThreadDataMap::const_iterator found = perThreadDataCRef.find(curThread);
        if ( found != perThreadDataCRef.end() ) {
            ret = found->second.value;
        }
    }

    return ret;
}

template <typename T>
std::shared_ptr<T>
TLSHolder<T>::getOrCreateTLSData() const
{
    QThread* curThread  = QThread::currentThread();

    //Attempt to find an object in the map. It will be there if we already called getOrCreateTLSData() for this thread
    //Note that if present, this call is extremely fast as we do not block other threads
    {
        std::shared_lock<std::shared_mutex> k(perThreadDataMutex);
        const ThreadDataMap& perThreadDataCRef = perThreadData; // take a const ref, since it's a read lock
        typename ThreadDataMap::const_iterator found = perThreadDataCRef.find(curThread);
        if ( found != perThreadDataCRef.end() ) {
            assert(found->second.value);

            return found->second.value;
        }
    }

    return createTLSDataAfterMiss();
}

template <typename T>
std::shared_ptr<T>
TLSHolder<T>::createTLSDataAfterMiss() const
{
    QThread* curThread  = QThread::currentThread();

    //getOrCreateTLSData() has never been called on the thread: insert its data, then register this holder, so that
    //the thread cleans the data up. In this order: the cleanup of another thread removes from AppTLS the holders that
    //have no data, which this one would be between a registration before the insert and the insert (#2236).
    ThreadData data;
    data.value = std::make_shared<T>();
    std::shared_ptr<T> ret;
    bool inserted;
    {
        std::unique_lock<std::shared_mutex> k(perThreadDataMutex);
        // the data in the map: a new one, or the one that the lookup missed
        const auto found = perThreadData.insert( std::make_pair(curThread, data) );
        ret = found.first->second.value;
        inserted = found.second;
    }
    if (!inserted) {
        // The lookup under the shared lock missed the data of this thread, which the insert finds (#2124): a failed
        // lookup, or another thread with the same QThread that created it meanwhile. The data that the insert didn't
        // insert would have been in no map: its pushes lost, its pops on nothing.
        std::cerr << "TLSHolder::getOrCreateTLSData(): the lookup missed the storage of " << currentThreadDescription()
                  << ", which is there" << std::endl;
        DebuggerBacktrace::print("TLSHolder::getOrCreateTLSData(): a lookup missed the thread storage");
    }
    appPTR->getAppTLS()->registerTLSHolder( shared_from_this() );
    assert(ret);

    return ret;
}

NATRON_NAMESPACE_EXIT

#endif // Engine_TLSHolderImpl_h
