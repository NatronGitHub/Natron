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

#include "OutputEffectInstance.h"

#include <map>
#include <sstream>
#include <algorithm> // min, max
#include <fstream>
#include <cassert>
#include <stdexcept>

#include <QReadWriteLock>
#include <QCoreApplication>
#include <QThread>
#include <QRegularExpression>
#include <QtConcurrentMap> // QtConcurrent
#include <QtConcurrentRun> // QtConcurrent


#include <SequenceParsing.h> // for removePath

#include "Global/QtCompat.h"
#include "Global/FStreamsSupport.h"

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/BlockingBackgroundRender.h"
#include "Engine/DiskCacheNode.h"
#include "Engine/Image.h"
#include "Engine/ImageParams.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Log.h"
#include "Engine/Node.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/OfxImageEffectInstance.h"
#include "Engine/OutputSchedulerThread.h"
#include "Engine/PluginMemory.h"
#include "Engine/Project.h"
#include "Engine/RenderStats.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoDrawableItem.h"
#include "Engine/Settings.h"
#include "Engine/Timer.h"
#include "Engine/Transform.h"
#include "Engine/ViewerInstance.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"

//#define NATRON_ALWAYS_ALLOCATE_FULL_IMAGE_BOUNDS


NATRON_NAMESPACE_ENTER


OutputEffectInstance::OutputEffectInstance(NodePtr node)
    : EffectInstance(node)
    , _outputEffectDataLock()
    , _renderSequenceRequests()
    , _nextRenderWaitsForHeldValues(false)
    , _settingHeldValues(false)
    , _renderEndSerial(0)
    , _engine()
{
}

OutputEffectInstance::OutputEffectInstance(const OutputEffectInstance& other)
: EffectInstance(other)
, _outputEffectDataLock()
, _renderSequenceRequests()
, _nextRenderWaitsForHeldValues(false)
, _settingHeldValues(false)
, _renderEndSerial(0)
, _engine(other._engine)
{
}

OutputEffectInstance::~OutputEffectInstance()
{
    // A blocking render whose request still waits here (queued behind a render whose end, posted to the main thread,
    // is dropped with this node) would wait forever: it returns, nothing rendered. The scheduler holds a shared pointer
    // to this node while it takes the finished render, so none of these was notified already (takeFinishedRender()).
    std::list<RenderSequenceArgs> requests;
    {
        QMutexLocker k(&_outputEffectDataLock);
        requests.swap(_renderSequenceRequests);
    }
    for (const RenderSequenceArgs& args : requests) {
        if (args.renderController) {
            args.renderController->notifyFinished();
        }
    }
}

void
OutputEffectInstance::renderCurrentFrame(bool canAbort)
{
    _engine->renderCurrentFrame(getApp()->isRenderStatsActionChecked(), canAbort);
}

void
OutputEffectInstance::renderCurrentFrameWithRenderStats(bool canAbort)
{
    _engine->renderCurrentFrame(true, canAbort);
}

bool
OutputEffectInstance::ifInfiniteclipRectToProjectDefault(RectD* rod) const
{
    if ( !getApp()->getProject() ) {
        return false;
    }
    /*If the rod is infinite clip it to the project's default*/
    Format projectDefault;
    getApp()->getProject()->getProjectDefaultFormat(&projectDefault);
    // BE CAREFUL:
    // std::numeric_limits<int>::infinity() does not exist (check std::numeric_limits<int>::has_infinity)
    // an int can not be equal to (or compared to) std::numeric_limits<double>::infinity()
    bool isRodProjectFormat = false;
    if (rod->left() <= kOfxFlagInfiniteMin) {
        rod->set_left( projectDefault.left() );
        isRodProjectFormat = true;
    }
    if (rod->bottom() <= kOfxFlagInfiniteMin) {
        rod->set_bottom( projectDefault.bottom() );
        isRodProjectFormat = true;
    }
    if (rod->right() >= kOfxFlagInfiniteMax) {
        rod->set_right( projectDefault.right() );
        isRodProjectFormat = true;
    }
    if (rod->top() >= kOfxFlagInfiniteMax) {
        rod->set_top( projectDefault.top() );
        isRodProjectFormat = true;
    }

    return isRodProjectFormat;
}

void
OutputEffectInstance::renderFullSequence(bool isBlocking,
                                         bool enableRenderStats,
                                         BlockingBackgroundRender* renderController,
                                         int first,
                                         int last,
                                         int frameStep,
                                         unsigned int mipMapLevel)
{
    int viewsCount = getApp()->getProject()->getProjectViewsCount();
    const ViewIdx mainView(0);
    std::vector<ViewIdx> viewsToRender(viewsCount);

    for (int i = 0; i < viewsCount; ++i) {
        viewsToRender[i] = ViewIdx(i);
    }

    ///The effect is sequential (e.g: WriteFFMPEG), and thus cannot render multiple views, we have to choose one
    ///We pick the user defined main view in the project settings
    SequentialPreferenceEnum sequentiallity = getSequentialPreference();
    bool canOnlyHandleOneView = sequentiallity == eSequentialPreferenceOnlySequential || sequentiallity == eSequentialPreferencePreferSequential;

    if (canOnlyHandleOneView) {
        viewsToRender.clear();
        viewsToRender.push_back(mainView);
    }

    KnobIPtr outputFileNameKnob = getKnobByName(kOfxImageEffectFileParamName);
    KnobOutputFile* outputFileName = outputFileNameKnob ? dynamic_cast<KnobOutputFile*>( outputFileNameKnob.get() ) : 0;
    std::string pattern = outputFileName ? outputFileName->getValue() : std::string();

    if ( isViewAware() ) {
        //If the Writer is view aware, check if it wants to render all views at once or not
        std::size_t foundViewPattern = pattern.find("%v");
        if (foundViewPattern == std::string::npos) {
            foundViewPattern = pattern.find("%V");
        }
        if (foundViewPattern == std::string::npos) {
            ///No view pattern
            ///all views will be overwritten to the same file
            ///If this is WriteOIIO, check the parameter "viewsSelector" to determine if the user wants to encode all
            ///views to a single file or not
            KnobIPtr viewsKnob = getKnobByName(kWriteOIIOParamViewsSelector);
            bool hasViewChoice = false;
            if ( viewsKnob && !viewsKnob->getIsSecret() ) {
                KnobChoice* viewsChoice = dynamic_cast<KnobChoice*>( viewsKnob.get() );
                if (viewsChoice) {
                    hasViewChoice = true;
                    int viewChoice_i = viewsChoice->getValue();
                    if (viewChoice_i == 0) { // the "All" choice
                        viewsToRender.clear();
                        // note: if the plugin renders all views to a single file, then rendering view 0 will do the job.
                        viewsToRender.push_back( ViewIdx(0) );
                    } else {
                        //The user has specified a view
                        viewsToRender.clear();
                        assert(viewChoice_i >= 1);
                        viewsToRender.push_back( ViewIdx(viewChoice_i - 1) );
                    }
                }
            }
            if (!hasViewChoice) {
                if (viewsToRender.size() > 1) {
                    std::string mainViewName;
                    const std::vector<std::string>& viewNames = getApp()->getProject()->getProjectViewNames();
                    if ( mainView < (int)viewNames.size() ) {
                        mainViewName = viewNames[mainView];
                    }
                    QString message = tr("%1 does not support multi-view, only the view %2 will be rendered.")
                    .arg( QString::fromUtf8( getNode()->getLabel_mt_safe().c_str() ) )
                    .arg( QString::fromUtf8( mainViewName.c_str() ) );
                    if (!renderController) {
                        message.append( QChar::fromLatin1('\n') );
                        message.append( QString::fromUtf8("You can use the %v or %V indicator in the filename to render to separate files.\n"
                                                          "Would you like to continue?") );
                        StandardButtonEnum rep = Dialogs::questionDialog(tr("Multi-view support").toStdString(), message.toStdString(), false, StandardButtons(eStandardButtonOk | eStandardButtonCancel), eStandardButtonOk);
                        if (rep != eStandardButtonOk) {
                            return;
                        }
                    } else {
                        Dialogs::warningDialog( tr("Multi-view support").toStdString(), message.toStdString() );
                    }
                }
                //Render the main-view only...
                viewsToRender.clear();
                viewsToRender.push_back(mainView);
            }
        } else {
            ///The user wants to write each view into a separate file
            ///This will disregard the content of kWriteOIIOParamViewsSelector and the Writer
            ///should write one view per-file.
        }


    } else { // !isViewAware
        if (viewsToRender.size() > 1) {
            std::string mainViewName;
            const std::vector<std::string>& viewNames = getApp()->getProject()->getProjectViewNames();
            if ( mainView < (int)viewNames.size() ) {
                mainViewName = viewNames[mainView];
            }
            QString message = tr("%1 does not support multi-view, only the view %2 will be rendered.")
                              .arg( QString::fromUtf8( getNode()->getLabel_mt_safe().c_str() ) )
                              .arg( QString::fromUtf8( mainViewName.c_str() ) );
            if (!renderController) {
                message.append( QChar::fromLatin1('\n') );
                message.append( QString::fromUtf8("You can use the %v or %V indicator in the filename to render to separate files.\n"
                                                  "Would you like to continue?") );
                StandardButtonEnum rep = Dialogs::questionDialog(tr("Multi-view support").toStdString(), message.toStdString(), false, StandardButtons(eStandardButtonOk | eStandardButtonCancel), eStandardButtonOk);
                if (rep != eStandardButtonOk) {
                    // Notify progress that we were aborted
                    getRenderEngine()->s_renderFinished(1);

                    return;
                }
            } else {
                Dialogs::warningDialog( tr("Multi-view support").toStdString(), message.toStdString() );
            }
        }
    }

    if (first != last && !isVideoWriter() && isWriter()) {
        // We render a sequence, check that the user wants to render multiple images
        // Look first for # character
        std::size_t foundHash = pattern.find_first_of("#");
        if (foundHash == std::string::npos) {
            // Look for printf style numbering
            QRegularExpression exp( QString::fromUtf8("%[0-9]*d") );
            QString qp(QString::fromUtf8(pattern.c_str()));
            if (!qp.contains(exp)) {
                QString message = tr("You are trying to render the frame range [%1 - %2] but you did not specify any hash ('#') character(s) or printf-like format ('%d') for the padding. This will result in the same image being overwritten multiple times.").arg(first).arg(last);
                if (!renderController) {
                    message += tr("Would you like to continue?");
                    StandardButtonEnum rep = Dialogs::questionDialog(tr("Image Sequence").toStdString(), message.toStdString(), false, StandardButtons(eStandardButtonOk | eStandardButtonCancel), eStandardButtonOk);
                    if (rep != eStandardButtonOk) {
                        // Notify progress that we were aborted, and start the next render of the render queue
                        getRenderEngine()->s_renderFinished(1);
                        getRenderEngine()->s_renderEnded();

                        return;
                    }
                } else {
                    Dialogs::warningDialog( tr("Image Sequence").toStdString(), message.toStdString() );
                }
                
            }
        }
    }
    RenderSequenceArgs args;
    {
        QMutexLocker k(&_outputEffectDataLock);
        args.firstFrame = first;
        args.lastFrame = last;
        args.frameStep = frameStep;
        args.renderController = renderController;
        args.useStats = enableRenderStats;
        args.blocking = isBlocking;
        args.viewsToRender = viewsToRender;
        args.mipMapLevel = mipMapLevel;
        _renderSequenceRequests.push_back(args);
        if ( (_renderSequenceRequests.size() > 1) || _nextRenderWaitsForHeldValues ) {
            // The node is already rendering a sequence, or its last one has not ended: queue it,
            // launchRenderIfNothingHeld(), or onRenderEnded() when values were held, starts it
            return;
        }
    }
    launchRenderSequence(args);
} // OutputEffectInstance::renderFullSequence

void
OutputEffectInstance::launchRenderSequence(const RenderSequenceArgs& args)
{
    createWriterPath();

    ///If you want writers to render backward (from last to first), just change the flag in parameter here
    if ( _engine->renderFrameRange(args.blocking,
                                   args.useStats,
                                   args.firstFrame,
                                   args.lastFrame,
                                   args.frameStep,
                                   args.viewsToRender,
                                   eRenderDirectionForward,
                                   args.mipMapLevel) ) {
        return;
    }
    // The render engine refused the render: a quit is under way, or its node is going away (a quit without restarts).
    // Nothing will render this request or the ones queued after it: their blocking callers waited forever before.
    releaseRenderSequenceRequests();
}

void
OutputEffectInstance::releaseRenderSequenceRequests()
{
    std::list<RenderSequenceArgs> released;
    {
        QMutexLocker k(&_outputEffectDataLock);
        released.swap(_renderSequenceRequests);
    }
    // without the lock: a released caller may queue a new render at once
    for (std::list<RenderSequenceArgs>::const_iterator it = released.begin(); it != released.end(); ++it) {
        if (it->renderController) {
            it->renderController->notifyFinished();
        }
    }
}

void
OutputEffectInstance::createWriterPath()
{
    ///Make sure that the file path exists
    KnobIPtr fileParam = getKnobByName(kOfxImageEffectFileParamName);

    if (fileParam) {
        KnobStringBase* isString = dynamic_cast<KnobStringBase*>( fileParam.get() );
        if (isString) {
            std::string pattern = isString->getValue();
            std::string path = SequenceParsing::removePath(pattern);
            std::map<std::string, std::string> env;
            getApp()->getProject()->getEnvironmentVariables(env);
            Project::expandVariable(env, path);
            if ( !path.empty() ) {
                QDir().mkpath( QString::fromUtf8( path.c_str() ) );
            }
        }
    }
}

BlockingBackgroundRender*
OutputEffectInstance::takeFinishedRender(unsigned* serial)
{
    QMutexLocker k(&_outputEffectDataLock);
    BlockingBackgroundRender* controller = NULL;
    if ( !_renderSequenceRequests.empty() ) {
        controller = _renderSequenceRequests.front().renderController;
        _renderSequenceRequests.pop_front();
    }
    // set before onRenderEnded() is posted: a request that comes meanwhile waits for launchRenderIfNothingHeld() or
    // onRenderEnded()
    _nextRenderWaitsForHeldValues = true;
    *serial = ++_renderEndSerial;

    return controller;
}

bool
OutputEffectInstance::claimRenderEnd(unsigned serial)
{
    QMutexLocker k(&_outputEffectDataLock);
    if ( !_nextRenderWaitsForHeldValues || (serial != _renderEndSerial) ) {
        return false;
    }
    // the next render keeps waiting, for launchRenderWaitingForHeldValues() once the values are set
    ++_renderEndSerial;

    return true;
}

bool
OutputEffectInstance::takeRenderWaitingForHeldValues(RenderSequenceArgs* args,
                                                     const unsigned* serial)
{
    QMutexLocker k(&_outputEffectDataLock);
    if (!_nextRenderWaitsForHeldValues) {
        // the scheduler thread (launchRenderIfNothingHeld()) or the main thread (launchRenderWaitingForHeldValues())
        // started it already
        return false;
    }
    if ( serial && (*serial != _renderEndSerial) ) {
        // the main thread claimed the end (onRenderEnded()): it may be setting the held values, and starts the next
        // render once they are set
        return false;
    }
    _nextRenderWaitsForHeldValues = false;
    // the onRenderEnded() still to come of the render that ended is now late: it must neither end the render to disk
    // of the next one nor start another
    ++_renderEndSerial;
    if ( _renderSequenceRequests.empty() ) {
        return false;
    }
    *args = _renderSequenceRequests.front();

    return true;
}

void
OutputEffectInstance::launchRenderIfNothingHeld(unsigned serial)
{
    // As in 2.5, the scheduler thread starts the next render itself when no value was held during the render (by this
    // node or by a parameter that it listens to): a render from a thread other than the main one must not need the
    // main thread to handle events (e.g. while it waits for that thread in Python). Held values are set by
    // onRenderEnded() on the main thread first, in the order they were set (any parameter held for a render to disk,
    // this one or another, takes that way).
    if ( hasValuesHeldDuringDiskRender() || KnobHelper::hasKnobsHeldForDiskRender() ) {
        return;
    }
    // The next render starts on this thread, after this function returns: it can't set the flag before.
    setDiskRenderInProgress(false);
    // A value whose set saw the flag before it was cleared may have been held meanwhile: onRenderEnded() sets it and
    // starts the next render
    if ( hasValuesHeldDuringDiskRender() || KnobHelper::hasKnobsHeldForDiskRender() ) {
        return;
    }
    // (unless the main thread claimed the end: the queues may be empty while it still sets the values, in the
    // param changed callbacks or on the nodes that this one follows)
    RenderSequenceArgs args;
    if ( takeRenderWaitingForHeldValues(&args, &serial) ) {
        launchRenderSequence(args);
    }
}

void
OutputEffectInstance::onRenderEnded(unsigned serial)
{
    assert( QThread::currentThread() == qApp->thread() );
    if ( !claimRenderEnd(serial) ) {
        // the scheduler thread ended it (launchRenderIfNothingHeld()), and may have started the next render: only set
        // a value held just before it cleared the flag, not on a node that renders to disk again (applyHeldValues())
        applyValuesQueuedDuringDiskRender();

        return;
    }
    // until now the values set on the node were held, also those set by a Python thread after afterRender
    setDiskRenderInProgress(false);
    _settingHeldValues = true;
    applyValuesQueuedDuringDiskRender();
    _settingHeldValues = false;
    launchRenderWaitingForHeldValues();
}

void
OutputEffectInstance::launchRenderWaitingForHeldValues()
{
    assert( QThread::currentThread() == qApp->thread() );
    {
        QMutexLocker k(&_outputEffectDataLock);
        if (!_nextRenderWaitsForHeldValues) {
            return;
        }
    }
    // (its own end dequeues the values of a node that a viewer renders, and calls this again).
    // isDiskRenderInProgress(): the flag can't be set again before the render that sets it ends, and then it waits
    // once more; a render that failed in DefaultScheduler::aboutToStartRender() was never marked in progress, and
    // DefaultScheduler::endRender() makes the next one wait all the same, until now.
    if ( _settingHeldValues || isDiskRenderInProgress() || hasValuesHeldDuringDiskRender() ) {
        return;
    }
    RenderSequenceArgs newArgs;
    if ( takeRenderWaitingForHeldValues(&newArgs) ) {
        launchRenderSequence(newArgs);
    }
}

bool
OutputEffectInstance::isSequentialRenderBeingAborted() const
{
    return _engine ? _engine->isSequentialRenderBeingAborted() : false;
}

bool
OutputEffectInstance::isDoingSequentialRender() const
{
    return _engine ? _engine->isDoingSequentialRender() : false;
}

void
OutputEffectInstance::initializeData()
{
    _engine.reset( createRenderEngine() );
}

RenderEngine*
OutputEffectInstance::createRenderEngine()
{
    OutputEffectInstancePtr thisShared = std::dynamic_pointer_cast<OutputEffectInstance>( shared_from_this() );

    assert(thisShared);

    return new RenderEngine(thisShared);
}

void
OutputEffectInstance::reportStats(int time,
                                  ViewIdx view,
                                  double wallTime,
                                  const std::map<NodePtr, NodeRenderStats > & stats)
{
    std::string filename;
    KnobIPtr fileKnob = getKnobByName(kOfxImageEffectFileParamName);

    if (fileKnob) {
        KnobOutputFile* strKnob = dynamic_cast<KnobOutputFile*>( fileKnob.get() );
        if  (strKnob) {
            QString qfileName = strKnob->generateFileNameAtTime(time, view);
            QtCompat::removeFileExtension(qfileName);
            qfileName.append( QString::fromUtf8("-stats.txt") );
            filename = qfileName.toStdString();
            // with the project paths expanded, as the encoder gets its file: a project saves a file in its folder as
            // [Project]/out.exr (#3097); its symbolic links are not resolved, as in 2.5, which wrote the path as given
            getApp()->getProject()->expandFilePath(filename);
        }
    }

    //If there's no filename knob, do not write anything
    if ( filename.empty() ) {
        std::cout << tr("Cannot write render statistics file: "
                        "%1 does not seem to have a parameter named \"filename\" "
                        "to determine the location where to write the stats file.")
            .arg( QString::fromUtf8( getScriptName_mt_safe().c_str() ) ).toStdString();

        return;
    }


    FStreamsSupport::ofstream ofile;
    FStreamsSupport::open(&ofile, filename);
    if (!ofile) {
        std::cout << tr("Failure to write render statistics file.").toStdString() << std::endl;

        return;
    }

    ofile << "Time spent to render frame (wall clock time): " << Timer::printAsTime(wallTime, false).toStdString() << std::endl;
    for (std::map<NodePtr, NodeRenderStats >::const_iterator it = stats.begin(); it != stats.end(); ++it) {
        ofile << "------------------------------- " << it->first->getScriptName_mt_safe() << "------------------------------- " << std::endl;
        ofile << "Time spent rendering: " << Timer::printAsTime(it->second.getTotalTimeSpentRendering(), false).toStdString() << std::endl;
        const RectD & rod = it->second.getRoD();
        ofile << "Region of definition: x1 = " << rod.x1  << " y1 = " << rod.y1 << " x2 = " << rod.x2 << " y2 = " << rod.y2 << std::endl;
        ofile << "Is Identity to Effect? ";
        NodePtr identity = it->second.getInputImageIdentity();
        if (identity) {
            ofile << "Yes, to " << identity->getScriptName_mt_safe() << std::endl;
        } else {
            ofile << "No" << std::endl;
        }
        ofile << "Has render-scale support? ";
        if ( it->second.isRenderScaleSupportEnabled() ) {
            ofile << "Yes";
        } else {
            ofile << "No";
        }
        ofile << std::endl;
        ofile << "Has tiles support? ";
        if ( it->second.isTilesSupportEnabled() ) {
            ofile << "Yes";
        } else {
            ofile << "No";
        }
        ofile << std::endl;
        ofile << "Channels processed: ";

        std::bitset<4> processChannels = it->second.getChannelsRendered();
        if (processChannels[0]) {
            ofile << "red ";
        }
        if (processChannels[1]) {
            ofile << "green ";
        }
        if (processChannels[2]) {
            ofile << "blue ";
        }
        if (processChannels[3]) {
            ofile << "alpha";
        }
        ofile << std::endl;

        ofile << "Output alpha premultiplication: ";
        switch ( it->second.getOutputPremult() ) {
        case eImagePremultiplicationOpaque:
            ofile << "opaque";
            break;
        case eImagePremultiplicationPremultiplied:
            ofile << "premultiplied";
            break;
        case eImagePremultiplicationUnPremultiplied:
            ofile << "unpremultiplied";
            break;
        }
        ofile << std::endl;

        ofile << "Mipmap level(s) rendered: ";
        for (std::set<unsigned int>::const_iterator it2 = it->second.getMipmapLevelsRendered().begin(); it2 != it->second.getMipmapLevelsRendered().end(); ++it2) {
            ofile << *it2 << ' ';
        }
        ofile << std::endl;
        int nbCacheMiss, nbCacheHit, nbCacheHitButDownscaled;
        it->second.getCacheAccessInfos(&nbCacheMiss, &nbCacheHit, &nbCacheHitButDownscaled);
        ofile << "Nb cache hit: " << nbCacheHit << std::endl;
        ofile << "Nb cache miss: " << nbCacheMiss << std::endl;
        ofile << "Nb cache hit requiring mipmap downscaling: " << nbCacheHitButDownscaled << std::endl;

        const std::set<std::string> & planes = it->second.getPlanesRendered();
        ofile << "Plane(s) rendered: ";
        for (std::set<std::string>::const_iterator it2 = planes.begin(); it2 != planes.end(); ++it2) {
            ofile << *it2 << ' ';
        }
        ofile << std::endl;

        std::list<std::pair<RectI, NodePtr> > identityRectangles = it->second.getIdentityRectangles();
        const std::list<RectI> & renderedRectangles = it->second.getRenderedRectangles();

        ofile << "Identity rectangles: " << identityRectangles.size() << std::endl;
        for (std::list<std::pair<RectI, NodePtr> > ::iterator it2 = identityRectangles.begin(); it2 != identityRectangles.end(); ++it2) {
            ofile << "Origin: " << it2->second->getScriptName_mt_safe() << ", rect: x1 = " << it2->first.x1
                  << " y1 = " << it2->first.y1 << " x2 = " << it2->first.x2 << " y2 = " << it2->first.y2 << std::endl;
        }

        ofile << "Rectangles rendered: " << renderedRectangles.size() << std::endl;
        for (std::list<RectI>::const_iterator it2 = renderedRectangles.begin(); it2 != renderedRectangles.end(); ++it2) {
            ofile << "x1 = " << it2->x1 << " y1 = " << it2->y1 << " x2 = " << it2->x2 << " y2 = " << it2->y2 << std::endl;
        }
    }
} // OutputEffectInstance::reportStats

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_OutputEffectInstance.cpp"
