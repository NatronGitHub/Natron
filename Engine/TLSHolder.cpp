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

#include "TLSHolder.h"
#include "TLSHolderImpl.h"

#include <cassert>
#include <iostream>
#include <sstream>
#include <stdexcept>

#include "Engine/DebuggerBacktrace.h"
#include "Engine/OfxClipInstance.h"
#include "Engine/OfxHost.h"
#include "Engine/OfxParamInstance.h"
#include "Engine/Project.h"
#include "Engine/ThreadPool.h"

#include <QCoreApplication>
#include <QWaitCondition>
#include <QThread>
#include <QDebug>

NATRON_NAMESPACE_ENTER

//Template specialization for EffectInstance::EffectTLSData: the new thread gets a copy of the whole EffectTLSData
//of fromThread (its copy constructor); OfxClipInstance::ClipTLSData is copied too (below), the other holders copy
//nothing. The new thread runs either a thread function
//of the multi-thread suite, which may call clipGetImage or abort() and read parameters at the render time, or
//host-frame threading (tiledRenderingFunctor), which reads the ParallelRenderArgs of the spawner.
//It is defined here, not in TLSHolderImpl.h, which the tests include for TLSHolder of their own types.

template <>
void
TLSHolder<EffectInstance::EffectTLSData>::copyTLS(const QThread* fromThread,
                                                  const QThread* toThread) const
{
    std::unique_lock<SharedMutex> k(perThreadDataMutex);
    ThreadDataMap::iterator found = perThreadData.find(fromThread);

    if ( found == perThreadData.end() ) {
        ///No TLS for fromThread
        return;
    }

    ThreadData data;
    //Copy constructor
    data.value = std::make_shared<EffectInstance::EffectTLSData>( *(found->second.value) );
    perThreadData[toThread] = data;
}

//Template specialization for OfxClipInstance::ClipTLSData: the new thread gets a copy of the view, mipmap level and
//plane of the action that runs on fromThread (its copy constructor), so that clipGetImage in a thread function of the
//multi-thread suite fetches the image of the render's view, at its mipmap level, instead of view 0 at full scale
//(#2603). Only the storage of a clip that is in an action on fromThread is copied: the others hold nothing that the
//new thread needs. The images that fromThread's actions fetched (imagesBeingRendered) are not copied: the new thread
//didn't fetch them, and tracks those it fetches itself. The copy is made on toThread (CopiedTLS_RAII), whose native
//thread then owns it, so that an action that the new thread runs on the clip doesn't report a storage shared by two
//threads (ClipTLSData::setByNativeThread). Host-frame threading (tiledRenderingFunctor) copies it as well: there, the
//spawner has a clip storage only for the clips of an effect in an action on it (e.g. the effect downstream, whose
//render fetches this one), which the tiles never use; their own actions push and pop their own entries.
template <>
void
TLSHolder<OfxClipInstance::ClipTLSData>::copyTLS(const QThread* fromThread,
                                                 const QThread* toThread) const
{
    std::unique_lock<SharedMutex> k(perThreadDataMutex);
    ThreadDataMap::iterator found = perThreadData.find(fromThread);

    if ( ( found == perThreadData.end() ) || !found->second.value || found->second.value->view.empty() ) {
        return;
    }

    ThreadData data;
    data.value = std::make_shared<OfxClipInstance::ClipTLSData>( *(found->second.value) );
    for (const auto& renderData : data.value->renderData) {
        renderData->imagesBeingRendered.clear(); // a deep copy (the ClipTLSData copy constructor)
    }
    if ( toThread == QThread::currentThread() ) {
        data.value->setByNativeThread = DebuggerBacktrace::nativeThreadId();
    }
    perThreadData[toThread] = data;
}

std::string
currentThreadDescription()
{
    QThread* curThread = QThread::currentThread();
    std::ostringstream ss;

    ss << "thread " << (const void*)curThread << " \"" << ( curThread ? curThread->objectName().toStdString() : std::string() )
       << "\" (native thread " << DebuggerBacktrace::nativeThreadId()
       << ( (qApp && curThread == qApp->thread()) ? ", the main thread)" : ")" );

    return ss.str();
}

AppTLS::AppTLS()
    : _objectMutex()
    , _object( new GlobalTLSObject() )
{
}

AppTLS::~AppTLS()
{
}

void
AppTLS::registerTLSHolder(const TLSHolderBaseConstPtr& holder)
{
    //This must be the first time for this thread that we reach here since cleanupTLSForThread() was made, otherwise
    //the TLS data should always be available on the TLSHolder
    {
        std::unique_lock<SharedMutex> k(_objectMutex);
        //The insert call might not succeed because another thread inserted this holder in the set already, that's fine
        _object->objects.insert(holder);
    }
}

static void
copyAbortInfo(QThread* fromThread,
              QThread* toThread)
{
    AbortableThread* fromAbortable = dynamic_cast<AbortableThread*>(fromThread);
    AbortableThread* toAbortable = dynamic_cast<AbortableThread*>(toThread);

    if (fromAbortable && toAbortable) {
        bool isRenderResponseToUserInteraction;
        AbortableRenderInfoPtr abortInfo;
        EffectInstancePtr treeRoot;
        fromAbortable->getAbortInfo(&isRenderResponseToUserInteraction, &abortInfo, &treeRoot);
        toAbortable->setAbortInfo(isRenderResponseToUserInteraction, abortInfo, treeRoot);
    }
}

void
AppTLS::copyTLS(QThread* fromThread,
                QThread* toThread)
{
    if ( (fromThread == toThread) || !fromThread || !toThread ) {
        return;
    }

    copyAbortInfo(fromThread, toThread);

    // The holders are released after _objectMutex (declared before the lock): one of them may be the last
    // reference to its holder, and destroying a holder may destroy effects (see cleanupTLSForThread()).
    std::vector<TLSHolderBaseConstPtr> holders;
    std::shared_lock<SharedMutex> k(_objectMutex);
    const TLSObjects& objectsCRef = _object->objects; // take a const ref, since it's a read lock
    holders.reserve( objectsCRef.size() );
    for (TLSObjects::const_iterator it = objectsCRef.begin();
         it != objectsCRef.end(); ++it) {
        TLSHolderBaseConstPtr p = (*it).lock();
        if (p) {
            p->copyTLS(fromThread, toThread);
            holders.push_back( std::move(p) );
        }
    }
}

void
AppTLS::cleanupTLSForThread()
{
    QThread* curThread = QThread::currentThread();

    // An action of an OFX effect is running on this thread: the rest of the action finds no clip thread storage
    // (#2124). Say which thread (the render soak test fails on this line).
    const int clipTLSDepth = OfxClipInstance::clipTLSDepthOnThisThread();
    if (clipTLSDepth != 0) {
        std::cerr << "AppTLS::cleanupTLSForThread(): " << currentThreadDescription() << " cleans up its storage while "
                  << clipTLSDepth << " clip thread storages are set on it" << std::endl;
        // where the cleanup is called from (the tests' NATRON_BACKTRACE_COMMAND)
        DebuggerBacktrace::print("AppTLS::cleanupTLSForThread() during an action");
    }

    AbortableThread* isAbortableThread = dynamic_cast<AbortableThread*>(curThread);

    if (isAbortableThread) {
        isAbortableThread->clearAbortInfo();
    }

    //Cleanup any cached data on the TLSHolder
    std::list<TLSHolderBaseConstPtr> objectsToClean;
    // A holder destroyed while a thread that never cleans up (the main thread) had data in it stays in the set as an
    // expired pointer: nothing removed them, and the set, which every tile and every job of a thread pool goes through
    // twice (copyTLS() and this cleanup), grew with every effect ever created, so that each render was slower than the
    // previous ones (#2615). The cleanup removes them.
    bool hasExpired = false;
    {
        // the holders that need no cleanup are released after _objectMutex (see copyTLS())
        std::vector<TLSHolderBaseConstPtr> otherHolders;
        std::shared_lock<SharedMutex> k(_objectMutex);
        const TLSObjects& objectsCRef = _object->objects;
        otherHolders.reserve( objectsCRef.size() );
        for (TLSObjects::iterator it = objectsCRef.begin();
             it != objectsCRef.end();
             ++it) {
            TLSHolderBaseConstPtr p = (*it).lock();
            if (p) {
                if ( p->canCleanupPerThreadData(curThread) ) {
                    objectsToClean.push_back( std::move(p) );
                } else {
                    otherHolders.push_back( std::move(p) );
                }
            } else {
                hasExpired = true;
            }
        }
    }
    if ( !objectsToClean.empty() || hasExpired ) {
        // The removed data is destroyed after _objectMutex is released (declared before the lock, and
        // reserved so that no allocation can fail under the lock): it may hold the last references to effects
        // of deleted nodes, and destroying them runs plug-in actions that register thread-local storage, which
        // takes _objectMutex (a self-deadlock, #1653). Those actions may create thread-local data for this
        // thread again (e.g. OfxHost's, with empty stacks): this cleanup doesn't remove it.
        std::vector<std::shared_ptr<const void>> removedData;
        removedData.reserve( objectsToClean.size() );
        std::unique_lock<SharedMutex> k(_objectMutex);
        for (std::list<TLSHolderBaseConstPtr>::iterator it = objectsToClean.begin();
             it != objectsToClean.end();
             ++it) {
            TLSHolderBase::CleanupResult cleanup = (*it)->cleanupPerThreadData(curThread);
            if (cleanup.removedData) {
                removedData.push_back( std::move(cleanup.removedData) ); // no allocation: reserved
            }
            if (cleanup.holderEmpty) {
                TLSObjects::iterator found = _object->objects.find(*it);
                if ( found != _object->objects.end() ) {
                    _object->objects.erase(found);
                }
            }
        }
        if (hasExpired) {
            // an expired pointer runs no destructor of its holder, which is gone
            for (TLSObjects::iterator it = _object->objects.begin(); it != _object->objects.end();) {
                if ( it->expired() ) {
                    it = _object->objects.erase(it);
                } else {
                    ++it;
                }
            }
        }
    }
} // AppTLS::cleanupTLSForThread

std::size_t
AppTLS::getRegisteredHoldersCount() const
{
    std::shared_lock<SharedMutex> k(_objectMutex);

    return _object->objects.size();
}

CopiedTLS_RAII::CopiedTLS_RAII(QThread* fromThread)
    : _otherThread( fromThread != QThread::currentThread() )
{
    if (_otherThread) {
        try {
            appPTR->getAppTLS()->copyTLS( fromThread, QThread::currentThread() );
        } catch (...) {
            // the destructor of a partly constructed object does not run: clean up the part of the copy that was
            // made, so that the next job of a pool thread does not start with it (#2519)
            appPTR->getAppTLS()->cleanupTLSForThread();
            throw;
        }
    }
}

CopiedTLS_RAII::~CopiedTLS_RAII()
{
    if (_otherThread) {
        appPTR->getAppTLS()->cleanupTLSForThread();
    }
}

template class TLSHolder<EffectInstance::EffectTLSData>;
template class TLSHolder<NATRON_NAMESPACE::OfxHost::OfxHostTLSData>;
template class TLSHolder<KnobHelper::KnobTLSData>;
template class TLSHolder<Project::ProjectTLSData>;
template class TLSHolder<OfxClipInstance::ClipTLSData>;
template class TLSHolder<OfxParamToKnob::OfxParamTLSData>;

NATRON_NAMESPACE_EXIT

