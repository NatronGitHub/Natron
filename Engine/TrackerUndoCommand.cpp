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

#include "TrackerUndoCommand.h"

#include <cmath>

#include "Engine/TrackerContext.h"
#include "Engine/Node.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h" // PythonGILUnlocker
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/TrackMarker.h"
#include "Engine/TrackerNode.h"


NATRON_NAMESPACE_ENTER

AddTrackCommand::AddTrackCommand(const TrackMarkerPtr &marker,
                                 const TrackerContextPtr& context)
    : UndoCommand()
    , _isFirstRedo(true)
    , _context(context)
{
    int index = context->getMarkerIndex(marker);
    _markers[index] = marker;
    setText( tr("Add Track(s)").toStdString() );
}

void
AddTrackCommand::undo()
{
    TrackerContextPtr context = _context.lock();

    if (!context) {
        return;
    }

    context->beginEditSelection(TrackerContext::eTrackSelectionInternal);
    for (std::map<int, TrackMarkerPtr>::const_iterator it = _markers.begin(); it != _markers.end(); ++it) {
        context->removeMarker(it->second);
    }
    context->endEditSelection(TrackerContext::eTrackSelectionInternal);
    context->getNode()->getApp()->triggerAutoSave();
}

void
AddTrackCommand::redo()
{
    TrackerContextPtr context = _context.lock();

    if (!context) {
        return;
    }
    context->beginEditSelection(TrackerContext::eTrackSelectionInternal);
    context->clearSelection(TrackerContext::eTrackSelectionInternal);

    if (!_isFirstRedo) {
        for (std::map<int, TrackMarkerPtr>::const_iterator it = _markers.begin(); it != _markers.end(); ++it) {
            context->insertMarker(it->second, it->first);
        }
    }
    for (std::map<int, TrackMarkerPtr>::const_iterator it = _markers.begin(); it != _markers.end(); ++it) {
        context->addTrackToSelection(it->second, TrackerContext::eTrackSelectionInternal);
    }

    context->endEditSelection(TrackerContext::eTrackSelectionInternal);
    context->getNode()->getApp()->triggerAutoSave();
    _isFirstRedo = false;
}

RemoveTracksCommand::RemoveTracksCommand(const std::list<TrackMarkerPtr> &markers,
                                         const TrackerContextPtr& context)
    : UndoCommand()
    , _markers()
    , _context(context)
{
    assert( !markers.empty() );
    for (std::list<TrackMarkerPtr>::const_iterator it = markers.begin(); it != markers.end(); ++it) {
        TrackToRemove t;
        t.track = *it;
        t.prevTrack = context->getPrevMarker(t.track, false);
        _markers.push_back(t);
    }
    setText( tr("Remove Track(s)").toStdString() );
}

void
RemoveTracksCommand::undo()
{
    TrackerContextPtr context = _context.lock();

    if (!context) {
        return;
    }
    context->beginEditSelection(TrackerContext::eTrackSelectionInternal);
    context->clearSelection(TrackerContext::eTrackSelectionInternal);
    for (std::list<TrackToRemove>::const_iterator it = _markers.begin(); it != _markers.end(); ++it) {
        int prevIndex = -1;
        TrackMarkerPtr prevMarker = it->prevTrack.lock();
        if (prevMarker) {
            prevIndex = context->getMarkerIndex(prevMarker);
        }
        if (prevIndex != -1) {
            context->insertMarker(it->track, prevIndex);
        } else {
            context->appendMarker(it->track);
        }
        context->addTrackToSelection(it->track, TrackerContext::eTrackSelectionInternal);
    }
    context->endEditSelection(TrackerContext::eTrackSelectionInternal);
    context->getNode()->getApp()->triggerAutoSave();
}

void
RemoveTracksCommand::redo()
{
    TrackerContextPtr context = _context.lock();

    if (!context) {
        return;
    }

    TrackMarkerPtr nextMarker = context->getNextMarker(_markers.back().track, true);

    context->beginEditSelection(TrackerContext::eTrackSelectionInternal);
    for (std::list<TrackToRemove>::const_iterator it = _markers.begin(); it != _markers.end(); ++it) {
        context->removeMarker(it->track);
    }
    if (nextMarker) {
        context->addTrackToSelection(nextMarker, TrackerContext::eTrackSelectionInternal);
    }
    context->endEditSelection(TrackerContext::eTrackSelectionInternal);
    context->getNode()->getApp()->triggerAutoSave();
}

// The value of a dimension without its animation nor its expression
static double
getKnobRawValue(const KnobIPtr& knob,
                int dimension)
{
    const KnobDoubleBase* isDouble = dynamic_cast<const KnobDoubleBase*>( knob.get() );
    const KnobIntBase* isInt = dynamic_cast<const KnobIntBase*>( knob.get() );
    const KnobBoolBase* isBool = dynamic_cast<const KnobBoolBase*>( knob.get() );

    assert(isDouble || isInt || isBool); // the parameters of a track have no other type
    if (isDouble) {
        return isDouble->getRawValue(dimension);
    }
    if (isInt) {
        return isInt->getRawValue(dimension);
    }

    return isBool ? isBool->getRawValue(dimension) : 0.;
}

static void
setKnobRawValue(const KnobIPtr& knob,
                int dimension,
                double value)
{
    KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase*>( knob.get() );
    KnobIntBase* isInt = dynamic_cast<KnobIntBase*>( knob.get() );
    KnobBoolBase* isBool = dynamic_cast<KnobBoolBase*>( knob.get() );

    if (isDouble) {
        ignore_result( isDouble->setValue(value, ViewSpec::all(), dimension, true) );
    } else if (isInt) {
        ignore_result( isInt->setValue( (int)value, ViewSpec::all(), dimension, true ) );
    } else if (isBool) {
        ignore_result( isBool->setValue(value != 0., ViewSpec::all(), dimension, true) );
    }
}

// Whether two keyframes at the same time are the same. The derivatives of most interpolations are computed from the
// neighbours, and change with them.
static bool
isSameKeyFrame(const KeyFrame& a,
               const KeyFrame& b,
               double tolerance = 0.)
{
    if ( ( std::abs( a.getValue() - b.getValue() ) > tolerance ) || ( a.getInterpolation() != b.getInterpolation() ) ) {
        return false;
    }
    if ( ( a.getInterpolation() != eKeyframeTypeFree ) && ( a.getInterpolation() != eKeyframeTypeBroken ) ) {
        return true;
    }

    return ( a.getLeftDerivative() == b.getLeftDerivative() ) && ( a.getRightDerivative() == b.getRightDerivative() );
}

static void
stopTrackingOf(const TrackMarker& track,
               TrackerContext* context)
{
    if ( track.isTracking() ) {
        PythonGILUnlocker gilUnlocker; // if this thread holds the GIL: the tracking may need it, for an expression
        context->abortTracking_blocking();
    }
}

// The keyframe at time of a curve, if there is one
static std::optional<KeyFrame>
getKeyFrameAt(const Curve& curve,
              double time)
{
    KeyFrame key;

    return curve.getKeyFrameWithTime(time, &key) ? std::optional<KeyFrame>(key) : std::nullopt;
}

EditTracksCommand::EditTracksCommand(const TrackChanges& changes,
                                     const TrackerContextPtr& context,
                                     const std::string& text,
                                     unsigned int step)
    : UndoCommand(text)
    , _changes(changes)
    , _keptFrames()
    , _context(context)
    , _step(step)
    , _isFirstRedo(true)
{
}

void
EditTracksCommand::undo()
{
    apply(true);
}

void
EditTracksCommand::redo()
{
    if (_isFirstRedo) {
        // the edit is made
        _isFirstRedo = false;
        const TrackerContextPtr context = _context.lock();
        if (context) {
            context->getNode()->getApp()->triggerAutoSave();
        }

        return;
    }
    apply(false);
}

std::set<double>
EditTracksCommand::getFramesChangedSince(const TrackChange& trackChange,
                                         bool isUndo)
{
    // A tracking also writes the frame that it starts from and the user keyframes, where it keeps the position that the
    // user gave, but for the rounding to single precision: a drag there can still be undone after the tracking
    const double tolerance = 1e-3; // pixels
    std::set<double> ret;

    for (const auto& [parameter, change] : trackChange.dimensions) {
        if ( change.keys.empty() ) {
            continue;
        }
        const Curve curve( *parameter.first->getCurve(ViewSpec::current(), parameter.second, true) );
        for (const auto& [time, keyChange] : change.keys) {
            const std::optional<KeyFrame>& expected = isUndo ? keyChange.second : keyChange.first;
            const std::optional<KeyFrame> current = getKeyFrameAt(curve, time);
            if ( ( expected.has_value() != current.has_value() ) ||
                 ( expected && !isSameKeyFrame(*expected, *current, tolerance) ) ) {
                ret.insert(time);
            }
        }
    }

    return ret;
}

void
EditTracksCommand::apply(bool isUndo)
{
    const TrackerContextPtr context = _context.lock();

    if (!context) {
        return;
    }
    for (const auto& [track, trackChange] : _changes) {
        stopTrackingOf( *track, context.get() );
    }

    // The parameters of the selected tracks that the settings panel shows are linked to those of the panel: the tracks
    // are unselected while these are set
    std::list<TrackMarkerPtr> selection;
    bool isLinked = false;
    for (const auto& [track, trackChange] : _changes) {
        for (const auto& [parameter, change] : trackChange.dimensions) {
            isLinked = isLinked || parameter.first->isSlave(parameter.second);
        }
    }
    if (isLinked) {
        context->getSelectedMarkers(&selection);
    }
    if ( !selection.empty() ) {
        context->beginEditSelection(TrackerContext::eTrackSelectionInternal);
        context->clearSelection(TrackerContext::eTrackSelectionInternal);
        context->endEditSelection(TrackerContext::eTrackSelectionInternal);
    }

    bool enabledChanged = false;
    KnobChanges_RAII changes( context->getNode()->getEffectInstance().get() );
    for (const auto& [track, trackChange] : _changes) {
        std::set<double>& keptFrames = _keptFrames[track];
        keptFrames.merge( getFramesChangedSince(trackChange, isUndo) );
        for (const auto& [parameter, change] : trackChange.dimensions) {
            const auto& [knob, dimension] = parameter;

            enabledChanged = enabledChanged || ( knob == track->getEnabledKnob() );
            if (change.expression) {
                knob->clearExpression(dimension, true);
            }
            if (change.value) {
                setKnobRawValue(knob, dimension, isUndo ? change.value->first : change.value->second);
            }
            if ( !change.keys.empty() ) {
                Curve curve( *knob->getCurve(ViewSpec::current(), dimension, true) );
                for (const auto& [time, keyChange] : change.keys) {
                    const std::optional<KeyFrame>& key = isUndo ? keyChange.first : keyChange.second;
                    if (keptFrames.count(time) != 0) {
                        continue;
                    }
                    if (key) {
                        curve.addKeyFrame(*key);
                    } else if ( getKeyFrameAt(curve, time) ) {
                        curve.removeKeyFrameWithTime(time);
                    }
                }
                knob->cloneCurve(ViewSpec::all(), dimension, curve);
            }
            if (change.expression) {
                const Expression& expression = isUndo ? change.expression->first : change.expression->second;
                if ( !expression.text.empty() ) {
                    knob->setExpression(dimension, expression.text, expression.hasRet, false);
                }
            }
        }
        for (const auto& [time, keyChange] : trackChange.userKeyframes) {
            if (keptFrames.count(time) != 0) {
                continue;
            }
            if (isUndo ? keyChange.first : keyChange.second) {
                track->setUserKeyframe(time);
            } else {
                track->removeUserKeyframe(time);
            }
        }
    }
    changes.end();

    if ( !selection.empty() ) {
        context->beginEditSelection(TrackerContext::eTrackSelectionInternal);
        context->addTracksToSelection(selection, TrackerContext::eTrackSelectionInternal);
        context->endEditSelection(TrackerContext::eTrackSelectionInternal);
    }
    if (enabledChanged) {
        context->solveTransformParamsIfAutomatic(); // as TrackMarker::setEnabledFromGui()
    }
    TrackerNode* tracker = dynamic_cast<TrackerNode*>( context->getNode()->getEffectInstance().get() );
    if (tracker) {
        tracker->onTracksEdited();
    }
    context->getNode()->getApp()->triggerAutoSave();
} // EditTracksCommand::apply

bool
EditTracksCommand::mergeWith(const UndoCommandPtr& other)
{
    const EditTracksCommand* command = dynamic_cast<const EditTracksCommand*>( other.get() );

    if ( !command || (_step == 0) || (command->_step != _step) || ( command->_context.lock() != _context.lock() ) ) {
        return false;
    }
    // the state before this edit, and the one after the other
    for (const auto& [track, trackChange] : command->_changes) {
        TrackChange& merged = _changes[track];
        for (const auto& [parameter, from] : trackChange.dimensions) {
            DimensionChange& to = merged.dimensions[parameter];
            for (const auto& [time, keyChange] : from.keys) {
                to.keys.emplace(time, keyChange).first->second.second = keyChange.second;
            }
            if (!to.value) {
                to.value = from.value;
            } else if (from.value) {
                to.value->second = from.value->second;
            }
            if (!to.expression) {
                to.expression = from.expression;
            } else if (from.expression) {
                to.expression->second = from.expression->second;
            }
        }
        for (const auto& [time, keyChange] : trackChange.userKeyframes) {
            merged.userKeyframes.emplace(time, keyChange).first->second.second = keyChange.second;
        }
    }

    return true;
}

TracksEdit::TracksEdit(const TrackerContextPtr& context,
                       const std::list<TrackMarkerPtr>& tracks)
    : _context(context)
    , _before()
    , _isInUndoGroup(context->getNode()->getApp()->getUndoGroupDepth() > 0)
{
    for (const TrackMarkerPtr& track : tracks) {
        stopTrackingOf( *track, context.get() );
        if (!_isInUndoGroup) {
            _before[track] = getState(track);
            continue;
        }
        for (const KnobIPtr& knob : track->getKnobs()) {
            context->getNode()->getApp()->recordKnobForUndoGroup(knob);
        }
    }
}

TracksEdit::TrackState
TracksEdit::getState(const TrackMarkerPtr& track)
{
    TrackState ret;

    track->getUserKeyframes(&ret.userKeyframes);
    for (const KnobIPtr& knob : track->getKnobs()) {
        for (int i = 0; i < knob->getDimension(); ++i) {
            DimensionState& state = ret.dimensions[std::make_pair(knob, i)];
            const CurvePtr curve = knob->getCurve(ViewSpec::current(), i, true);
            if (curve) {
                state.keys = curve->getKeyFrames_mt_safe();
            }
            state.value = getKnobRawValue(knob, i);
            state.expression.text = knob->getExpression(i);
            state.expression.hasRet = knob->isExpressionUsingRetVariable(i);
        }
    }

    return ret;
}

void
TracksEdit::push(const std::string& text,
                 unsigned int step) const
{
    EditTracksCommand::TrackChanges changes;

    for (const auto& [track, before] : _before) {
        const TrackState after = getState(track);
        EditTracksCommand::TrackChange trackChange;
        for (const auto& [parameter, oldState] : before.dimensions) {
            const DimensionState& newState = after.dimensions.at(parameter);
            EditTracksCommand::DimensionChange change;
            for (const KeyFrame& key : oldState.keys) {
                const KeyFrameSet::const_iterator found = newState.keys.find(key);
                if ( found == newState.keys.end() ) {
                    change.keys[key.getTime()].first = key;
                } else if ( !isSameKeyFrame(key, *found) ) {
                    change.keys[key.getTime()] = std::make_pair(key, *found);
                }
            }
            for (const KeyFrame& key : newState.keys) {
                if ( oldState.keys.find(key) == oldState.keys.end() ) {
                    change.keys[key.getTime()].second = key;
                }
            }
            if (oldState.value != newState.value) {
                change.value.emplace(oldState.value, newState.value);
            }
            if (oldState.expression.text != newState.expression.text) {
                change.expression.emplace(oldState.expression, newState.expression);
            }
            if ( !change.keys.empty() || change.value || change.expression ) {
                trackChange.dimensions[parameter] = change;
            }
        }
        for (int time : before.userKeyframes) {
            if (after.userKeyframes.count(time) == 0) {
                trackChange.userKeyframes[time] = std::make_pair(true, false);
            }
        }
        for (int time : after.userKeyframes) {
            if (before.userKeyframes.count(time) == 0) {
                trackChange.userKeyframes[time] = std::make_pair(false, true);
            }
        }
        if ( !trackChange.empty() ) {
            changes[track] = trackChange;
        }
    }
    if ( !changes.empty() ) {
        const EffectInstancePtr effect = _context->getNode()->getEffectInstance();
        effect->pushUndoCommand( new EditTracksCommand(changes, _context, text, step) );
    }
} // TracksEdit::push

NATRON_NAMESPACE_EXIT
