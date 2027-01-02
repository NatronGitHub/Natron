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

#include "OutputSchedulerThread.h"

#include <iostream>
#include <set>
#include <limits>
#include <list>
#include <algorithm> // min, max
#include <atomic>
#include <cassert>
#include <stdexcept>
#include <sstream> // stringstream
#include <string>
#include <vector>

#include <QMetaType>
#include <QMutex>
#include <QWaitCondition>
#include <QCoreApplication>
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QThreadPool>
#include <QDebug>
#include <QTextStream>
#include <QRunnable>

#include "Global/MathUtils.h"
#ifdef DEBUG
#include "Global/FloatingPointExceptions.h"
#endif
#include "Engine/AbortableRenderInfo.h"
#include "Engine/AppManager.h"
#include "Engine/AppInstance.h"
#include "Engine/BlockingBackgroundRender.h"
#include "Engine/EffectInstance.h"
#include "Engine/Image.h"
#include "Engine/KnobFile.h"
#include "Engine/Node.h"
#include "Engine/OpenGLViewerI.h"
#include "Engine/GenericSchedulerThreadWatcher.h"
#include "Engine/Project.h"
#include "Engine/RenderStats.h"
#include "Engine/RotoContext.h"
#include "Engine/Settings.h"
#include "Engine/Timer.h"
#include "Engine/TimeLine.h"
#include "Engine/TLSHolder.h"
#include "Engine/UpdateViewerParams.h"
#include "Engine/ViewIdx.h"
#include "Engine/ViewerInstance.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/WriteNode.h"

#ifdef DEBUG
//#define TRACE_CURRENT_FRAME_SCHEDULER
#endif

#define NATRON_FPS_REFRESH_RATE_SECONDS 1.5

#define NATRON_SCHEDULER_ABORT_AFTER_X_UNSUCCESSFUL_ITERATIONS 5000

NATRON_NAMESPACE_ENTER

namespace {
// See OutputSchedulerThread::setTestHooks()
std::atomic<bool> gTestChurnRenderThreads(false);
std::atomic<int> gTestDelayUs(0);
}

void
OutputSchedulerThread::setTestHooks(bool churnRenderThreads,
                                    int delayUs)
{
    gTestChurnRenderThreads = churnRenderThreads;
    gTestDelayUs = delayUs;
}

///Sort the frames by time and then by view

struct BufferedFrameKey
{
    int time;
};

struct BufferedFrameCompare_less
{
    bool operator()(const BufferedFrameKey& lhs,
                    const BufferedFrameKey& rhs) const
    {
        return lhs.time < rhs.time;
    }
};

typedef std::multimap<BufferedFrameKey, BufferedFrame, BufferedFrameCompare_less> FrameBuffer;

/**
 * @brief Checks the parameters of the Python callback cb of a render: returns why it can't be called as
 * callback(expectedArgs...), or an empty string. name is the callback's name in the messages ("Wrong signature of
 * <name> callback"), description its name in the signature help ("The <description> callback supports..."). nameOnly:
 * KnobString::isCallbackNameOnly() of the callback's knob.
 **/
static std::string
renderCallbackSignatureError(const std::string& cb,
                             bool nameOnly,
                             const std::string& name,
                             const std::string& description,
                             const std::vector<std::string>& expectedArgs)
{
    std::vector<std::string> args;
    std::string error;
    try {
        NATRON_PYTHON_NAMESPACE::getFunctionArguments(cb, &error, &args, nameOnly);
    } catch (const std::exception& e) {
        return "Failed to get signature of " + name + " callback: " + e.what();
    }
    if ( !error.empty() ) {
        return "Failed to get signature of " + name + " callback: " + error;
    }
    if (args != expectedArgs) {
        std::string signature;
        for (std::vector<std::string>::const_iterator it = expectedArgs.begin(); it != expectedArgs.end(); ++it) {
            if ( it != expectedArgs.begin() ) {
                signature += ", ";
            }
            signature += *it;
        }

        return "Wrong signature of " + name + " callback: The " + description + " callback supports the following signature(s):\n- callback(" + signature + ")";
    }

    return std::string();
}

/**
 * @brief Why the render to disk of output can't render at the render scale mipMapLevel (App.render(), NatronRenderer
 * --render-scale), or an empty string. writer is the node that writes the frames (the writer that a Write node
 * contains, else output). The render then fails, instead of writing full-size frames, or reduced frames over the File:
 * - when writer renders only at scale 1 (its actions fail at another scale, as those of openfx-io's writers did before
 *   they supported render scale);
 * - when writer has no Proxy File (kOfxImageEffectProxyParamName), which a render at a render scale writes to, never to
 *   the File, or no Proxy Scale (kNatronWriterParamProxyScale), the render scale that the Proxy File is for. Their
 *   values are checked by the writer, which writes to the Proxy File (openfx-io's writers).
 **/
static std::string
renderScaleError(const EffectInstance& output,
                 const EffectInstance& writer,
                 unsigned int mipMapLevel)
{
    if (mipMapLevel == 0) {
        return std::string();
    }
    // the parameters of a writer are on its Write node for the writers that come with Natron
    // (WriteNode::isBundledWriter()), else on the writer
    const auto hasParam = [&](const char* name) {
        return writer.getKnobByName(name) || output.getKnobByName(name);
    };
    std::string why;
    if (writer.supportsRenderScaleMaybe() == EffectInstance::eSupportsNo) {
        why = "it only writes full-size images";
    } else if ( writer.isWriter() && !hasParam(kOfxImageEffectProxyParamName) ) {
        why = "its writer has no Proxy File, which a render at a render scale writes to, never to the File";
    } else if ( writer.isWriter() && !hasParam(kNatronWriterParamProxyScale) ) {
        why = "its writer has no Proxy Scale, the render scale that its Proxy File is for";
    } else {
        return std::string();
    }
    std::ostringstream message;
    message << "Error while rendering: " << output.getScriptName_mt_safe() << " cannot render at the render scale "
            << RenderScale::fromMipmapLevel(mipMapLevel).toOfxPointD().x << ": " << why;

    return message.str();
}

// The node that writes the frames of a render to disk of output: the writer of a Write node, else output itself
static EffectInstancePtr
diskRenderWriter(const EffectInstancePtr& output)
{
    WriteNode* isWriteNode = dynamic_cast<WriteNode*>( output.get() );
    NodePtr embeddedWriter = isWriteNode ? isWriteNode->getEmbeddedWriter() : NodePtr();

    return embeddedWriter ? embeddedWriter->getEffectInstance() : output;
}


NATRON_NAMESPACE_ANONYMOUS_ENTER

class MetaTypesRegistration
{
public:
    inline MetaTypesRegistration()
    {
        qRegisterMetaType<BufferedFrames>("BufferedFrames");
        qRegisterMetaType<BufferableObjectPtrList>("BufferableObjectPtrList");
    }
};

NATRON_NAMESPACE_ANONYMOUS_EXIT


static MetaTypesRegistration registration;
struct RenderThread
{
    RenderThreadTask* thread;
    bool active;
};

typedef std::list<RenderThread> RenderThreads;


struct ProducedFrame
{
    BufferableObjectPtrList frames;
    U64 age;
    RenderStatsPtr stats;
};

struct ProducedFrameCompareAgeLess
{
    bool operator() (const ProducedFrame& lhs,
                     const ProducedFrame& rhs) const
    {
        return lhs.age < rhs.age;
    }
};

typedef std::set<ProducedFrame, ProducedFrameCompareAgeLess> ProducedFrameSet;

class OutputSchedulerThreadExecMTArgs
    : public GenericThreadExecOnMainThreadArgs
{
public:

    BufferedFrames frames;

    OutputSchedulerThreadExecMTArgs()
        : GenericThreadExecOnMainThreadArgs()
    {}

    virtual ~OutputSchedulerThreadExecMTArgs() {}
};

typedef std::shared_ptr<OutputSchedulerThreadExecMTArgs> OutputSchedulerThreadExecMTArgsPtr;

static bool
isBufferFull(int nbBufferedElement,
             int hardwardIdealThreadCount)
{
    return nbBufferedElement >= hardwardIdealThreadCount * 3;
}

struct OutputSchedulerThreadPrivate
{
    FrameBuffer buf; //the frames rendered by the worker threads that needs to be rendered in order by the output device
    QWaitCondition bufEmptyCondition;
    mutable QMutex bufMutex;
    // The predicate of bufEmptyCondition: set by whoever wakes it (a frame was appended, the render finished or was
    // aborted), cleared by the scheduler thread each time it reads buf, so that a wake-up sent while the scheduler
    // was not waiting yet is not lost (#1607). Protected by bufMutex.
    bool bufChanged;

    //doesn't need any protection since it never changes and is set in the constructor
    OutputSchedulerThread::ProcessFrameModeEnum mode; //is the frame to be processed on the main-thread (i.e OpenGL rendering) or on the scheduler thread
    Timer timer; // Timer regulating the engine execution. It is controlled by the GUI and MT-safe.
    std::unique_ptr<TimeLapse> renderTimer; // Timer used to report stats when rendering
    // beginSequenceRender_public() succeeded in startRender(): stopRender() calls endSequenceRender_public().
    // Only used by the scheduler thread.
    bool sequenceRenderBegun;

    ///When the render threads are not using the appendToBuffer API, the scheduler has no way to know the rendering is finished
    ///but to count the number of frames rendered via notifyFrameRended which is called by the render thread.
    mutable QMutex renderFinishedMutex;
    U64 nFramesRendered;
    bool renderFinished; //< set to true when nFramesRendered = runArgs->lastFrame - runArgs->firstFrame + 1

    // Pointer to the args used in threadLoopOnce(), only usable from the scheduler thread
    OutputSchedulerThreadStartArgsWPtr runArgs;
    mutable QMutex lastRunArgsMutex;
    std::vector<ViewIdx> lastPlaybackViewsToRender;
    RenderDirectionEnum lastPlaybackRenderDirection;

    ///Worker threads
    mutable QMutex renderThreadsMutex;
    RenderThreads renderThreads;
    // Set by stopRenderThreads(0), when all the render threads are told to quit, until the next startRender():
    // no render thread may start meanwhile, e.g. from adjustNumberOfThreads() in a thread finishing its last
    // frame, since stopRender() and the destructor wait for the threads that were told to quit.
    // Protected by renderThreadsMutex.
    bool renderThreadsStopping;
    QWaitCondition allRenderThreadsInactiveCond; // wait condition to make sure all render threads are asleep

    std::list<int> framesToRender;

    ///Render threads wait in this condition and the scheduler wake them when it needs to render some frames
    QWaitCondition framesToRenderNotEmptyCond;

    ///Work queue filled by the scheduler thread when in playback/render on disk
    QMutex framesToRenderMutex; // protects framesToRender & currentFrameRequests

    ///index of the last frame pushed (framesToRender.back())
    ///we store this because when we call pushFramesToRender we need to know what was the last frame that was queued
    ///Protected by framesToRenderMutex
    int lastFramePushedIndex;
    int expectFrameToRender;
    // Scheduler thread only: the frame that the playback last displayed and moved the timeline to, and its direction
    // then (startRender() of a playback restart). INT_MIN from a start that doesn't go on after a displayed frame
    // until the playback displays one.
    int playbackTimelineFrame;
    // Scheduler thread only: the timeline frame that a fresh start of the playback found, until the playback displays
    // a frame or a seek restarts it (INT_MIN otherwise): a restart from it, before any frame is displayed, starts
    // where that start did.
    int playbackStartTimelineFrame;
    // Scheduler thread only: the playback start count of this run (OutputSchedulerThreadStartArgs::playbackStartCount),
    // set by startRender()
    U64 playbackStartCount;
    RenderDirectionEnum playbackDirection;
    OutputEffectInstanceWPtr outputEffect; //< The effect used as output device
    RenderEngine* engine;

    QMutex bufferedOutputMutex;
    int lastBufferedOutputSize;

    // Set by startRender() before the render threads start (see OutputSchedulerThread::getFrameOrderRender())
    mutable QMutex frameOrderRenderMutex;
    FrameOrderRenderPtr frameOrderRender;


    OutputSchedulerThreadPrivate(RenderEngine* engine,
                                 const OutputEffectInstancePtr& effect,
                                 OutputSchedulerThread::ProcessFrameModeEnum mode)
        : buf()
        , bufEmptyCondition()
        , bufMutex()
        , bufChanged(false)
        , mode(mode)
        , timer()
        , renderTimer()
        , sequenceRenderBegun(false)
        , renderFinishedMutex()
        , nFramesRendered(0)
        , renderFinished(false)
        , runArgs()
        , lastRunArgsMutex()
        , lastPlaybackViewsToRender()
        , lastPlaybackRenderDirection(eRenderDirectionForward)
        , renderThreadsMutex()
        , renderThreads()
        , renderThreadsStopping(false)
        , allRenderThreadsInactiveCond()
        , framesToRender()
        , framesToRenderNotEmptyCond()
        , framesToRenderMutex()
        , lastFramePushedIndex(0)
        , expectFrameToRender(0)
        , playbackTimelineFrame( std::numeric_limits<int>::min() )
        , playbackStartTimelineFrame( std::numeric_limits<int>::min() )
        , playbackStartCount(0)
        , playbackDirection(eRenderDirectionForward)
        , outputEffect(effect)
        , engine(engine)
        , bufferedOutputMutex()
        , lastBufferedOutputSize(0)
        , frameOrderRenderMutex()
        , frameOrderRender()
    {
    }

    void appendBufferedFrame(double time,
                             ViewIdx view,
                             const RenderStatsPtr& stats,
                             const BufferableObjectPtr& image)
    {
        ///Private, shouldn't lock
        assert( !bufMutex.tryLock() );
        BufferedFrameKey key;
        BufferedFrame value;
        value.time = key.time = time;
        value.view = view;
        value.frame = image;
        value.stats = stats;
        buf.insert( std::make_pair(key, value) );
    }

    struct ViewUniqueIDPair
    {
        int view;
        int uniqueId;
    };

    struct ViewUniqueIDPairCompareLess
    {
        bool operator() (const ViewUniqueIDPair& lhs,
                         const ViewUniqueIDPair& rhs) const
        {
            if (lhs.view < rhs.view) {
                return true;
            } else if (lhs.view > rhs.view) {
                return false;
            } else {
                if (lhs.uniqueId < rhs.uniqueId) {
                    return true;
                } else if (lhs.uniqueId > rhs.uniqueId) {
                    return false;
                } else {
                    return false;
                }
            }
        }
    };

    typedef std::set<ViewUniqueIDPair, ViewUniqueIDPairCompareLess> ViewUniqueIDSet;

    void getFromBufferAndErase(double time,
                               BufferedFrames& frames)
    {
        ///Private, shouldn't lock
        assert( !bufMutex.tryLock() );

        /*
           Note that the frame buffer does not hold any particular ordering and just contains all the frames as they
           were received by render threads.
           In the buffer, for any particular given time there can be:
           - Multiple views
           - Multiple "unique ID" (corresponds to viewer input A or B)

           Also since we are rendering ahead, we can have a buffered frame at time 23,
           and also another frame at time 23, each of which could have multiple unique IDs and so on

           To retrieve what we need to render, we extract at least one view and unique ID for this particular time
         */

        ViewUniqueIDSet uniqueIdsRetrieved;
        BufferedFrameKey key;
        key.time = time;
        std::pair<FrameBuffer::iterator, FrameBuffer::iterator> range = buf.equal_range(key);
        std::list<std::pair<BufferedFrameKey, BufferedFrame> > toKeep;
        for (FrameBuffer::iterator it = range.first; it != range.second; ++it) {
            bool keepInBuf = true;
            if (it->second.frame) {
                ViewUniqueIDPair p;
                p.view = (int)it->second.view;
                p.uniqueId = it->second.frame->getUniqueID();
                std::pair<ViewUniqueIDSet::iterator, bool> alreadyRetrievedIndex = uniqueIdsRetrieved.insert(p);
                if (alreadyRetrievedIndex.second) {
                    frames.push_back(it->second);
                    keepInBuf = false;
                }
            }


            if (keepInBuf) {
                toKeep.push_back(*it);
            }
        }
        if ( range.first != buf.end() ) {
            buf.erase(range.first, range.second);
            buf.insert( toKeep.begin(), toKeep.end() );
        }
    }

    void appendRunnable(RenderThreadTask* runnable)
    {
        assert( !renderThreadsMutex.tryLock() );
        RenderThread r;
        r.thread = runnable;
        r.active = true;
        renderThreads.push_back(r);
        runnable->start();
    }

    RenderThreads::iterator getRunnableIterator(RenderThreadTask* runnable)
    {
        ///Private shouldn't lock
        assert( !renderThreadsMutex.tryLock() );
        for (RenderThreads::iterator it = renderThreads.begin(); it != renderThreads.end(); ++it) {
            if (it->thread == runnable) {
                return it;
            }
        }

        return renderThreads.end();
    }

    // The number of render threads that were not told to quit by stopRenderThreads(). The others may
    // still be rendering their last frame, but they won't take any other frame.
    int getNRenderThreadsNotQuitting() const
    {
        ///Private shouldn't lock
        assert( !renderThreadsMutex.tryLock() );
        int ret = 0;
        for (RenderThreads::const_iterator it = renderThreads.begin(); it != renderThreads.end(); ++it) {
            if ( !it->thread->mustQuit() ) {
                ++ret;
            }
        }

        return ret;
    }

    int getNBufferedFrames() const
    {
        QMutexLocker l(&bufMutex);

        return buf.size();
    }

    static bool getNextFrameInSequence(PlaybackModeEnum pMode,
                                       RenderDirectionEnum direction,
                                       int frame,
                                       int firstFrame,
                                       int lastFrame,
                                       unsigned int frameStep,
                                       int* nextFrame,
                                       RenderDirectionEnum* newDirection);
    static int getNearestInRange(int frame,
                                 int firstFrame,
                                 int lastFrame);


    void waitForRenderThreadsToBeDone()
    {
        assert( !renderThreadsMutex.tryLock() );
        while (renderThreads.size() > 0
               /*
                  When not using the thread pool we use the same threads for computing several frames.
                  When using the thread-pool tasks are actually just removed from renderThreads when they are finisehd
                */
               && getNActiveRenderThreads() > 0
               ) {
            allRenderThreadsInactiveCond.wait(&renderThreadsMutex);
        }
    }

    int getNActiveRenderThreads() const
    {
        ///Private shouldn't lock
        assert( !renderThreadsMutex.tryLock() );

        int ret = 0;
        for (RenderThreads::const_iterator it = renderThreads.begin(); it != renderThreads.end(); ++it) {
            if (it->active) {
                ++ret;
            }
        }

        return ret;
    }

    void removeQuitRenderThreadsInternal()
    {
        for (;; ) {
            bool hasRemoved = false;
            for (RenderThreads::iterator it = renderThreads.begin(); it != renderThreads.end(); ++it) {
                // hasQuit() is set at the end of run(), which may not have returned yet: the
                // QThread must not be deleted before it is finished (else Qt aborts with "QThread:
                // Destroyed while thread is still running"). We can't wait() for it here, since
                // the end of run() locks renderThreadsMutex: it is removed by a later call.
                if ( it->thread->hasQuit() && it->thread->isFinished() ) {
                    it->thread->deleteLater();
                    renderThreads.erase(it);
                    hasRemoved = true;
                    break;
                }
            }

            if (!hasRemoved) {
                break;
            }
        }
    }

    void removeAllQuitRenderThreads()
    {
        ///Private shouldn't lock
        assert( !renderThreadsMutex.tryLock() );

        removeQuitRenderThreadsInternal();
    }

    void waitForRenderThreadsToQuit()
    {
        RenderThreads threads;
        {
            QMutexLocker l(&renderThreadsMutex);
            threads = renderThreads;
        }

        for (RenderThreads::iterator it = threads.begin(); it != threads.end(); ++it) {
            it->thread->wait();
        }
        {
            QMutexLocker l(&renderThreadsMutex);

            removeQuitRenderThreadsInternal();
            assert( renderThreads.empty() );
        }
    }
};


OutputSchedulerThread::OutputSchedulerThread(RenderEngine* engine,
                                             const OutputEffectInstancePtr& effect,
                                             ProcessFrameModeEnum mode)
    : GenericSchedulerThread()
    , _imp( new OutputSchedulerThreadPrivate(engine, effect, mode) )
{
    QObject::connect( &_imp->timer, SIGNAL(fpsChanged(double,double)), _imp->engine, SIGNAL(fpsChanged(double,double)) );


    setThreadName("Scheduler thread");
}

void
OutputSchedulerThread::stopThreadsBeforeDestruction()
{
    // the scheduler thread first: once it has quit, it starts no render thread
    stopThreadBeforeDestruction();
    stopRenderThreads(0);
    _imp->waitForRenderThreadsToQuit();
}

OutputSchedulerThread::~OutputSchedulerThread()
{
    ///Wake-up all threads and tell them that they must quit
    stopRenderThreads(0);


    ///Make sure they are all gone, there will be a deadlock here if that's not the case.
    _imp->waitForRenderThreadsToQuit();
}

bool
OutputSchedulerThreadPrivate::getNextFrameInSequence(PlaybackModeEnum pMode,
                                                     RenderDirectionEnum direction,
                                                     int frame,
                                                     int firstFrame,
                                                     int lastFrame,
                                                     unsigned int frameStep,
                                                     int* nextFrame,
                                                     RenderDirectionEnum* newDirection)
{
    assert(frameStep >= 1);
    *newDirection = direction;
    if (firstFrame == lastFrame) {
        *nextFrame = firstFrame;

        return true;
    }
    // At the first frame, a backward loop goes on from the last frame, and a bounce turns forward; a forward playback
    // just goes on. At the last frame, the same the other way round. From a frame before the first one or after the
    // last one (a seek out of the range), the playback goes on in the range from that end itself, not one step past it
    // (#2856).
    const int afterFirst = (frame < firstFrame) ? firstFrame : (firstFrame + (int)frameStep);
    const int beforeLast = (frame > lastFrame) ? lastFrame : (lastFrame - (int)frameStep);
    if (frame <= firstFrame) {
        switch (pMode) {
        case ePlaybackModeLoop:
            if (direction == eRenderDirectionForward) {
                *nextFrame = afterFirst;
            } else {
                *nextFrame = lastFrame;
            }
            break;
        case ePlaybackModeBounce:
            *newDirection = eRenderDirectionForward;
            *nextFrame = afterFirst;
            break;
        case ePlaybackModeOnce:
        default:
            if (direction == eRenderDirectionForward) {
                *nextFrame = afterFirst;
                break;
            } else {
                return false;
            }
        }
    } else if (frame >= lastFrame) {
        switch (pMode) {
        case ePlaybackModeLoop:
            if (direction == eRenderDirectionForward) {
                *nextFrame = firstFrame;
            } else {
                *nextFrame = beforeLast;
            }
            break;
        case ePlaybackModeBounce:
            *newDirection = eRenderDirectionBackward;
            *nextFrame = beforeLast;
            break;
        case ePlaybackModeOnce:
        default:
            if (direction == eRenderDirectionForward) {
                return false;
            } else {
                *nextFrame = beforeLast;
                break;
            }
        }
    } else {
        if (direction == eRenderDirectionForward) {
            *nextFrame = frame + frameStep;
        } else {
            *nextFrame = frame - frameStep;
        }
    }

    return true;
} // OutputSchedulerThreadPrivate::getNextFrameInSequence

// The frame that a playback started at frame shows first (#2856): frame if it is in the range, else the nearest end of
// the range (In before it, Out after it), whatever the direction of the playback, which then goes on from that end as
// its playback mode does there (played once forward from after Out, it shows Out and ends)
int
OutputSchedulerThreadPrivate::getNearestInRange(int frame,
                                                int firstFrame,
                                                int lastFrame)
{
    return std::max( firstFrame, std::min(frame, lastFrame) );
}

void
OutputSchedulerThread::pushFramesToRender(int startingFrame,
                                          int nThreads)
{
    QMutexLocker l(&_imp->framesToRenderMutex);

    _imp->lastFramePushedIndex = startingFrame;

    pushFramesToRenderInternal(startingFrame, nThreads);
}

void
OutputSchedulerThread::pushFramesToRenderInternal(int startingFrame,
                                                  int nThreads)
{
    // QMutexLocker l(&_imp->framesToRenderMutex); already locked (check below)
    assert( !_imp->framesToRenderMutex.tryLock() );

    ///Make sure at least 1 frame is pushed
    if (nThreads <= 0) {
        nThreads = 1;
    }

    RenderDirectionEnum direction;
    int firstFrame, lastFrame, frameStep;
    OutputSchedulerThreadStartArgsPtr runArgs = _imp->runArgs.lock();
    assert(runArgs);
    direction = runArgs->pushTimelineDirection;
    firstFrame = runArgs->firstFrame;
    lastFrame = runArgs->lastFrame;
    frameStep = runArgs->frameStep;

    PlaybackModeEnum pMode = _imp->engine->getPlaybackMode();
    RenderDirectionEnum newDirection = direction;
    if (firstFrame == lastFrame) {
        _imp->framesToRender.push_back(startingFrame);
        _imp->lastFramePushedIndex = startingFrame;
    } else {
        ///Push 2x the count of threads to be sure no one will be waiting
        while ( (int)_imp->framesToRender.size() < nThreads * 2 ) {
            _imp->framesToRender.push_back(startingFrame);
            _imp->lastFramePushedIndex = startingFrame;
            runArgs->pushTimelineDirection = newDirection;

            if ( !OutputSchedulerThreadPrivate::getNextFrameInSequence(pMode, newDirection, startingFrame,
                                                                       firstFrame, lastFrame, frameStep, &startingFrame, &newDirection) ) {
                break;
            }
        }
    }


    ///Wake up render threads to notify them there's work to do
    _imp->framesToRenderNotEmptyCond.wakeAll();
}

void
OutputSchedulerThread::pushAllFrameRange()
{
    QMutexLocker l(&_imp->framesToRenderMutex);
    RenderDirectionEnum direction;
    int firstFrame, lastFrame, frameStep;
    OutputSchedulerThreadStartArgsPtr runArgs = _imp->runArgs.lock();

    assert(runArgs);
    direction = runArgs->pushTimelineDirection;
    firstFrame = runArgs->firstFrame;
    lastFrame = runArgs->lastFrame;
    frameStep = runArgs->frameStep;


    if (direction == eRenderDirectionForward) {
        for (int i = firstFrame; i <= lastFrame; i += frameStep) {
            _imp->framesToRender.push_back(i);
        }
    } else {
        for (int i = lastFrame; i >= firstFrame; i -= frameStep) {
            _imp->framesToRender.push_back(i);
        }
    }
    ///Wake up render threads to notify them there's work to do
    _imp->framesToRenderNotEmptyCond.wakeAll();
}

void
OutputSchedulerThread::pushFramesToRender(int nThreads)
{
    QMutexLocker l(&_imp->framesToRenderMutex);
    RenderDirectionEnum direction;
    int firstFrame, lastFrame, frameStep;
    OutputSchedulerThreadStartArgsPtr runArgs = _imp->runArgs.lock();

    assert(runArgs);
    direction = runArgs->pushTimelineDirection;
    firstFrame = runArgs->firstFrame;
    lastFrame = runArgs->lastFrame;
    frameStep = runArgs->frameStep;

    PlaybackModeEnum pMode = _imp->engine->getPlaybackMode();
    int frame = _imp->lastFramePushedIndex;

    if ( (firstFrame == lastFrame) && (frame == firstFrame) ) {
        return;
    }
    RenderDirectionEnum newDirection = direction;
    ///If startingTime is already taken into account in the framesToRender, push new frames from the last one in the stack instead
    bool canContinue = OutputSchedulerThreadPrivate::getNextFrameInSequence(pMode, direction, frame,
                                                                            firstFrame, lastFrame, frameStep, &frame, &newDirection);

    if ( canContinue && (direction != newDirection) ) {
        runArgs->pushTimelineDirection = newDirection;
    }
    if (canContinue) {
        pushFramesToRenderInternal(frame, nThreads);
    } else {
        ///Still wake up threads that may still sleep
        _imp->framesToRenderNotEmptyCond.wakeAll();
    }
}

bool
OutputSchedulerThread::pickFrameToRender(RenderThreadTask* thread,
                                         int* time,
                                         bool* enableRenderStats,
                                         std::vector<ViewIdx>* viewsToRender)
{
    ///Flag the thread as inactive
    {
        QMutexLocker l(&_imp->renderThreadsMutex);
        RenderThreads::iterator found = _imp->getRunnableIterator(thread);
        assert( found != _imp->renderThreads.end() );
        found->active = false;

        ///Wake up the scheduler if it is waiting for all threads do be inactive
        _imp->allRenderThreadsInactiveCond.wakeOne();
    }


    bool gotFrame = false;
    int frame = -1;
    {
        QMutexLocker l(&_imp->framesToRenderMutex);
        while ( _imp->framesToRender.empty() && !thread->mustQuit() ) {
            ///Notify that we're no longer doing work
            thread->notifyIsRunning(false);

            _imp->framesToRenderNotEmptyCond.wait(l.mutex());
        }

        // A thread that must quit takes no frame: the other threads render the remaining frames.
        // (It used to take one and quit without rendering it, so that the render never finished, #248.)
        if ( !_imp->framesToRender.empty() && !thread->mustQuit() ) {
            ///Notify that we're running for good, will do nothing if flagged already running
            thread->notifyIsRunning(true);

            frame = _imp->framesToRender.front();

            _imp->framesToRender.pop_front();

            gotFrame = true;
        }
    }

    if (gTestDelayUs > 0) {
        // Tests: widen the window between taking a frame and rendering it
        QThread::usleep( (unsigned long)gTestDelayUs );
    }

    // thread is quitting, make sure we notified the application it is no longer running
    if (!gotFrame) {
        thread->notifyIsRunning(false);

        *time = -1;
        *enableRenderStats = false;

        return false;
    } else {
        ///Flag the thread as active
        {
            QMutexLocker l(&_imp->renderThreadsMutex);
            RenderThreads::iterator found = _imp->getRunnableIterator(thread);
            assert( found != _imp->renderThreads.end() );
            found->active = true;
        }

        OutputSchedulerThreadStartArgsPtr args = _imp->runArgs.lock();
        *time = frame;
        *enableRenderStats = args->enableRenderStats;
        *viewsToRender = args->viewsToRender;

        return true;
    }
} // OutputSchedulerThread::pickFrameToRender

void
OutputSchedulerThread::onThreadSpawnsTimerTriggered()
{
}

void
OutputSchedulerThread::notifyThreadAboutToQuit(RenderThreadTask* thread)
{
    QMutexLocker l(&_imp->renderThreadsMutex);
    RenderThreads::iterator found = _imp->getRunnableIterator(thread);

    if ( found != _imp->renderThreads.end() ) {
        found->active = false;
        _imp->allRenderThreadsInactiveCond.wakeOne();
    }
}

void
OutputSchedulerThread::startRender()
{
    // Start measuring
    _imp->renderTimer.reset(new TimeLapse);

    ///We will push frame to renders starting at startingFrame.
    ///They will be in the range determined by firstFrame-lastFrame
    int startingFrame;
    int firstFrame, lastFrame;
    int frameStep;
    bool forward;
    OutputSchedulerThreadStartArgsPtr args = _imp->runArgs.lock();
    _imp->playbackStartCount = args->playbackStartCount;
    ///Copy the last requested run args

    firstFrame = args->firstFrame;
    lastFrame = args->lastFrame;
    frameStep = args->frameStep;
    startingFrame = timelineGetTime();

    // A restart of a running playback, the timeline still where the playback moved it: the timeline shows the frame
    // already displayed, so go on with the next one, in the direction the playback was going. After a seek (the
    // timeline elsewhere), start from the frame sought.
    if ( args->isPlaybackRestart && (startingFrame == _imp->playbackTimelineFrame) ) {
        if ( (startingFrame < firstFrame) || (startingFrame > lastFrame) ) {
            // the frame displayed is out of the range (the In or Out point moved past it, or a seek put it there):
            // go on from the nearest end of the range, in the direction the playback was going (#2856)
            args->processTimelineDirection = _imp->playbackDirection;
            args->pushTimelineDirection = _imp->playbackDirection;
            startingFrame = OutputSchedulerThreadPrivate::getNearestInRange(startingFrame, firstFrame, lastFrame);
        } else {
            int nextFrame;
            RenderDirectionEnum newDirection;
            if ( OutputSchedulerThreadPrivate::getNextFrameInSequence(_imp->engine->getPlaybackMode(),
                                                                      _imp->playbackDirection, startingFrame,
                                                                      firstFrame, lastFrame, frameStep,
                                                                      &nextFrame, &newDirection) ) {
                startingFrame = nextFrame;
                args->processTimelineDirection = newDirection;
                args->pushTimelineDirection = newDirection;
            }
        }
    } else {
        // A fresh start, or a restart after a seek: no frame of this run is displayed yet, so a restart before the
        // first one is displayed (a change right after the start or the seek) starts from the same frame (#2837)
        _imp->playbackTimelineFrame = std::numeric_limits<int>::min();
        if ( !args->isPlaybackRestart || (startingFrame == _imp->playbackStartTimelineFrame) ) {
            // The timeline may be out of the range (the viewer's In and Out points): the playback starts at its
            // nearest end, and the timeline goes there with the first frame shown (#2856). So does a restart before
            // that frame is shown, the timeline still where the start found it
            if (!args->isPlaybackRestart) {
                _imp->playbackStartTimelineFrame = startingFrame;
            }
            startingFrame = OutputSchedulerThreadPrivate::getNearestInRange(startingFrame, firstFrame, lastFrame);
        } else {
            // A seek during the playback shows the frame sought, in the range or not, then the playback goes on from
            // it, in the direction the playback was going (which a bounce updates at each end, before the frame
            // there is displayed), not in the one it started with (#3089)
            _imp->playbackStartTimelineFrame = std::numeric_limits<int>::min();
            args->processTimelineDirection = _imp->playbackDirection;
            args->pushTimelineDirection = _imp->playbackDirection;
        }
    }
    forward = args->pushTimelineDirection == eRenderDirectionForward;

    if ( isFPSRegulationNeeded() ) {
        if (args->isPlaybackRestart) {
            // same pace: the next frame is due one frame duration after the last one displayed
            _imp->timer.continuePlayback();
        } else {
            _imp->timer.startPlayback();
        }
    }


    if ( !aboutToStartRender() ) {
        // the render failed (it is being aborted): don't start it, stopRender() follows (#2094). Before
        // s_renderStarted(), which would clear the failure message of the Progress panel.
        return;
    }

    // Before the first render thread starts (in adjustNumberOfThreads() below)
    {
        FrameOrderRenderPtr frameOrderRender = createFrameOrderRender();
        QMutexLocker k(&_imp->frameOrderRenderMutex);
        _imp->frameOrderRender = frameOrderRender;
    }

    ///Notify everyone that the render is started
    _imp->engine->s_renderStarted(forward);

    int nThreads;
    {
        QMutexLocker l(&_imp->renderThreadsMutex);
        _imp->renderThreadsStopping = false;
        _imp->removeAllQuitRenderThreads();
        nThreads = (int)_imp->renderThreads.size();
    }

    ///Start with one thread if it doesn't exist
    if (nThreads == 0) {
        int lastNThreads;
        adjustNumberOfThreads(&nThreads, &lastNThreads);
    }

    QMutexLocker l(&_imp->renderThreadsMutex);


    ///If the output effect is sequential (only WriteFFMPEG for now)
    EffectInstancePtr effect = diskRenderWriter( _imp->outputEffect.lock() );
    SequentialPreferenceEnum pref = effect->getSequentialPreference();
    if ( (pref == eSequentialPreferenceOnlySequential) || (pref == eSequentialPreferencePreferSequential) ) {
        // A render on disk: kOfxPropIsInteractive is 0 ("a proper full sequence render") and so is
        // kOfxImageEffectPropInteractiveRenderStatus (not "rendered because a user is modifying parameters",
        // ofxImageEffect.h). endSequenceRender_public() below gets the same arguments.
        if (effect->beginSequenceRender_public( firstFrame, lastFrame,
                                                frameStep,
                                                false, // interactive
                                                RenderScale::fromMipmapLevel(args->mipMapLevel), true,
                                                false, // isRenderResponseToUserInteraction
                                                false,
                                                ViewIdx(0),
                                                false /*useOpenGL*/,
                                                nullptr ) == eStatusFailed) {
            l.unlock();

            // e.g. a movie writer that can't open its output file. Not notifyRenderFailure(): this is
            // the scheduler thread, and for a blocking render it waits for the abort to complete.
            handleRenderFailure( "Error while rendering: " + _imp->outputEffect.lock()->getNode()->getScriptName_mt_safe() +
                                 " could not start the render of the sequence" );

            _imp->engine->abortRenderingNoRestart();

            return;
        }
        _imp->sequenceRenderBegun = true;
    }

    {
        QMutexLocker k(&_imp->framesToRenderMutex);
        _imp->expectFrameToRender = startingFrame;
    }
    SchedulingPolicyEnum policy = getSchedulingPolicy();
    if (policy == eSchedulingPolicyFFA) {
        ///push all frame range and let the threads deal with it
        pushAllFrameRange();
    } else {
        ///Push as many frames as there are threads
        pushFramesToRender(startingFrame, nThreads);
    }


} // OutputSchedulerThread::startRender

void
OutputSchedulerThread::stopRender()
{
    _imp->timer.playState = ePlayStatePause;

    ///Wait for all render threads to be done

    ///Clear the work queue
    {
        QMutexLocker framesLocker (&_imp->framesToRenderMutex);
        _imp->framesToRender.clear();
    }

    ///Remove all current threads so the new render doesn't have many threads concurrently trying to do the same thing at the same time
    stopRenderThreads(0);
    if (gTestDelayUs > 0) {
        // Tests: widen the window in which a render thread could start after the others were told to quit
        QThread::usleep( (unsigned long)gTestDelayUs );
    }
    _imp->waitForRenderThreadsToQuit();

    ///If the output effect is sequential (only WriteFFMPEG for now), and only if its sequence render began
    if (_imp->sequenceRenderBegun) {
        _imp->sequenceRenderBegun = false;
        EffectInstancePtr effect = diskRenderWriter( _imp->outputEffect.lock() );
        int firstFrame, lastFrame, frameStep;
        OutputSchedulerThreadStartArgsPtr args = _imp->runArgs.lock();
        firstFrame = args->firstFrame;
        lastFrame = args->lastFrame;
        frameStep = args->frameStep;

        // the arguments of beginSequenceRender_public() in startRender()
        if (effect->endSequenceRender_public( firstFrame, lastFrame,
                                              frameStep,
                                              false, // interactive
                                              RenderScale::fromMipmapLevel(args->mipMapLevel), true,
                                              false, // isRenderResponseToUserInteraction
                                              false,
                                              ViewIdx(0),
                                              false /*use OpenGL render*/,
                                              nullptr ) == eStatusFailed) {
            // e.g. a movie writer that can't finish its file
            handleRenderFailure( "Error while rendering: " + _imp->outputEffect.lock()->getNode()->getScriptName_mt_safe() +
                                 " could not end the render of the sequence" );
        }
    }


    bool wasAborted = isBeingAborted();


    {
        // The end of the render (endRender()) after the afterRender callback (onRenderStopped()), also if it throws, and
        // before renderFinished(): DefaultScheduler makes the next render of the node wait, posts the end to the main
        // thread (the values held during the render are set there), and a blocking render returns
        class RenderEnd
        {
        public:
            explicit RenderEnd(OutputSchedulerThread* scheduler)
                : _scheduler(scheduler)
            {
            }

            ~RenderEnd()
            {
                try {
                    _scheduler->endRender();
                } catch (const std::exception& e) {
                    qDebug() << "Rendering finished:" << e.what();
                } catch (...) {
                    // nothing may leave a destructor (C.36, E.16)
                    qDebug() << "Rendering finished: unknown exception";
                }
            }

            RenderEnd(const RenderEnd&) = delete;
            RenderEnd& operator=(const RenderEnd&) = delete;

        private:
            OutputSchedulerThread* const _scheduler;
        };
        const RenderEnd renderEnd(this);

        onRenderStopped(wasAborted);
    }

    ///Notify everyone that the render is finished
    _imp->engine->s_renderFinished(wasAborted ? 1 : 0);
    // then renderEnded(), queued to the main thread after the renderFinished() queued there and after the end posted by
    // endRender(): the render queue (AppInstance::onQueuedRenderEnded()) starts its next render once the held values
    // are set (posted to the engine: dropped if it is deleted first)
    {
        RenderEngine* const engine = _imp->engine;
        QMetaObject::invokeMethod( engine, [engine] {
            engine->s_renderEnded();
        }, Qt::QueuedConnection );
    }

    // When playing once disable auto-restart, unless a playback was started or restarted meanwhile (e.g. once the end
    // above was reported, or by a seek or a parameter change since wasAborted was read): a change during that playback
    // restarts it
    if (!wasAborted && _imp->engine->getPlaybackMode() == ePlaybackModeOnce) {
        _imp->engine->disablePlaybackAutoRestartUnlessStartedSince(_imp->playbackStartCount);
    }


    {
        QMutexLocker k(&_imp->bufMutex);
        _imp->buf.clear();
    }

    _imp->renderTimer.reset();
} // OutputSchedulerThread::stopRender

GenericSchedulerThread::ThreadStateEnum
OutputSchedulerThread::threadLoopOnce(const GenericThreadStartArgsPtr &inArgs)
{
    OutputSchedulerThreadStartArgsPtr args = std::dynamic_pointer_cast<OutputSchedulerThreadStartArgs>(inArgs);

    assert(args);
    _imp->runArgs = args;

    ThreadStateEnum state = eThreadStateActive;
    int expectedTimeToRenderPreviousIteration = std::numeric_limits<int>::min();

    // This is the number of time this thread was woken up by a render thread because a frame was available for processing,
    // but this is not the frame this thread expects to render. If it reaches a certain amount, we detected a stall and abort.
    int nbIterationsWithoutProcessing = 0;

    startRender();

    // the frame that this loop last moved the timeline to: if the timeline is elsewhere, another thread moved the
    // playhead, and the loop leaves it there until the playback reaches it
    int timelineFrame = timelineGetTime();
    _imp->playbackDirection = args->processTimelineDirection;

    for (;; ) {
        ///When set to true, we don't sleep in the bufEmptyCondition but in the startCondition instead, indicating
        ///we finished a render
        bool renderFinished = false;

        {
            ///_imp->renderFinished might be set when in FFA scheduling policy
            QMutexLocker l(&_imp->renderFinishedMutex);
            if (_imp->renderFinished) {
                renderFinished = true;
            }
        }
        bool bufferEmpty;
        {
            QMutexLocker l(&_imp->bufMutex);
            bufferEmpty = _imp->buf.empty();
            _imp->bufChanged = false;
        }
        int expectedTimeToRender;


        while (!bufferEmpty) {
            state = resolveState();
            if ( (state == eThreadStateAborted) || (state == eThreadStateStopped) ) {
                ///Do not wait in the buf wait condition and go directly into the stopEngine()
                renderFinished = true;
                break;
            }


            {
                QMutexLocker k(&_imp->framesToRenderMutex);
                expectedTimeToRender = _imp->expectFrameToRender;
            }

            if (expectedTimeToRenderPreviousIteration == expectedTimeToRender) {
                ++nbIterationsWithoutProcessing;
                if (nbIterationsWithoutProcessing >= NATRON_SCHEDULER_ABORT_AFTER_X_UNSUCCESSFUL_ITERATIONS) {
                    renderFinished = true;
                    break;
                }
            } else {
                nbIterationsWithoutProcessing = 0;
            }
            OutputSchedulerThreadExecMTArgsPtr framesToRender = std::make_shared<OutputSchedulerThreadExecMTArgs>();
            {
                QMutexLocker l(&_imp->bufMutex);
                _imp->getFromBufferAndErase(expectedTimeToRender, framesToRender->frames);
                _imp->bufChanged = false;
            }

            ///The expected frame is not yet ready, go to sleep again
            if ( framesToRender->frames.empty() ) {
                expectedTimeToRenderPreviousIteration = expectedTimeToRender;
                break;
            }

            int nextFrameToRender = -1;
            RenderDirectionEnum newDirection = eRenderDirectionForward;

            if (!renderFinished) {
                ///////////
                /////Refresh frame range if needed (for viewers)


                int firstFrame, lastFrame;
                getFrameRangeToRender(firstFrame, lastFrame);


                RenderDirectionEnum timelineDirection;
                int frameStep;

                ///Refresh the firstframe/lastFrame as they might have changed on the timeline
                args->firstFrame = firstFrame;
                args->lastFrame = lastFrame;


                timelineDirection = args->processTimelineDirection;
                frameStep = args->frameStep;


                ///////////
                ///Determine if we finished rendering or if we should just increment/decrement the timeline
                ///or just loop/bounce
                PlaybackModeEnum pMode = _imp->engine->getPlaybackMode();
                if ( (firstFrame == lastFrame) && (pMode == ePlaybackModeOnce) ) {
                    renderFinished = true;
                    newDirection = eRenderDirectionForward;
                } else {
                    renderFinished = !OutputSchedulerThreadPrivate::getNextFrameInSequence(pMode, timelineDirection,
                                                                                           expectedTimeToRender, firstFrame,
                                                                                           lastFrame, frameStep, &nextFrameToRender, &newDirection);
                }

                if (newDirection != timelineDirection) {
                    args->processTimelineDirection = newDirection;
                }

                if (!renderFinished) {
                    {
                        QMutexLocker k(&_imp->framesToRenderMutex);
                        _imp->expectFrameToRender = nextFrameToRender;
                    }

                    ///////////
                    /////If we were analysing the CPU activity, now set the appropriate number of threads to render.
                    int newNThreads, lastNThreads;
                    adjustNumberOfThreads(&newNThreads, &lastNThreads);

                    ///////////
                    /////Append render requests for the render threads

                    ///Simple heuristic to limit the size of the internal buffer.
                    ///If the buffer grows too much, we will keep shared ptr to images, hence keep them in RAM which
                    ///can lead to RAM issue for the end user.
                    ///We can end up in this situation for very simple graphs where the rendering of the output node (the writer or viewer)
                    ///is much slower than things upstream, hence the buffer grows quickly, and fills up the RAM.
                    bool bufferFull;
                    {
                        QMutexLocker k(&_imp->bufMutex);
                        int nbThreadsHardware = appPTR->getHardwareIdealThreadCount();
                        bufferFull = isBufferFull(_imp->buf.size(), nbThreadsHardware);
                    }
                    if (!bufferFull) {
                        pushFramesToRender(newNThreads);
                    }

                }
            } // if (!renderFinished) {

            if (_imp->timer.playState == ePlayStateRunning) {
                _imp->timer.waitUntilNextFrameIsDue(); // timer synchronizing with the requested fps
            }


            state = resolveState();
            if ( (state == eThreadStateAborted) || (state == eThreadStateStopped) ) {
                // The frame is not displayed: the next one (of a restart) is due one frame duration after the last
                // one displayed, not after this wait
                _imp->timer.cancelLastFrame();
                // Do not wait in the buf wait condition and go directly into the stopEngine()
                renderFinished = true;
                break;
            }

            if (_imp->mode == eProcessFrameBySchedulerThread) {
                processFrame(framesToRender->frames);
            } else if ( !requestExecutionOnMainThread(framesToRender) ) {
                // The scheduler is being destroyed (stopThreadBeforeDestruction()), and so may be its viewer: stop at
                // once, as for a stop
                _imp->timer.cancelLastFrame();
                renderFinished = true;
                break;
            }

            expectedTimeToRenderPreviousIteration = expectedTimeToRender;
            // a frame is displayed: a restart no longer starts where the start did
            _imp->playbackStartTimelineFrame = std::numeric_limits<int>::min();

            // The timeline shows the frame just displayed (not the next one, which is displayed only after the wait
            // for its time above), unless another thread moved the playhead elsewhere (e.g. to a keyframe, without
            // a restart)
            {
                const int timelineTime = timelineGetTime();
                if ( (timelineTime == timelineFrame) || (timelineTime == expectedTimeToRender) ) {
                    timelineGoTo(expectedTimeToRender);
                    timelineFrame = expectedTimeToRender;
                    _imp->playbackTimelineFrame = timelineFrame;
                }
            }
            _imp->playbackDirection = args->processTimelineDirection;

            ////////////
            /////At this point the frame has been processed by the output device

            assert( !framesToRender->frames.empty() );
            {
                const BufferedFrame& frame = framesToRender->frames.front();
                std::vector<ViewIdx> views(1);
                views[0] = frame.view;
                notifyFrameRendered(expectedTimeToRender, frame.view, views, frame.stats, eSchedulingPolicyOrdered);
            }

            ///////////
            /// End of the loop, refresh bufferEmpty
            {
                QMutexLocker l(&_imp->bufMutex);
                bufferEmpty = _imp->buf.empty();
                _imp->bufChanged = false;
            }
        } // while(!bufferEmpty)

        if (state == eThreadStateActive) {
            state = resolveState();
        }

        if ( (state == eThreadStateAborted) || (state == eThreadStateStopped) ) {
            renderFinished = true;
        }

        if (!renderFinished) {
            // The end of an FFA render (renderFinished, then its fake frame, which stays in buf) may have come since
            // renderFinished was read above, and the reads of buf have cleared bufChanged since (#1607)
            QMutexLocker l(&_imp->renderFinishedMutex);
            renderFinished = _imp->renderFinished;
        }

        if (!renderFinished) {
            assert(state == eThreadStateActive);
            if (gTestDelayUs > 0) {
                // Tests: let the render finish or be aborted before the scheduler waits (#1607), for at most 5 s
                for (int i = 0; i < 5000 && !isBeingAborted(); ++i) {
                    {
                        QMutexLocker l(&_imp->renderFinishedMutex);
                        if (_imp->renderFinished) {
                            break;
                        }
                    }
                    QThread::msleep(1);
                }
            }
            QMutexLocker bufLocker (&_imp->bufMutex);
            // Wait here for more frames to be rendered, we will be woken up once appendToBuffer(...) is called,
            // unless that happened since buf was last read
            while (!_imp->bufChanged) {
                _imp->bufEmptyCondition.wait( bufLocker.mutex() );
            }
        } else {
            if ( !_imp->engine->isPlaybackAutoRestartEnabled() ) {
                //Move the timeline to the last rendered frame to keep it in sync with what is displayed
                timelineGoTo( getLastRenderedTime() );
            }
            break;
        }
    } // for (;;)

    stopRender();

    return state;
} // OutputSchedulerThread::threadLoopOnce

void
OutputSchedulerThread::onQueuedTasksDropped()
{
    // The tasks of a Write's scheduler are the renders that OutputEffectInstance::launchRenderSequence() started, one
    // at a time, for the request at the front of its queue: a quit that drops it (e.g. the next render, which the end of
    // the previous one launched while a quit stopped the thread) would leave that request, and the ones queued after
    // it, waiting forever, their app.render() included. A viewer's queue of render sequences is empty.
    OutputEffectInstancePtr effect = _imp->outputEffect.lock();
    if (effect) {
        effect->releaseRenderSequenceRequests();
    }
}

void
OutputSchedulerThread::onAbortRequested(bool /*keepOldestRender*/)
{
    ///We make sure the render-threads don't wait for the main-thread to process a frame
    ///This function (abortRendering) was probably called from a user event that was posted earlier in the
    ///event-loop, we just flag that the next event that will process the frame should NOT process it by
    ///resetting the processRunning flag
    // Flag directly all threads that they are aborted, this enables each thread to have a shorter code-path
    // when checking for abortion and will generally abort faster
    {
        QMutexLocker l(&_imp->renderThreadsMutex);
        for (RenderThreads::iterator it = _imp->renderThreads.begin(); it != _imp->renderThreads.end(); ++it) {
            AbortableThread* isAbortableThread = dynamic_cast<AbortableThread*>(it->thread);
            if (isAbortableThread) {
                bool userInteraction;
                AbortableRenderInfoPtr abortInfo;
                EffectInstancePtr treeRoot;
                isAbortableThread->getAbortInfo(&userInteraction, &abortInfo, &treeRoot);
                if (abortInfo) {
                    abortInfo->setAborted();
                }
            }
        }
    }

    ///If the scheduler is asleep waiting for the buffer to be filling up, we post a fake request
    ///that will not be processed anyway because the first thing it does is checking for abort
    {
        QMutexLocker l2(&_imp->bufMutex);
        _imp->bufChanged = true;
        _imp->bufEmptyCondition.wakeOne();
    }
}

void
OutputSchedulerThread::executeOnMainThread(const GenericThreadExecOnMainThreadArgsPtr& inArgs)
{
    OutputSchedulerThreadExecMTArgs* args = dynamic_cast<OutputSchedulerThreadExecMTArgs*>( inArgs.get() );

    assert(args);
    processFrame(args->frames);
}

void
OutputSchedulerThread::adjustNumberOfThreads(int* newNThreads,
                                             int *lastNThreads)
{
    ///////////
    /////If we were analysing the CPU activity, now set the appropriate number of threads to render.
    int optimalNThreads;

    ///How many parallel renders the user wants
    int userSettingParallelThreads = appPTR->getCurrentSettings()->getNumberOfParallelRenders();

    ///How many threads are running in the application
    int runningThreads = appPTR->getNRunningThreads() + QThreadPool::globalInstance()->activeThreadCount();

    ///How many current threads are used by THIS renderer.
    ///The threads that were told to quit don't count: else, while they render their last frame, more
    ///threads would be told to quit, until no thread is left to render the remaining frames (#248).
    int currentParallelRenders;
    {
        QMutexLocker l(&_imp->renderThreadsMutex);
        currentParallelRenders = _imp->getNRenderThreadsNotQuitting();
    }

    *lastNThreads = currentParallelRenders;

    if (userSettingParallelThreads == 0) {
        ///User wants it to be automatically computed, do a simple heuristic: launch as many parallel renders
        ///as there are cores
        optimalNThreads = appPTR->getHardwareIdealThreadCount();
    } else {
        optimalNThreads = userSettingParallelThreads;
    }
    optimalNThreads = std::max(1, optimalNThreads);
    if ( getFrameOrderRender() ) {
        // One render thread: it takes the frames in order from framesToRender (see pushAllFrameRange())
        optimalNThreads = 1;
    }

    bool launch = ( (runningThreads < optimalNThreads) && (currentParallelRenders < optimalNThreads) ) || (currentParallelRenders == 0);
    bool stop = !launch && (runningThreads > optimalNThreads) && (currentParallelRenders > optimalNThreads);
    if (gTestChurnRenderThreads) {
        // Tests: stop and start a thread alternately, to exercise the races of #248
        launch = (currentParallelRenders < 2);
        stop = !launch;
    }

    if (launch) {
        ////////
        ///Launch 1 thread, unless the render is finished or being stopped: stopRender() (or the destructor)
        ///waits for the threads that were told to quit, and a new thread would never be told to quit (and
        ///createRunnable() is pure virtual in the destructor).
        bool renderFinished;
        {
            QMutexLocker k(&_imp->renderFinishedMutex);
            renderFinished = _imp->renderFinished;
        }
        QMutexLocker l(&_imp->renderThreadsMutex);
        if ( _imp->renderThreadsStopping || renderFinished || isBeingAborted() ) {
            *newNThreads = currentParallelRenders;

            return;
        }
        _imp->appendRunnable( createRunnable() );
        *newNThreads = currentParallelRenders +  1;
    } else if (stop) {
        ////////
        ///Stop 1 thread
        stopRenderThreads(1);
        *newNThreads = currentParallelRenders - 1;
    } else {
        /////////
        ///Keep the current count
        *newNThreads = std::max(1, currentParallelRenders);
    }
}

void
OutputSchedulerThread::notifyFrameRendered(int frame,
                                           ViewIdx viewIndex,
                                           const std::vector<ViewIdx>& viewsToRender,
                                           const RenderStatsPtr& stats,
                                           SchedulingPolicyEnum policy)
{
    assert(viewsToRender.size() > 0);

    bool isLastView = viewIndex == viewsToRender[viewsToRender.size() - 1] || viewIndex == -1;

    // Report render stats if desired
    OutputEffectInstancePtr effect = _imp->outputEffect.lock();
    if (stats) {
        double timeSpentForFrame;
        std::map<NodePtr, NodeRenderStats > statResults = stats->getStats(&timeSpentForFrame);
        if ( !statResults.empty() ) {
            effect->reportStats(frame, viewIndex, timeSpentForFrame, statResults);
        }
    }


    bool isBackground = appPTR->isBackground();
    OutputSchedulerThreadStartArgsPtr runArgs = _imp->runArgs.lock();
    assert(runArgs);

    // If FFA all parallel renders call render on the Writer in their own thread,
    // otherwise the OutputSchedulerThread thread calls the render of the Writer.
    U64 nbTotalFrames;
    U64 nbFramesRendered;
    //bool renderingIsFinished = false;
    if (policy == eSchedulingPolicyFFA) {
        QMutexLocker l(&_imp->renderFinishedMutex);
        if (isLastView) {
            ++_imp->nFramesRendered;
        }
        nbTotalFrames = std::ceil( (double)(runArgs->lastFrame - runArgs->firstFrame + 1) / runArgs->frameStep );
        nbFramesRendered = _imp->nFramesRendered;


        if (_imp->nFramesRendered == nbTotalFrames) {
            _imp->renderFinished = true;
            l.unlock();

            // Notify the scheduler rendering is finished by append a fake frame to the buffer
            {
                QMutexLocker bufLocker (&_imp->bufMutex);
                _imp->appendBufferedFrame( 0, viewIndex, RenderStatsPtr(), BufferableObjectPtr() );
                _imp->bufChanged = true;
                _imp->bufEmptyCondition.wakeOne();
            }
        } else {
            l.unlock();

            ///////////
            /////Now set the appropriate number of threads to render.
            int newNThreads, nbCurParallelRenders;
            if (gTestDelayUs > 0) {
                // Tests: let stopRender() start meanwhile
                QThread::usleep( (unsigned long)gTestDelayUs );
            }
            adjustNumberOfThreads(&newNThreads, &nbCurParallelRenders);

        }
        //renderingIsFinished = _imp->renderFinished;
    } else {
        // the frames are rendered in order: the frames before this one, and this one once all its views are
        nbTotalFrames = std::ceil( (double)(runArgs->lastFrame - runArgs->firstFrame + 1) / runArgs->frameStep );
        if (runArgs->processTimelineDirection == eRenderDirectionForward) {
            nbFramesRendered = (frame - runArgs->firstFrame) / runArgs->frameStep;
        } else {
            nbFramesRendered = (runArgs->lastFrame - frame) / runArgs->frameStep;
        }
        if (isLastView) {
            ++nbFramesRendered;
        }
    } // if (policy == eSchedulingPolicyFFA) {

    // nbFramesRendered, not nFramesRendered: the FFA count, read above under its mutex while the other parallel
    // renders increment it, or the position of the frame in the Ordered policy, which doesn't count the frames
    double fractionDone = 0.;
    assert(nbTotalFrames > 0);
    if (nbTotalFrames != 0) {
        fractionDone = (double)nbFramesRendered / nbTotalFrames;
    }
    assert(_imp->renderTimer);
    double timeSpentSinceStartSec = _imp->renderTimer->getTimeSinceCreation();
    double estimatedFps = (double)nbFramesRendered / timeSpentSinceStartSec;
    // total estimated time is: timeSpentSinceStartSec / fractionDone
    // remaining time is thus:
    double timeRemaining = (nbTotalFrames <= 0 || nbFramesRendered <= 0) ? -1. : timeSpentSinceStartSec / fractionDone - timeSpentSinceStartSec;

    // If running in background, notify to the pipe that we rendered a frame
    if (isBackground) {
        QString longMessage;
        QTextStream ts(&longMessage);
        QString frameStr = QString::number(frame);
        QString fpsStr = QString::number(estimatedFps, 'f', 1);
        QString percentageStr = QString::number(fractionDone * 100, 'f', 1);
        QString timeRemainingStr = timeRemaining < 0 ? tr("unknown") : Timer::printAsTime(timeRemaining, true);

        longMessage = (tr("%1 ==> Frame: %2, Progress: %3%, %4 Fps, Time Remaining: %5")
                       .arg(QString::fromUtf8(effect->getScriptName_mt_safe().c_str()))
                       .arg(frameStr)
                       .arg(percentageStr)
                       .arg(fpsStr)
                       .arg(timeRemainingStr));

        QString shortMessage = QString::fromUtf8(kFrameRenderedStringShort) + frameStr + QString::fromUtf8(kProgressChangedStringShort) + QString::number(fractionDone);
        {
            QMutexLocker l(&_imp->bufferedOutputMutex);
            std::string toPrint = longMessage.toStdString();
            if ( (_imp->lastBufferedOutputSize != 0) && ( _imp->lastBufferedOutputSize > longMessage.size() ) ) {
                int nSpacesToAppend = _imp->lastBufferedOutputSize - longMessage.size();
                toPrint.append(nSpacesToAppend, ' ');
            }
            //std::cout << '\r';
            std::cout << toPrint;
            std::cout << std::endl;

            /*std::cout.flush();
               if (renderingIsFinished) {
                std::cout << std::endl;
               }*/
            _imp->lastBufferedOutputSize = longMessage.size();
        }

        appPTR->writeToOutputPipe(longMessage, shortMessage, false);
    }

    // Notify we rendered a frame
    if (isLastView) {
        _imp->engine->s_frameRendered(frame, fractionDone);
    }

    // Call Python after frame ranedered callback
    if ( isLastView && effect->isWriter() ) {
        bool nameOnly = false;
        std::string cb = effect->getNode()->getAfterFrameRenderCallback(&nameOnly);
        if ( !cb.empty() ) {
            const std::string signatureError = renderCallbackSignatureError( cb, nameOnly, "onFrameRendered", "after frame render", {"frame", "thisNode", "app"} );
            if ( !signatureError.empty() ) {
                // a failed callback fails the render, as when it raises (#817)
                notifyRenderFailure(signatureError);

                return;
            }

            std::stringstream ss;
            std::string appStr = effect->getApp()->getAppIDString();
            std::string outputNodeName = appStr + "." + effect->getNode()->getFullyQualifiedName();
            ss << cb << "(" << frame << ", ";
            ss << outputNodeName << ", " << appStr << ")";
            std::string script = ss.str();
            try {
                if ( !runCallbackWithVariables( QString::fromUtf8( script.c_str() ) ) ) {
                    return;
                }
            } catch (const std::exception& e) {
                notifyCallbackFailure( e.what() );

                return;
            }
        }
    }
} // OutputSchedulerThread::notifyFrameRendered

void
OutputSchedulerThread::appendToBuffer_internal(double time,
                                               ViewIdx view,
                                               const RenderStatsPtr& stats,
                                               const BufferableObjectPtr& frame,
                                               bool wakeThread)
{
    if ( QThread::currentThread() == qApp->thread() ) {
        ///Single-threaded , call directly the function
        if (frame) {
            BufferedFrame b;
            b.time = time;
            b.view = view;
            b.frame = frame;
            BufferedFrames frames;
            frames.push_back(b);
            processFrame(frames);
        }
    } else {
        ///Called by the scheduler thread when an image is rendered

        QMutexLocker l(&_imp->bufMutex);
        _imp->appendBufferedFrame(time, view, stats, frame);
        if (wakeThread) {
            ///Wake up the scheduler thread that an image is available if it is asleep so it can process it.
            _imp->bufChanged = true;
            _imp->bufEmptyCondition.wakeOne();
        }
    }
}

void
OutputSchedulerThread::appendToBuffer(double time,
                                      ViewIdx view,
                                      const RenderStatsPtr& stats,
                                      const BufferableObjectPtr& image)
{
    appendToBuffer_internal(time, view, stats, image, true);
}

void
OutputSchedulerThread::appendToBuffer(double time,
                                      ViewIdx view,
                                      const RenderStatsPtr& stats,
                                      const BufferableObjectPtrList& frames)
{
    if ( frames.empty() ) {
        return;
    }
    BufferableObjectPtrList::const_iterator next = frames.begin();
    if ( next != frames.end() ) {
        ++next;
    }
    for (BufferableObjectPtrList::const_iterator it = frames.begin(); it != frames.end(); ++it) {
        if ( next != frames.end() ) {
            appendToBuffer_internal(time, view, stats, *it, false);
            ++next;
        } else {
            appendToBuffer_internal(time, view, stats, *it, true);
        }
    }
}

void
OutputSchedulerThread::setDesiredFPS(double d)
{
    _imp->timer.setDesiredFrameRate(d);
}

double
OutputSchedulerThread::getDesiredFPS() const
{
    return _imp->timer.getDesiredFrameRate();
}

void
OutputSchedulerThread::getLastRunArgs(RenderDirectionEnum* direction,
                                      std::vector<ViewIdx>* viewsToRender) const
{
    QMutexLocker k(&_imp->lastRunArgsMutex);

    *direction = _imp->lastPlaybackRenderDirection;
    *viewsToRender = _imp->lastPlaybackViewsToRender;
}

bool
OutputSchedulerThread::renderFrameRange(bool isBlocking,
                                        bool enableRenderStats,
                                        int firstFrame,
                                        int lastFrame,
                                        int frameStep,
                                        const std::vector<ViewIdx>& viewsToRender,
                                        RenderDirectionEnum direction,
                                        unsigned int mipMapLevel,
                                        U64 playbackStartCount)
{
    {
        QMutexLocker k(&_imp->lastRunArgsMutex);
        _imp->lastPlaybackRenderDirection = direction;
        _imp->lastPlaybackViewsToRender = viewsToRender;
    }
    if (direction == eRenderDirectionForward) {
        timelineGoTo(firstFrame);
    } else {
        timelineGoTo(lastFrame);
    }

    OutputSchedulerThreadStartArgsPtr args = std::make_shared<OutputSchedulerThreadStartArgs>(isBlocking, enableRenderStats, firstFrame, lastFrame, frameStep, viewsToRender, direction);
    args->mipMapLevel = mipMapLevel;
    args->playbackStartCount = playbackStartCount;

    {
        QMutexLocker k(&_imp->renderFinishedMutex);
        _imp->nFramesRendered = 0;
        _imp->renderFinished = false;
    }

    return startTask(args);
}

void
OutputSchedulerThread::renderFromCurrentFrame(bool enableRenderStats,
                                              const std::vector<ViewIdx>& viewsToRender,
                                              RenderDirectionEnum timelineDirection,
                                              bool isPlaybackRestart,
                                              U64 playbackStartCount)
{
    {
        QMutexLocker k(&_imp->lastRunArgsMutex);
        _imp->lastPlaybackRenderDirection = timelineDirection;
        _imp->lastPlaybackViewsToRender = viewsToRender;
    }
    int firstFrame, lastFrame;

    getFrameRangeToRender(firstFrame, lastFrame);

    // startRender() starts from the timeline's frame, moved into the range (#2856)
    OutputSchedulerThreadStartArgsPtr args = std::make_shared<OutputSchedulerThreadStartArgs>(false, enableRenderStats, firstFrame, lastFrame, 1, viewsToRender, timelineDirection);
    args->isPlaybackRestart = isPlaybackRestart;
    args->playbackStartCount = playbackStartCount;
    startTask(args);
}

void
OutputSchedulerThread::notifyRenderFailure(const std::string& errorMessage)
{
    ///Handle failure: for viewers we make it black and don't display the error message which is irrelevant
    handleRenderFailure(errorMessage);

    ///Abort all ongoing rendering.
    // Don't wait for the abort to complete: this runs on this scheduler thread, on one of its render threads
    // (which stopRender() waits for) or on the main thread while this thread waits in requestExecutionOnMainThread(),
    // so the wait would never return (#1617).
    // Blocking renders (BlockingBackgroundRender) wait for the end of the render anyway.
    _imp->engine->abortRenderingNoRestart();
}

OutputSchedulerThreadStartArgsPtr
OutputSchedulerThread::getCurrentRunArgs() const
{
    return _imp->runArgs.lock();
}

FrameOrderRenderPtr
OutputSchedulerThread::getFrameOrderRender() const
{
    QMutexLocker k(&_imp->frameOrderRenderMutex);

    return _imp->frameOrderRender;
}

int
OutputSchedulerThread::getNRenderThreads() const
{
    QMutexLocker l(&_imp->renderThreadsMutex);

    return (int)_imp->renderThreads.size();
}

int
OutputSchedulerThread::getNActiveRenderThreads() const
{
    QMutexLocker l(&_imp->renderThreadsMutex);

    return _imp->getNActiveRenderThreads();
}

void
OutputSchedulerThread::stopRenderThreads(int nThreadsToStop)
{
    {
        ///First flag the number of threads to stop
        QMutexLocker l(&_imp->renderThreadsMutex);
        if (nThreadsToStop == 0) {
            _imp->renderThreadsStopping = true;
        }
        if (nThreadsToStop > 0) {
            // Keep at least one thread to render the remaining frames, even if several threads call
            // adjustNumberOfThreads() at the same time (#248)
            nThreadsToStop = std::min(nThreadsToStop, _imp->getNRenderThreadsNotQuitting() - 1);
            if (nThreadsToStop <= 0) {
                return;
            }
        }
        int i = 0;
        for (RenderThreads::iterator it = _imp->renderThreads.begin();
             it != _imp->renderThreads.end() && (i < nThreadsToStop || nThreadsToStop == 0); ++it) {
            if ( !it->thread->mustQuit() ) {
                it->thread->scheduleForRemoval();
                ++i;
            }
        }

        ///Clean-up remaining zombie threads that are no longer useful
        _imp->removeAllQuitRenderThreads();
    }


    ///Wake-up all threads to make sure that they are notified that they must quit
    {
        QMutexLocker framesLocker(&_imp->framesToRenderMutex);
        _imp->framesToRenderNotEmptyCond.wakeAll();
    }

}

RenderEngine*
OutputSchedulerThread::getEngine() const
{
    return _imp->engine;
}

bool
OutputSchedulerThread::runCallbackWithVariables(const QString& callback)
{
    if ( callback.isEmpty() ) {
        return true;
    }
    OutputEffectInstancePtr effect = _imp->outputEffect.lock();
    NodePtr node = effect ? effect->getNode() : NodePtr();
    if ( !node || !node->isActivated() ) {
        // the output node was deleted during the render: its Python variable is gone, and its render stops (#2524)
        _imp->engine->abortRenderingNoRestart();

        return false;
    }

    std::string err, output;
    // a deletion that the callback queues (Effect.destroyLater()) waits until it returns
    const Node::RenderCallbackScope callbackRuns(node);
    if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(callback.toStdString(), &err, &output) ) {
        // the node may have been deleted while the callback started: Node::deactivate() deletes its Python variable
        // after it marks it as deactivated, and notifyCallbackFailure() then aborts the render quietly
        if ( node->isActivated() ) {
            effect->getApp()->appendPlainTextToScriptEditor("Failed to run callback: " + err);
        }
        throw std::runtime_error(err);
    } else if ( !output.empty() ) {
        effect->getApp()->appendPlainTextToScriptEditor(output);
    }

    return true;
}

void
OutputSchedulerThread::notifyCallbackFailure(const std::string& errorMessage)
{
    OutputEffectInstancePtr effect = _imp->outputEffect.lock();
    NodePtr node = effect ? effect->getNode() : NodePtr();

    if ( !node || !node->isActivated() ) {
        // deleted during the render (#2524)
        _imp->engine->abortRenderingNoRestart();

        return;
    }
    notifyRenderFailure(errorMessage);
}

////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////
//////////////////////// RenderThreadTask ////////////

struct RenderThreadTaskPrivate
{
    OutputSchedulerThread* scheduler;
    OutputEffectInstanceWPtr output;

    QMutex mustQuitMutex;
    bool mustQuit;
    bool hasQuit;
    QMutex runningMutex;
    bool running;


    RenderThreadTaskPrivate(const OutputEffectInstancePtr& output,
                            OutputSchedulerThread* scheduler
                            )
        : scheduler(scheduler)
        , output(output)
        , mustQuitMutex()
        , mustQuit(false)
        , hasQuit(false)
        , runningMutex()
        , running(false)
    {
    }
};


RenderThreadTask::RenderThreadTask(const OutputEffectInstancePtr& output,
                                   OutputSchedulerThread* scheduler)
    : QThread()
    , AbortableThread(this)
    , _imp( new RenderThreadTaskPrivate(output, scheduler) )
{
    setThreadName("Parallel render thread");
}

RenderThreadTask::~RenderThreadTask()
{
}

void
RenderThreadTask::run()
{
#ifdef DEBUG
    boost_adaptbx::floating_point::exception_trapping trap(boost_adaptbx::floating_point::exception_trapping::division_by_zero |
                                                           boost_adaptbx::floating_point::exception_trapping::invalid |
                                                           boost_adaptbx::floating_point::exception_trapping::overflow);
#endif
    notifyIsRunning(true);

    for (;; ) {
        int time;
        bool enableRenderStats;
        std::vector<ViewIdx> viewsToRender;
        if ( !_imp->scheduler->pickFrameToRender(this, &time, &enableRenderStats, &viewsToRender) ) {
            // This thread must quit
            break;
        }
        // The frame was removed from the frames to render: render it, even if this thread was told
        // to quit meanwhile, else the render would never finish (#248). Unless the render is aborted.
        if ( mustQuit() && _imp->scheduler->isBeingAborted() ) {
            break;
        }

        renderFrame(time, viewsToRender, enableRenderStats);

        appPTR->getAppTLS()->cleanupTLSForThread();

        if ( mustQuit() ) {
            break;
        }
    }

    {
        QMutexLocker l(&_imp->mustQuitMutex);
        _imp->hasQuit = true;
    }
    notifyIsRunning(false);
    _imp->scheduler->notifyThreadAboutToQuit(this);
}

bool
RenderThreadTask::hasQuit() const
{
    QMutexLocker l(&_imp->mustQuitMutex);

    return _imp->hasQuit;
}

void
RenderThreadTask::scheduleForRemoval()
{
    QMutexLocker l(&_imp->mustQuitMutex);

    assert(!_imp->mustQuit);
    _imp->mustQuit = true;
}

bool
RenderThreadTask::mustQuit() const
{
    QMutexLocker l(&_imp->mustQuitMutex);

    return _imp->mustQuit;
}

void
RenderThreadTask::notifyIsRunning(bool running)
{
    {
        QMutexLocker l(&_imp->runningMutex);
        if (_imp->running == running) {
            return;
        }
        _imp->running = running;
    }

    appPTR->fetchAndAddNRunningThreads(running ? 1 : -1);
}

////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////
//////////////////////// DefaultScheduler ////////////


DefaultScheduler::DefaultScheduler(RenderEngine* engine,
                                   const OutputEffectInstancePtr& effect)
    : OutputSchedulerThread(engine, effect, eProcessFrameBySchedulerThread)
    , _effect(effect)
    , _currentTimeMutex()
    , _currentTime(0)
{
    engine->setPlaybackMode(ePlaybackModeOnce);
}

DefaultScheduler::~DefaultScheduler()
{
    stopThreadsBeforeDestruction();
}

class DefaultRenderFrameRunnable
    : public RenderThreadTask
{
public:


    DefaultRenderFrameRunnable(const OutputEffectInstancePtr& writer,
                               OutputSchedulerThread* scheduler)
        : RenderThreadTask(writer, scheduler)
    {
    }

    virtual ~DefaultRenderFrameRunnable()
    {
    }

private:


    virtual void renderFrame(int time,
                             const std::vector<ViewIdx>& viewsToRender,
                             bool enableRenderStats)
    {
        OutputEffectInstancePtr output = _imp->output.lock();

        if (!output) {
            _imp->scheduler->notifyRenderFailure("");

            return;
        }

        AbortableThread* isAbortableThread = dynamic_cast<AbortableThread*>( QThread::currentThread() );

        ///Even if enableRenderStats is false, we at least profile the time spent rendering the frame when rendering with a Write node.
        ///Though we don't enable render stats for sequential renders (e.g: WriteFFMPEG) since this is 1 file.
        RenderStatsPtr stats = std::make_shared<RenderStats>(enableRenderStats);
        NodePtr outputNode = output->getNode();
        bool nameOnly = false;
        std::string cb = outputNode->getBeforeFrameRenderCallback(&nameOnly);
        if ( !cb.empty() ) {
            const std::string signatureError = renderCallbackSignatureError( cb, nameOnly, "beforeFrameRendered", "before frame render", {"frame", "thisNode", "app"} );
            if ( !signatureError.empty() ) {
                // the frame is not rendered: fail the render, as when the callback raises. It used to wait forever
                // for that frame (#817)
                _imp->scheduler->notifyRenderFailure(signatureError);

                return;
            }

            std::stringstream ss;
            std::string appStr = outputNode->getApp()->getAppIDString();
            std::string outputNodeName = appStr + "." + outputNode->getFullyQualifiedName();
            ss << cb << "(" << time << ", " << outputNodeName << ", " << appStr << ")";
            std::string script = ss.str();
            try {
                if ( !_imp->scheduler->runCallbackWithVariables( QString::fromUtf8( script.c_str() ) ) ) {
                    return;
                }
            } catch (const std::exception &e) {
                _imp->scheduler->notifyCallbackFailure( e.what() );

                return;
            }
        }

        try {
            // the render scale of the render (App.render(), NatronRenderer --render-scale), 1 by default. The run
            // arguments that pickFrameToRender() read for this frame: they change only after stopRender() has waited
            // for the render threads to quit
            const OutputSchedulerThreadStartArgsPtr runArgs = _imp->scheduler->getCurrentRunArgs();
            assert(runArgs);
            const unsigned int mipmapLevel = runArgs->mipMapLevel;
            const RenderScale scale = RenderScale::fromMipmapLevel(mipmapLevel);
            RectD rod;
            bool isProjectFormat;

            // Do not catch exceptions: if an exception occurs here it is probably fatal, since
            // it comes from Natron itself. All exceptions from plugins are already caught
            // by the HostSupport library.
            const EffectInstancePtr activeInputToRender = diskRenderWriter(output);
            WriteNode* isWriteNode = dynamic_cast<WriteNode*>( output.get() );
            assert(activeInputToRender);
            NodePtr activeInputNode = activeInputToRender->getNode();
            U64 activeInputToRenderHash = isWriteNode ? isWriteNode->getHash() : activeInputToRender->getHash();
            const double par = activeInputToRender->getAspectRatio(-1);
            const bool isRenderDueToRenderInteraction = false;
            const bool isSequentialRender = true;

            for (std::size_t view = 0; view < viewsToRender.size(); ++view) {
                // Set the render args before computing the RoD and the components: they may read parameters whose
                // expressions read other nodes, which must be read at the frame of the render, not at the timeline's
                // frame (#1564)
                AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(true, 0);
                if (isAbortableThread) {
                    isAbortableThread->setAbortInfo(isRenderDueToRenderInteraction, abortInfo, activeInputToRender);
                }

                ParallelRenderArgsSetter frameRenderArgs(time,
                                                         viewsToRender[view],
                                                         isRenderDueToRenderInteraction,  // is this render due to user interaction ?
                                                         isSequentialRender,
                                                         abortInfo, //abortInfo
                                                         activeInputNode, // viewer requester
                                                         0, //texture index
                                                         output->getApp()->getTimeLine().get(),
                                                         NodePtr(),
                                                         false,
                                                         false,
                                                         stats,
                                                         _imp->scheduler->getFrameOrderRender(),
                                                         true /*isFrameRender*/ );

                StatusEnum stat = activeInputToRender->getRegionOfDefinition_public(activeInputToRenderHash, time, scale, viewsToRender[view], &rod, &isProjectFormat);
                if (stat == eStatusFailed) {
                    _imp->scheduler->notifyRenderFailure("Error caught while rendering");

                    return;
                }
                // the RoD action at that scale may have found that the writer renders only at scale 1
                const std::string scaleError = renderScaleError(*output, *activeInputToRender, mipmapLevel);
                if ( !scaleError.empty() ) {
                    _imp->scheduler->notifyRenderFailure(scaleError);

                    return;
                }
                std::list<ImagePlaneDesc> components;
                ImageBitDepthEnum imageDepth;

                //Use needed components to figure out what we need to render
                EffectInstance::ComponentsNeededMap neededComps;
                std::list<ImagePlaneDesc> passThroughPlanes;
                bool processAll = false;
                double ptTime = time;
                int ptView = viewsToRender[view];
                std::bitset<4> processChannels;
                int ptInput = -1;
                if (activeInputToRender->getComponentsNeededAndProduced_public(activeInputToRenderHash,time, viewsToRender[view], &neededComps, &passThroughPlanes, &processAll, &ptTime, &ptView, &processChannels, &ptInput) != eStatusOK) {
                    _imp->scheduler->notifyRenderFailure("Error caught while rendering");

                    return;
                }


                //Retrieve bitdepth only
                imageDepth = activeInputToRender->getBitDepth(-1);
                components.clear();

                EffectInstance::ComponentsNeededMap::iterator foundOutput = neededComps.find(-1);
                if ( foundOutput != neededComps.end() ) {
                    for (std::list<ImagePlaneDesc>::const_iterator it2 = foundOutput->second.begin(); it2 != foundOutput->second.end(); ++it2) {
                        components.push_back(*it2);
                    }
                }
                const RectI renderWindow = rod.toPixelEnclosing(scale, par);

                {
                    FrameRequestMap request;
                    stat = EffectInstance::computeRequestPass(time, viewsToRender[view], mipmapLevel, rod, activeInputNode, request);
                    if (stat == eStatusFailed) {
                        _imp->scheduler->notifyRenderFailure("Error caught while rendering");

                        return;
                    }
                    frameRenderArgs.updateNodesRequest(request);
                }
                RenderingFlagSetter flagIsRendering( activeInputToRender->getNode() );
                std::map<ImagePlaneDesc, ImagePtr> planes;
                std::unique_ptr<EffectInstance::RenderRoIArgs> renderArgs( new EffectInstance::RenderRoIArgs(time, //< the time at which to render
                                                                                                               scale, //< the scale at which to render
                                                                                                               mipmapLevel, //< the mipmap level (redundant with the scale)
                                                                                                               viewsToRender[view], //< the view to render
                                                                                                               false,
                                                                                                               renderWindow, //< the region of interest (in pixel coordinates)
                                                                                                               rod, // < any precomputed rod ? in canonical coordinates
                                                                                                               components,
                                                                                                               imageDepth,
                                                                                                               false,
                                                                                                               activeInputToRender.get(),
                                                                                                               eStorageModeRAM,
                                                                                                               time) );
                EffectInstance::RenderRoIRetCode retCode;
                retCode = activeInputToRender->renderRoI(*renderArgs, &planes);
                if (retCode != EffectInstance::eRenderRoIRetCodeOk) {
                    if (retCode == EffectInstance::eRenderRoIRetCodeAborted) {
                        _imp->scheduler->notifyRenderFailure("Render aborted");
                    } else {
                        _imp->scheduler->notifyRenderFailure("Error caught while rendering");
                    }

                    return;
                }

                ///If we need sequential rendering, pass the image to the output scheduler that will ensure the sequential ordering
                /*if (!renderDirectly) {
                    for (std::map<ImagePlaneDesc,ImagePtr>::iterator it = planes.begin(); it != planes.end(); ++it) {
                        _imp->scheduler->appendToBuffer(time, viewsToRender[view], stats, std::dynamic_pointer_cast<BufferableObject>(it->second));
                    }
                   } else {*/
                _imp->scheduler->notifyFrameRendered(time, viewsToRender[view], viewsToRender, stats, eSchedulingPolicyFFA);
                //}
            }
        } catch (const std::exception& e) {
            _imp->scheduler->notifyRenderFailure( std::string("Error while rendering: ") + e.what() );
        }
    } // renderFrame
};

RenderThreadTask*
DefaultScheduler::createRunnable()
{
    return new DefaultRenderFrameRunnable(_effect.lock(), this);
}

/**
 * @brief Called whenever there are images available to process in the buffer.
 * Once processed, the frame will be removed from the buffer.
 *
 * According to the ProcessFrameModeEnum given to the scheduler this function will be called either by the scheduler thread (this)
 * or by the application's main-thread (typically to do OpenGL rendering).
 **/
void
DefaultScheduler::processFrame(const BufferedFrames& frames)
{
    assert( !frames.empty() );
    //Only consider the first frame, we shouldn't have multiple view here anyway.
    const BufferedFrame& frame = frames.front();

    OutputEffectInstancePtr effect = _effect.lock();
    U64 hash = effect->getHash();
    bool isProjectFormat;
    std::list<ImagePlaneDesc> components;

    {
        ImagePlaneDesc metadataPlane, metadataPairedPlane;
        effect->getMetadataComponents(-1, &metadataPlane, &metadataPairedPlane);
        if (metadataPlane.getNumComponents() > 0) {
            components.push_back(metadataPlane);
        }
    }

    ImageBitDepthEnum imageDepth = effect->getBitDepth(-1);
    const double par = effect->getAspectRatio(-1);
    const bool isRenderDueToRenderInteraction = false;
    const bool isSequentialRender = true;
    const OutputSchedulerThreadStartArgsPtr runArgs = getCurrentRunArgs();
    assert(runArgs);
    const unsigned int mipmapLevel = runArgs->mipMapLevel;

    for (BufferedFrames::const_iterator it = frames.begin(); it != frames.end(); ++it) {
        AbortableRenderInfoPtr abortInfo = AbortableRenderInfo::create(true, 0);

        setAbortInfo(isRenderDueToRenderInteraction, abortInfo, effect);

        ParallelRenderArgsSetter frameRenderArgs(it->time,
                                                 it->view,
                                                 isRenderDueToRenderInteraction,  // is this render due to user interaction ?
                                                 isSequentialRender, // is this sequential ?
                                                 abortInfo, //abortInfo
                                                 effect->getNode(), //tree root
                                                 0, //texture index
                                                 effect->getApp()->getTimeLine().get(),
                                                 NodePtr(),
                                                 false,
                                                 false,
                                                 it->stats,
                                                 FrameOrderRenderPtr(),
                                                 true /*isFrameRender*/);
        RectD rod;
        // the render scale of the render (App.render(), NatronRenderer --render-scale)
        const RenderScale scale = RenderScale::fromMipmapLevel(mipmapLevel);
        ignore_result( effect->getRegionOfDefinition_public(hash, it->time, scale, it->view, &rod, &isProjectFormat) );
        const RectI roi = rod.toPixelEnclosing(mipmapLevel, par);


        RenderingFlagSetter flagIsRendering( effect->getNode() );
        ImagePtr inputImage = std::dynamic_pointer_cast<Image>(it->frame);
        assert(inputImage);

        EffectInstance::InputImagesMap inputImages;
        inputImages[0].push_back(inputImage);
        std::unique_ptr<EffectInstance::RenderRoIArgs> renderArgs( new EffectInstance::RenderRoIArgs(frame.time,
                                                                                                       scale, mipmapLevel,
                                                                                                       it->view,
                                                                                                       true, // for writers, always by-pass cache for the write node only @see renderRoiInternal
                                                                                                       roi,
                                                                                                       rod,
                                                                                                       components,
                                                                                                       imageDepth,
                                                                                                       false,
                                                                                                       effect.get(),
                                                                                                       eStorageModeRAM,
                                                                                                       frame.time,
                                                                                                       inputImages) );
        try {
            std::map<ImagePlaneDesc, ImagePtr> planes;
            EffectInstance::RenderRoIRetCode retCode;
            retCode = effect->renderRoI(*renderArgs, &planes);
            if (retCode != EffectInstance::eRenderRoIRetCodeOk) {
                notifyRenderFailure("");
            }
        } catch (const std::exception& e) {
            notifyRenderFailure( e.what() );
        }
    }
} // DefaultScheduler::processFrame

void
DefaultScheduler::timelineStepOne(RenderDirectionEnum direction)
{
    QMutexLocker k(&_currentTimeMutex);

    if (direction == eRenderDirectionForward) {
        ++_currentTime;
    } else {
        --_currentTime;
    }
}

void
DefaultScheduler::timelineGoTo(int time)
{
    QMutexLocker k(&_currentTimeMutex);

    _currentTime =  time;
}

int
DefaultScheduler::timelineGetTime() const
{
    QMutexLocker k(&_currentTimeMutex);

    return _currentTime;
}

void
DefaultScheduler::getFrameRangeToRender(int& first,
                                        int& last) const
{
    OutputSchedulerThreadStartArgsPtr args = getCurrentRunArgs();

    first = args->firstFrame;
    last = args->lastFrame;
}

void
DefaultScheduler::handleRenderFailure(const std::string& errorMessage)
{
    std::string message = errorMessage;
    if ( message.empty() ) {
        OutputEffectInstancePtr effect = _effect.lock();
        message = "Error while rendering" + ( effect ? ": " + effect->getNode()->getScriptName_mt_safe() : std::string() );
    }
    if ( appPTR->isBackground() ) {
        std::cerr << message << std::endl;
        // the exit status of the process tells whether the writers succeeded
        appPTR->setBackgroundRenderFailed();
    }
    // the Progress panel shows why the render failed (#817)
    getEngine()->s_renderFailed( QString::fromUtf8( message.c_str() ) );
}

// true if node can only be rendered sequentially or is downstream of such a node; such nodes are added to affected.
// visited memoizes the result for each node (the graph may have diamonds).
static bool
findSequentialOnlyNodesUpstream(const NodePtr& node,
                                std::map<const Node*, bool>& visited,
                                std::set<const Node*>& affected,
                                std::list<std::string>& sequentialNodeNames)
{
    std::map<const Node*, bool>::const_iterator found = visited.find( node.get() );
    if ( found != visited.end() ) {
        return found->second;
    }
    visited[node.get()] = false; // (cycles are not allowed, but don't loop if there is one)
    // A disabled node is not rendered: it is the identity of an input
    bool isAffected = false;
    EffectInstancePtr effect = node->getEffectInstance();
    if ( effect && !node->isNodeDisabled() && (effect->getSequentialPreference() == eSequentialPreferenceOnlySequential) ) {
        isAffected = true;
        sequentialNodeNames.push_back( node->getScriptName_mt_safe() );
    }
    // The inputs that are not rendered (e.g. the inputs of a Switch that are not selected) are not excluded: that
    // would need the RoI and identity actions at each frame of the render.
    int nInputs = node->getNInputs();
    for (int i = 0; i < nInputs; ++i) {
        NodePtr input = node->getInput(i);
        if ( input && input->isActivated() && findSequentialOnlyNodesUpstream(input, visited, affected, sequentialNodeNames) ) {
            isAffected = true;
        }
    }
    visited[node.get()] = isAffected;
    if (isAffected) {
        affected.insert( node.get() );
    }

    return isAffected;
}

// Adds to names, once each, node and the nodes upstream of it (through the inputs that Node::getInput() follows, into
// groups) that are not disabled and whose plug-in rendered unlicensed (Node::setRenderedUnlicensed()), as "Script name
// (Plug-in label)"; the reader of a Read node and the writer of a Write node count as theirs. Every input is followed,
// rendered or not (e.g. the inputs of a Switch that are not selected): the warning says "may". visited: the nodes seen
// (the graph may have diamonds).
static void
findUnlicensedNodesUpstream(const NodePtr& node,
                            std::set<const Node*>& visited,
                            QStringList& names)
{
    if ( !node || !visited.insert( node.get() ).second ) {
        return;
    }
    const NodePtr embedded = node->getEmbeddedPluginNode();
    const NodePtr rendered = embedded ? embedded : node;
    // a disabled node is not rendered (it is the identity of an input, as in findSequentialOnlyNodesUpstream()): its
    // inputs are
    if ( !node->isNodeDisabled() && ( node->hasRenderedUnlicensed() || rendered->hasRenderedUnlicensed() ) ) {
        names.push_back( QString::fromUtf8( node->getFullyQualifiedName().c_str() ) + QString::fromUtf8(" (") +
                         QString::fromUtf8( rendered->getPluginLabel().c_str() ) + QLatin1Char(')') );
    }
    const int nInputs = node->getNInputs();
    for (int i = 0; i < nInputs; ++i) {
        NodePtr input = node->getInput(i);
        if ( input && input->isActivated() ) {
            findUnlicensedNodesUpstream(input, visited, names);
        }
    }
}

FrameOrderRenderPtr
DefaultScheduler::createFrameOrderRender() const
{
    // A node that "needs to be sequentially rendered to be correct" (kOfxImageEffectInstancePropSequentialRender=1,
    // e.g. a particle system or a temporal denoiser) must be rendered "on a single computer over it's entire frame
    // range, from first to last", so the render on disk renders one frame at a time, in frame order. The Writer
    // itself is not concerned: a sequential Writer such as WriteFFmpeg puts the frames in order itself, while the
    // nodes upstream render frames in parallel.
    OutputEffectInstancePtr effect = _effect.lock();
    if (!effect) {
        return FrameOrderRenderPtr();
    }
    NodePtr outputNode = effect->getNode();
    WriteNode* isWriteNode = dynamic_cast<WriteNode*>( effect.get() );
    if (isWriteNode) {
        NodePtr embeddedWriter = isWriteNode->getEmbeddedWriter();
        if (embeddedWriter) {
            outputNode = embeddedWriter;
        }
    }
    if (!outputNode) {
        return FrameOrderRenderPtr();
    }
    std::map<const Node*, bool> visited;
    std::set<const Node*> affected;
    std::list<std::string> sequentialNodeNames;
    int nInputs = outputNode->getNInputs();
    for (int i = 0; i < nInputs; ++i) {
        NodePtr input = outputNode->getInput(i);
        if (input && input->isActivated()) {
            findSequentialOnlyNodesUpstream(input, visited, affected, sequentialNodeNames);
        }
    }
    if ( affected.empty() ) {
        return FrameOrderRenderPtr();
    }
    // the output node is downstream too (its cache lookup is skipped anyway if it is a Writer)
    affected.insert( outputNode.get() );
    if ( effect->getNode() != outputNode ) {
        affected.insert( effect->getNode().get() );
    }
    QStringList names;
    for (std::list<std::string>::const_iterator it = sequentialNodeNames.begin(); it != sequentialNodeNames.end(); ++it) {
        names.push_back( QString::fromUtf8( it->c_str() ) );
    }
    qDebug() << effect->getScriptName_mt_safe().c_str() << ": rendering one frame at a time, in frame order, because"
             << names.join( QString::fromUtf8(", ") ) << "must be rendered sequentially";

    return std::make_shared<FrameOrderRender>(affected);
}

SchedulingPolicyEnum
DefaultScheduler::getSchedulingPolicy() const
{
    /*SequentialPreferenceEnum sequentiallity = _effect.lock()->getSequentialPreference();
       if (sequentiallity == eSequentialPreferenceNotSequential) {*/
    return eSchedulingPolicyFFA;
    /*} else {
        return eSchedulingPolicyOrdered;
       }*/
}

bool
DefaultScheduler::aboutToStartRender()
{
    OutputSchedulerThreadStartArgsPtr args = getCurrentRunArgs();
    OutputEffectInstancePtr effect = _effect.lock();

    // before this render can post a message on the node
    clearUnlicensedWarning();

    {
        QMutexLocker k(&_currentTimeMutex);
        if (args->pushTimelineDirection == eRenderDirectionForward) {
            _currentTime  = args->firstFrame;
        } else {
            _currentTime  = args->lastFrame;
        }
    }
    bool isBackGround = appPTR->isBackground();

    if (!isBackGround) {
        effect->setKnobsFrozen(true);
    } else {
        QString longText = QString::fromUtf8( effect->getScriptName_mt_safe().c_str() ) + tr(" ==> Rendering started");
        appPTR->writeToOutputPipe(longText, QString::fromUtf8(kRenderingStartedShort), true);
    }

    // Activate the internal writer node for a write node
    WriteNode* isWriter = dynamic_cast<WriteNode*>( effect.get() );
    if (isWriter) {
        isWriter->onSequenceRenderStarted();
    }

    // a writer that renders only at scale 1, or that has no Proxy File or no Proxy Scale, fails a render at another
    // scale before it starts (a movie writer would fail to begin the sequence; a writer without a Proxy File would
    // write the reduced frames over its File)
    const std::string scaleError = renderScaleError(*effect, *diskRenderWriter(effect), args->mipMapLevel);
    if ( !scaleError.empty() ) {
        notifyRenderFailure(scaleError);

        return false;
    }

    bool nameOnly = false;
    std::string cb = effect->getNode()->getBeforeRenderCallback(&nameOnly);
    if ( !cb.empty() ) {
        const std::string signatureError = renderCallbackSignatureError( cb, nameOnly, "beforeRender", "beforeRender", {"thisNode", "app"} );
        if ( !signatureError.empty() ) {
            // a failed callback fails the render, as when it raises, and as the per-frame callbacks (#2094, #817)
            effect->getApp()->appendPlainTextToScriptEditor(signatureError);
            notifyRenderFailure(signatureError);

            return false;
        }

        std::stringstream ss;
        std::string appStr = effect->getApp()->getAppIDString();
        std::string outputNodeName = appStr + "." + effect->getNode()->getFullyQualifiedName();
        ss << cb << "(" << outputNodeName << ", " << appStr << ")";
        std::string script = ss.str();
        try {
            if ( !runCallbackWithVariables( QString::fromUtf8( script.c_str() ) ) ) {
                return false;
            }
        } catch (const std::exception &e) {
            notifyCallbackFailure( e.what() );

            return false;
        }
    }

    // from now on, the values set on the node (e.g. by a render callback) are set when the render ends, after the
    // values that the beforeRender callback set
    effect->setDiskRenderInProgress(true);

    return true;
} // DefaultScheduler::aboutToStartRender

void
DefaultScheduler::warnIfUnlicensedPluginsRendered()
{
    // Once per render to disk (a Write node or a DiskCache node, from the GUI, app.render() or NatronRenderer): the
    // nodes upstream whose plug-in returned kOfxStatUnlicensed from a render action, which Natron calls with
    // kOfxImageEffectPropBehaviourWhenUnlicensed set to kOfxUnlicensedContinue: they rendered, "typically watermarked
    // or a placeholder" (ofxImageEffect.h, OFX after 1.5.1). Also for an aborted render, whose first frames were
    // written. It goes to the error log, which prints it on stderr in background mode (NatronRenderer, and the render
    // process of "Render in a separate process", whose stderr is in its process log); in the GUI, it is also the
    // persistent warning of the output node, unless the render left another message there (the reason of a failure),
    // until the next render to disk of the node starts (clearUnlicensedWarning()).
    OutputEffectInstancePtr effect = _effect.lock();
    if (!effect) {
        return;
    }
    const NodePtr output = effect->getNode();
    std::set<const Node*> visited;
    QStringList names;
    findUnlicensedNodesUpstream(output, visited, names);
    if ( names.isEmpty() ) {
        return;
    }
    const QString warning = tr("These plug-ins are not licensed: %1. The rendered frames may be degraded or watermarked.")
                            .arg( names.join( QString::fromUtf8(", ") ) );
    appPTR->writeToErrorLog_mt_safe( QString::fromUtf8( output->getFullyQualifiedName().c_str() ), QDateTime::currentDateTime(), warning );
    // (in background mode, a persistent message is only printed: the log entry was)
    if ( !appPTR->isBackground() && ( !output->hasAnyPersistentMessage() || hasUnlicensedWarning(*output) ) ) {
        output->setPersistentMessage( eMessageTypeWarning, warning.toStdString() );
        _unlicensedWarning = warning;
    }
}

bool
DefaultScheduler::hasUnlicensedWarning(const Node& output) const
{
    if ( _unlicensedWarning.isEmpty() ) {
        return false;
    }
    QString message;
    int type = eMessageTypeInfo;
    output.getPersistentMessage(&message, &type, false);

    return (type == eMessageTypeWarning) && (message == _unlicensedWarning);
}

void
DefaultScheduler::clearUnlicensedWarning()
{
    // the warning of the last render, unless another message replaced it since: while it is there, the encoder of a
    // Write node would post no message of its own (it posts one only when the node has none)
    OutputEffectInstancePtr effect = _effect.lock();
    const NodePtr output = effect ? effect->getNode() : NodePtr();
    if ( output && hasUnlicensedWarning(*output) ) {
        output->clearPersistentMessage(false);
    }
    _unlicensedWarning.clear();
}

void
DefaultScheduler::onRenderStopped(bool aborted)
{
    OutputEffectInstancePtr effect = _effect.lock();
    bool isBackGround = appPTR->isBackground();

    if (!isBackGround) {
        effect->setKnobsFrozen(false);
    }

    {
        QString longText = QString::fromUtf8( effect->getScriptName_mt_safe().c_str() ) + tr(" ==> Rendering finished");
        appPTR->writeToOutputPipe(longText, QString::fromUtf8(kRenderingFinishedStringShort), true);
    }

    warnIfUnlicensedPluginsRendered();

    // The values that afterRender sets are held too, after those set during the render, so they win (endRender())
    bool nameOnly = false;
    std::string cb = effect->getNode()->getAfterRenderCallback(&nameOnly);
    if ( !cb.empty() ) {
        const std::string signatureError = renderCallbackSignatureError( cb, nameOnly, "afterRender", "after render", {"aborted", "thisNode", "app"} );
        if ( !signatureError.empty() ) {
            // the frames are written, but the render fails, as with the other render callbacks (the exit status of
            // NatronRenderer, the Progress panel)
            effect->getApp()->appendPlainTextToScriptEditor(signatureError);
            handleRenderFailure(signatureError);

            return;
        }

        std::stringstream ss;
        std::string appStr = effect->getApp()->getAppIDString();
        std::string outputNodeName = appStr + "." + effect->getNode()->getFullyQualifiedName();
        ss << cb << "(";
        if (aborted) {
            ss << "True, ";
        } else {
            ss << "False, ";
        }
        ss << outputNodeName << ", " << appStr << ")";
        std::string script = ss.str();
        try {
            ignore_result( runCallbackWithVariables( QString::fromUtf8( script.c_str() ) ) );
        } catch (const std::exception& e) {
            // the render is finished: nothing to abort (notifyCallbackFailure() would), but it fails, unless the node
            // was deleted during the render
            if ( effect->getNode()->isActivated() ) {
                handleRenderFailure( e.what() );
            }
        } catch (...) {
            // not a std::exception: stopRender() goes on, to signal the end of the render
            if ( effect->getNode()->isActivated() ) {
                handleRenderFailure("Error while rendering: the afterRender callback failed");
            }
        }
    }
} // DefaultScheduler::onRenderStopped

void
DefaultScheduler::endRender()
{
    OutputEffectInstancePtr effect = _effect.lock();
    if (!effect) {
        return;
    }
    // The next render of the node waits (takeFinishedRender()). When no value was held during the render, this thread
    // ends the render to disk and starts it (launchRenderIfNothingHeld()). Otherwise onRenderEnded(), posted to the
    // effect (dropped if it is deleted first), ends the render to disk on the main thread, sets the values held during
    // it, and starts that next render. By the event loop, or by a blocking render
    // (AppInstancePrivate::renderBlockingOnMainThread(), which runs none), which returns once it has run it: the
    // controller is notified after the post.
    unsigned serial = 0;
    BlockingBackgroundRender* const controller = effect->takeFinishedRender(&serial);
    OutputEffectInstance* const output = effect.get();
    effect->postToMainThread([output, serial] {
        output->onRenderEnded(serial);
    });
    if (gTestDelayUs > 0) {
        // test hook: the main thread runs onRenderEnded() before this thread looks for held values, and before the
        // blocking render is notified
        QThread::usleep( (unsigned long)gTestDelayUs );
    }
    effect->launchRenderIfNothingHeld(serial);
    if (controller) {
        controller->notifyFinished();
    }
}

////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////
//////////////////////// ViewerDisplayScheduler ////////////


ViewerDisplayScheduler::ViewerDisplayScheduler(RenderEngine* engine,
                                               const ViewerInstancePtr& viewer)
    : OutputSchedulerThread(engine, viewer, eProcessFrameByMainThread) //< OpenGL rendering is done on the main-thread
    , _viewer(viewer)
{
}

ViewerDisplayScheduler::~ViewerDisplayScheduler()
{
    stopThreadsBeforeDestruction();
}

/**
 * @brief Called whenever there are images available to process in the buffer.
 * Once processed, the frame will be removed from the buffer.
 *
 * According to the ProcessFrameModeEnum given to the scheduler this function will be called either by the scheduler thread (this)
 * or by the application's main-thread (typically to do OpenGL rendering).
 **/
void
ViewerDisplayScheduler::processFrame(const BufferedFrames& frames)
{
    ViewerInstancePtr viewer = _viewer.lock();

    if (!viewer) {
        return;
    }
    if ( !frames.empty() ) {
        viewer->aboutToUpdateTextures();
    }
    if ( !frames.empty() ) {
        for (BufferedFrames::const_iterator it = frames.begin(); it != frames.end(); ++it) {
            UpdateViewerParamsPtr params = std::dynamic_pointer_cast<UpdateViewerParams>(it->frame);
            assert(params);
            viewer->updateViewer(params);
        }
        viewer->redrawViewerNow();
    } else {
        viewer->redrawViewer();
    }
}

void
ViewerDisplayScheduler::timelineStepOne(RenderDirectionEnum direction)
{
    ViewerInstancePtr viewer = _viewer.lock();

    if (direction == eRenderDirectionForward) {
        viewer->getTimeline()->incrementCurrentFrame();
    } else {
        viewer->getTimeline()->decrementCurrentFrame();
    }
}

void
ViewerDisplayScheduler::timelineGoTo(int time)
{
    ViewerInstancePtr viewer = _viewer.lock();

    if (!viewer) {
        return;
    }
    // the playing viewer is the one using the timeline: the timeline change does not make it render the current frame
    // again (Gui::renderViewersAndRefreshKnobsAfterTimelineTimeChange()), which would restart the playback at every
    // frame after a seek that made no viewer the one using the timeline (e.g. Previous Keyframe)
    viewer->getTimeline()->seekFrame(time, true, viewer.get(), eTimelineChangeReasonPlaybackSeek);
}

int
ViewerDisplayScheduler::timelineGetTime() const
{
    return _viewer.lock()->getTimeline()->currentFrame();
}

void
ViewerDisplayScheduler::getFrameRangeToRender(int &first,
                                              int &last) const
{
    ViewerInstancePtr viewer = _viewer.lock();
    ViewerInstance* leadViewer = viewer->getApp()->getLastViewerUsingTimeline();
    ViewerInstance* v = leadViewer ? leadViewer : viewer.get();

    assert(v);
    v->getTimelineBounds(&first, &last);
}

class ViewerRenderFrameRunnable
    : public RenderThreadTask
{
    ViewerInstanceWPtr _viewer;

public:

    ViewerRenderFrameRunnable(const ViewerInstancePtr& viewer,
                              OutputSchedulerThread* scheduler)
        : RenderThreadTask(viewer, scheduler)
        , _viewer(viewer)
    {
    }

    virtual ~ViewerRenderFrameRunnable()
    {
    }

private:

    virtual void renderFrame(int time,
                             const std::vector<ViewIdx>& viewsToRender,
                             bool enableRenderStats)
    {
        RenderStatsPtr stats;

        if (enableRenderStats) {
            stats = std::make_shared<RenderStats>(enableRenderStats);
        }
        ///The viewer always uses the scheduler thread to regulate the output rate, @see ViewerInstance::renderViewer_internal
        ///it calls appendToBuffer by itself
        ViewerInstance::ViewerRenderRetCode stat = ViewerInstance::eViewerRenderRetCodeRedraw;

        //Viewer can only render 1 view for now
        assert(viewsToRender.size() == 1);
        ViewIdx view = viewsToRender.front();
        ViewerInstancePtr viewer = _viewer.lock();
        U64 viewerHash = viewer->getHash();
        ViewerArgsPtr args[2];
        ViewerInstance::ViewerRenderRetCode status[2] = {
            ViewerInstance::eViewerRenderRetCodeFail, ViewerInstance::eViewerRenderRetCodeFail
        };
        bool clearTexture[2] = { false, false };
        BufferableObjectPtrList toAppend;

        for (int i = 0; i < 2; ++i) {
            args[i] = std::make_shared<ViewerArgs>();
            status[i] = viewer->getRenderViewerArgsAndCheckCache_public( time, true, view, i, viewerHash, viewer->createRenderRequest(i, true), NodePtr(), stats, args[i].get() );
            clearTexture[i] = status[i] == ViewerInstance::eViewerRenderRetCodeFail || status[i] == ViewerInstance::eViewerRenderRetCodeBlack;
            if (status[i] == ViewerInstance::eViewerRenderRetCodeFail) {
                //Just clear the viewer, nothing to do
                args[i]->params.reset();
                args[i].reset();
            } else if (status[i] == ViewerInstance::eViewerRenderRetCodeBlack) {
                if (args[i]->params) {
                    args[i]->params->tiles.clear();
                    toAppend.push_back(args[i]->params);
                    args[i]->params.reset();
                }
                args[i].reset();
            }
        }

        if ( (status[0] == ViewerInstance::eViewerRenderRetCodeFail) && (status[1] == ViewerInstance::eViewerRenderRetCodeFail) ) {
            // Nothing to show at this frame (no input, or an input tree that can't render): clear the viewer, and
            // give the scheduler thread, which waits for this frame, a frame without tiles, so that the playback
            // goes on. Without it, the playback waited forever (#1652).
            viewer->disconnectViewer();
            UpdateViewerParamsPtr emptyFrame = std::make_shared<UpdateViewerParams>();
            emptyFrame->time = time;
            emptyFrame->view = view;
            emptyFrame->setUniqueID(0);
            _imp->scheduler->appendToBuffer(time, view, stats, emptyFrame);

            return;
        }

        if (clearTexture[0]) {
            viewer->disconnectTexture(0, status[0] == ViewerInstance::eViewerRenderRetCodeFail);
        }
        if (clearTexture[1]) {
            viewer->disconnectTexture(1, status[1] == ViewerInstance::eViewerRenderRetCodeFail);
        }

        if ( ( (status[0] == ViewerInstance::eViewerRenderRetCodeRedraw) && !args[0]->params->isViewerPaused ) &&
                    ( ( status[1] == ViewerInstance::eViewerRenderRetCodeRedraw) && !args[1]->params->isViewerPaused ) ) {
            return;
        } else {
            for (int i = 0; i < 2; ++i) {
                if (args[i] && args[i]->params) {
                    if ( ( (args[i]->params->nbCachedTile > 0) && ( args[i]->params->nbCachedTile == (int)args[i]->params->tiles.size() ) ) || args[i]->params->isViewerPaused ) {
                        toAppend.push_back(args[i]->params);
                        args[i].reset();
                    }
                }
            }
        }


        if ( ( args[0] && (status[0] != ViewerInstance::eViewerRenderRetCodeFail) ) || ( args[1] && (status[1] != ViewerInstance::eViewerRenderRetCodeFail) ) ) {
            try {
                stat = viewer->renderViewer(view, false, true, viewerHash, true, NodePtr(), true,  args, ViewerCurrentFrameRequestSchedulerStartArgsPtr(), stats);
            } catch (...) {
                stat = ViewerInstance::eViewerRenderRetCodeFail;
            }
        }
        if (stat == ViewerInstance::eViewerRenderRetCodeFail) {
            ///Don't report any error message otherwise we will flood the viewer with irrelevant messages such as
            ///"Render failed", instead we let the plug-in that failed post an error message which will be more helpful.
            _imp->scheduler->notifyRenderFailure( std::string() );
        } else {
            for (int i = 0; i < 2; ++i) {
                if (args[i] && args[i]->params) {
                    toAppend.push_back(args[i]->params);
                    args[i].reset();
                }
            }
        }
        _imp->scheduler->appendToBuffer(time, view, stats, toAppend);
    } // renderFrame
};


RenderThreadTask*
ViewerDisplayScheduler::createRunnable()
{
    return new ViewerRenderFrameRunnable(_viewer.lock(), this);
}

void
ViewerDisplayScheduler::handleRenderFailure(const std::string& /*errorMessage*/)
{
    _viewer.lock()->disconnectViewer();
}

void
ViewerDisplayScheduler::onRenderStopped(bool /*/aborted*/)
{
    ///Refresh all previews in the tree
    ViewerInstancePtr viewer = _viewer.lock();

    if (!viewer) {
        return;
    }
    viewer->getApp()->refreshAllPreviews();

    if ( !viewer->getApp() || viewer->getApp()->isGuiFrozen() ) {
        getEngine()->s_refreshAllKnobs();
    }
}

int
ViewerDisplayScheduler::getLastRenderedTime() const
{
    ViewerInstancePtr viewer = _viewer.lock();

    // without a viewer (a scheduler destroyed after it), timelineGoTo() does nothing
    return viewer ? viewer->getLastRenderedTime() : 0;
}

////////////////////////// RenderEngine

struct RenderEnginePrivate
{
    QMutex schedulerCreationLock;
    OutputSchedulerThread* scheduler;

    //If true then a current frame render can start playback, protected by canAutoRestartPlaybackMutex
    bool canAutoRestartPlayback;
    // the number of playback starts, restarts included (enablePlaybackAutoRestartAndNoteStart(),
    // noteRestartIfPlaybackAutoRestartEnabled()), protected by canAutoRestartPlaybackMutex
    U64 playbackStartCount;
    QMutex canAutoRestartPlaybackMutex; // protects canAutoRestartPlayback and playbackStartCount
    OutputEffectInstanceWPtr output;
    mutable QMutex pbModeMutex;
    PlaybackModeEnum pbMode;
    ViewerCurrentFrameRequestScheduler* currentFrameScheduler;

    // Only used on the main-thread
    std::unique_ptr<RenderEngineWatcher> engineWatcher;
    struct RefreshRequest
    {
        bool enableStats;
        bool enableAbort;
    };

    /*
       This queue tracks all calls made to renderCurrentFrame() and attempts to concatenate the calls
       once the event loop fires the signal currentFrameRenderRequestPosted()
       This is only accessed on the main thread
     */
    std::list<RefreshRequest> refreshQueue;

    RenderEnginePrivate(const OutputEffectInstancePtr& output)
        : schedulerCreationLock()
        , scheduler(0)
        , canAutoRestartPlayback(false)
        , playbackStartCount(0)
        , canAutoRestartPlaybackMutex()
        , output(output)
        , pbModeMutex()
        , pbMode(ePlaybackModeLoop)
        , currentFrameScheduler(0)
        , refreshQueue()
    {
    }
};

RenderEngine::RenderEngine(const OutputEffectInstancePtr& output)
    : _imp( new RenderEnginePrivate(output) )
{
    QObject::connect(this, SIGNAL(currentFrameRenderRequestPosted()), this, SLOT(onCurrentFrameRenderRequestPosted()), Qt::QueuedConnection);
}

RenderEngine::~RenderEngine()
{
    // stop the threads of both schedulers before deleting either: the current-frame renders read scheduler when they
    // check for abort (isSequentialRenderBeingAborted()), and the sequential threads read currentFrameScheduler when
    // they abort the renders of the engine (abortRenderingInternal()). The current-frame threads first: the
    // destructor of the sequential scheduler stops its own threads, which may still abort the stopped current-frame
    // scheduler, and nothing restarts it, since only the main thread, which runs this destructor, starts its renders.
    if (_imp->currentFrameScheduler) {
        _imp->currentFrameScheduler->stopThreadsBeforeDestruction();
    }
    delete _imp->scheduler;
    _imp->scheduler = 0;
    delete _imp->currentFrameScheduler;
    _imp->currentFrameScheduler = 0;
}

OutputSchedulerThread*
RenderEngine::createScheduler(const OutputEffectInstancePtr& effect)
{
    return new DefaultScheduler(this, effect);
}

OutputEffectInstancePtr
RenderEngine::getOutput() const
{
    return _imp->output.lock();
}

bool
RenderEngine::renderFrameRange(bool isBlocking,
                               bool enableRenderStats,
                               int firstFrame,
                               int lastFrame,
                               int frameStep,
                               const std::vector<ViewIdx>& viewsToRender,
                               RenderDirectionEnum forward,
                               unsigned int mipMapLevel)
{
    const U64 startCount = enablePlaybackAutoRestartAndNoteStart();

    {
        QMutexLocker k(&_imp->schedulerCreationLock);
        if (!_imp->scheduler) {
            _imp->scheduler = createScheduler( _imp->output.lock() );
        }
    }

    return _imp->scheduler->renderFrameRange(isBlocking, enableRenderStats, firstFrame, lastFrame, frameStep,
                                             viewsToRender, forward, mipMapLevel, startCount);
}

void
RenderEngine::renderFromCurrentFrame(bool enableRenderStats,
                                     const std::vector<ViewIdx>& viewsToRender,
                                     RenderDirectionEnum forward)
{
    const U64 startCount = enablePlaybackAutoRestartAndNoteStart();

    {
        QMutexLocker k(&_imp->schedulerCreationLock);
        if (!_imp->scheduler) {
            _imp->scheduler = createScheduler( _imp->output.lock() );
        }
    }

    _imp->scheduler->renderFromCurrentFrame(enableRenderStats, viewsToRender, forward, false, startCount);
}

void
RenderEngine::onCurrentFrameRenderRequestPosted()
{
    assert( QThread::currentThread() == qApp->thread() );

    //Okay we are at the end of the event loop, concatenate all similar events
    // Each request leaves the queue before its render: RotoContext::evaluateNeatStrokeRender() also calls this function,
    // and must not find the request being rendered here, if the render serves events (a plug-in's message dialog).
    RenderEnginePrivate::RefreshRequest r;
    bool rSet = false;
    while ( !_imp->refreshQueue.empty() ) {
        const RenderEnginePrivate::RefreshRequest next = _imp->refreshQueue.front();
        _imp->refreshQueue.pop_front();
        if ( rSet && (next.enableAbort == r.enableAbort) && (next.enableStats == r.enableStats) ) {
            continue;
        }
        rSet = true;
        r = next;
        renderCurrentFrameInternal(r.enableStats, r.enableAbort);
    }
}

void
RenderEngine::renderCurrentFrameInternal(bool enableRenderStats,
                                         bool canAbort)
{
    assert( QThread::currentThread() == qApp->thread() );

    ViewerInstance* isViewer = dynamic_cast<ViewerInstance*>( _imp->output.lock().get() );
    if (!isViewer) {
        qDebug() << "RenderEngine::renderCurrentFrame for a writer is unsupported";

        return;
    }


    ///If the scheduler is already doing playback, continue it, unless it was stopped (stopPlayback() for K, or
    ///abortRenderingNoRestart()) and is not done yet: then just render the current frame
    if (_imp->scheduler) {
        if ( isPlaybackAutoRestartEnabled() ) {
            if ( _imp->scheduler->hasQueuedTasks() ) {
                // a start is queued (e.g. J or L during the playback, waiting for its abort): it begins after this
                // change, so it renders it, and a restart here would replace it
                return;
            }
            // counted only if auto-restart is still on, in the same critical section as the check: the end of a
            // playback played once, which may turn it off meanwhile, then sees the restart (a restart doesn't turn it
            // on, which abortRenderingNoRestart() may have turned off, also from other threads)
            U64 startCount = 0;
            if ( noteRestartIfPlaybackAutoRestartEnabled(&startCount) ) {
                if ( _imp->scheduler->isWorking() ) {
                    _imp->scheduler->abortThreadedTask();
                }
                RenderDirectionEnum lastDirection;
                std::vector<ViewIdx> lastViews;
                _imp->scheduler->getLastRunArgs(&lastDirection, &lastViews);
                _imp->scheduler->renderFromCurrentFrame(enableRenderStats, lastViews, lastDirection, true, startCount);

                return;
            }
        }
    }


    renderCurrentFrameNotAsPlayback(enableRenderStats, canAbort);
}

void
RenderEngine::renderCurrentFrameNotAsPlayback(bool enableRenderStats,
                                              bool canAbort)
{
    assert( QThread::currentThread() == qApp->thread() );

    ViewerInstance* isViewer = dynamic_cast<ViewerInstance*>( _imp->output.lock().get() );
    if (!isViewer) {
        return;
    }
    {
        QMutexLocker k(&_imp->schedulerCreationLock);
        if (!_imp->scheduler) {
            _imp->scheduler = createScheduler( _imp->output.lock() );
        }
    }

    if (!_imp->currentFrameScheduler) {
        _imp->currentFrameScheduler = new ViewerCurrentFrameRequestScheduler(isViewer);
    }

    _imp->currentFrameScheduler->renderCurrentFrame(enableRenderStats, canAbort);
}

void
RenderEngine::renderCurrentFrame(bool enableRenderStats,
                                 bool canAbort)
{
    assert( QThread::currentThread() == qApp->thread() );
    RenderEnginePrivate::RefreshRequest r;
    r.enableStats = enableRenderStats;
    r.enableAbort = canAbort;
    _imp->refreshQueue.push_back(r);
    Q_EMIT currentFrameRenderRequestPosted();
}

void
RenderEngine::setPlaybackAutoRestartEnabled(bool enabled)
{
    QMutexLocker k(&_imp->canAutoRestartPlaybackMutex);

    _imp->canAutoRestartPlayback = enabled;
}

U64
RenderEngine::enablePlaybackAutoRestartAndNoteStart()
{
    QMutexLocker k(&_imp->canAutoRestartPlaybackMutex);

    _imp->canAutoRestartPlayback = true;

    return ++_imp->playbackStartCount;
}

bool
RenderEngine::noteRestartIfPlaybackAutoRestartEnabled(U64* startCount)
{
    QMutexLocker k(&_imp->canAutoRestartPlaybackMutex);

    if (!_imp->canAutoRestartPlayback) {
        return false;
    }
    *startCount = ++_imp->playbackStartCount;

    return true;
}

void
RenderEngine::disablePlaybackAutoRestartUnlessStartedSince(U64 startCount)
{
    QMutexLocker k(&_imp->canAutoRestartPlaybackMutex);

    if (_imp->playbackStartCount == startCount) {
        _imp->canAutoRestartPlayback = false;
    }
}

bool
RenderEngine::isPlaybackAutoRestartEnabled() const
{
    QMutexLocker k(&_imp->canAutoRestartPlaybackMutex);

    return _imp->canAutoRestartPlayback;
}

void
RenderEngine::quitEngine(bool allowRestarts)
{
    if (_imp->scheduler) {
        _imp->scheduler->quitThread(allowRestarts);
    }

    if (_imp->currentFrameScheduler) {
        _imp->currentFrameScheduler->quitThread(allowRestarts);
    }
}

void
RenderEngine::waitForEngineToQuit_not_main_thread()
{
    if (_imp->scheduler) {
        _imp->scheduler->waitForThreadToQuit_not_main_thread();
    }

    if (_imp->currentFrameScheduler) {
        _imp->currentFrameScheduler->waitForThreadToQuit_not_main_thread();
    }
}

void
RenderEngine::waitForEngineToQuit_main_thread(bool allowRestart)
{
    assert( QThread::currentThread() == qApp->thread() );
    assert(!_imp->engineWatcher);
    _imp->engineWatcher.reset( new RenderEngineWatcher(this) );
    QObject::connect( _imp->engineWatcher.get(), SIGNAL(taskFinished(int,GenericWatcherCallerArgsPtr)), this, SLOT(onWatcherEngineQuitEmitted()) );
    _imp->engineWatcher->scheduleBlockingTask(allowRestart ? RenderEngineWatcher::eBlockingTaskWaitForQuitAllowRestart : RenderEngineWatcher::eBlockingTaskWaitForQuitDisallowRestart);
}

void
RenderEngine::waitForEngineToQuit_enforce_blocking()
{
    if (_imp->scheduler) {
        _imp->scheduler->waitForThreadToQuit_enforce_blocking();
    }

    if (_imp->currentFrameScheduler) {
        _imp->currentFrameScheduler->waitForThreadToQuit_enforce_blocking();
    }
}

bool
RenderEngine::abortRenderingInternal(bool keepOldestRender)
{
    bool ret = false;

    if (_imp->currentFrameScheduler) {
        ret |= _imp->currentFrameScheduler->abortThreadedTask(keepOldestRender);
    }

    if ( _imp->scheduler && _imp->scheduler->isWorking() ) {
        //If any playback active, abort it
        ret |= _imp->scheduler->abortThreadedTask(keepOldestRender);
    }

    return ret;
}

bool
RenderEngine::abortRenderingNoRestart(bool keepOldestRender)
{
    if ( abortRenderingInternal(keepOldestRender) ) {
        setPlaybackAutoRestartEnabled(false);

        return true;
    }

    return false;
}

void
RenderEngine::stopPlayback()
{
    // Also when nothing is rendering: between the abort of a playback for a restart (e.g. after a parameter change)
    // and the start of that restart, neither the restart that is queued nor a later one must play on
    setPlaybackAutoRestartEnabled(false);
    const bool droppedStart = _imp->scheduler && _imp->scheduler->clearQueuedTasks();
    abortRenderingInternal(true);
    if (droppedStart) {
        // The dropped start would have shown the change that queued it, and the playback that it restarts may have
        // reported its end already: report the stop, after which the viewer shows the current frame
        // (ViewerTab::onEngineStopped()). Posted: when L or J (which stop first) start a playback at once, the viewer
        // then skips that render.
        QMetaObject::invokeMethod(this, [this] { Q_EMIT renderFinished(1); }, Qt::QueuedConnection);
    }
}

bool
RenderEngine::abortRenderingAutoRestart(bool keepOldestRender)
{
    if ( abortRenderingInternal(keepOldestRender) ) {
        return true;
    }

    return false;
}

void
RenderEngine::waitForAbortToComplete_not_main_thread()
{
    if (_imp->currentFrameScheduler) {
        _imp->currentFrameScheduler->waitForAbortToComplete_not_main_thread();
    }
    if (_imp->scheduler) {
        _imp->scheduler->waitForAbortToComplete_not_main_thread();
    }
}

void
RenderEngine::waitForAbortToComplete_enforce_blocking()
{
    if (_imp->scheduler) {
        _imp->scheduler->waitForAbortToComplete_enforce_blocking();
    }

    if (_imp->currentFrameScheduler) {
        _imp->currentFrameScheduler->waitForAbortToComplete_enforce_blocking();
    }
}

void
RenderEngine::onWatcherEngineAbortedEmitted()
{
    assert(_imp->engineWatcher);
    if (!_imp->engineWatcher) {
        return;
    }
    _imp->engineWatcher.reset();
    Q_EMIT engineAborted();
}

void
RenderEngine::onWatcherEngineQuitEmitted()
{
    assert(_imp->engineWatcher);
    if (!_imp->engineWatcher) {
        return;
    }
    _imp->engineWatcher.reset();
    Q_EMIT engineQuit();
}

void
RenderEngine::waitForAbortToComplete_main_thread()
{
    assert( QThread::currentThread() == qApp->thread() );
    assert(!_imp->engineWatcher);
    _imp->engineWatcher.reset( new RenderEngineWatcher(this) );
    QObject::connect( _imp->engineWatcher.get(), SIGNAL(taskFinished(int,GenericWatcherCallerArgsPtr)), this, SLOT(onWatcherEngineAbortedEmitted()) );
    _imp->engineWatcher->scheduleBlockingTask(RenderEngineWatcher::eBlockingTaskWaitForAbort);
}

bool
RenderEngine::isSequentialRenderBeingAborted() const
{
    if (!_imp->scheduler) {
        return false;
    }

    return _imp->scheduler->isBeingAborted();
}

bool
RenderEngine::hasThreadsAlive() const
{
    bool schedulerRunning = false;

    if (_imp->scheduler) {
        schedulerRunning = _imp->scheduler->isRunning();
    }
    bool currentFrameSchedulerRunning = false;
    if (_imp->currentFrameScheduler) {
        // its renders too, which may outlive its thread: the node is destroyed without the wait for them otherwise
        // (Node::areAllProcessingThreadsQuit())
        currentFrameSchedulerRunning = _imp->currentFrameScheduler->isRunning() || _imp->currentFrameScheduler->hasRendersRunning();
    }

    return schedulerRunning || currentFrameSchedulerRunning;
}

bool
RenderEngine::hasThreadsWorking() const
{
    bool working = false;

    if (_imp->scheduler) {
        working |= _imp->scheduler->isWorking();
    }

    if (!working && _imp->currentFrameScheduler) {
        working |= _imp->currentFrameScheduler->isWorking();
    }

    return working;
}

bool
RenderEngine::isDoingSequentialRender() const
{
    return _imp->scheduler ? _imp->scheduler->isWorking() : false;
}

void
RenderEngine::setPlaybackMode(int mode)
{
    QMutexLocker l(&_imp->pbModeMutex);

    _imp->pbMode = (PlaybackModeEnum)mode;
}

PlaybackModeEnum
RenderEngine::getPlaybackMode() const
{
    QMutexLocker l(&_imp->pbModeMutex);

    return _imp->pbMode;
}

void
RenderEngine::setDesiredFPS(double d)
{
    {
        QMutexLocker k(&_imp->schedulerCreationLock);
        if (!_imp->scheduler) {
            _imp->scheduler = createScheduler( _imp->output.lock() );
        }
    }
    _imp->scheduler->setDesiredFPS(d);
}

double
RenderEngine::getDesiredFPS() const
{
    return _imp->scheduler ? _imp->scheduler->getDesiredFPS() : 24;
}

void
RenderEngine::notifyFrameProduced(const BufferableObjectPtrList& frames,
                                  const RenderStatsPtr& stats,
                                  const ViewerCurrentFrameRequestSchedulerStartArgsPtr& request)
{
    _imp->currentFrameScheduler->notifyFrameProduced(frames, stats, request);
}

OutputSchedulerThread*
ViewerRenderEngine::createScheduler(const OutputEffectInstancePtr& effect)
{
    return new ViewerDisplayScheduler( this, std::dynamic_pointer_cast<ViewerInstance>(effect) );
}

////////////////////////ViewerCurrentFrameRequestScheduler////////////////////////
class CurrentFrameFunctorArgs
    : public GenericThreadStartArgs
{
public:

    ViewIdx view;
    int time;
    RenderStatsPtr stats;
    ViewerInstance* viewer;
    U64 viewerHash;
    ViewerCurrentFrameRequestSchedulerStartArgsPtr request;
    ViewerCurrentFrameRequestSchedulerPrivate* scheduler;
    bool canAbort;
    NodePtr isRotoPaintRequest;
    RotoStrokeItemWPtr strokeItem;
    ViewerArgsPtr args[2];
    AbortableRenderInfoPtr abortInfo[2]; // the request of each input, which has its age
    bool isRotoNeatRender;

    CurrentFrameFunctorArgs()
        : GenericThreadStartArgs()
        , view(0)
        , time(0)
        , stats()
        , viewer(0)
        , viewerHash(0)
        , request()
        , scheduler(0)
        , canAbort(true)
        , isRotoPaintRequest()
        , strokeItem()
        , args()
        , abortInfo()
        , isRotoNeatRender(false)
    {
    }

    CurrentFrameFunctorArgs(ViewIdx view,
                            int time,
                            const RenderStatsPtr& stats,
                            ViewerInstance* viewer,
                            U64 viewerHash,
                            ViewerCurrentFrameRequestSchedulerPrivate* scheduler,
                            bool canAbort,
                            const NodePtr& isRotoPaintRequest,
                            const RotoStrokeItemPtr& strokeItem,
                            bool isRotoNeatRender)
        : GenericThreadStartArgs()
        , view(view)
        , time(time)
        , stats(stats)
        , viewer(viewer)
        , viewerHash(viewerHash)
        , request()
        , scheduler(scheduler)
        , canAbort(canAbort)
        , isRotoPaintRequest(isRotoPaintRequest)
        , strokeItem(strokeItem)
        , args()
        , abortInfo()
        , isRotoNeatRender(isRotoNeatRender)
    {
        if (isRotoPaintRequest && isRotoNeatRender) {
            isRotoPaintRequest->getRotoContext()->setIsDoingNeatRender(true);
        }
    }

    ~CurrentFrameFunctorArgs()
    {
        if (isRotoPaintRequest && isRotoNeatRender) {
            isRotoPaintRequest->getRotoContext()->setIsDoingNeatRender(false);
        }
    }
};

typedef std::shared_ptr<CurrentFrameFunctorArgs> CurrentFrameFunctorArgsPtr;

class RenderCurrentFrameFunctorRunnable;
struct ViewerCurrentFrameRequestSchedulerPrivate
{
    ViewerInstance* viewer;
    QThreadPool* threadPool;
    QMutex producedFramesMutex;
    ProducedFrameSet producedFrames;
    QWaitCondition producedFramesNotEmpty;


    /**
     * Single thread used by the ViewerCurrentFrameRequestScheduler when the global thread pool has reached its maximum
     * activity to keep the renders responsive even if the thread pool is choking.
     **/
    ViewerCurrentFrameRequestRendererBackup backupThread;
    mutable QMutex currentFrameRenderTasksMutex;
    QWaitCondition currentFrameRenderTasksCond;
    std::list<RenderCurrentFrameFunctorRunnable*> currentFrameRenderTasks;

    // Used to attribute an age to each renderCurrentFrameRequest
    U64 ageCounter;

    ViewerCurrentFrameRequestSchedulerPrivate(ViewerInstance* viewer)
        : viewer(viewer)
        , threadPool( QThreadPool::globalInstance() )
        , producedFramesMutex()
        , producedFrames()
        , producedFramesNotEmpty()
        , backupThread()
        , currentFrameRenderTasksCond()
        , currentFrameRenderTasks()
        , ageCounter(0)
    {
    }

    void appendRunnableTask(RenderCurrentFrameFunctorRunnable* task)
    {
        {
            QMutexLocker k(&currentFrameRenderTasksMutex);
            currentFrameRenderTasks.push_back(task);
        }
    }

    void removeRunnableTask(RenderCurrentFrameFunctorRunnable* task)
    {
        {
            QMutexLocker k(&currentFrameRenderTasksMutex);
            for (std::list<RenderCurrentFrameFunctorRunnable*>::iterator it = currentFrameRenderTasks.begin();
                 it != currentFrameRenderTasks.end(); ++it) {
                if (*it == task) {
                    currentFrameRenderTasks.erase(it);

                    currentFrameRenderTasksCond.wakeAll();
                    break;
                }
            }
        }
    }

    bool hasRunnableTasks() const
    {
        QMutexLocker k(&currentFrameRenderTasksMutex);

        return !currentFrameRenderTasks.empty();
    }

    void waitForRunnableTasks()
    {
        QMutexLocker k(&currentFrameRenderTasksMutex);

        while ( !currentFrameRenderTasks.empty() ) {
            currentFrameRenderTasksCond.wait(k.mutex());
        }
    }

    void notifyFrameProduced(const BufferableObjectPtrList& frames,
                             const RenderStatsPtr& stats,
                             U64 age)
    {
        QMutexLocker k(&producedFramesMutex);
        ProducedFrame p;

        p.frames = frames;
        p.age = age;
        p.stats = stats;
        producedFrames.insert(p);
        producedFramesNotEmpty.wakeOne();
    }

    void processProducedFrame(const RenderStatsPtr& stats, const BufferableObjectPtrList& frames);
};

class RenderCurrentFrameFunctorRunnable
    : public QRunnable
{
    CurrentFrameFunctorArgsPtr _args;

public:

    RenderCurrentFrameFunctorRunnable(const CurrentFrameFunctorArgsPtr& args)
        : _args(args)
    {
    }

    virtual ~RenderCurrentFrameFunctorRunnable()
    {
    }

    virtual void run() OVERRIDE FINAL
    {
#ifdef DEBUG
        boost_adaptbx::floating_point::exception_trapping trap(boost_adaptbx::floating_point::exception_trapping::division_by_zero |
                                                               boost_adaptbx::floating_point::exception_trapping::invalid |
                                                               boost_adaptbx::floating_point::exception_trapping::overflow);
#endif
        ///The viewer always uses the scheduler thread to regulate the output rate, @see ViewerInstance::renderViewer_internal
        ///it calls appendToBuffer by itself
        ViewerInstance::ViewerRenderRetCode stat = ViewerInstance::eViewerRenderRetCodeFail;
        BufferableObjectPtrList ret;

        try {
            if (!_args->isRotoPaintRequest || _args->isRotoNeatRender) {
                stat = _args->viewer->renderViewer(_args->view, QThread::currentThread() == qApp->thread(), false, _args->viewerHash, _args->canAbort,
                                                   NodePtr(), true, _args->args, _args->request, _args->stats);
            } else {
                stat = _args->viewer->getViewerArgsAndRenderViewer(_args->time, _args->canAbort, _args->view, _args->viewerHash, _args->isRotoPaintRequest, _args->strokeItem.lock(), _args->abortInfo, _args->stats, &_args->args[0], &_args->args[1]);
            }
        } catch (...) {
            stat = ViewerInstance::eViewerRenderRetCodeFail;
        }

        if (stat == ViewerInstance::eViewerRenderRetCodeFail) {
            ///Don't report any error message otherwise we will flood the viewer with irrelevant messages such as
            ///"Render failed", instead we let the plug-in that failed post an error message which will be more helpful.
            _args->viewer->disconnectViewerUnlessNewer({ { _args->abortInfo[0]->getRenderAge(), _args->abortInfo[1]->getRenderAge() } });
            ret.clear();
        } else {
            for (int i = 0; i < 2; ++i) {
                if (_args->args[i] && _args->args[i]->params) {
                    if (_args->args[i]->params->tiles.size() > 0) {
                        ret.push_back(_args->args[i]->params);
                    }
                }
            }
        }

        if (_args->request) {
#ifdef DEBUG
            for (BufferableObjectPtrList::iterator it = ret.begin(); it != ret.end(); ++it) {
                UpdateViewerParams* isParams = dynamic_cast<UpdateViewerParams*>( it->get() );
                assert(isParams);
                assert( !isParams->tiles.empty() );
                for (std::list<UpdateViewerParams::CachedTile>::iterator it2 = isParams->tiles.begin(); it2 != isParams->tiles.end(); ++it2) {
                    assert(it2->ramBuffer);
                }
            }
#endif
            _args->scheduler->notifyFrameProduced(ret, _args->stats, _args->request->age);
        } else {
            assert( QThread::currentThread() == qApp->thread() );
            _args->scheduler->processProducedFrame(_args->stats, ret);
        }

        ///This thread is done, clean-up its TLS
        appPTR->getAppTLS()->cleanupTLSForThread();

        // The arguments hold the render's images and its input effect: release them before the waits for this task
        // (waitForRunnableTasks()) return, after which the viewer and its inputs may be deleted. The runnable itself is
        // deleted by the thread pool after run() returns.
        ViewerCurrentFrameRequestSchedulerPrivate* scheduler = _args->scheduler;
        _args.reset();
        scheduler->removeRunnableTask(this);
    } // run
};


class ViewerCurrentFrameRequestSchedulerExecOnMT
    : public GenericThreadExecOnMainThreadArgs
{
public:

    RenderStatsPtr stats;
    BufferableObjectPtrList frames;

    ViewerCurrentFrameRequestSchedulerExecOnMT()
        : GenericThreadExecOnMainThreadArgs()
    {
    }

    virtual ~ViewerCurrentFrameRequestSchedulerExecOnMT()
    {
    }
};

typedef std::shared_ptr<ViewerCurrentFrameRequestSchedulerExecOnMT> ViewerCurrentFrameRequestSchedulerExecOnMTPtr;

ViewerCurrentFrameRequestScheduler::ViewerCurrentFrameRequestScheduler(ViewerInstance* viewer)
    : GenericSchedulerThread()
    , _imp( new ViewerCurrentFrameRequestSchedulerPrivate(viewer) )
{
    setThreadName("ViewerCurrentFrameRequestScheduler");
}

ViewerCurrentFrameRequestScheduler::~ViewerCurrentFrameRequestScheduler()
{
    stopThreadsBeforeDestruction();
}

void
ViewerCurrentFrameRequestScheduler::stopThreadsBeforeDestruction()
{
    // the waits below rely on it: no other thread starts the renders (renderCurrentFrame())
    assert( QThread::currentThread() == qApp->thread() );
    // the thread first, which waits for the frames of the renders below
    stopThreadBeforeDestruction();
    // then the renders on the global thread pool, which use _imp: stopThreadBeforeDestruction() waits (and so calls
    // onWaitForThreadToQuit()) only for a thread that was still running, and the main thread, which runs this
    // function, is the only one that starts them (renderCurrentFrame())
    _imp->waitForRunnableTasks();
    // and the backup thread, which the main thread also gives its tasks to: quit without restarts, and joined also when
    // it was stopping (quitThread() then returns false)
    _imp->backupThread.stopThreadBeforeDestruction();
}

bool
ViewerCurrentFrameRequestScheduler::hasRendersRunning() const
{
    return _imp->hasRunnableTasks() || _imp->backupThread.isRunning();
}

GenericSchedulerThread::TaskQueueBehaviorEnum
ViewerCurrentFrameRequestScheduler::tasksQueueBehaviour() const
{
    return eTaskQueueBehaviorProcessInOrder;
}

GenericSchedulerThread::ThreadStateEnum
ViewerCurrentFrameRequestScheduler::threadLoopOnce(const GenericThreadStartArgsPtr &inArgs)
{
    ThreadStateEnum state = eThreadStateActive;
    ViewerCurrentFrameRequestSchedulerStartArgsPtr args = std::dynamic_pointer_cast<ViewerCurrentFrameRequestSchedulerStartArgs>(inArgs);

    assert(args);

#ifdef TRACE_CURRENT_FRAME_SCHEDULER
    qDebug() << getThreadName().c_str() << "Thread loop once, waiting for" << args->age << "to be produced";
#endif

    ///Wait for the work to be done
    ViewerCurrentFrameRequestSchedulerExecOnMTPtr mtArgs = std::make_shared<ViewerCurrentFrameRequestSchedulerExecOnMT>();
    {
        QMutexLocker k(&_imp->producedFramesMutex);
        ProducedFrameSet::iterator found = _imp->producedFrames.end();
        for (ProducedFrameSet::iterator it = _imp->producedFrames.begin(); it != _imp->producedFrames.end(); ++it) {
            if (it->age == args->age) {
                found = it;
                break;
            }
        }

        while ( found == _imp->producedFrames.end() ) {
            state = resolveState();
            if ( (state == eThreadStateStopped) || (state == eThreadStateAborted) ) {
                //_imp->producedFrames.clear();
                break;
            }
            _imp->producedFramesNotEmpty.wait(k.mutex());

            for (ProducedFrameSet::iterator it = _imp->producedFrames.begin(); it != _imp->producedFrames.end(); ++it) {
                if (it->age == args->age) {
                    found = it;
                    break;
                }
            }
        }

        if ( found != _imp->producedFrames.end() ) {
#ifdef TRACE_CURRENT_FRAME_SCHEDULER
            qDebug() << getThreadName().c_str() << "Found" << args->age << "produced";
#endif

            mtArgs->frames = found->frames;
            mtArgs->stats = found->stats;

            // Erase from the produced frames all renders that are older that the age we want to render
            // since they are no longer going to be used.
            // Only do this if the render had frames it is not just a redraw
            //if (!found->frames.empty()) {
            //    ++found;
            //    _imp->producedFrames.erase(_imp->producedFrames.begin(), found);
            //} else {
            ++found;
            _imp->producedFrames.erase(_imp->producedFrames.begin(), found);
            //}
        } else {
#ifdef TRACE_CURRENT_FRAME_SCHEDULER
            qDebug() << getThreadName().c_str() << "Got aborted, skip waiting for" << args->age;
#endif
        }
    } // QMutexLocker k(&_imp->producedQueueMutex);


    if (state == eThreadStateActive) {
        state = resolveState();
    }
    // Do not uncomment the second part: if we don't update on the viewer aborted tasks then user will never even see valid images that were fully rendered
    if (state == eThreadStateStopped /*|| (state == eThreadStateAborted)*/ ) {
        return state;
    }

    // false if the scheduler is being destroyed (the frame is dropped): the quit then stops the thread
    requestExecutionOnMainThread(mtArgs);

#ifdef TRACE_CURRENT_FRAME_SCHEDULER
    qDebug() << getThreadName().c_str() << "Frame processed" << args->age;
#endif

    return state;
} // ViewerCurrentFrameRequestScheduler::threadLoopOnce

void
ViewerCurrentFrameRequestScheduler::executeOnMainThread(const GenericThreadExecOnMainThreadArgsPtr& inArgs)
{
    ViewerCurrentFrameRequestSchedulerExecOnMT* args = dynamic_cast<ViewerCurrentFrameRequestSchedulerExecOnMT*>( inArgs.get() );

    assert(args);
    if (args) {
        _imp->processProducedFrame(args->stats, args->frames);
    }
}

void
ViewerCurrentFrameRequestSchedulerPrivate::processProducedFrame(const RenderStatsPtr& stats,
                                                                const BufferableObjectPtrList& frames)
{
    assert( QThread::currentThread() == qApp->thread() );

    bool isFirst = true;
    for (BufferableObjectPtrList::const_iterator it2 = frames.begin(); it2 != frames.end(); ++it2) {
        assert(*it2);
        UpdateViewerParamsPtr params = std::dynamic_pointer_cast<UpdateViewerParams>(*it2);
        assert(params);
        if ( params && (params->tiles.size() >= 1) && !viewer->isOlderThanDisplayed(*params) ) {
            if (isFirst) {
                // not for an image that is dropped: the partial rectangles displayed stay (a tracking)
                viewer->aboutToUpdateTextures();
                isFirst = false;
            }
            if (stats) {
                double timeSpent;
                std::map<NodePtr, NodeRenderStats > ret = stats->getStats(&timeSpent);
                viewer->reportStats(0, ViewIdx(0), timeSpent, ret);
            }

            viewer->updateViewer(params);
        }
    }


    ///At least redraw the viewer, we might be here when the user removed a node upstream of the viewer.
    viewer->redrawViewer();
}

void
ViewerCurrentFrameRequestScheduler::onAbortRequested(bool keepOldestRender)
{
#ifdef TRACE_CURRENT_FRAME_SCHEDULER
    qDebug() << getThreadName().c_str() << "Received abort request";
#endif
    //This will make all processing nodes that call the abort() function return true
    //This function marks all active renders of the viewer as aborted (except the oldest one)
    //and each node actually check if the render has been aborted in EffectInstance::Implementation::aborted()
    _imp->viewer->markAllOnGoingRendersAsAborted(keepOldestRender);
    _imp->backupThread.abortThreadedTask();
}

void
ViewerCurrentFrameRequestScheduler::onQuitRequested(bool allowRestarts)
{
    _imp->backupThread.quitThread(allowRestarts);
}

void
ViewerCurrentFrameRequestScheduler::onWaitForThreadToQuit()
{
    _imp->waitForRunnableTasks();
    _imp->backupThread.waitForThreadToQuit_enforce_blocking();
}

void
ViewerCurrentFrameRequestScheduler::onWaitForAbortCompleted()
{
    _imp->waitForRunnableTasks();
    _imp->backupThread.waitForAbortToComplete_enforce_blocking();
}

void
ViewerCurrentFrameRequestScheduler::notifyFrameProduced(const BufferableObjectPtrList& frames,
                                                        const RenderStatsPtr& stats,
                                                        const ViewerCurrentFrameRequestSchedulerStartArgsPtr& request)
{
    _imp->notifyFrameProduced(frames, stats,  request->age);
}

void
ViewerCurrentFrameRequestScheduler::renderCurrentFrame(bool enableRenderStats,
                                                       bool canAbort)
{
    int frame = _imp->viewer->getTimeline()->currentFrame();
    int viewsCount = _imp->viewer->getRenderViewsCount();
    ViewIdx view = viewsCount > 0 ? _imp->viewer->getViewerCurrentView() : ViewIdx(0);
    U64 viewerHash = _imp->viewer->getHash();
    ViewerInstance::ViewerRenderRetCode status[2] = {
        ViewerInstance::eViewerRenderRetCodeFail, ViewerInstance::eViewerRenderRetCodeFail
    };

    // Do not render viewer that are not made visible by the user
    if ( !_imp->viewer->isViewerUIVisible() ) {
        return;
    }

    RenderStatsPtr stats;
    if (enableRenderStats) {
        stats.reset( new RenderStats(enableRenderStats) );
    }

    bool isTracking = _imp->viewer->isDoingPartialUpdates();
    NodePtr rotoPaintNode;
    RotoStrokeItemPtr curStroke;
    bool isDrawing = false;
    _imp->viewer->getApp()->getActiveRotoDrawingStroke(&rotoPaintNode, &curStroke, &isDrawing);

    bool rotoUse1Thread = false;
    bool isRotoNeatRender = false;
    if (!isDrawing) {
        isRotoNeatRender = rotoPaintNode ? rotoPaintNode->getRotoContext()->mustDoNeatRender() : false;
        if (rotoPaintNode && isRotoNeatRender) {
            rotoUse1Thread = true;
        } else {
            rotoPaintNode.reset();
            curStroke.reset();
        }
    } else {
        assert(rotoPaintNode);
        rotoUse1Thread = true;
    }

    ViewerArgsPtr args[2];
    // Here for the previews of a paint stroke too, although they get their arguments when they start: one that starts
    // after the neat render of the stroke was requested is older than it
    const AbortableRenderInfoPtr abortInfo[2] = {
        _imp->viewer->createRenderRequest(0, canAbort), _imp->viewer->createRenderRequest(1, canAbort)
    };
    if (!rotoPaintNode || isRotoNeatRender) {
        bool clearTexture[2] = {false, false};

        for (int i = 0; i < 2; ++i) {
            args[i] = std::make_shared<ViewerArgs>();
            // without the roto paint node, as RenderCurrentFrameFunctorRunnable renders these (a neat render too): with
            // it, the arguments would be made for a render without the texture cache, and renderViewer_internal(),
            // which uses the texture cache, would get no tile size
            status[i] = _imp->viewer->getRenderViewerArgsAndCheckCache_public( frame, false, view, i, viewerHash, abortInfo[i], NodePtr(), stats, args[i].get() );

            clearTexture[i] = status[i] == ViewerInstance::eViewerRenderRetCodeFail || status[i] == ViewerInstance::eViewerRenderRetCodeBlack;
            if (clearTexture[i] || args[i]->params->isViewerPaused) {
                //Just clear the viewer, nothing to do
                args[i]->params.reset();
            }

            if ( (status[i] == ViewerInstance::eViewerRenderRetCodeRedraw) && args[i]->params ) {
                //We must redraw (re-render) don't hold a pointer to the cached frame
                args[i]->params->tiles.clear();
            }
        }

        if (status[0] == ViewerInstance::eViewerRenderRetCodeFail && status[1] == ViewerInstance::eViewerRenderRetCodeFail) {
            _imp->viewer->disconnectViewer();
            return;
        }
        if (clearTexture[0]) {
            _imp->viewer->disconnectTexture(0, status[0] == ViewerInstance::eViewerRenderRetCodeFail);
        }
        if (clearTexture[1]) {
            _imp->viewer->disconnectTexture(1, status[1] == ViewerInstance::eViewerRenderRetCodeFail);
        }

        if ( (status[0] == ViewerInstance::eViewerRenderRetCodeRedraw) && (status[1] == ViewerInstance::eViewerRenderRetCodeRedraw) ) {
            _imp->viewer->redrawViewer();

            return;
        }

        bool hasTextureCached = false;
        for (int i = 0; i < 2; ++i) {
            if ( args[i]->params && (args[i]->params->nbCachedTile > 0) && ( args[i]->params->nbCachedTile == (int)args[i]->params->tiles.size() ) ) {
                hasTextureCached = true;
                break;
            }
        }
        if (hasTextureCached) {
            _imp->viewer->aboutToUpdateTextures();
        }

        for (int i = 0; i < 2; ++i) {
            if ( args[i]->params && (args[i]->params->nbCachedTile > 0) && ( args[i]->params->nbCachedTile == (int)args[i]->params->tiles.size() ) ) {
                /*
                   The texture was cached
                 */
                if ( stats && (i == 0) ) {
                    double timeSpent;
                    std::map<NodePtr, NodeRenderStats > statResults = stats->getStats(&timeSpent);
                    _imp->viewer->reportStats(frame, view, timeSpent, statResults);
                }
                _imp->viewer->updateViewer(args[i]->params);
                args[i].reset();
            }
        }
        if ( (!args[0] && !args[1]) ||
             ( !args[0] && ( status[0] == ViewerInstance::eViewerRenderRetCodeRender) && args[1] && ( status[1] == ViewerInstance::eViewerRenderRetCodeFail) ) ||
             ( !args[1] && ( status[1] == ViewerInstance::eViewerRenderRetCodeRender) && args[0] && ( status[0] == ViewerInstance::eViewerRenderRetCodeFail) ) ) {
            _imp->viewer->redrawViewer();

            return;
        }
    }
    CurrentFrameFunctorArgsPtr functorArgs = std::make_shared<CurrentFrameFunctorArgs>(view,
                                                                                                         frame,
                                                                                                         stats,
                                                                                                         _imp->viewer,
                                                                                                         viewerHash,
                                                                                                         _imp.get(),
                                                                                                         canAbort,
                                                                                                         rotoPaintNode,
                                                                                                         curStroke,
                                                                                                         isRotoNeatRender);
    for (int i = 0; i < 2; ++i) {
        functorArgs->args[i] = args[i];
        functorArgs->abortInfo[i] = abortInfo[i];
    }

    if (appPTR->getCurrentSettings()->getNumberOfThreads() == -1) {
        // Multi-threading off: the frame renders here, on the main thread, which holds the Python GIL when a script
        // triggered the render (a param.set(), a frame change). The render may wait for other threads (the render lock
        // of a node, the pixels that another render computes) that need the GIL, e.g. for a Python expression: release it
        // while it renders, as clipGetImage() does (#2700). The render takes it again where it runs Python.
        PythonGILUnlocker gilUnlocker; // if this thread holds the GIL
        RenderCurrentFrameFunctorRunnable task(functorArgs);
        task.run();
    } else {
        // Identify this render request with an age
        ViewerCurrentFrameRequestSchedulerStartArgsPtr request = std::make_shared<ViewerCurrentFrameRequestSchedulerStartArgs>();
        request->age = _imp->ageCounter;

        // If we reached the max amount of age, reset to 0... should never happen anyway
        if ( _imp->ageCounter >= std::numeric_limits<U64>::max() ) {
            _imp->ageCounter = 0;
        } else {
            ++_imp->ageCounter;
        }

        if ( !startTask(request) ) {
            // The scheduler is quitting or has quit (its owner is going away): nothing would show this frame, and a
            // render started now could outlive the waits for the renders (stopThreadsBeforeDestruction())
            return;
        }
        functorArgs->request = request;

        /*
         * Let at least 1 free thread in the thread-pool to allow the renderer to use the thread pool if we use the thread-pool
         */
        int maxThreads = _imp->threadPool->maxThreadCount();

        //When painting, limit the number of threads to 1 to be sure strokes are painted in the right order
        if (rotoUse1Thread || isTracking) {
            maxThreads = 1;
        }
        if ( (maxThreads == 1) || (_imp->threadPool->activeThreadCount() >= maxThreads - 1) ) {
            _imp->backupThread.startTask(functorArgs);
        } else {
            RenderCurrentFrameFunctorRunnable* task = new RenderCurrentFrameFunctorRunnable(functorArgs);
            _imp->appendRunnableTask(task);
            _imp->threadPool->start(task);
        }
    }
} // ViewerCurrentFrameRequestScheduler::renderCurrentFrame

ViewerCurrentFrameRequestRendererBackup::ViewerCurrentFrameRequestRendererBackup()
    : GenericSchedulerThread()
{
    setThreadName("ViewerCurrentFrameRequestRendererBackup");
}

ViewerCurrentFrameRequestRendererBackup::~ViewerCurrentFrameRequestRendererBackup()
{
    stopThreadBeforeDestruction();
}

GenericSchedulerThread::ThreadStateEnum
ViewerCurrentFrameRequestRendererBackup::threadLoopOnce(const GenericThreadStartArgsPtr& inArgs)
{
    CurrentFrameFunctorArgsPtr args = std::dynamic_pointer_cast<CurrentFrameFunctorArgs>(inArgs);

    assert(args);
    RenderCurrentFrameFunctorRunnable task(args);
    task.run();

    return eThreadStateActive;
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_OutputSchedulerThread.cpp"
