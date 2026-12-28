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

#ifndef TRACKERCONTEXT_H
#define TRACKERCONTEXT_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <functional>
#include <list>
#include <set>

#include "Global/GlobalDefines.h"

#include <QMutex>
#include <QThread>

#include "Global/KeySymbols.h"
#include "Engine/EngineFwd.h"
#include "Engine/ChoiceOption.h"
#include "Engine/RectI.h"
#include "Engine/RectD.h"
#include "Engine/GenericSchedulerThread.h"
#include "Engine/Transform.h"
#include "Engine/ViewIdx.h"

// The major versions of the Tracker (TrackerNode::getMajorVersion(), #2916). Version 1 is the Tracker of Natron 2.5,
// which the projects and the PyPlugs of Natron 2.5 create (they save the major): it has a Transform 1 and a CornerPin 1
// inside, whose Clamp limits the ringing of the sharp filters to the range of the nearby source values, and renders as
// in Natron 2.5. It is obsolete: kept out of the menus, but created by the projects and scripts that ask for it.
// Version 2, which new Trackers are, has a Transform 2 and a CornerPin 2 inside: their Clamp sets the negative values
// to 0, Deringing limits the ringing as Clamp did in version 1 (one filtering pass at a time), and the Tracker has
// their Deringing, Downscale Filtering and Extend Edges too.
#define kTrackerNodeMajorVersion1 1
#define kTrackerNodeMajorVersion 2

// The major version of the TrackerPM plug-in of the pattern-matching track markers (TrackMarkerPM::initializeKnobs()),
// whose parameters Natron reads and sets (#2930)
#define kTrackerPMMajorVersion 1

namespace mv {
class AutoTrack;
}


NATRON_NAMESPACE_ENTER

// The major versions of the Transform and CornerPin plug-ins that a Tracker of the major trackerMajorVersion creates,
// inside it and on export (and the export of the Tracker panel of Natron 1 projects, TrackerPanelV1, as a Tracker 1),
// so that their parameters mean the same as the Tracker's. A later major of either plug-in is a new major of the
// Tracker if it changes a meaning.
// Transform 2.0 and CornerPin 2.2 are the first with the new Clamp and Deringing; version 1 has the Clamp of 2.5.
constexpr int kTrackerTransformNatron25MajorVersion = 1;
constexpr int kTrackerTransformLatestMajorVersion = 2;

inline int
trackerTransformMajorVersion(int trackerMajorVersion)
{
    return (trackerMajorVersion >= kTrackerNodeMajorVersion) ? kTrackerTransformLatestMajorVersion : kTrackerTransformNatron25MajorVersion;
}

// The same majors as Transform's (CornerPin 1 is the CornerPin of Natron 2.5)
inline int
trackerCornerPinMajorVersion(int trackerMajorVersion)
{
    return trackerTransformMajorVersion(trackerMajorVersion);
}

class TrackerParamsProvider
{
    mutable QMutex _trackParamsMutex; //< protects _centerTrack and _updateViewer
    bool _centerTrack;
    bool _updateViewer;

public:

    TrackerParamsProvider()
        : _trackParamsMutex()
        , _centerTrack(false)
        , _updateViewer(false)
    {
    }

    virtual ~TrackerParamsProvider()
    {
    }

    void setCenterOnTrack(bool centerTrack)
    {
        QMutexLocker k(&_trackParamsMutex);

        _centerTrack = centerTrack;
    }

    void setUpdateViewer(bool updateViewer)
    {
        QMutexLocker k(&_trackParamsMutex);

        _updateViewer =  updateViewer;
    }

    bool getCenterOnTrack() const
    {
        QMutexLocker k(&_trackParamsMutex);

        return _centerTrack;
    }

    bool getUpdateViewer() const
    {
        QMutexLocker k(&_trackParamsMutex);

        return _updateViewer;
    }
};

class TrackerContextPrivate;
class TrackerContext
    : public QObject
    , public std::enable_shared_from_this<TrackerContext>
, public TrackerParamsProvider
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

public:

    enum TrackSelectionReason
    {
        eTrackSelectionSettingsPanel,
        eTrackSelectionViewer,
        eTrackSelectionInternal,
    };

private:
    struct MakeSharedEnabler;

    // constructors should be privatized in any class that derives from std::enable_shared_from_this<>

    TrackerContext(const NodePtr &node);

public:
    static TrackerContextPtr create(const NodePtr &node);

    virtual ~TrackerContext();

    void load(const TrackerContextSerialization& serialization);

    void save(TrackerContextSerialization* serialization) const;


    NodePtr getNode() const;
    KnobChoicePtr getCorrelationScoreTypeKnob() const;
    KnobBoolPtr getEnabledKnob() const;
    KnobPagePtr getTrackingPageKnob() const;

    KnobIntPtr getDefaultMarkerPatternWinSizeKnob() const;

    KnobIntPtr getDefaultMarkerSearchWinSizeKnob() const;

    KnobChoicePtr getDefaultMotionModelKnob() const;

    bool isTrackerPMEnabled() const;

    // A new track, which uses pattern matching if the node's parameter says so (isTrackerPMEnabled())
    TrackMarkerPtr createMarker();
    // A new track, which uses pattern matching (TrackMarkerPM) or not (TrackMarker)
    TrackMarkerPtr createMarker(bool usePatternMatching);

    int getMarkerIndex(const TrackMarkerPtr& marker) const;

    TrackMarkerPtr getPrevMarker(const TrackMarkerPtr& marker, bool loop) const;
    TrackMarkerPtr getNextMarker(const TrackMarkerPtr& marker, bool loop) const;

    void appendMarker(const TrackMarkerPtr& marker);

    void insertMarker(const TrackMarkerPtr& marker, int index);

    void removeMarker(const TrackMarkerPtr& marker);

    TrackMarkerPtr getMarkerByName(const std::string & name) const;

    std::string generateUniqueTrackName(const std::string& baseName);

    int getTimeLineFirstFrame() const;
    int getTimeLineLastFrame() const;

    /**
     * @brief Tracks the selected markers over the range defined by [start,end[ (end pointing to the frame
     * after the last one, a la STL).
     **/
    void trackSelectedMarkers(int start, int end, int frameStep, OverlaySupport* viewer);
    void trackMarkers(const std::list<TrackMarkerPtr>& marks,
                      int start,
                      int end,
                      int frameStep,
                      OverlaySupport* viewer);


    void abortTracking();

    void abortTracking_blocking();

    bool isCurrentlyTracking() const;

    // Whether a tracking is running or was asked for and did not start yet: unlike isCurrentlyTracking(), it is true
    // as soon as trackMarkers() returns
    bool isTrackingQueuedOrActive() const;

    void quitTrackerThread_non_blocking();

    bool hasTrackerThreadQuit() const;

    void quitTrackerThread_blocking(bool allowRestart);

    void beginEditSelection(TrackSelectionReason reason);

    void endEditSelection(TrackSelectionReason reason);

    void addTracksToSelection(const std::list<TrackMarkerPtr>& marks, TrackSelectionReason reason);
    void addTrackToSelection(const TrackMarkerPtr& mark, TrackSelectionReason reason);

    void removeTracksFromSelection(const std::list<TrackMarkerPtr>& marks, TrackSelectionReason reason);
    void removeTrackFromSelection(const TrackMarkerPtr& mark, TrackSelectionReason reason);

    void clearSelection(TrackSelectionReason reason);

    void selectAll(TrackSelectionReason reason);

    void getAllMarkers(std::vector<TrackMarkerPtr>* markers) const;

    void getSelectedMarkers(std::list<TrackMarkerPtr>* markers) const;

    void getAllEnabledMarkers(std::vector<TrackMarkerPtr>* markers) const;

    bool isMarkerSelected(const TrackMarkerPtr& marker) const;

    static void getMotionModelsAndHelps(bool addPerspective,
                                        std::vector<ChoiceOption>* models);


    int getTransformReferenceFrame() const;

    void goToPreviousKeyFrame(int time);
    void goToNextKeyFrame(int time);

    void resetTransformCenter();

    NodePtr getCurrentlySelectedTransformNode() const;

    void drawInternalNodesOverlay(double time,
                                  const RenderScale& scale,
                                  ViewIdx view,
                                  OverlaySupport* viewer);

    bool onOverlayPenDownInternalNodes(double time,
                                       const RenderScale & renderScale,
                                       ViewIdx view, const QPointF & viewportPos, const QPointF & pos, double pressure, double timestamp, PenType pen, KeyboardModifiers modifiers, OverlaySupport* viewer) WARN_UNUSED_RETURN;

    bool onOverlayPenMotionInternalNodes(double time,
                                         const RenderScale & renderScale,
                                         ViewIdx view, const QPointF & viewportPos, const QPointF & pos, double pressure, double timestamp, KeyboardModifiers modifiers, OverlaySupport* viewer) WARN_UNUSED_RETURN;

    bool onOverlayPenUpInternalNodes(double time,
                                     const RenderScale & renderScale,
                                     ViewIdx view, const QPointF & viewportPos, const QPointF & pos, double pressure, double timestamp, KeyboardModifiers modifiers, OverlaySupport* viewer) WARN_UNUSED_RETURN;

    bool onOverlayKeyDownInternalNodes(double time,
                                       const RenderScale & renderScale,
                                       ViewIdx view, Key key, KeyboardModifiers modifiers, const QString& keyText, OverlaySupport* viewer) WARN_UNUSED_RETURN;

    bool onOverlayKeyUpInternalNodes(double time,
                                     const RenderScale & renderScale,
                                     ViewIdx view, Key key, KeyboardModifiers modifiers, const QString& keyText, OverlaySupport* viewer) WARN_UNUSED_RETURN;

    bool onOverlayKeyRepeatInternalNodes(double time,
                                         const RenderScale & renderScale,
                                         ViewIdx view, Key key, KeyboardModifiers modifiers, const QString& keyText, OverlaySupport* viewer) WARN_UNUSED_RETURN;

    bool onOverlayFocusGainedInternalNodes(double time,
                                           const RenderScale & renderScale,
                                           ViewIdx view, OverlaySupport* viewer) WARN_UNUSED_RETURN;

    bool onOverlayFocusLostInternalNodes(double time,
                                         const RenderScale & renderScale,
                                         ViewIdx view, OverlaySupport* viewer) WARN_UNUSED_RETURN;


    void solveTransformParams();

    void solveTransformParamsIfAutomatic();


    void exportTrackDataFromExportOptions();


    void onKnobsLoaded();

    // A project, a copy or a PyPlug of a Natron older than 2.6 didn't save knob (it had its default value): keep the
    // value that Natron 2.5 gave it, if it is the Transform center or a CornerPin From or To point
    void keepNatron25DefaultValue(const KnobIPtr& knob);

    void inputChanged(int inputNb);

    bool knobChanged(KnobI* k,
                     ValueChangedReasonEnum reason,
                     ViewSpec view,
                     double time,
                     bool originatedFromMainThread);


    void declarePythonFields();

    void removeItemAsPythonField(const TrackMarkerPtr& item);

    void declareItemAsPythonField(const TrackMarkerPtr& item);

    /*KnobDoublePtr getSearchWindowBottomLeftKnob() const;
       KnobDoublePtr getSearchWindowTopRightKnob() const;
       KnobDoublePtr getPatternTopLeftKnob() const;
       KnobDoublePtr getPatternTopRightKnob() const;
       KnobDoublePtr getPatternBtmRightKnob() const;
       KnobDoublePtr getPatternBtmLeftKnob() const;
       KnobDoublePtr getWeightKnob() const;
       KnobDoublePtr getCenterKnob() const;
       KnobDoublePtr getOffsetKnob() const;
       KnobDoublePtr getCorrelationKnob() const;
       KnobChoicePtr getMotionModelKnob() const;*/

    void s_keyframeSetOnTrack(const TrackMarkerPtr& marker,
                              int key) { Q_EMIT keyframeSetOnTrack(marker, key); }

    void s_keyframeRemovedOnTrack(const TrackMarkerPtr& marker,
                                  int key) { Q_EMIT keyframeRemovedOnTrack(marker, key); }

    void s_allKeyframesRemovedOnTrack(const TrackMarkerPtr& marker) { Q_EMIT allKeyframesRemovedOnTrack(marker); }

    void s_keyframeSetOnTrackCenter(const TrackMarkerPtr& marker,
                                    int key) { Q_EMIT keyframeSetOnTrackCenter(marker, key); }

    void s_keyframeRemovedOnTrackCenter(const TrackMarkerPtr& marker,
                                        int key) { Q_EMIT keyframeRemovedOnTrackCenter(marker, key); }

    void s_multipleKeyframesRemovedOnTrackCenter(const TrackMarkerPtr& marker,
                                                 const std::list<double>& keys) { Q_EMIT multipleKeyframesRemovedOnTrackCenter(marker, keys); }

    void s_allKeyframesRemovedOnTrackCenter(const TrackMarkerPtr& marker) { Q_EMIT allKeyframesRemovedOnTrackCenter(marker); }

    void s_multipleKeyframesSetOnTrackCenter(const TrackMarkerPtr& marker,
                                             const std::list<double>& keys) { Q_EMIT multipleKeyframesSetOnTrackCenter(marker, keys); }

    void s_trackAboutToClone(const TrackMarkerPtr& marker) { Q_EMIT trackAboutToClone(marker); }

    void s_trackCloned(const TrackMarkerPtr& marker) { Q_EMIT trackCloned(marker); }

    void s_trackLabelChanged(const TrackMarkerPtr& marker) { Q_EMIT trackLabelChanged(marker); }

    void s_centerKnobValueChanged(const TrackMarkerPtr& marker,
                                  int dimension,
                                  int reason) { Q_EMIT centerKnobValueChanged(marker, dimension, reason); }

    void s_offsetKnobValueChanged(const TrackMarkerPtr& marker,
                                  int dimension,
                                  int reason) { Q_EMIT offsetKnobValueChanged(marker, dimension, reason); }

    void s_errorKnobValueChanged(const TrackMarkerPtr& marker,
                                 int dimension,
                                 int reason) { Q_EMIT errorKnobValueChanged(marker, dimension, reason); }

    void s_weightKnobValueChanged(const TrackMarkerPtr& marker,
                                  int dimension,
                                  int reason) { Q_EMIT weightKnobValueChanged(marker, dimension, reason); }

    void s_motionModelKnobValueChanged(const TrackMarkerPtr& marker,
                                       int dimension,
                                       int reason) { Q_EMIT motionModelKnobValueChanged(marker, dimension, reason); }

    /* void s_patternTopLeftKnobValueChanged(const TrackMarkerPtr& marker,int dimension,int reason) { Q_EMIT patternTopLeftKnobValueChanged(marker,dimension,reason); }
       void s_patternTopRightKnobValueChanged(const TrackMarkerPtr& marker,int dimension,int reason) { Q_EMIT patternTopRightKnobValueChanged(marker,dimension, reason); }
       void s_patternBtmRightKnobValueChanged(const TrackMarkerPtr& marker,int dimension,int reason) { Q_EMIT patternBtmRightKnobValueChanged(marker,dimension, reason); }
       void s_patternBtmLeftKnobValueChanged(const TrackMarkerPtr& marker,int dimension,int reason) { Q_EMIT patternBtmLeftKnobValueChanged(marker,dimension, reason); }*/

    void s_searchBtmLeftKnobValueChanged(const TrackMarkerPtr& marker,
                                         int dimension,
                                         int reason) { Q_EMIT searchBtmLeftKnobValueChanged(marker, dimension, reason); }

    void s_searchTopRightKnobValueChanged(const TrackMarkerPtr& marker,
                                          int dimension,
                                          int reason) { Q_EMIT searchTopRightKnobValueChanged(marker, dimension, reason); }

    void s_onNodeInputChanged(int inputNb) { Q_EMIT onNodeInputChanged(inputNb); }

public Q_SLOTS:

    void onMarkerEnabledChanged(int reason);

    void onSchedulerTrackingStarted(int frameStep);
    void onSchedulerTrackingFinished();

    void onSchedulerTrackingProgress(double progress);

    // Black Outside changed: Extend Edges is enabled only while it is unchecked
    // (TrackerContextPrivate::refreshExtendEdgesEnabled())
    void onBlackOutsideChanged();

Q_SIGNALS:

    void keyframeSetOnTrack(TrackMarkerPtr marker, int);
    void keyframeRemovedOnTrack(TrackMarkerPtr marker, int);
    void allKeyframesRemovedOnTrack(TrackMarkerPtr marker);

    void keyframeSetOnTrackCenter(TrackMarkerPtr marker, int);
    void keyframeRemovedOnTrackCenter(TrackMarkerPtr marker, int);
    void multipleKeyframesRemovedOnTrackCenter(TrackMarkerPtr marker, std::list<double>);
    void allKeyframesRemovedOnTrackCenter(TrackMarkerPtr marker);
    void multipleKeyframesSetOnTrackCenter(TrackMarkerPtr marker, std::list<double>);

    void trackAboutToClone(TrackMarkerPtr marker);
    void trackCloned(TrackMarkerPtr marker);
    // TrackMarker::setLabel(), e.g. from Python (the tracks table shows the label)
    void trackLabelChanged(TrackMarkerPtr marker);

    //reason is of type TrackSelectionReason
    void selectionChanged(int reason);
    void selectionAboutToChange(int reason);

    void trackInserted(TrackMarkerPtr marker, int index);
    void trackRemoved(TrackMarkerPtr marker);

    void enabledChanged(TrackMarkerPtr marker, int reason);

    void centerKnobValueChanged(TrackMarkerPtr marker, int, int);
    void offsetKnobValueChanged(TrackMarkerPtr marker, int, int);
    void errorKnobValueChanged(TrackMarkerPtr marker, int, int);
    void weightKnobValueChanged(TrackMarkerPtr marker, int, int);
    void motionModelKnobValueChanged(TrackMarkerPtr marker, int, int);

    /*void patternTopLeftKnobValueChanged(TrackMarkerPtr marker,int,int);
       void patternTopRightKnobValueChanged(TrackMarkerPtr marker,int,int);
       void patternBtmRightKnobValueChanged(TrackMarkerPtr marker,int,int);
       void patternBtmLeftKnobValueChanged(TrackMarkerPtr marker,int,int);*/

    void searchBtmLeftKnobValueChanged(TrackMarkerPtr marker, int, int);
    void searchTopRightKnobValueChanged(TrackMarkerPtr marker, int, int);

    void trackingStarted(int);
    void trackingFinished();

    void onNodeInputChanged(int inputNb);

private:

    void setFromPointsToInputRod();

    void endSelection(TrackSelectionReason reason);

    std::unique_ptr<TrackerContextPrivate> _imp;
};

struct TrackArgsPrivate;
class TrackArgs
    : public GenericThreadStartArgs
{
public:

    TrackArgs();

    TrackArgs(int start,
              int end,
              int step,
              const TimeLinePtr& timeline,
              const ViewerInstancePtr& viewer,
              const mv::AutoTrackPtr& autoTrack,
              const TrackerFrameAccessorPtr& fa,
              const std::vector<TrackMarkerAndOptionsPtr>& tracks,
              double formatWidth,
              double formatHeight,
              bool autoKeyEnabled);

    TrackArgs(const TrackArgs& other);
    void operator=(const TrackArgs& other);

    virtual ~TrackArgs();
    
    bool isAutoKeyingEnabledParamEnabled() const;

    double getFormatHeight() const;
    double getFormatWidth() const;

    QMutex* getAutoTrackMutex() const;
    int getStart() const;

    int getEnd() const;

    int getStep() const;

    TimeLinePtr getTimeLine() const;

    /**
     * @brief The viewer that the tracking was started from, if any. It can be deleted during the tracking: lock it on
     * the main thread only, where the viewer is destroyed (~ViewerInstance()), so that its last reference is never
     * released elsewhere.
     **/
    ViewerInstanceWPtr getViewer() const;

    int getNumTracks() const;
    const std::vector<TrackMarkerAndOptionsPtr>& getTracks() const;
    mv::AutoTrackPtr getLibMVAutoTrack() const;

    void getEnabledChannels(bool* r, bool* g, bool* b) const;

    void getRedrawAreasNeeded(int time, std::list<RectD>* canonicalRects) const;

private:

    std::unique_ptr<TrackArgsPrivate> _imp;
};

struct TrackSchedulerPrivate;
class TrackScheduler
    : public GenericSchedulerThread
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

public:


    TrackScheduler(TrackerParamsProvider* paramsProvider,
                   const NodeWPtr& node);

    virtual ~TrackScheduler();

    /**
     * @brief Track the selectedInstances, calling the instance change action on each button (either the previous or
     * next button) in a separate thread.
     * @param start the first frame to track, if forward is true then start < end otherwise start > end
     * @param end the next frame after the last frame to track (a la STL iterators), if forward is true then end > start
     **/
    void track(const TrackArgsPtr& args)
    {
        startTask(args);
    }

    void emit_trackingStarted(int step)
    {
        Q_EMIT trackingStarted(step);
    }

    void emit_trackingFinished( )
    {
        Q_EMIT trackingFinished();
    }

    /**
     * @brief Sets a function that the tracking thread calls before each frame, just before it checks whether the
     * tracking was stopped. A test can hold the thread there until it has asked for the stop, so that the stop arrives
     * before the frame whatever the speed of the machine. An empty function removes it.
     **/
    static void setFrameStartHookForTesting(const std::function<void()>& hook);

Q_SIGNALS:

    void trackingStarted(int step);

    void trackingFinished();

    void trackingProgress(double progress);

private:

    virtual TaskQueueBehaviorEnum tasksQueueBehaviour() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return eTaskQueueBehaviorSkipToMostRecent;
    }

    virtual ThreadStateEnum threadLoopOnce(const GenericThreadStartArgsPtr& inArgs) OVERRIDE FINAL WARN_UNUSED_RETURN;
    std::unique_ptr<TrackSchedulerPrivate> _imp;
};

NATRON_NAMESPACE_EXIT

#endif // TRACKERCONTEXT_H
