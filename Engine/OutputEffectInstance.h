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

#ifndef Engine_OutputEffectInstance_h
#define Engine_OutputEffectInstance_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>

#include <QMutex>

#include "Engine/EffectInstance.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"


class QThread;


NATRON_NAMESPACE_ENTER

class OutputEffectInstance
    : public EffectInstance
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

private:
    struct RenderSequenceArgs
    {
        BlockingBackgroundRender* renderController;
        std::vector<ViewIdx> viewsToRender;
        int firstFrame;
        int lastFrame;
        int frameStep;
        bool useStats;
        bool blocking;
        unsigned int mipMapLevel = 0; // the render scale (RenderScale::fromMipmapLevel())
    };

    // protects _renderSequenceRequests, _nextRenderWaitsForHeldValues and _renderEndSerial; never held while a
    // render starts or a waiting caller is released (notifyFinished())
    mutable QMutex _outputEffectDataLock;
    // the front one renders; the others wait for it, and, once it ended, for launchRenderIfNothingHeld() on the
    // scheduler thread, or for onRenderEnded() on the main thread when values were held
    // (_nextRenderWaitsForHeldValues, set by takeFinishedRender())
    std::list<RenderSequenceArgs> _renderSequenceRequests;
    bool _nextRenderWaitsForHeldValues;
    // onRenderEnded() sets the values held during the render (main thread only)
    bool _settingHeldValues;
    // changes at each end of a render, when the main thread claims that end (onRenderEnded()) and when the next render
    // starts: a late onRenderEnded() neither ends a render nor starts one (it only sets the values held meanwhile), and
    // the scheduler thread doesn't start the next render once the main thread has claimed the end
    unsigned _renderEndSerial;
    RenderEnginePtr _engine;

public:

    OutputEffectInstance(NodePtr node);

protected:
    OutputEffectInstance(const OutputEffectInstance& other);

public:
    virtual ~OutputEffectInstance();

    virtual bool isOutput() const OVERRIDE
    {
        return true;
    }

    RenderEnginePtr getRenderEngine() const
    {
        return _engine;
    }

    /**
     * @brief Returns true if a sequential render is being aborted
     **/
    bool isSequentialRenderBeingAborted() const;

    /**
     * @brief Is this node currently doing playback ?
     **/
    bool isDoingSequentialRender() const;

    /**
     * @brief Starts rendering of all the sequence available, from start to end.
     * This function is meant to be called for on-disk renderer only (i.e: not viewers).
     * mipMapLevel: the render scale (RenderScale::fromMipmapLevel()) at which the frames are rendered and written
     **/
    void renderFullSequence(bool isBlocking, bool enableRenderStats, BlockingBackgroundRender* renderController, int first, int last, int frameStep,
                            unsigned int mipMapLevel = 0);

    /**
     * @brief Called by the scheduler at the end of a render, before it posts onRenderEnded(serial) to the main thread:
     * removes the render from the requests, and makes the next one wait (launchRenderIfNothingHeld(),
     * onRenderEnded()). Returns the controller of a blocking render, to be notified
     * (BlockingBackgroundRender::notifyFinished()) once onRenderEnded() is posted.
     **/
    BlockingBackgroundRender* takeFinishedRender(unsigned* serial) WARN_UNUSED_RETURN;

    /**
     * @brief Called by the scheduler after takeFinishedRender(), on its thread: when no value was held during the
     * render, and unless the main thread has claimed the end (onRenderEnded()), ends the render to disk and starts
     * the next render of this node; otherwise onRenderEnded() does.
     **/
    void launchRenderIfNothingHeld(unsigned serial);

    /**
     * @brief Called on the main thread after each render of this node, after its afterRender callback
     * (DefaultScheduler::endRender() posts it): unless launchRenderIfNothingHeld() did, claims the end, ends the render
     * to disk (setDiskRenderInProgress()), sets the values held during it (applyValuesQueuedDuringDiskRender()), and
     * starts the next render of this node (launchRenderWaitingForHeldValues()); late, it only sets the values held
     * meanwhile. RenderEngine::renderEnded() comes after it.
     **/
    void onRenderEnded(unsigned serial);

    /**
     * @brief Starts the render of this node that waits for onRenderEnded(), once the values held during the last one
     * are set: by onRenderEnded(), or, when a viewer renders the node then, at the end of that render
     * (Node::dequeueActions(), EffectInstance::startRenderWaitingForHeldValues()). Main thread only.
     **/
    void launchRenderWaitingForHeldValues();

private:
    // the main thread's claim of the end of a render (onRenderEnded()): true if serial is that of the last end and the
    // next render still waits for it; the scheduler thread then can't start it (launchRenderIfNothingHeld())
    bool claimRenderEnd(unsigned serial) WARN_UNUSED_RETURN;

    // ends the wait of the next render: false if it has ended already, if there is no next render, or, given a
    // serial, if the end of the render with that serial was claimed meanwhile
    bool takeRenderWaitingForHeldValues(RenderSequenceArgs* args, const unsigned* serial = NULL) WARN_UNUSED_RETURN;

public:

    /**
     * @brief Releases the blocking callers (app.render(), BlockingBackgroundRender) of every queued render sequence, as
     * if they had ended, and empties the queue: the render engine will render none of them (it refused the next one, or
     * a quit dropped it). No render end (DefaultScheduler::endRender()) will release them.
     **/
    void releaseRenderSequenceRequests();

    void renderCurrentFrame(bool canAbort);

    void renderCurrentFrameWithRenderStats(bool canAbort);

    bool ifInfiniteclipRectToProjectDefault(RectD* rod) const;


    virtual void initializeData() OVERRIDE FINAL;
    virtual void reportStats(int time, ViewIdx view, double wallTime, const std::map<NodePtr, NodeRenderStats > & stats);

protected:

    void createWriterPath();

    void launchRenderSequence(const RenderSequenceArgs& args);

    /**
     * @brief Creates the engine that will control the output rendering
     **/
    virtual RenderEngine* createRenderEngine();
};

NATRON_NAMESPACE_EXIT

#endif // Engine_OutputEffectInstance_h
