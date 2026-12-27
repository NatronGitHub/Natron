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

#include "PyTracker.h"

#include <set>
#include <stdexcept>
#include <string>

#include "Engine/AppManager.h"
#include "Engine/AppInstance.h"
#include "Engine/Node.h"
#include "Engine/PyNode.h"
#include "Engine/TrackMarker.h"
#include "Engine/TrackerContext.h"


NATRON_NAMESPACE_ENTER
NATRON_PYTHON_NAMESPACE_ENTER

// The tracks of a destroyed or deleted Tracker node can't be used (see raiseIfNodeDeleted()). The Tracker and its tracks
// hold the context weakly, and the context its node: either goes away with the node.
static bool
raiseIfContextDeleted(const TrackerContextPtr& context)
{
    return raiseIfNodeDeleted(context ? context->getNode().get() : nullptr, true);
}

static bool
raiseIfMarkerDeleted(const TrackMarkerPtr& marker)
{
    return marker && raiseIfContextDeleted( marker->getContext() );
}

Track::Track(const TrackMarkerPtr& marker)
    : _marker(marker)
{
}

Track::~Track()
{
}

// The functions that edit a track (create, rename, reset it, set or remove its user keyframes) or start tracking raise
// RuntimeError off the main thread (raiseIfNotMainThread()), as those that edit the Roto items (#2523). The parameters
// of a track can be set on any thread, and Tracker.stopTracking() only asks the tracking thread to stop, under its
// mutexes, as the Stop button does.
void
Track::setScriptName(const QString& scriptName)
{
    if ( raiseIfNotMainThread("Track.setScriptName()") ) {
        return;
    }
    if ( raiseIfMarkerDeleted( _marker.lock() ) ) {
        return;
    }
    TrackMarkerPtr marker = getInternalMarker();
    if (!marker) {
        return;
    }
    marker->setScriptName( scriptName.toStdString() );
}

QString
Track::getScriptName() const
{
    // identity: answers for the tracks of a deleted node too, as Effect.getScriptName() does
    TrackMarkerPtr marker = getInternalMarker();
    if (!marker) {
        return QString();
    }
    return QString::fromUtf8( marker->getScriptName_mt_safe().c_str() );
}

Param*
Track::getParam(const QString& scriptName) const
{
    if ( raiseIfMarkerDeleted( _marker.lock() ) ) {
        return {};
    }
    TrackMarkerPtr marker = getInternalMarker();
    if (!marker) {
        return 0;
    }
    KnobIPtr knob = marker->getKnobByName( scriptName.toStdString() );

    if (!knob) {
        return 0;
    }
    Param* ret = Effect::createParamWrapperForKnob(knob);

    return ret;
}

std::list<Param*>
Track::getParams() const
{
    if ( raiseIfMarkerDeleted( _marker.lock() ) ) {
        return {};
    }
    
    std::list<Param*> ret;
    TrackMarkerPtr marker = getInternalMarker();
    if (!marker) {
        return ret;
    }
    // a copy made under the marker's mutex, as in Effect::getParams()
    const KnobsVec knobs = marker->getKnobs_mt_safe();

    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        Param* p = Effect::createParamWrapperForKnob(*it);
        if (p) {
            ret.push_back(p);
        }
    }

    return ret;
}

void
Track::setLabel(const QString& label)
{
    if ( raiseIfNotMainThread("Track.setLabel()") ) {
        return;
    }
    if ( raiseIfMarkerDeleted( _marker.lock() ) ) {
        return;
    }
    TrackMarkerPtr marker = getInternalMarker();
    if (!marker) {
        return;
    }
    marker->setLabel( label.toStdString() );
}

QString
Track::getLabel() const
{
    // identity: answers for the tracks of a deleted node too, as Effect.getScriptName() does
    TrackMarkerPtr marker = getInternalMarker();
    if (!marker) {
        return QString();
    }

    return QString::fromUtf8( marker->getLabel().c_str() );
}

void
Track::getUserKeyframes(std::list<int>* frames) const
{
    if ( raiseIfMarkerDeleted( _marker.lock() ) ) {
        return;
    }
    TrackMarkerPtr marker = getInternalMarker();
    if (!marker) {
        return;
    }
    std::set<int> keys;
    marker->getUserKeyframes(&keys);
    frames->assign( keys.begin(), keys.end() );
}

void
Track::setUserKeyframe(int frame)
{
    if ( raiseIfNotMainThread("Track.setUserKeyframe()") ) {
        return;
    }
    if ( raiseIfMarkerDeleted( _marker.lock() ) ) {
        return;
    }
    TrackMarkerPtr marker = getInternalMarker();
    if (!marker) {
        return;
    }
    marker->setUserKeyframe(frame);
}

void
Track::removeUserKeyframe(int frame)
{
    if ( raiseIfNotMainThread("Track.removeUserKeyframe()") ) {
        return;
    }
    if ( raiseIfMarkerDeleted( _marker.lock() ) ) {
        return;
    }
    TrackMarkerPtr marker = getInternalMarker();
    if (!marker) {
        return;
    }
    marker->removeUserKeyframe(frame);
}

void
Track::reset()
{
    if ( raiseIfNotMainThread("Track.reset()") ) {
        return;
    }
    if ( raiseIfMarkerDeleted( _marker.lock() ) ) {
        return;
    }
    TrackMarkerPtr marker = getInternalMarker();
    if (!marker) {
        return;
    }
    marker->resetTrack();
}

Tracker::Tracker(const TrackerContextPtr& ctx)
    : _ctx(ctx)
{
}

Tracker::~Tracker()
{
}

Track*
Tracker::getTrackByName(const QString& name) const
{
    if ( raiseIfContextDeleted( _ctx.lock() ) ) {
        return {};
    }
    TrackerContextPtr ctx = getInternalContext();
    if (!ctx) {
        return 0;
    }
    TrackMarkerPtr t = ctx->getMarkerByName( name.toStdString() );

    if (t) {
        return new Track(t);
    } else {
        return 0;
    }
}

void
Tracker::startTracking(const std::list<Track*>& marks,
                       int start,
                       int end,
                       bool forward)
{
    if ( raiseIfNotMainThread("Tracker.startTracking()") ) {
        return;
    }
    if ( raiseIfContextDeleted( _ctx.lock() ) ) {
        return;
    }
    TrackerContextPtr ctx = getInternalContext();
    if (!ctx) {
        return;
    }
    std::list<TrackMarkerPtr> markers;

    for (std::list<Track*>::const_iterator it = marks.begin(); it != marks.end(); ++it) {
        markers.push_back( (*it)->getInternalMarker() );
    }
    // The frame step is 1 forward, -1 backward (#1255): passing the bool gave a step of 0 for backward tracking
    ctx->trackMarkers(markers, start, end, forward ? 1 : -1, 0);
}

void
Tracker::stopTracking()
{
    if ( raiseIfContextDeleted( _ctx.lock() ) ) {
        return;
    }
    TrackerContextPtr ctx = getInternalContext();
    if (!ctx) {
        return;
    }
    ctx->abortTracking();
}

bool
Tracker::isTracking() const
{
    if ( raiseIfContextDeleted( _ctx.lock() ) ) {
        return {};
    }
    TrackerContextPtr ctx = getInternalContext();

    // from startTracking(): the tracking thread may not have started yet (isCurrentlyTracking() is false then)
    return ctx && ctx->isTrackingQueuedOrActive();
}

void
Tracker::getAllTracks(std::list<Track*>* tracks) const
{
    if ( raiseIfContextDeleted( _ctx.lock() ) ) {
        return;
    }
    TrackerContextPtr ctx = getInternalContext();
    if (!ctx) {
        return;
    }
    std::vector<TrackMarkerPtr> markers;

    ctx->getAllMarkers(&markers);
    for (std::vector<TrackMarkerPtr>::const_iterator it = markers.begin(); it != markers.end(); ++it) {
        tracks->push_back( new Track(*it) );
    }
}

void
Tracker::getSelectedTracks(std::list<Track*>* tracks) const
{
    if ( raiseIfContextDeleted( _ctx.lock() ) ) {
        return;
    }
    TrackerContextPtr ctx = getInternalContext();
    if (!ctx) {
        return;
    }
    std::list<TrackMarkerPtr> markers;

    ctx->getSelectedMarkers(&markers);
    for (std::list<TrackMarkerPtr>::const_iterator it = markers.begin(); it != markers.end(); ++it) {
        tracks->push_back( new Track(*it) );
    }
}

// A pattern-matching track needs a TrackerPM node, whose creation throws if its plug-in is missing: a C++
// exception must not go through the Python interpreter (see makeShape() in PyRoto.cpp). Print the error and
// return null (None).
template <typename MakeMarker>
static Track*
newTrack(const TrackerContextPtr& ctx,
         MakeMarker make)
{
    if (!ctx) {
        return 0;
    }
    std::string error;
    try {
        TrackMarkerPtr track = make();

        return track ? new Track(track) : 0;
    } catch (const std::exception& e) {
        error = e.what();
    } catch (...) {
        error = "Unknown error while creating the track";
    }
    NodePtr node = ctx->getNode();
    AppInstancePtr app = node ? node->getApp() : AppInstancePtr();
    if (app) {
        app->appendPlainTextToScriptEditor(error);
    }

    return 0;
}

Track*
Tracker::createTrack()
{
    if ( raiseIfNotMainThread("Tracker.createTrack()") ) {
        return {};
    }
    if ( raiseIfContextDeleted( _ctx.lock() ) ) {
        return {};
    }
    TrackerContextPtr ctx = getInternalContext();

    return newTrack(ctx, [&] { return ctx->createMarker(); });
}

Track*
Tracker::createTrack(bool usePatternMatching)
{
    if ( raiseIfNotMainThread("Tracker.createTrack()") ) {
        return {};
    }
    if ( raiseIfContextDeleted( _ctx.lock() ) ) {
        return {};
    }
    TrackerContextPtr ctx = getInternalContext();

    return newTrack(ctx, [&] { return ctx->createMarker(usePatternMatching); });
}

NATRON_PYTHON_NAMESPACE_EXIT
NATRON_NAMESPACE_EXIT
