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

#include "CurveEditorUndoRedo.h"

#include <cassert>
#include <cmath>
#include <stdexcept>

#include <QDebug>
#include <QCoreApplication>

#include "Global/GlobalDefines.h"

#include "Gui/CurveEditor.h"
#include "Gui/CurveGui.h"
#include "Gui/KnobGui.h"
#include "Gui/KnobGuiContainerHelper.h"
#include "Gui/CurveWidget.h"

#include "Engine/Bezier.h"
#include "Engine/Knob.h"
#include "Engine/Curve.h"
#include "Engine/EffectInstance.h"
#include "Engine/RotoContext.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Transform.h"
#include "Engine/ViewIdx.h"

NATRON_NAMESPACE_ENTER

// Whether the curve is one of the node's: a parameter of the node, of one of its Roto items, or a Roto shape; also a
// curve whose parameter is gone, which no command can edit any more
static bool
isCurveOf(const CurveGuiPtr& curve,
          const Node* node)
{
    if (!curve) {
        return false;
    }
    RotoContextPtr roto;
    const KnobCurveGui* isKnobCurve = dynamic_cast<const KnobCurveGui*>( curve.get() );
    const BezierCPCurveGui* isBezierCurve = dynamic_cast<const BezierCPCurveGui*>( curve.get() );
    if (isKnobCurve) {
        roto = isKnobCurve->getRotoContext();
        if (!roto) {
            const KnobIPtr knob = isKnobCurve->getInternalKnob();
            if (!knob) {
                return true;
            }
            const EffectInstance* effect = dynamic_cast<const EffectInstance*>( knob->getHolder() );

            return effect && (effect->getNode().get() == node);
        }
    } else if (isBezierCurve) {
        roto = isBezierCurve->getRotoContext();
    }

    return roto && (roto->getNode().get() == node);
}

//////////////////////////////ADD MULTIPLE KEYS COMMAND//////////////////////////////////////////////
// The name of the undo step: "Add keyframe" for one key (e.g. Set Key on a parameter of one dimension)
static QString
addKeysText(const AddKeysCommand::KeysToAddList& keys)
{
    std::size_t n = 0;
    for (AddKeysCommand::KeysToAddList::const_iterator it = keys.begin(); it != keys.end(); ++it) {
        n += it->keyframes.size();
    }

    return (n == 1) ? QCoreApplication::translate("AddKeysCommand", "Add keyframe") :
           QCoreApplication::translate("AddKeysCommand", "Add keyframes");
}

bool
AddKeysCommand::editsNode(const Node* node) const
{
    for (KeysToAddList::const_iterator it = _keys.begin(); it != _keys.end(); ++it) {
        if ( isCurveOf(it->curveUI, node) ) {
            return true;
        }
    }

    return false;
}

AddKeysCommand::AddKeysCommand(CurveWidget *editor,
                               const KeysToAddList & keys,
                               QUndoCommand *parent)
    : QUndoCommand(parent)
    , _keys(keys)
    , _curveWidget(editor)
{
    setText( addKeysText(_keys) );
}

AddKeysCommand::AddKeysCommand(CurveWidget *editor,
                               const CurveGuiPtr& curve,
                               const std::vector<KeyFrame> & keys,
                               const KnobChoice::KeyframeOptions& options,
                               QUndoCommand *parent)
    : QUndoCommand(parent)
    , _keys()
    , _curveWidget(editor)
{
    KeyToAdd k;

    k.curveUI = curve;
    KnobCurveGui* isKnobCurve = dynamic_cast<KnobCurveGui*>( curve.get() );
    KnobGuiPtr guiKnob;
    if (isKnobCurve) {
        guiKnob = isKnobCurve->getKnobGui();
        k.dimension = isKnobCurve->getDimension();
    } else {
        k.dimension = 0;
    }
    k.knobUI = guiKnob;
    k.keyframes = keys;
    k.options = options;
    _keys.push_back(k);

    setText( addKeysText(_keys) );
}

void
AddKeysCommand::addOrRemoveKeyframe(bool isSetKeyCommand,
                                    bool add)
{
    for (KeysToAddList::iterator it = _keys.begin(); it != _keys.end(); ++it) {
        KnobCurveGui* isKnobCurve = dynamic_cast<KnobCurveGui*>( it->curveUI.get() );
        BezierCPCurveGui* isBezierCurve = dynamic_cast<BezierCPCurveGui*>( it->curveUI.get() );
        KnobGuiPtr guiKnob = it->knobUI.lock();
        KnobIPtr knob;

        if (guiKnob) {
            knob = guiKnob->getKnob();
        } else if (isKnobCurve) {
            knob = isKnobCurve->getInternalKnob();
        }
        KnobParametricPtr isParametric;
        if (knob) {
            isParametric = std::dynamic_pointer_cast<KnobParametric>(knob);
        }
        // one block of the knob's holder for the keyframes of the curve: it was begun once per keyframe of a parametric
        // curve (or of a curve whose knob has no interface) and ended once, which left the others open, and ended
        // without a begin for the other curves
        const KnobChanges_RAII changes( knob ? knob->getHolder() : nullptr );

        if (add && isSetKeyCommand) {
            if (isKnobCurve) {
                if (isParametric) {
                    StatusEnum st = isParametric->deleteAllControlPoints( eValueChangedReasonUserEdited, isKnobCurve->getDimension() );
                    assert(st == eStatusOK);
                    if (st != eStatusOK) {
                        throw std::logic_error("addOrRemoveKeyframe");
                    }
                } else {
                    knob->removeAnimation( ViewIdx(0), isKnobCurve->getDimension() );
                }
            } else if (isBezierCurve) {
                BezierPtr b = isBezierCurve->getBezier();
                assert(b);
                if (b) {
                    b->removeAnimation();
                }
            }
        }

        if (guiKnob && !isParametric) {
            if (isKnobCurve) {
                if (add) {
                    guiKnob->setKeyframes( it->keyframes, isKnobCurve->getDimension(), ViewIdx(0) );
                } else {
                    guiKnob->removeKeyframes( it->keyframes, isKnobCurve->getDimension(), ViewIdx(0) );
                }
            }
        } else {
            for (std::size_t i = 0; i < it->keyframes.size(); ++i) {
                if (knob) {
                    if (add) {
                        int time = it->keyframes[i].getTime();
                        if (isParametric) {
                            // keyframes added to parametric params are Cubic by default
                            StatusEnum st = isParametric->addControlPoint( eValueChangedReasonUserEdited, it->dimension, it->keyframes[i].getTime(), it->keyframes[i].getValue(), eKeyframeTypeCubic );
                            assert(st == eStatusOK);
                            Q_UNUSED(st);
                        } else {
                            KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase*>( knob.get() );
                            KnobBoolBase* isBool = dynamic_cast<KnobBoolBase*>( knob.get() );
                            KnobIntBase* isInt = dynamic_cast<KnobIntBase*>( knob.get() );
                            KnobStringBase* isString = dynamic_cast<KnobStringBase*>( knob.get() );
                            if (isDouble) {
                                isDouble->setValueAtTime( time, isDouble->getValueAtTime( time, 0, ViewIdx(0) ), ViewIdx(0), isKnobCurve->getDimension() );
                            } else if (isBool) {
                                isBool->setValueAtTime( time,   isBool->getValueAtTime( time, 0, ViewIdx(0) ),   ViewIdx(0), isKnobCurve->getDimension() );
                            } else if (isInt) {
                                isInt->setValueAtTime( time,    isInt->getValueAtTime( time, 0, ViewIdx(0) ),    ViewIdx(0), isKnobCurve->getDimension() );
                            } else if (isString) {
                                isString->setValueAtTime( time, isString->getValueAtTime( time, 0, ViewIdx(0) ), ViewIdx(0), isKnobCurve->getDimension() );
                            }
                        }
                    } else {
                        KnobParametricPtr parametricKnob = std::dynamic_pointer_cast<KnobParametric>( isKnobCurve->getInternalKnob() );

                        if (parametricKnob) {
                            StatusEnum st = parametricKnob->deleteControlPoint( eValueChangedReasonUserEdited, it->dimension,
                                                                                it->curveUI->getInternalCurve()->keyFrameIndex( it->keyframes[i].getTime() ) );
                            assert(st == eStatusOK);
                            Q_UNUSED(st);
                        } else {
                            isKnobCurve->getInternalKnob()->deleteValueAtTime( eCurveChangeReasonCurveEditor, it->keyframes[i].getTime(), ViewIdx(0),  isKnobCurve->getDimension(), i == 0 );
                        }
                    }
                } else if (isBezierCurve) {
                    if (add) {
                        isBezierCurve->getBezier()->setKeyframe( it->keyframes[i].getTime() );
                    } else {
                        isBezierCurve->getBezier()->removeKeyframe( it->keyframes[i].getTime() );
                    }
                } // if (isKnobCurve) {
            } // for (std::size_t i = 0; i < it->second.size(); ++i) {
        } // if (guiKnob) {
        KnobChoice* isChoice = dynamic_cast<KnobChoice*>( knob.get() );
        if ( add && isChoice && isKnobCurve ) {
            // pasted keyframes get the options of the copied ones
            isChoice->pasteKeyframeOptions( it->options, isKnobCurve->getDimension() );
        }
    }

    _curveWidget->update();
} // addOrRemoveKeyframe

void
AddKeysCommand::recordItemStates()
{
    for (KeysToAddList::const_iterator it = _keys.begin(); it != _keys.end(); ++it) {
        const KnobGuiPtr guiKnob = it->knobUI.lock();
        const KnobCurveGui* isKnobCurve = dynamic_cast<const KnobCurveGui*>( it->curveUI.get() );
        const KnobIPtr knob = guiKnob ? guiKnob->getKnob() : ( isKnobCurve ? isKnobCurve->getInternalKnob() : KnobIPtr() );
        if (knob) {
            _itemStates.record(knob);
        }
        // a shape keyframe pasted at the time of one of its keyframes replaces nothing, and its undo keeps it
        const BezierCPCurveGui* isBezierCurve = dynamic_cast<const BezierCPCurveGui*>( it->curveUI.get() );
        if (isBezierCurve) {
            _shapes.record( isBezierCurve->getBezier() );
        }
    }
}

void
AddKeysCommand::recordReplacedKeys()
{
    _replaced.assign( _keys.size(), std::vector<KeyFrame>() );
    _replacedOptions = ChoiceKeyframeOptionStates();
    std::size_t index = 0;
    for (KeysToAddList::const_iterator it = _keys.begin(); it != _keys.end(); ++it, ++index) {
        const KnobGuiPtr guiKnob = it->knobUI.lock();
        const KnobCurveGui* isKnobCurve = dynamic_cast<const KnobCurveGui*>( it->curveUI.get() );
        const KnobIPtr knob = guiKnob ? guiKnob->getKnob() : KnobIPtr();
        // the keys that addOrRemoveKeyframe() sets through the param's interface (KnobGui::setKeyframes())
        if ( !knob || !isKnobCurve || std::dynamic_pointer_cast<KnobParametric>(knob) ) {
            continue;
        }
        // the curve that the keys are set on: during a render, the GUI curve, which has the edits made during it
        const CurvePtr curve = knob->getCurveForKeyFrameSet( ViewIdx(0), isKnobCurve->getDimension() );
        // and the options that the keyframes of a choice param keep while the menu doesn't have them
        _replacedOptions.record(knob);
        KeyFrame existing;
        for (std::size_t i = 0; curve && i < it->keyframes.size(); ++i) {
            if ( curve->getKeyFrameWithTime(it->keyframes[i].getTime(), &existing) ) {
                _replaced[index].push_back(existing);
            }
        }
    }
}

void
AddKeysCommand::restoreReplacedKeys()
{
    std::size_t index = 0;
    for (KeysToAddList::const_iterator it = _keys.begin(); it != _keys.end() && index < _replaced.size(); ++it, ++index) {
        const KnobGuiPtr guiKnob = it->knobUI.lock();
        const KnobCurveGui* isKnobCurve = dynamic_cast<const KnobCurveGui*>( it->curveUI.get() );
        if ( guiKnob && isKnobCurve && !_replaced[index].empty() ) {
            guiKnob->setKeyframes( _replaced[index], isKnobCurve->getDimension(), ViewIdx(0) );
        }
    }
}

void
AddKeysCommand::undo()
{
    const UndoCommandRunning_RAII running;
    addOrRemoveKeyframe(false, false);
    // the keyframes that were at the times of the keys come back, with their values and interpolations
    restoreReplacedKeys();
    _replacedOptions.restore();
    // the shapes get back the keyframes they had, with their points
    _shapes.restore();
    _shapes.evaluate();
    // the selected Roto items that kept their own value get it back (#2533)
    _itemStates.restore();
}

void
AddKeysCommand::redo()
{
    const UndoCommandRunning_RAII running(_redone);
    _redone = true;
    recordItemStates();
    recordReplacedKeys();
    addOrRemoveKeyframe(false, true);
}

SetKeysCommand::SetKeysCommand(CurveWidget *editor,
                               const AddKeysCommand::KeysToAddList & keys,
                               QUndoCommand *parent)
    : AddKeysCommand(editor, keys, parent)
{
}

SetKeysCommand::SetKeysCommand(CurveWidget *editor,
                               const CurveGuiPtr& curve,
                               const std::vector<KeyFrame> & keys,
                               QUndoCommand *parent)
    : AddKeysCommand(editor, curve, keys, KnobChoice::KeyframeOptions(), parent)
    , _guiCurve(curve)
    , _oldCurve()
{
    CurvePtr internalCurve = curve->getInternalCurve();

    assert(internalCurve);
    _oldCurve.reset( new Curve(*internalCurve) );
    KnobCurveGui* isKnobCurve = dynamic_cast<KnobCurveGui*>( curve.get() );
    if (isKnobCurve) {
        _oldOptions.record( isKnobCurve->getInternalKnob() );
    }
}

void
SetKeysCommand::undo()
{
    const UndoCommandRunning_RAII running;
    KnobCurveGui* isKnobCurve = dynamic_cast<KnobCurveGui*>( _guiCurve.get() );
    BezierCPCurveGui* isBezierCurve = dynamic_cast<BezierCPCurveGui*>( _guiCurve.get() );

    if (isKnobCurve) {
        KnobIPtr knob = isKnobCurve->getInternalKnob();
        KnobParametricPtr isParametric = std::dynamic_pointer_cast<KnobParametric>(knob);
        if (!isParametric) {
            knob->cloneCurve(ViewSpec::all(), isKnobCurve->getDimension(), *_oldCurve);
            _oldOptions.restore();
        } else {
            _guiCurve->getInternalCurve()->clone(*_oldCurve);
        }
    } else if (isBezierCurve) {
        _shapes.restore();
        _shapes.evaluate();
    }
    // the selected Roto items that kept their own value get it back (#2533)
    _itemStates.restore();
}

void
SetKeysCommand::redo()
{
    const UndoCommandRunning_RAII running(_redone);
    _redone = true;
    recordItemStates();
    addOrRemoveKeyframe(true, true);
}

//////////////////////////////REMOVE  MULTIPLE KEYS COMMAND//////////////////////////////////////////////
bool
RemoveKeysCommand::editsNode(const Node* node) const
{
    for (std::map<CurveGuiPtr, std::vector<KeyFrame> >::const_iterator it = _keys.begin(); it != _keys.end(); ++it) {
        if ( isCurveOf(it->first, node) ) {
            return true;
        }
    }

    return false;
}

RemoveKeysCommand::RemoveKeysCommand(CurveWidget* editor,
                                     const std::map<CurveGuiPtr, std::vector<KeyFrame> > & keys,
                                     QUndoCommand *parent )
    : QUndoCommand(parent)
    , _keys(keys)
    , _curveWidget(editor)
{
    setText( tr("Remove multiple keyframes") );
}

void
RemoveKeysCommand::addOrRemoveKeyframe(bool add)
{
    std::set<KnobIPtr> knobsSet;
    // a block of the holder of each knob (KnobI::beginChanges()), ended after the knobs' evaluations below (or on an
    // exception)
    std::list<KnobChanges_RAII> changes;
    for (std::map<CurveGuiPtr, std::vector<KeyFrame> >::iterator it = _keys.begin(); it != _keys.end(); ++it) {
        KnobCurveGui* isKnobCurve = dynamic_cast<KnobCurveGui*>( it->first.get() );
        BezierCPCurveGui* isBezierCurve = dynamic_cast<BezierCPCurveGui*>( it->first.get() );
        KnobGuiPtr guiKnob;
        if (isKnobCurve) {
            guiKnob = isKnobCurve->getKnobGui();
        }

        KnobIPtr knob;

        if (isKnobCurve) {
            knob = isKnobCurve->getInternalKnob();
        }
        KnobParametricPtr isParametric;

        std::pair<std::set<KnobIPtr>::iterator, bool> insertOk;
        if (knob) {
            insertOk = knobsSet.insert(knob);
            if (insertOk.second) {
                changes.emplace_back( knob->getHolder() );
                knob->blockValueChanges();
            }
            isParametric = std::dynamic_pointer_cast<KnobParametric>(knob);
        }

        if (guiKnob && isKnobCurve && !isParametric) {
            if (add) {
                guiKnob->setKeyframes( it->second, isKnobCurve->getDimension(), ViewIdx(0) );
            } else {
                guiKnob->removeKeyframes( it->second, isKnobCurve->getDimension(), ViewIdx(0) );
            }
        } else {
            for (std::size_t i = 0; i < it->second.size(); ++i) {
                if (isKnobCurve) {

                    if (add) {
                        if (isParametric) {
                            StatusEnum st = isParametric->addControlPoint( eValueChangedReasonUserEdited, isKnobCurve->getDimension(), it->second[i].getTime(), it->second[i].getValue() );
                            Q_UNUSED(st);
                        } else {
                            KnobStringBase* isString = dynamic_cast<KnobStringBase*>( knob.get() );
                            if (isString) {
                                const int time = it->second[i].getTime();
                                isString->setValueAtTime( time, isString->getValueAtTime( time, 0, ViewIdx(0) ), ViewIdx(0), isKnobCurve->getDimension() );
                            } else if (knob) {
                                // the removed keyframe, with its value and interpolation, not the value there now
                                knob->setKeyFrame( it->second[i], ViewIdx(0), isKnobCurve->getDimension(), eValueChangedReasonUserEdited );
                            }
                        }
                    } else {
                        KnobParametricPtr knob = std::dynamic_pointer_cast<KnobParametric>( isKnobCurve->getInternalKnob() );

                        if (knob) {
                            StatusEnum st = knob->deleteControlPoint( eValueChangedReasonUserEdited, isKnobCurve->getDimension(),
                                                                      it->first->getInternalCurve()->keyFrameIndex( it->second[i].getTime() ) );
                            Q_UNUSED(st);
                        } else {
                            isKnobCurve->getInternalKnob()->deleteValueAtTime( eCurveChangeReasonCurveEditor, it->second[i].getTime(), ViewSpec::all(), isKnobCurve->getDimension(), i == 0 );
                        }
                    }
                } else if (isBezierCurve) {
                    BezierPtr b = isBezierCurve->getBezier();
                    assert(b);
                    if (add) {
                        b->setKeyframe( it->second[i].getTime() );
                    } else {
                        b->removeKeyframe( it->second[i].getTime() );
                    }
                } // if (isKnobCurve) {
            } // for (std::size_t i = 0; i < it->second.size(); ++i) {
        } // if (guiKnob) {
 
    }

    for (std::set<KnobIPtr>::iterator it = knobsSet.begin(); it!=knobsSet.end(); ++it) {
        (*it)->unblockValueChanges();
        (*it)->evaluateValueChange(0, (*it)->getCurrentTime(), ViewSpec(0), eValueChangedReasonUserEdited);
    }
    for (KnobChanges_RAII& change : changes) {
        change.end();
    }

    _curveWidget->update();
} // RemoveKeysCommand::addOrRemoveKeyframe

void
RemoveKeysCommand::undo()
{
    const UndoCommandRunning_RAII running;
    addOrRemoveKeyframe(true);
    // the shapes get back their points at the keyframes, not the ones interpolated there
    _shapes.restore();
    _shapes.evaluate();
    // the selected Roto items that kept their own value get it back (#2533)
    _itemStates.restore();
    // the keyframes get back the missing options that they kept
    _options.restore();
}

void
RemoveKeysCommand::redo()
{
    const UndoCommandRunning_RAII running(_redone);
    _redone = true;
    // the selected Roto items that keep their own value, which the removal replaces (#2533)
    for (std::map<CurveGuiPtr, std::vector<KeyFrame> >::const_iterator it = _keys.begin(); it != _keys.end(); ++it) {
        const KnobCurveGui* isKnobCurve = dynamic_cast<const KnobCurveGui*>( it->first.get() );
        if (isKnobCurve) {
            _itemStates.record( isKnobCurve->getInternalKnob() );
            _options.record( isKnobCurve->getInternalKnob() );
        }
        const BezierCPCurveGui* isBezierCurve = dynamic_cast<const BezierCPCurveGui*>( it->first.get() );
        if (isBezierCurve) {
            _shapes.record( isBezierCurve->getBezier() );
        }
    }
    addOrRemoveKeyframe(false);
}

//////////////////////////////MOVE MULTIPLE KEYS COMMAND//////////////////////////////////////////////
bool
MoveKeysCommand::editsNode(const Node* node) const
{
    for (std::map<CurveGuiPtr, std::vector<MoveKeysCommand::KeyToMove> >::const_iterator it = _keys.begin(); it != _keys.end(); ++it) {
        if ( isCurveOf(it->first, node) ) {
            return true;
        }
    }

    return false;
}

MoveKeysCommand::MoveKeysCommand(CurveWidget* widget,
                                 const std::map<CurveGuiPtr, std::vector<MoveKeysCommand::KeyToMove> > &keys,
                                 double dt,
                                 double dv,
                                 bool updateOnFirstRedo,
                                 QUndoCommand *parent )
    : QUndoCommand(parent)
    , _firstRedoCalled(false)
    , _updateOnFirstRedo(updateOnFirstRedo)
    , _dt(dt)
    , _dv(dv)
    , _keys(keys)
    , _widget(widget)
{
    setText( tr("Move multiple keys") );
}

static void
moveKeys(CurveGui* curve,
         std::vector<MoveKeysCommand::KeyToMove> &vect,
         double dt,
         double dv)
{
    if (!curve) {
        return;
    }
    KnobCurveGui* isKnobCurve = dynamic_cast<KnobCurveGui*>(curve);
    BezierCPCurveGui* isBezierCurve = dynamic_cast<BezierCPCurveGui*>(curve);

    if (isBezierCurve) {
        std::list<std::pair<double, double> > moves;
        for (std::size_t i = 0; i < vect.size(); ++i) {
            const MoveKeysCommand::KeyToMove& k = vect[i];
            double oldTime = k.key->key.getTime();
            k.key->key.setTime(oldTime + dt);
            moves.push_back( std::make_pair( oldTime, k.key->key.getTime() ) );
        }
        // (in an order where none lands on a keyframe that has not moved yet, #2720)
        isBezierCurve->getBezier()->moveKeyframes(moves);
    } else if (isKnobCurve) {
        KnobIPtr knob = isKnobCurve->getInternalKnob();
        if (!knob) {
            return;
        }
        KnobParametric* isParametric = dynamic_cast<KnobParametric*>( knob.get() );

        if (!isParametric) {
            std::vector<KeyFrame> keysToChange( vect.size() );
            for (std::size_t i = 0; i < vect.size(); ++i) {
                keysToChange[i] = vect[i].key->key;
            }
            knob->moveValuesAtTime(eCurveChangeReasonCurveEditor, ViewSpec::all(), isKnobCurve->getDimension(), dt, dv, &keysToChange);
            for (std::size_t i = 0; i < vect.size(); ++i) {
                vect[i].key->key = keysToChange[i];
            }
        } else {
            CurvePtr internalCurve = curve->getInternalCurve();

            for (std::size_t i = 0; i < vect.size(); ++i) {
                const MoveKeysCommand::KeyToMove& k = vect[i];
                double oldTime = k.key->key.getTime();
                double newX = oldTime + dt;
                double newY = k.key->key.getValue() + dv;
                int keyframeIndex = internalCurve->keyFrameIndex(oldTime);
                int newIndex;

                k.key->key = internalCurve->setKeyFrameValueAndTime(newX, newY, keyframeIndex, &newIndex);
            }
            isParametric->evaluateValueChange(isKnobCurve->getDimension(), isParametric->getCurrentTime(), ViewIdx(0), eValueChangedReasonUserEdited);
        }
    }
}

void
MoveKeysCommand::move(double dt,
                      double dv)
{
    //Prevent all redraws from moveKey
    _widget->setUpdatesEnabled(false);

    // A block for each holder, ended in this order below (or on an exception). Without an update (the first redo of
    // a drag when the render waits for the pen up, where CurveWidget::mouseReleaseEvent() evaluates), it ends without
    // a render: the block was left open, which kept the holder's evaluation blocked for good.
    const bool update = _firstRedoCalled || _updateOnFirstRedo;
    std::list<KnobHolder*> differentKnobs;
    std::list<KnobChanges_RAII> changes;
    std::list<RotoContextPtr> rotoToEvaluate;

    for (std::map<CurveGuiPtr, std::vector<MoveKeysCommand::KeyToMove> >::iterator it = _keys.begin(); it != _keys.end(); ++it) {
        KnobCurveGui* isKnobCurve = dynamic_cast<KnobCurveGui*>( it->first.get() );
        if (isKnobCurve) {
            if ( !isKnobCurve->getKnobGui() ) {
                RotoContextPtr roto = isKnobCurve->getRotoContext();
                assert(roto);
                if ( std::find(rotoToEvaluate.begin(), rotoToEvaluate.end(), roto) == rotoToEvaluate.end() ) {
                    rotoToEvaluate.push_back(roto);
                }
            } else {
                KnobI* k = isKnobCurve->getInternalKnob().get();
                if ( k->getHolder() ) {
                    if ( std::find( differentKnobs.begin(), differentKnobs.end(), k->getHolder() ) == differentKnobs.end() ) {
                        differentKnobs.push_back( k->getHolder() );
                        changes.emplace_back(k->getHolder(), !update);
                    }
                }
            }
        }
        moveKeys(it->first.get(), it->second, dt, dv);
        _widget->updateSelectionAfterCurveChange( it->first.get() );
    }

    for (KnobChanges_RAII& change : changes) {
        change.end();
    }

    _widget->setUpdatesEnabled(true);

    for (std::list<RotoContextPtr>::iterator it = rotoToEvaluate.begin(); it != rotoToEvaluate.end(); ++it) {
        (*it)->evaluateChange();
    }

    _widget->refreshSelectedKeysAndUpdate();
}

void
MoveKeysCommand::undo()
{
    const UndoCommandRunning_RAII running;
    move(-_dt, -_dv);
}

void
MoveKeysCommand::redo()
{
    const UndoCommandRunning_RAII running(_firstRedoCalled);
    move(_dt, _dv);
    _firstRedoCalled = true;
}

bool
MoveKeysCommand::mergeWith(const QUndoCommand * command)
{
    const MoveKeysCommand* cmd = dynamic_cast<const MoveKeysCommand*>(command);

    if ( cmd && ( cmd->id() == id() ) && sameMergeGroup(*cmd) ) {
        if ( cmd->_keys.size() != _keys.size() ) {
            return false;
        }

        std::map<CurveGuiPtr, std::vector<MoveKeysCommand::KeyToMove> >::const_iterator itother = cmd->_keys.begin();
        for (std::map<CurveGuiPtr, std::vector<MoveKeysCommand::KeyToMove> >::const_iterator it = _keys.begin(); it != _keys.end(); ++it, ++itother) {
            if (itother->first != it->first) {
                return false;
            }

            if ( itother->second.size() != it->second.size() ) {
                return false;
            }

            for (std::size_t i = 0; i < it->second.size(); ++i) {
                if (it->second[i].key != itother->second[i].key) {
                    return false;
                }
            }
        }

        _dt += cmd->_dt;
        _dv += cmd->_dv;

        return true;
    } else {
        return false;
    }
}

int
MoveKeysCommand::id() const
{
    return kCurveEditorMoveMultipleKeysCommandCompressionID;
}

//////////////////////////////SET MULTIPLE KEYS INTERPOLATION COMMAND//////////////////////////////////////////////
bool
SetKeysInterpolationCommand::editsNode(const Node* node) const
{
    for (std::list<KeyInterpolationChange>::const_iterator it = _keys.begin(); it != _keys.end(); ++it) {
        if ( it->key && isCurveOf(it->key->curve, node) ) {
            return true;
        }
    }

    return false;
}

SetKeysInterpolationCommand::SetKeysInterpolationCommand(CurveWidget* widget,
                                                         const std::list<KeyInterpolationChange > & keys,
                                                         QUndoCommand *parent)
    : QUndoCommand(parent)
    , _keys(keys)
    , _widget(widget)
{
    setText( tr("Set multiple keys interpolation") );
}

void
SetKeysInterpolationCommand::setNewInterpolation(bool undo)
{
    std::list<KnobI*> differentKnobs;
    // a block of the holder of each knob (KnobI::beginChanges()), ended after the curves' brackets below (or on an
    // exception)
    std::list<KnobChanges_RAII> changes;
    std::list<RotoContextPtr> rotoToEvaluate;

    for (std::list<KeyInterpolationChange >::iterator it = _keys.begin(); it != _keys.end(); ++it) {
        KnobCurveGui* isKnobCurve = dynamic_cast<KnobCurveGui*>( it->key->curve.get() );
        if (isKnobCurve) {
            if ( !isKnobCurve->getKnobGui() ) {
                RotoContextPtr roto = isKnobCurve->getRotoContext();
                assert(roto);
                if ( std::find(rotoToEvaluate.begin(), rotoToEvaluate.end(), roto) == rotoToEvaluate.end() ) {
                    rotoToEvaluate.push_back(roto);
                }
            } else {
                KnobI* k = isKnobCurve->getInternalKnob().get();
                if ( std::find(differentKnobs.begin(), differentKnobs.end(), k) == differentKnobs.end() ) {
                    differentKnobs.push_back(k);
                    changes.emplace_back( k->getHolder() );
                    // the derivatives of the keyframes are refreshed once, and the knob has one change
                    k->beginCurvesChanges();
                }
            }
        } else {
            BezierCPCurveGui* bezierCurve = dynamic_cast<BezierCPCurveGui*>( it->key->curve.get() );
            assert(bezierCurve);
            if (bezierCurve) {
                assert( bezierCurve->getBezier() );
                rotoToEvaluate.push_back( bezierCurve->getBezier()->getContext() );
            }
        }
    }

    for (std::list<KeyInterpolationChange >::iterator it = _keys.begin(); it != _keys.end(); ++it) {
        KeyframeTypeEnum interp = undo ? it->oldInterp : it->newInterp;
        KnobCurveGui* isKnobCurve = dynamic_cast<KnobCurveGui*>( it->key->curve.get() );
        if (isKnobCurve) {
            KnobIPtr knob = isKnobCurve->getInternalKnob();
            KnobParametric* isParametric = dynamic_cast<KnobParametric*>( knob.get() );

            if (isParametric) {
                int keyframeIndex = it->key->curve->getKeyFrameIndex( it->key->key.getTime() );
                if (keyframeIndex != -1) {
                    it->key->key = it->key->curve->setKeyFrameInterpolation(interp, keyframeIndex);
                }
                isParametric->evaluateValueChange(isKnobCurve->getDimension(), it->key->key.getTime(), ViewIdx(0), eValueChangedReasonUserEdited);
            } else {
                knob->setInterpolationAtTime(eCurveChangeReasonCurveEditor, ViewIdx(0),  isKnobCurve->getDimension(), it->key->key.getTime(), interp, &it->key->key);
            }
        } else {
            ///interpolation for bezier curve is either linear or constant
            interp = interp == eKeyframeTypeConstant ? eKeyframeTypeConstant :
                     eKeyframeTypeLinear;
            int keyframeIndex = it->key->curve->getKeyFrameIndex( it->key->key.getTime() );
            if (keyframeIndex != -1) {
                it->key->curve->setKeyFrameInterpolation(interp, keyframeIndex);
            }
        }
    }

    for (std::list<KnobI*>::iterator it = differentKnobs.begin(); it != differentKnobs.end(); ++it) {
        ignore_result( (*it)->endCurvesChanges() );
    }
    for (KnobChanges_RAII& change : changes) {
        change.end();
    }
    // the keyframes returned in the brackets may have had the derivatives from before their refresh: read them again
    for (std::list<KeyInterpolationChange >::iterator it = _keys.begin(); it != _keys.end(); ++it) {
        if ( std::dynamic_pointer_cast<KnobCurveGui>(it->key->curve) ) {
            CurvePtr curve = it->key->curve->getInternalCurve();
            KeyFrame k;
            if ( curve && curve->getKeyFrameWithTime(it->key->key.getTime(), &k) ) {
                it->key->key = k;
            }
        }
    }
    for (std::list<RotoContextPtr>::iterator it = rotoToEvaluate.begin(); it != rotoToEvaluate.end(); ++it) {
        (*it)->evaluateChange();
    }

    _widget->refreshSelectedKeysAndUpdate();
} // SetKeysInterpolationCommand::setNewInterpolation

void
SetKeysInterpolationCommand::undo()
{
    const UndoCommandRunning_RAII running;
    setNewInterpolation(true);
}

void
SetKeysInterpolationCommand::redo()
{
    const UndoCommandRunning_RAII running(_redone);
    _redone = true;
    setNewInterpolation(false);
}

/////////////////////////// MoveTangentCommand

bool
MoveTangentCommand::editsNode(const Node* node) const
{
    return _key && isCurveOf(_key->curve, node);
}

MoveTangentCommand::MoveTangentCommand(CurveWidget* widget,
                                       SelectedTangentEnum deriv,
                                       const KeyPtr& key,
                                       double dx,
                                       double dy,           //< dx dy relative to the center of the keyframe
                                       bool updateOnFirstRedo,
                                       QUndoCommand *parent)
    : QUndoCommand(parent)
    , _widget(widget)
    , _key(key)
    , _deriv(deriv)
    , _oldInterp( key->key.getInterpolation() )
    , _oldLeft( key->key.getLeftDerivative() )
    , _oldRight( key->key.getRightDerivative() )
    , _setBoth(false)
    , _updateOnFirstRedo(updateOnFirstRedo)
    , _firstRedoCalled(false)
{
    CurvePtr internalCurve = key->curve->getInternalCurve();
    KeyFrameSet keys = internalCurve->getKeyFrames_mt_safe();
    KeyFrameSet::const_iterator cur = keys.find(key->key);

    assert( cur != keys.end() );

    //find next and previous keyframes
    KeyFrameSet::const_iterator prev = cur;
    if ( prev != keys.begin() ) {
        --prev;
    } else {
        prev = keys.end();
    }
    KeyFrameSet::const_iterator next = cur;
    if ( next != keys.end() ) {
        ++next;
    }

    // handle first and last keyframe correctly:
    // - if their interpolation was eKeyframeTypeCatmullRom or eKeyframeTypeCubic, then it becomes eKeyframeTypeFree
    // - in all other cases it becomes eKeyframeTypeBroken
    KeyframeTypeEnum interp = key->key.getInterpolation();
    bool keyframeIsFirstOrLast = ( prev == keys.end() || next == keys.end() );
    bool interpIsNotBroken = (interp != eKeyframeTypeBroken);
    bool interpIsCatmullRomOrCubicOrFree = (interp == eKeyframeTypeCatmullRom ||
                                            interp == eKeyframeTypeCubic ||
                                            interp == eKeyframeTypeFree);
    _setBoth = keyframeIsFirstOrLast ? interpIsCatmullRomOrCubicOrFree  || internalCurve->isCurvePeriodic() : interpIsNotBroken;

    bool isLeft;
    if (deriv == eSelectedTangentLeft) {
        //if dx is not of the good sign it would make the curve uncontrollable
        if (dx <= 0) {
            dx = 0.0001;
        }
        isLeft = true;
    } else {
        //if dx is not of the good sign it would make the curve uncontrollable
        if (dx >= 0) {
            dx = -0.0001;
        }
        isLeft = false;
    }
    double derivative = dy / dx;

    if (_setBoth) {
        _newInterp = eKeyframeTypeFree;
        _newLeft = derivative;
        _newRight = derivative;
    } else {
        if (isLeft) {
            _newLeft = derivative;
            _newRight = _oldRight;
        } else {
            _newLeft = _oldLeft;
            _newRight = derivative;
        }
        _newInterp = eKeyframeTypeBroken;
    }
}

MoveTangentCommand::MoveTangentCommand(CurveWidget* widget,
                                       SelectedTangentEnum deriv,
                                       const KeyPtr& key,
                                       double derivative,
                                       QUndoCommand *parent)
    : QUndoCommand(parent)
    , _widget(widget)
    , _key(key)
    , _deriv(deriv)
    , _oldInterp( key->key.getInterpolation() )
    , _oldLeft( key->key.getLeftDerivative() )
    , _oldRight( key->key.getRightDerivative() )
    , _setBoth(true)
    , _updateOnFirstRedo(true)
    , _firstRedoCalled(false)
{
    _newInterp = _oldInterp == eKeyframeTypeBroken ? eKeyframeTypeBroken : eKeyframeTypeFree;
    _setBoth = _newInterp == eKeyframeTypeFree;

    switch (deriv) {
    case eSelectedTangentLeft:
        _newLeft = derivative;
        if (_newInterp == eKeyframeTypeBroken) {
            _newRight = _oldRight;
        } else {
            _newRight = derivative;
        }
        break;
    case eSelectedTangentRight:
        _newRight = derivative;
        if (_newInterp == eKeyframeTypeBroken) {
            _newLeft = _oldLeft;
        } else {
            _newLeft = derivative;
        }
    default:
        break;
    }
    setText( tr("Move keyframe slope") );
}

void
MoveTangentCommand::setNewDerivatives(bool undo)
{
    KnobCurveGui* isKnobCurve = dynamic_cast<KnobCurveGui*>( _key->curve.get() );

    if (isKnobCurve) {
        KnobIPtr attachedKnob = isKnobCurve->getInternalKnob();
        assert(attachedKnob);
        KnobParametric* isParametric = dynamic_cast<KnobParametric*>( attachedKnob.get() );
        double left = undo ? _oldLeft : _newLeft;
        double right = undo ? _oldRight : _newRight;
        KeyframeTypeEnum interp = undo ? _oldInterp : _newInterp;

        if (!isParametric) {
            // the block of the knob's holder (KnobI::beginChanges()), ended without a render when there is no update
            // (see MoveKeysCommand::move()): it was left open
            const KnobChanges_RAII changes( attachedKnob->getHolder(), !(_firstRedoCalled || _updateOnFirstRedo) );
            if (_setBoth) {
                attachedKnob->moveDerivativesAtTime(eCurveChangeReasonCurveEditor, ViewIdx(0), isKnobCurve->getDimension(), _key->key.getTime(), left, right);
            } else {
                attachedKnob->moveDerivativeAtTime(eCurveChangeReasonCurveEditor, ViewIdx(0), isKnobCurve->getDimension(), _key->key.getTime(),
                                                   _deriv == eSelectedTangentLeft ? left : right,
                                                   _deriv == eSelectedTangentLeft);
            }
            attachedKnob->setInterpolationAtTime(eCurveChangeReasonCurveEditor, ViewIdx(0), isKnobCurve->getDimension(), _key->key.getTime(), interp, &_key->key);
        } else {
            int keyframeIndexInCurve = _key->curve->getInternalCurve()->keyFrameIndex( _key->key.getTime() );
            _key->key = _key->curve->getInternalCurve()->setKeyFrameInterpolation(interp, keyframeIndexInCurve);
            _key->key = _key->curve->getInternalCurve()->setKeyFrameDerivatives(left, right, keyframeIndexInCurve);
            attachedKnob->evaluateValueChange(isKnobCurve->getDimension(), _key->key.getTime(), ViewIdx(0),  eValueChangedReasonUserEdited);
        }

        _widget->refreshCurveDisplayTangents( _key->curve.get() );
    }
}

void
MoveTangentCommand::undo()
{
    const UndoCommandRunning_RAII running;
    setNewDerivatives(true);
}

void
MoveTangentCommand::redo()
{
    const UndoCommandRunning_RAII running(_firstRedoCalled);
    setNewDerivatives(false);
    _firstRedoCalled = true;
}

int
MoveTangentCommand::id() const
{
    return kCurveEditorMoveTangentsCommandCompressionID;
}

bool
MoveTangentCommand::mergeWith(const QUndoCommand * command)
{
    const MoveTangentCommand* cmd = dynamic_cast<const MoveTangentCommand*>(command);

    if ( cmd && ( cmd->id() == id() ) && sameMergeGroup(*cmd) ) {
        if (cmd->_key != _key) {
            return false;
        }


        _newInterp = cmd->_newInterp;
        _newLeft = cmd->_newLeft;
        _newRight = cmd->_newRight;

        return true;
    } else {
        return false;
    }
}

bool
TransformKeysCommand::editsNode(const Node* node) const
{
    for (SelectedKeys::const_iterator it = _keys.begin(); it != _keys.end(); ++it) {
        if ( isCurveOf(it->first, node) ) {
            return true;
        }
    }

    return false;
}

TransformKeysCommand::TransformKeysCommand(CurveWidget* widget,
                                           const SelectedKeys & keys,
                                           double centerX,
                                           double centerY,
                                           double tx,
                                           double ty,
                                           double sx,
                                           double sy,
                                           bool updateOnFirstRedo,
                                           QUndoCommand *parent)
    : QUndoCommand(parent)
    , _firstRedoCalled(false)
    , _updateOnFirstRedo(updateOnFirstRedo)
    , _keys(keys)
    , _widget(widget)
    , _matrix()
    , _invMatrix()
{
    _matrix = Transform::matTransformCanonical(tx, ty, sx, sy, 0, 0, true, 0, centerX, centerY);
    _invMatrix = Transform::matTransformCanonical(-tx, -ty, 1. / sx, 1. / sy, 0, 0, true, 0, centerX, centerY);
    for (SelectedKeys::const_iterator it = _keys.begin(); it != _keys.end(); ++it) {
        KnobCurveGui* isKnobCurve = dynamic_cast<KnobCurveGui*>( it->first.get() );
        KnobIPtr knob = isKnobCurve ? isKnobCurve->getInternalKnob() : KnobIPtr();
        if ( knob && !dynamic_cast<KnobParametric*>( knob.get() ) ) {
            CurvePtr curve = knob->getCurve( ViewIdx(0), isKnobCurve->getDimension() );
            if (curve) {
                _oldCurves[it->first] = std::make_shared<Curve>(*curve);
                _oldOptions.record(knob);
            }
        }
        const BezierCPCurveGui* isBezierCurve = dynamic_cast<const BezierCPCurveGui*>( it->first.get() );
        if (isBezierCurve) {
            _oldShapes.record( isBezierCurve->getBezier() );
        }
        for (std::list<KeyPtr>::const_iterator k = it->second.begin(); k != it->second.end(); ++k) {
            _oldKeys.push_back( std::make_pair( *k, (*k)->key ) );
        }
    }
}

TransformKeysCommand::~TransformKeysCommand()
{
}

static void
transformKeyFrame(KeyFrame* key,
                  const Transform::Matrix3x3& m)
{
    double oldTime = key->getTime();
    Transform::Point3D p;

    p.x = oldTime;
    p.y = key->getValue();
    p.z = 1;
    p = Transform::matApply(m, p);
    key->setTime(p.x);
}

static void
transform(const Transform::Matrix3x3& matrix,
          CurveGui* curve,
          const std::list<KeyPtr>& keyframes)
{
    KnobCurveGui* isKnobCurve = dynamic_cast<KnobCurveGui*>(curve);
    BezierCPCurveGui* isBezierCurve = dynamic_cast<BezierCPCurveGui*>(curve);

    if (isKnobCurve) {
        KnobIPtr knob = isKnobCurve->getInternalKnob();
        KnobParametric* isParametric = dynamic_cast<KnobParametric*>( knob.get() );

        if (isParametric) {
            CurvePtr internalCurve = curve->getInternalCurve();
            for (std::list<KeyPtr>::const_iterator it = keyframes.begin(); it != keyframes.end(); ++it) {
                const KeyPtr& k = (*it);
                Transform::Point3D p;
                p.x = k->key.getTime();
                p.y = k->key.getValue();
                p.z = 1;
                p = Transform::matApply(matrix, p);


                double oldTime = k->key.getTime();
                int keyframeIndex = internalCurve->keyFrameIndex(oldTime);
                int newIndex;

                k->key = internalCurve->setKeyFrameValueAndTime(p.x, p.y, keyframeIndex, &newIndex);
            }
            isParametric->evaluateValueChange(isKnobCurve->getDimension(), isParametric->getCurrentTime(), ViewIdx(0), eValueChangedReasonUserEdited);
        } else {
            std::vector<KeyFrame> keys( keyframes.size() );
            int i = 0;
            for (std::list<KeyPtr>::const_iterator it = keyframes.begin(); it != keyframes.end(); ++it, ++i) {
                keys[i] = (*it)->key;
            }
            knob->transformValuesAtTime(eCurveChangeReasonCurveEditor, ViewSpec::all(), isKnobCurve->getDimension(), matrix, &keys);
            i = 0;
            for (std::list<KeyPtr>::const_iterator it = keyframes.begin(); it != keyframes.end(); ++it, ++i) {
                (*it)->key = keys[i];
            }
        }
    } else if (isBezierCurve) {
        std::list<std::pair<double, double> > moves;
        for (std::list<KeyPtr>::const_iterator it = keyframes.begin(); it != keyframes.end(); ++it) {
            double oldTime = (*it)->key.getTime();
            transformKeyFrame(&(*it)->key, matrix);
            moves.push_back( std::make_pair( oldTime, (*it)->key.getTime() ) );
        }
        // (in an order where none lands on a keyframe that has not moved yet, #2720)
        isBezierCurve->getBezier()->moveKeyframes(moves);
    }
}

void
TransformKeysCommand::transformKeys(const Transform::Matrix3x3& matrix,
                                    bool undo)
{
    // A block for each holder, ended in this order below (or on an exception). Without an update (the first redo of
    // a drag when the render waits for the pen up, where CurveWidget::mouseReleaseEvent() evaluates), it ends without
    // a render: the block was left open, which kept the holder's evaluation blocked for good.
    const bool update = _firstRedoCalled || _updateOnFirstRedo;
    std::list<KnobHolder*> differentKnobs;
    std::list<KnobChanges_RAII> changes;
    std::list<RotoContextPtr> rotoToEvaluate;

    for (SelectedKeys::iterator it = _keys.begin(); it != _keys.end(); ++it) {
        KnobCurveGui* isKnobCurve = dynamic_cast<KnobCurveGui*>( it->first.get() );
        if (isKnobCurve) {
            if ( !isKnobCurve->getKnobGui() ) {
                RotoContextPtr roto = isKnobCurve->getRotoContext();
                assert(roto);
                if ( std::find(rotoToEvaluate.begin(), rotoToEvaluate.end(), roto) == rotoToEvaluate.end() ) {
                    rotoToEvaluate.push_back(roto);
                }
            } else {
                KnobI* k = isKnobCurve->getInternalKnob().get();
                if ( k->getHolder() ) {
                    if ( std::find( differentKnobs.begin(), differentKnobs.end(), k->getHolder() ) == differentKnobs.end() ) {
                        differentKnobs.push_back( k->getHolder() );
                        changes.emplace_back(k->getHolder(), !update);
                    }
                }
            }
        }
    }


    if ( undo && _newKeys.empty() ) {
        // the first undo: the state after the transform, for the redos (the transforms of a drag are merged)
        for (std::map<CurveGuiPtr, CurvePtr>::const_iterator it = _oldCurves.begin(); it != _oldCurves.end(); ++it) {
            KnobCurveGui* isKnobCurve = dynamic_cast<KnobCurveGui*>( it->first.get() );
            CurvePtr curve = isKnobCurve->getInternalKnob()->getCurve( ViewIdx(0), isKnobCurve->getDimension() );
            if (curve) {
                _newCurves[it->first] = std::make_shared<Curve>(*curve);
                _newOptions.record( isKnobCurve->getInternalKnob() );
            }
        }
        for (std::list<std::pair<KeyPtr, KeyFrame> >::const_iterator it = _oldKeys.begin(); it != _oldKeys.end(); ++it) {
            _newKeys.push_back( std::make_pair( it->first, it->first->key ) );
        }
        for (SelectedKeys::const_iterator it = _keys.begin(); it != _keys.end(); ++it) {
            const BezierCPCurveGui* isBezierCurve = dynamic_cast<const BezierCPCurveGui*>( it->first.get() );
            if (isBezierCurve) {
                _newShapes.record( isBezierCurve->getBezier() );
            }
        }
    }
    const std::map<CurveGuiPtr, CurvePtr>& curves = undo ? _oldCurves : _newCurves;
    // the shapes too: a keyframe that the transform put onto another one replaced it, which the inverse transform
    // doesn't give back (#2720)
    const BezierShapeStates& shapes = undo ? _oldShapes : _newShapes;
    for (SelectedKeys::iterator it = _keys.begin(); it != _keys.end(); ++it) {
        std::map<CurveGuiPtr, CurvePtr>::const_iterator saved = curves.find(it->first);
        if ( saved != curves.end() ) {
            KnobCurveGui* isKnobCurve = dynamic_cast<KnobCurveGui*>( it->first.get() );
            isKnobCurve->getInternalKnob()->cloneCurve(ViewSpec::all(), isKnobCurve->getDimension(), *saved->second);
        } else if ( shapes.empty() || !dynamic_cast<BezierCPCurveGui*>( it->first.get() ) ) {
            transform(matrix, it->first.get(), it->second);
        }
    }
    shapes.restore();
    // the keyframes get back the missing options that they kept (cloneCurve() keeps only those of the same keyframes)
    if (undo) {
        _oldOptions.restore();
    } else {
        _newOptions.restore();
    }
    const std::list<std::pair<KeyPtr, KeyFrame> >& keys = undo ? _oldKeys : _newKeys;
    for (std::list<std::pair<KeyPtr, KeyFrame> >::const_iterator it = keys.begin(); it != keys.end(); ++it) {
        it->first->key = it->second;
    }
    for (SelectedKeys::iterator it = _keys.begin(); it != _keys.end(); ++it) {
        _widget->updateSelectionAfterCurveChange( it->first.get() );
    }


    for (KnobChanges_RAII& change : changes) {
        change.end();
    }

    for (std::list<RotoContextPtr>::iterator it = rotoToEvaluate.begin(); it != rotoToEvaluate.end(); ++it) {
        (*it)->evaluateChange();
    }
    if (_firstRedoCalled || _updateOnFirstRedo) {
        _oldShapes.evaluate(); // the Roto nodes of the shapes, which rotoToEvaluate doesn't list
    }

    _widget->setSelectedKeys(_keys);
    _firstRedoCalled = true;
}

void
TransformKeysCommand::undo()
{
    const UndoCommandRunning_RAII running;
    transformKeys(_invMatrix, true);
}

void
TransformKeysCommand::redo()
{
    const UndoCommandRunning_RAII running(_firstRedoCalled);
    transformKeys(_matrix, false);
}

int
TransformKeysCommand::id() const
{
    return kCurveEditorTransformKeysCommandCompressionID;
}

bool
TransformKeysCommand::mergeWith(const QUndoCommand * command)
{
    const TransformKeysCommand* cmd = dynamic_cast<const TransformKeysCommand*>(command);

    if ( cmd && ( cmd->id() == id() ) && sameMergeGroup(*cmd) ) {
        if ( cmd->_keys.size() != _keys.size() ) {
            return false;
        }

        SelectedKeys::const_iterator itother = cmd->_keys.begin();
        for (SelectedKeys::const_iterator it = _keys.begin(); it != _keys.end(); ++it, ++itother) {
            if (*itother != *it) {
                return false;
            }
        }

        _matrix = matMul(_matrix, cmd->_matrix);
        _invMatrix = matMul(_invMatrix, cmd->_invMatrix);
        // the state after the transform changed: saved again at the next undo
        _newCurves.clear();
        _newKeys.clear();
        _newOptions = ChoiceKeyframeOptionStates();
        _newShapes = BezierShapeStates();

        return true;
    } else {
        return false;
    }
}

NATRON_NAMESPACE_EXIT
