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

#include "KnobUndoCommand.h"

#include <algorithm> // min
#include <optional>
#include <stdexcept>
#include <sstream> // stringstream
#include <QDebug>
#include <QThread>
#include <QCoreApplication>
#if !defined(Q_MOC_RUN) && !defined(SBK_RUN)
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_OFF
// clang-format off
GCC_DIAG_OFF(unused-parameter)
// /opt/local/include/boost/serialization/smart_cast.hpp:254:25: warning: unused parameter 'u' [-Wunused-parameter]
#include <boost/archive/xml_iarchive.hpp>
#include <boost/archive/xml_oarchive.hpp>
#include <boost/serialization/map.hpp>
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_ON
GCC_DIAG_ON(unused-parameter)
// clang-format on
#endif

#include "Engine/KnobTypes.h"
#include "Engine/KnobFile.h"
#include "Engine/Node.h"
#include "Engine/TimeLine.h"
#include "Engine/AppInstance.h"
#include "Engine/KnobSerialization.h"
#include "Engine/ViewIdx.h"

#include "Gui/GuiApplicationManager.h"


NATRON_NAMESPACE_ENTER
struct PasteUndoCommandPrivate
{
    KnobGuiWPtr knob;
    KnobClipBoardType type;
    int fromDimension;
    int targetDimension;
    KnobSerializationPtr originalSerialization;
    KnobIPtr fromKnob;
    RotoItemKnobStates itemStates; // the selected Roto items that kept their own value before the paste
    ChoiceKeyframeOptionStates options; // the missing options that the keyframes kept before the paste
    ChoiceActiveEntryState activeEntry; // the active entry of a menu before the paste

    PasteUndoCommandPrivate()
        : knob()
        , type(eKnobClipBoardTypeCopyLink)
        , fromDimension(-1)
        , targetDimension(-1)
        , originalSerialization()
        , itemStates()
        , options()
        , activeEntry()
    {
        originalSerialization = std::make_shared<KnobSerialization>();
    }
};

PasteUndoCommand::PasteUndoCommand(const KnobGuiPtr& knob,
                                   KnobClipBoardType type,
                                   int fromDimension,
                                   int targetDimension,
                                   const KnobIPtr& fromKnob)
    : QUndoCommand(0)
    , _imp( new PasteUndoCommandPrivate() )
{
    _imp->knob = knob;
    _imp->type = type;
    _imp->fromDimension = fromDimension;
    _imp->targetDimension = targetDimension;
    _imp->fromKnob = fromKnob;

    {
        std::ostringstream ss;
        {
            try {
                boost::archive::xml_oarchive oArchive(ss);
                _imp->originalSerialization->initialize( knob->getKnob() );
                oArchive << boost::serialization::make_nvp("KnobClipboard", *_imp->originalSerialization);
            } catch (...) {
                assert(false);
            }
        }
        _imp->originalSerialization = std::make_shared<KnobSerialization>();
        std::string str = ss.str();
        {
            try {
                std::stringstream ss(str);
                boost::archive::xml_iarchive iArchive(ss);
                iArchive >> boost::serialization::make_nvp("KnobClipboard", *_imp->originalSerialization);
            } catch (...) {
                assert(false);
            }
        }
    }
    assert( _imp->originalSerialization->getKnob() );

    assert(knob);
    assert( _imp->targetDimension >= -1 && _imp->targetDimension < _imp->knob.lock()->getKnob()->getDimension() );
    assert( _imp->fromDimension >= -1 && _imp->fromDimension < _imp->fromKnob->getDimension() );
    QString text;
    switch (type) {
    case eKnobClipBoardTypeCopyAnim:
        text = tr("Paste Animation to %1");
        break;
    case eKnobClipBoardTypeCopyValue:
        text = tr("Paste Value to %1");
        break;
    case eKnobClipBoardTypeCopyLink:
        text = tr("Paste Link to %1");
        break;
    }
    setText( text.arg( QString::fromUtf8( knob->getKnob()->getLabel().c_str() ) ) );
}

PasteUndoCommand::~PasteUndoCommand()
{
}

void
PasteUndoCommand::undo()
{
    const UndoCommandRunning_RAII running;

    copyFrom(_imp->originalSerialization->getKnob(), false);
    // the selected Roto items that kept their own value get it back (#2533)
    _imp->itemStates.restore();
    // the keyframes get back the missing options that they kept
    _imp->options.restore();
    // a menu gets back its active entry, which the value set back (Paste Value) or the copy of the recorded knob, which
    // has no options (Paste Link), replaced: a menu that was never set stays so, a set one keeps its option (#2744)
    _imp->activeEntry.restore();
} // undo

void
PasteUndoCommand::redo()
{
    const UndoCommandRunning_RAII running(_redone);

    _redone = true;
    // the selected Roto items that keep their own value, which the paste replaces (#2533)
    _imp->itemStates.record( _imp->knob.lock()->getKnob() );
    _imp->options.record( _imp->knob.lock()->getKnob() );
    _imp->activeEntry.record( _imp->knob.lock()->getKnob() );
    copyFrom(_imp->fromKnob, true);
} // undo

void
PasteUndoCommand::copyFrom(const KnobIPtr& serializedKnob,
                           bool isRedo)
{
    KnobIPtr internalKnob = _imp->knob.lock()->getKnob();
    // the paste, and its undo, are one value change of the parameter, reported with all its pasted dimensions
    KnobDimensionsChange_RAII change(internalKnob);

    switch (_imp->type) {
    case eKnobClipBoardTypeCopyAnim: {
        // The keyframes of a choice param get the options of the copied keyframes, by ID, if the param has them, and
        // the options that the copied param keeps while they are missing (KnobChoice::copyKeyframeOptions()); the
        // others keep their indices. The undo gives back the target's (undo()). Read before the copy, which may be to
        // the same param.
        KnobChoice* toChoice = dynamic_cast<KnobChoice*>( internalKnob.get() );
        KnobChoice* fromChoice = (isRedo && toChoice) ? dynamic_cast<KnobChoice*>( serializedKnob.get() ) : NULL;
        std::vector<KnobChoice::KeyframeOptions> fromOptions;
        for (int i = 0; fromChoice && i < fromChoice->getDimension(); ++i) {
            fromOptions.push_back( fromChoice->copyKeyframeOptions(i) );
        }
        KnobChanges_RAII changes( internalKnob->getHolder() );
        for (int i = 0; i < internalKnob->getDimension(); ++i) {
            if ( ( _imp->targetDimension == -1) || ( i == _imp->targetDimension) ) {
                const int fromDimension = ( ( i == _imp->targetDimension) && ( _imp->fromDimension != -1) ) ? _imp->fromDimension : i;
                CurvePtr fromCurve = serializedKnob->getCurve(ViewIdx(0), fromDimension);
                if (!fromCurve) {
                    continue;
                }
                internalKnob->cloneCurve(ViewIdx(0), i, *fromCurve);
                if ( fromDimension < (int)fromOptions.size() ) {
                    toChoice->pasteKeyframeOptions(fromOptions[fromDimension], i);
                }
            }
        }
        changes.end();
        break;
    }
    case eKnobClipBoardTypeCopyValue: {
        KnobIntBase* isInt = dynamic_cast<KnobIntBase*>( internalKnob.get() );
        KnobBoolBase* isBool = dynamic_cast<KnobBoolBase*>( internalKnob.get() );
        KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase*>( internalKnob.get() );
        KnobStringBase* isString = dynamic_cast<KnobStringBase*>( internalKnob.get() );

        KnobIntBase* isFromInt = dynamic_cast<KnobIntBase*>( serializedKnob.get() );
        KnobBoolBase* isFromBool = dynamic_cast<KnobBoolBase*>( serializedKnob.get() );
        KnobDoubleBase* isFromDouble = dynamic_cast<KnobDoubleBase*>( serializedKnob.get() );
        KnobStringBase* isFromString = dynamic_cast<KnobStringBase*>( serializedKnob.get() );

        KnobChanges_RAII changes( internalKnob->getHolder() );
        for (int i = 0; i < internalKnob->getDimension(); ++i) {
            if ( ( _imp->targetDimension == -1) || ( i == _imp->targetDimension) ) {
                if (isInt && isFromInt) {
                    int f = (i == _imp->targetDimension && _imp->fromDimension != -1) ? isFromInt->getValue(_imp->fromDimension) : isFromInt->getValue(i);
                    isInt->setValue(f, ViewIdx(0), i, eValueChangedReasonNatronInternalEdited, 0);
                } else if (isBool && isFromBool) {
                    bool f = (i == _imp->targetDimension && _imp->fromDimension != -1) ? isFromBool->getValue(_imp->fromDimension) : isFromBool->getValue(i);
                    isBool->setValue(f, ViewIdx(0), i, eValueChangedReasonNatronInternalEdited, 0);
                } else if (isDouble && isFromDouble) {
                    double f = (i == _imp->targetDimension && _imp->fromDimension != -1) ? isFromDouble->getValue(_imp->fromDimension) : isFromDouble->getValue(i);
                    isDouble->setValue(f, ViewIdx(0), i, eValueChangedReasonNatronInternalEdited, 0);
                } else if ( isString && isFromString &&
                            ( ( dynamic_cast<KnobBytes * >(isString) != NULL ) == ( dynamic_cast<KnobBytes * >(isFromString) != NULL ) ) ) {
                    // (raw bytes and text are not pasted into each other, see Knob<T>::isTypeCompatible())
                    std::string f = (i == _imp->targetDimension && _imp->fromDimension != -1) ? isFromString->getValue(_imp->fromDimension) : isFromString->getValue(i);
                    isString->setValue(f, ViewIdx(0), i, eValueChangedReasonNatronInternalEdited, 0);
                }
            }
        }
        changes.end();
        break;
    }
    case eKnobClipBoardTypeCopyLink: {
        //bool useExpression = !KnobI::areTypesCompatibleForSlave(internalKnob.get(), serializedKnob.get());

        KnobChanges_RAII changes( internalKnob->getHolder() );
        for (int i = 0; i < internalKnob->getDimension(); ++i) {
            if ( ( _imp->targetDimension == -1) || ( i == _imp->targetDimension) ) {
                if (isRedo) {
                    if (_imp->fromDimension != -1) {
                        internalKnob->slaveTo(i, serializedKnob, _imp->fromDimension);
                    } else {
                        internalKnob->slaveTo(i, serializedKnob, i);
                    }
                } else {
                    // unlink, and give the parameter back the value and animation it had before the paste
                    internalKnob->unSlave(i, false);
                    internalKnob->clone(serializedKnob, i, i);
                }
            }
        }
        changes.end();
        break;
    }
    } // switch
    // reported here, not by the destructor (see KnobDimensionsChange_RAII)
    change.end();
} // redo

namespace {
// The overlay drag in progress (see MultipleKnobEditsUndoCommand::beginOverlayGesture()): its effect, or NULL, and
// its number. The holder is only compared, never used: it may be deleted during the drag.
const KnobHolder* gOverlayGestureHolder = 0;
unsigned int gOverlayGestureSerial = 0;
}

void
MultipleKnobEditsUndoCommand::beginOverlayGesture(const KnobHolder* holder)
{
    assert( QThread::currentThread() == qApp->thread() );
    gOverlayGestureHolder = holder;
    ++gOverlayGestureSerial;
    if (gOverlayGestureSerial == 0) { // 0 means no drag
        gOverlayGestureSerial = 1;
    }
}

void
MultipleKnobEditsUndoCommand::endOverlayGesture()
{
    assert( QThread::currentThread() == qApp->thread() );
    gOverlayGestureHolder = 0;
}

MultipleKnobEditsUndoCommand::MultipleKnobEditsUndoCommand(const KnobGuiPtr& knob,
                                                           ValueChangedReasonEnum reason,
                                                           bool createNew,
                                                           bool setKeyFrame,
                                                           const Variant & value,
                                                           int dimension,
                                                           double time,
                                                           bool deleteKey,
                                                           bool allKeys)
    : QUndoCommand()
    , knobs()
    , createNew(createNew)
    , firstRedoCalled(false)
    , _reason(reason)
    , _overlayGesture(0)
{
    if (createNew) {
        //qDebug() << "new MultipleKnobEditsUndoCommand";
    }
    assert(knob);
    std::list<ValueToSet>& vlist = knobs[knob];
    ValueToSet v;
    v.newValue = value;
    v.dimension = dimension;
    assert(dimension != -1);
    v.time = time;
    v.setKeyFrame = setKeyFrame;
    v.setValueRetCode = -1;
    v.deleteKey = deleteKey;
    v.allKeys = deleteKey && allKeys;
    vlist.push_back(v);

    KnobHolder* holder = knob->getKnob()->getHolder();
    // an edit made by an overlay action of the effect that the user drags
    if ( holder && (holder == gOverlayGestureHolder) && holder->isDoingInteractAction() ) {
        _overlayGesture = gOverlayGestureSerial;
    }
    EffectInstance* effect = dynamic_cast<EffectInstance*>(holder);
    QString holderName;
    if (effect) {
        holderName = QString::fromUtf8( effect->getNode()->getLabel().c_str() );
    }

    // "label to attach to any undo/redo string" (paramEditBegin() of an OpenFX plug-in): plug-ins often pass an
    // internal name (e.g. "setTransform"), so it is attached to the usual text, not a replacement. HostSupport turns a
    // NULL name into "": the usual text alone.
    const std::string label = holder ? holder->getMultipleParamsEditLabel() : std::string();
    if ( !label.empty() ) {
        setText( tr("Multiple edits of %1 (%2)").arg( holderName, QString::fromUtf8( label.c_str() ) ) );
    } else {
        setText( tr("Multiple edits of %1").arg(holderName) );
    }
}

MultipleKnobEditsUndoCommand::~MultipleKnobEditsUndoCommand()
{
}

KnobIPtr
MultipleKnobEditsUndoCommand::createCopyForKnob(const KnobIPtr & originalKnob)
{
    KnobIPtr copy = createKnobCopy(originalKnob);

    ///If this is another type of knob this is wrong since they do not hold any value
    assert(copy);

    return copy;
}

namespace {
// Sets back, or again, a value change without its own time (setKeyFrame false): for an animated dimension, at the time
// of the change (the current frame of the first redo), not at the current frame, which may have changed since; else
// the static value. Returns the Knob<T>::setValue() return code.
template <typename T>
int
setChangeValue(const KnobGuiPtr& knobUI,
               int dimension,
               const T& v,
               double time,
               bool atTime,
               ValueChangedReasonEnum reason)
{
    KeyFrame k;

    if (atTime) {
        bool refreshGui = time == knobUI->getKnob()->getHolder()->getApp()->getTimeLine()->currentFrame();
        bool keyAdded = knobUI->setValueAtTime<T>(dimension, v, time, ViewIdx(0), &k, refreshGui, reason);

        return keyAdded ? KnobHelper::eValueChangedReturnCodeKeyframeAdded : KnobHelper::eValueChangedReturnCodeKeyframeModified;
    }

    return knobUI->setValue<T>(dimension, v, &k, true, reason);
}

// Sets back the static value of a dimension without keys, if it changed
template <typename T>
void
setStaticValue(const KnobGuiPtr& knobUI,
               const Knob<T>* knob,
               int dimension,
               const T& v,
               ValueChangedReasonEnum reason)
{
    if (knob->getRawValue(dimension) != v) {
        KeyFrame k;
        ignore_result( knobUI->setValue<T>(dimension, v, &k, true, reason) );
    }
}

// The time at which the change of a parameter of a MultipleKnobEditsUndoCommand is reported: that of its first change,
// as the command of a single edit reports its change at the time of the edit
template <typename Values>
double
changeTime(const Values& values)
{
    return values.empty() ? 0. : values.front().time;
}
}  // namespace

void
MultipleKnobEditsUndoCommand::undo()
{
    const UndoCommandRunning_RAII running;
    assert( !knobs.empty() );
    KnobChanges_RAII changes( knobs.begin()->first.lock()->getKnob()->getHolder() );
    // each parameter's change is one change, reported once all the parameters are undone (KnobDimensionsChanges), so
    // that the plug-in's kOfxActionInstanceChanged sees the whole command undone, not a parameter with one dimension
    // undone and the other not, nor the parameters undone before the others
    KnobDimensionsChanges valueChanges;

    for (ParamsMap::iterator it = knobs.begin(); it != knobs.end(); ++it) {
        KnobGuiPtr knobUI = it->first.lock();
        if (!knobUI) {
            continue;
        }
        KnobIPtr knob = knobUI->getKnob();
        if (!knob) {
            continue;
        }
        const KnobDimensionsChanges::Writes writes(&valueChanges, knob, changeTime(it->second), ViewIdx(0), _reason);
        //qDebug() << "Undo" << knob->getName().c_str();
        const KnobChanges_RAII knobChanges( knob->getHolder() );
        KnobIntBase* isInt = dynamic_cast<KnobIntBase*>( knob.get() );
        KnobBoolBase* isBool = dynamic_cast<KnobBoolBase*>( knob.get() );
        KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase*>( knob.get() );
        KnobStringBase* isString = dynamic_cast<KnobStringBase*>( knob.get() );
        KeyFrame k;
        // For setValue calls, only set back the old value once per-dimension: that of the first one
        std::map<int, const ValueToSet*> firstValueSet;
        for (std::list<ValueToSet>::const_iterator it2 = it->second.begin(); it2 != it->second.end(); ++it2) {
            if ( !it2->deleteKey && !it2->setKeyFrame &&
                 (it2->setValueRetCode != KnobHelper::eValueChangedReturnCodeKeyframeAdded) ) {
                firstValueSet.emplace(it2->dimension, &*it2);
            }
        }
        // the changes in the reverse order: e.g. of two keys added by the merged edits, the last one is removed first,
        // and the first one, then the only one, gives back the value before both; a key that the block set, then
        // deleted, is set back before it is removed
        for (std::list<ValueToSet>::reverse_iterator it2 = it->second.rbegin(); it2 != it->second.rend(); ++it2) {
            if (it2->deleteKey) {
                if ( it2->allKeys && !it2->deletedKeys.empty() ) {
                    // the static value that the deletion of all the keys replaced by their value at the current time
                    // (Knob<T>::copyValuesFromCurve()), set back while the dimension has no key: the keys set back
                    // below hide it again
                    CurvePtr curve = knob->getGuiCurve(ViewIdx(0), it2->dimension);
                    if (!curve) {
                        curve = knob->getCurve(ViewIdx(0), it2->dimension);
                    }
                    if ( curve ? !curve->isAnimated() : !knob->isAnimated(it2->dimension) ) {
                        const int dim = it2->dimension;
                        if (isInt) {
                            setStaticValue<int>(knobUI, isInt, dim, it2->oldValue.toInt(), _reason);
                        } else if (isBool) {
                            setStaticValue<bool>(knobUI, isBool, dim, it2->oldValue.toBool(), _reason);
                        } else if (isDouble) {
                            setStaticValue<double>(knobUI, isDouble, dim, it2->oldValue.toDouble(), _reason);
                        } else if (isString) {
                            const std::string oldValue = KnobBytes::stringFromVariant(knob.get(), it2->oldValue);
                            setStaticValue<std::string>(knobUI, isString, dim, oldValue, _reason);
                        }
                    }
                }
                // with the reason of the command, as its redo deletes the keys
                // (KnobHelper::deleteValueAtTimeFromPlugin(), KnobHelper::removeAnimationFromPlugin()) and its other
                // changes are undone and redone: one reason for the plug-in in each step
                for (const KeyFrame& key : it2->deletedKeys) {
                    knobUI->setKeyframe( key.getTime(), key, it2->dimension, ViewIdx(0), _reason );
                }
                continue;
            }
            KnobHelper::ValueChangedReturnCodeEnum retCode = (KnobHelper::ValueChangedReturnCodeEnum)it2->setValueRetCode;
            // the curve that the GUI shows, which also has the keys set during a render (Knob<T>::setValue() queues
            // them), and has none once the only key is removed, while the internal curve keeps its keys until the end
            // of the render
            CurvePtr curve = knob->getGuiCurve(ViewIdx(0), it2->dimension);
            if (!curve) {
                curve = knob->getCurve(ViewIdx(0), it2->dimension);
            }

            if (retCode == KnobHelper::eValueChangedReturnCodeKeyframeAdded) {
                //qDebug() << "Undo " << knob->getName().c_str() << "[" << it2->dimension << "] remove keyFrame";
                KeyFrame added;
                if ( !curve || !curve->getKeyFrameWithTime(it2->time, &added) ) {
                    // already removed (by a plug-in's paramDeleteKey() outside of an edit block, which makes no undo
                    // command): removing it again would throw
                    continue;
                }
                const bool onlyKey = curve->getKeyFramesCount() == 1;
                knobUI->removeKeyFrame( it2->time, it2->dimension, ViewIdx(0) );
                if (!onlyKey) {
                    continue;
                }
                // the removal of the only key kept its value, the new one, as the static value
                // (KnobGui::removeKeyFrame()): the old value is set back below, as the static value
            }
            // the old value is set back as a key while the curve that the GUI shows has keys, else as the static value:
            // also during a render, after the only key was removed from the GUI curve only, by this change or by a
            // later one of the command (a static value set before the first key, undone after it)
            const bool atTime = curve ? curve->isAnimated() : knob->isAnimated(it2->dimension);
            if ( it2->setKeyFrame && (retCode != KnobHelper::eValueChangedReturnCodeKeyframeAdded) ) {
                bool refreshGui =  it2->time == knob->getHolder()->getApp()->getTimeLine()->currentFrame();
                if (isInt) {
                    //qDebug() << "Undo " << knob->getName().c_str() << "[" << it2->dimension << "] to " << it2->oldValue.toInt() << "at time" << it2->time;
                    knobUI->setValueAtTime<int>(it2->dimension, it2->oldValue.toInt(), it2->time, ViewIdx(0), &k, refreshGui, _reason);
                } else if (isBool) {
                    //qDebug() << "Undo " << knob->getName().c_str() << "[" << it2->dimension << "] to " << it2->oldValue.toBool() << "at time" << it2->time;
                    knobUI->setValueAtTime<bool>(it2->dimension, it2->oldValue.toBool(), it2->time, ViewIdx(0), &k, refreshGui, _reason);
                } else if (isDouble) {
                    //qDebug() << "Undo " << knob->getName().c_str() << "[" << it2->dimension << "] to " << it2->oldValue.toDouble() << "at time" << it2->time;
                    knobUI->setValueAtTime<double>(it2->dimension, it2->oldValue.toDouble(), it2->time, ViewIdx(0), &k, refreshGui, _reason);
                } else if (isString) {
                    //qDebug() << "Undo " << knob->getName().c_str() << "[" << it2->dimension << "] to " << it2->oldValue.toString() << "at time" << it2->time;
                    knobUI->setValueAtTime<std::string>(it2->dimension, KnobBytes::stringFromVariant(knob.get(), it2->oldValue), it2->time, ViewIdx(0), &k, refreshGui, _reason);
                } else {
                    assert(false);
                }
            } else {
                // Only set back the first value that was set in the command (or the value before an only key)
                if ( (retCode != KnobHelper::eValueChangedReturnCodeKeyframeAdded) &&
                     (firstValueSet[it2->dimension] != &*it2) ) {
                    continue;
                }
                if (isInt) {
                    int oldValue = it2->oldValue.toInt();
                    if (isInt->getValueAtTime(it2->time, it2->dimension) != oldValue) {
                        //qDebug() << "Undo" << knob->getName().c_str() << "[" << it2->dimension << "] to " << it2->oldValue.toInt();
                        setChangeValue<int>(knobUI, it2->dimension, oldValue, it2->time, atTime, _reason);
                    }
                } else if (isBool) {
                    bool oldValue = it2->oldValue.toBool();
                    if (isBool->getValueAtTime(it2->time, it2->dimension) != oldValue) {
                        //qDebug() << "Undo" << knob->getName().c_str() << "[" << it2->dimension << "] to " << it2->oldValue.toBool();
                        setChangeValue<bool>(knobUI, it2->dimension, oldValue, it2->time, atTime, _reason);
                    }
                } else if (isDouble) {
                    double oldValue = it2->oldValue.toDouble();
                    if (isDouble->getValueAtTime(it2->time, it2->dimension) != oldValue) {
                        //qDebug() << "Undo" << knob->getName().c_str() << "[" << it2->dimension << "] to " << it2->oldValue.toDouble();
                        setChangeValue<double>(knobUI, it2->dimension, oldValue, it2->time, atTime, _reason);
                    }
                } else if (isString) {
                    std::string oldValue = KnobBytes::stringFromVariant(knob.get(), it2->oldValue);
                    if (isString->getValueAtTime(it2->time, it2->dimension) != oldValue) {
                        //qDebug() << "Undo" << knob->getName().c_str() << "[" << it2->dimension << "] to " << it2->oldValue.toString();
                        setChangeValue<std::string>(knobUI, it2->dimension, oldValue, it2->time, atTime, _reason);
                    }
                } else {
                    assert(false);
                }
            }
        }
    }

    valueChanges.end();
    changes.end();
    // the selected Roto items that kept their own value get it back (#2533)
    _itemStates.restore();
} // MultipleKnobEditsUndoCommand::undo

void
MultipleKnobEditsUndoCommand::redo()
{
    const UndoCommandRunning_RAII running(firstRedoCalled);
    assert( !knobs.empty() );
    // the selected Roto items that keep their own value, which the edit replaces (#2533)
    for (ParamsMap::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        const KnobGuiPtr knobUI = it->first.lock();
        if (knobUI) {
            _itemStates.record( knobUI->getKnob() );
        }
    }
    KnobChanges_RAII changes( knobs.begin()->first.lock()->getKnob()->getHolder() );
    // a redo after an undo: reported once all the parameters are set again (as in undo()); the first redo sets the
    // value that the plug-in gives, inside its edit block
    KnobDimensionsChanges valueChanges;

    ///this is the first redo command, set values
    for (ParamsMap::iterator it = knobs.begin(); it != knobs.end(); ++it) {
        KnobGuiPtr knobUI = it->first.lock();
        if (!knobUI) {
            continue;
        }
        KnobIPtr knob = knobUI->getKnob();
        if (!knob) {
            continue;
        }
        const KnobDimensionsChanges::Writes writes(firstRedoCalled ? &valueChanges : 0, knob, changeTime(it->second),
                                                   ViewIdx(0), _reason);
        //qDebug() << "redo: knob" << knob->getName().c_str();
        const KnobChanges_RAII knobChanges( knob->getHolder() );
        KnobIntBase* isInt = dynamic_cast<KnobIntBase*>( knob.get() );
        KnobBoolBase* isBool = dynamic_cast<KnobBoolBase*>( knob.get() );
        KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase*>( knob.get() );
        KnobStringBase* isString = dynamic_cast<KnobStringBase*>( knob.get() );

        for (std::list<ValueToSet>::iterator it2 = it->second.begin(); it2 != it->second.end(); ++it2) {
            //qDebug() << "redo: value change" << it2->dimension << it2->time << it2->setKeyFrame << "new:" << it2->newValue << "old:" << it2->oldValue;
            KeyFrame k;
            if (it2->deleteKey) {
                if (!firstRedoCalled) {
                    // the keys that the GUI shows, which may have been set during a render (Knob<T>::setValue() queues
                    // them)
                    CurvePtr curve = knob->getGuiCurve(ViewIdx(0), it2->dimension);
                    if (!curve) {
                        curve = knob->getCurve(ViewIdx(0), it2->dimension);
                    }
                    if (curve && it2->allKeys) {
                        const KeyFrameSet keys = curve->getKeyFrames_mt_safe();
                        it2->deletedKeys.assign( keys.begin(), keys.end() );
                        // the static value, which the deletion replaces (Knob<T>::copyValuesFromCurve())
                        if (isInt) {
                            it2->oldValue.setValue( isInt->getRawValue(it2->dimension) );
                        } else if (isBool) {
                            it2->oldValue.setValue( isBool->getRawValue(it2->dimension) );
                        } else if (isDouble) {
                            it2->oldValue.setValue( isDouble->getRawValue(it2->dimension) );
                        } else if (isString) {
                            const std::string value = isString->getRawValue(it2->dimension);
                            if ( dynamic_cast<KnobBytes * >( knob.get() ) ) {
                                KnobBytes::stringToVariant(knob.get(), value, &it2->oldValue);
                            } else {
                                it2->oldValue.setValue(value);
                            }
                        }
                    } else if (curve) {
                        KeyFrame key;
                        if ( curve->getKeyFrameWithTime(it2->time, &key) ) {
                            it2->deletedKeys.push_back(key);
                        }
                    }
                }
                if ( !it2->deletedKeys.empty() ) {
                    // the first redo runs inside the plug-in's paramDeleteKey() or paramDeleteAllKeys(), on the main
                    // thread, which then deletes the keys (see KnobHelper::deleteValueAtTimeFromPlugin() and
                    // KnobHelper::removeAnimationFromPlugin()); a later one outside of any edit block
                    if (it2->allKeys) {
                        knob->removeAnimationFromPlugin(ViewIdx(0), it2->dimension);
                    } else {
                        knob->deleteValueAtTimeFromPlugin(it2->time, ViewIdx(0), it2->dimension);
                    }
                }
                continue;
            }
            if (!firstRedoCalled) {
                // A change without its own time (an edit of an overlay or a plug-in, see Knob<T>::setValue()) is made at
                // the current time: read the old value there, not at time 0, which is another value of an animated
                // parameter (the undo of a drag on a keyframe restored the value at time 0, and a value equal to it
                // was not set).
                if (!it2->setKeyFrame) {
                    it2->time = knob->getCurrentTime();
                }
                //qDebug() << "redo: !firstRedoCalled (not the first redo), setting old value";
                if (isInt) {
                    it2->oldValue.setValue( isInt->getValueAtTime(it2->time, it2->dimension) );
                } else if (isBool) {
                    it2->oldValue.setValue( isBool->getValueAtTime(it2->time, it2->dimension) );
                } else if (isDouble) {
                    it2->oldValue.setValue( isDouble->getValueAtTime(it2->time, it2->dimension) );
                } else if (isString) {
                    if ( dynamic_cast<KnobBytes * >( knob.get() ) ) {
                        // raw bytes: a QByteArray (see KnobBytes::stringToVariant())
                        KnobBytes::stringToVariant(knob.get(), isString->getValueAtTime(it2->time, it2->dimension), &it2->oldValue);
                    } else {
                        it2->oldValue.setValue( isString->getValueAtTime(it2->time, it2->dimension) );
                    }
                }
            }

            if (it2->setKeyFrame) {
                bool keyAdded = false;
                bool refreshGui =  it2->time == knob->getHolder()->getApp()->getTimeLine()->currentFrame();
                if (isInt) {
                    keyAdded = knobUI->setValueAtTime<int>(it2->dimension, it2->newValue.toInt(), it2->time, ViewIdx(0), &k, refreshGui, _reason);
                } else if (isBool) {
                    keyAdded = knobUI->setValueAtTime<bool>(it2->dimension, it2->newValue.toBool(), it2->time, ViewIdx(0), &k, refreshGui, _reason);
                } else if (isDouble) {
                    keyAdded = knobUI->setValueAtTime<double>(it2->dimension, it2->newValue.toDouble(), it2->time, ViewIdx(0), &k, refreshGui, _reason);
                } else if (isString) {
                    keyAdded = knobUI->setValueAtTime<std::string>(it2->dimension, KnobBytes::stringFromVariant(knob.get(), it2->newValue), it2->time,
                                                                   ViewIdx(0), &k, refreshGui, _reason);
                } else {
                    assert(false);
                }
                it2->setValueRetCode = keyAdded ? KnobHelper::eValueChangedReturnCodeKeyframeAdded : KnobHelper::eValueChangedReturnCodeKeyframeModified;
            } else {
                const bool animated = knob->isAnimated(it2->dimension);
                // the second and later redos: at the time of the change if it keyed the dimension
                const bool redoAtTime = firstRedoCalled &&
                                        ( animated || (it2->setValueRetCode == KnobHelper::eValueChangedReturnCodeKeyframeAdded) );
                // An animated dimension is set (keyed) even at its current value, as Knob<T>::setValue() does without an
                // undo command: e.g. both dimensions of a point that an overlay drags horizontally get a key.
                const bool setAnyway = animated || redoAtTime;
                if (isInt) {
                    int newValue = it2->newValue.toInt();
                    if ( setAnyway || (isInt->getValueAtTime(it2->time, it2->dimension) != newValue) ) {
                        it2->setValueRetCode = setChangeValue<int>(knobUI, it2->dimension, newValue, it2->time, redoAtTime, _reason);
                    }
                } else if (isBool) {
                    bool newValue = it2->newValue.toBool();
                    if ( setAnyway || (isBool->getValueAtTime(it2->time, it2->dimension) != newValue) ) {
                        it2->setValueRetCode = setChangeValue<bool>(knobUI, it2->dimension, newValue, it2->time, redoAtTime, _reason);
                    }
                } else if (isDouble) {
                    double newValue = it2->newValue.toDouble();
                    if ( setAnyway || (isDouble->getValueAtTime(it2->time, it2->dimension) != newValue) ) {
                        it2->setValueRetCode = setChangeValue<double>(knobUI, it2->dimension, newValue, it2->time, redoAtTime, _reason);
                    }
                } else if (isString) {
                    std::string newValue = KnobBytes::stringFromVariant(knob.get(), it2->newValue);
                    if ( setAnyway || (isString->getValueAtTime(it2->time, it2->dimension) != newValue) ) {
                        it2->setValueRetCode = setChangeValue<std::string>(knobUI, it2->dimension, newValue, it2->time, redoAtTime, _reason);
                    }
                } else {
                    assert(false);
                }
            }
        }
    }

    valueChanges.end();
    changes.end();

    firstRedoCalled = true;
    //qDebug() << "redo: firstRedoCalled=true";
} // redo

// Whether a parameter that it changes is one of node's, or one whose GUI is gone, which no command can set any more
bool
MultipleKnobEditsUndoCommand::editsNode(const Node* node) const
{
    for (ParamsMap::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        const KnobGuiPtr knobUI = it->first.lock();
        const KnobIPtr knob = knobUI ? knobUI->getKnob() : KnobIPtr();
        if (!knob) {
            return true;
        }
        const EffectInstance* effect = dynamic_cast<const EffectInstance*>( knob->getHolder() );
        if ( effect && (effect->getNode().get() == node) ) {
            return true;
        }
    }

    return false;
}

int
MultipleKnobEditsUndoCommand::id() const
{
    return kMultipleKnobsUndoChangeCommandCompressionID;
}

bool
MultipleKnobEditsUndoCommand::mergeWith(const QUndoCommand *command)
{
    /*
     * The command in parameter just had its redo() function call and we attempt to merge it with a previous
     * command that has been redone already
     */
    const MultipleKnobEditsUndoCommand *knobCommand = dynamic_cast<const MultipleKnobEditsUndoCommand *>(command);

    if ( !knobCommand || ( command->id() != id() ) ) {
        //qDebug() << "mergeWith failed: knobCommand=" << bool(knobCommand) << "id=" << command->id() << "!=" << id();
        return false;
    }

    // The edits of one overlay drag make one undo command, whatever parameters each edit block changes first: e.g.
    // the Transform overlay sets all its parameters at each pen motion, the first changed one starts a new command,
    // which the rule below merged only if it changed no other parameter (#839). The edits of two drags, or of a drag
    // and anything else, are never merged.
    if (knobCommand->_overlayGesture != _overlayGesture) {
        return false;
    }

    // A new edit block is merged into the previous command only if its first change (the only one of its createNew
    // command; the rest of the block merges unconditionally) repeats one of the previous command: the same
    // parameter, dimension and time, and both a key or both a value, e.g. a plug-in that sets the same parameters in
    // one block at each event of a gesture. A block that changes the same parameters at another time, e.g. a Set Key
    // button pressed at frame 1 then at frame 10, is another undo step, which gives back the keys of its own frame.
    // The lookup uses the map's own ordering (std::owner_less), so that the result doesn't depend on heap addresses
    // (#1445).
    if ( knobCommand->createNew && (_overlayGesture == 0) ) {
        // A new edit block whose first change deletes a key is its own undo step (a deletion later in a block merges
        // with the block's first change)
        for (ParamsMap::const_iterator otherIt = knobCommand->knobs.begin(); otherIt != knobCommand->knobs.end(); ++otherIt) {
            for (std::list<ValueToSet>::const_iterator vit = otherIt->second.begin(); vit != otherIt->second.end(); ++vit) {
                if (vit->deleteKey) {
                    return false;
                }
            }
        }
        for (ParamsMap::const_iterator otherIt = knobCommand->knobs.begin(); otherIt != knobCommand->knobs.end(); ++otherIt) {
            const ParamsMap::const_iterator found = knobs.find(otherIt->first);
            if ( found == knobs.end() ) {
                return false;
            }
            const std::list<ValueToSet>& previous = found->second;
            for (std::list<ValueToSet>::const_iterator vit = otherIt->second.begin(); vit != otherIt->second.end();
                 ++vit) {
                bool repeated = false;
                for (std::list<ValueToSet>::const_iterator wit = previous.begin(); wit != previous.end() && !repeated;
                     ++wit) {
                    repeated = !wit->deleteKey && (wit->dimension == vit->dimension) && (wit->time == vit->time) &&
                               (wit->setKeyFrame == vit->setKeyFrame);
                }
                if (!repeated) {
                    return false;
                }
            }
        }
    }
    //qDebug() << "mergeWith: list of existing knob/values:";
    //for (ParamsMap::const_iterator thisIt = knobs.begin(); thisIt != knobs.end(); ++thisIt) {
    //    qDebug() << "mergeWith existing knob" << thisIt->first.lock()->getKnob()->getName().c_str();
    //    for (std::list<ValueToSet>::const_iterator vit = thisIt->second.begin();
    //         vit != thisIt->second.end(); ++vit) {
    //        qDebug() << "mergeWith: existing value change" << vit->dimension << vit->time << vit->setKeyFrame << "new:" << vit->newValue << "old:" << vit->oldValue;
    //    }
    //
    //}

    for (ParamsMap::const_iterator otherIt = knobCommand->knobs.begin(); otherIt != knobCommand->knobs.end(); ++otherIt) {
        ParamsMap::iterator foundExistinKnob =  knobs.find(otherIt->first);
        if ( foundExistinKnob == knobs.end() ) {
            //qDebug() << "mergeWith: adding knob" << otherIt->first.lock()->getKnob()->getName().c_str();

            knobs.insert(*otherIt);
        } else {
            //qDebug() << "mergeWith: adding values to knob" << otherIt->first.lock()->getKnob()->getName().c_str();
            // Merge the value changes with the existing ones:
            // for each ValueToSet v in otherIt->second,
            // if there is a ValueToSet w in foundExistinKnob->second such that
            // - v.dimension == w.dimension
            // - v.time == w.time
            // - v.setKeyFrame == w.setKeyFrame
            // - v.oldValue == w.newValue (optional)
            // then set w.newValue = v.newValue
            // else add new value change: foundExistinKnob->second.push_back(v)
            for (std::list<ValueToSet>::const_iterator vit = otherIt->second.begin();
                 vit != otherIt->second.end(); ++vit) {
                //qDebug() << "mergeWith: adding value change" << vit->dimension << vit->time << vit->setKeyFrame << "new:" << vit->newValue << "old:" << vit->oldValue;
                bool found = false;
                // A deletion of keys is never merged, nor a value change into one made before a deletion at its time
                // or of all the keys of its dimension: undo() undoes the changes in the reverse order
                for (std::list<ValueToSet>::reverse_iterator wit = foundExistinKnob->second.rbegin();
                     !vit->deleteKey && !found && wit != foundExistinKnob->second.rend(); ++wit) {
                    //qDebug() << "mergeWith: testing compat with value change" << wit->dimension << wit->time << wit->setKeyFrame << "new:" << wit->newValue << "old:" << wit->oldValue;
                    if ( wit->deleteKey && (vit->dimension == wit->dimension) &&
                         ( wit->allKeys || (vit->time == wit->time) ) ) {
                        break;
                    }
                    if (vit->dimension == wit->dimension &&
                        vit->time == wit->time &&
                        vit->setKeyFrame == wit->setKeyFrame) {
                        //qDebug() << "mergeWith: update value for dim" << vit->dimension << "of knob" << foundExistinKnob->first.lock()->getKnob()->getName().c_str();
                        if (vit->oldValue != wit->newValue) {
                            qDebug() << "mergeWith: warning: old=" << vit->oldValue << "!= new=" << wit->newValue;
                        }
                        if (wit->newValue != vit->newValue) {
                            //qDebug() << "mergeWith: update newValue" << wit->newValue << "->" << vit->newValue << "oldValue remains" << wit->oldValue;
                            wit->newValue = vit->newValue;
                        }
                        found = true;
                    } else {
                        //qDebug() << "mergeWith incompatible value change";
                    }
                }
                if (!found) {
                    //qDebug() << "mergeWith did not find dim" << vit->dimension << "of knob" << foundExistinKnob->first.lock()->getKnob()->getName().c_str() << "-> adding it";
                    foundExistinKnob->second.push_back(*vit);
                }
            }
        }
    }

    //qDebug() << "mergeWith succeeded";
    _itemStates.append(knobCommand->_itemStates);

    return true;
}

RestoreDefaultsCommand::RestoreDefaultsCommand(bool isNodeReset,
                                               const std::list<KnobIPtr> & knobs,
                                               int targetDim,
                                               QUndoCommand *parent)
    : QUndoCommand(parent)
    , _isNodeReset(isNodeReset)
    , _targetDim(targetDim)
    , _knobs()
{
    for (std::list<KnobIPtr>::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        _knobs.push_back(*it);
        KnobState state;
        state.copy = MultipleKnobEditsUndoCommand::createCopyForKnob(*it);
        for (int i = 0; i < (*it)->getDimension(); ++i) {
            state.expressions.emplace_back( (*it)->getExpression(i), (*it)->isExpressionUsingRetVariable(i) );
        }
        _states.push_back( std::move(state) );
    }

    KnobIPtr first = _knobs.front().lock();
    KnobHolder* holder = first ? first->getHolder() : nullptr;
    EffectInstance* effect = dynamic_cast<EffectInstance*>(holder);
    QString holderName;
    if (effect) {
        holderName = QString::fromUtf8( effect->getNode()->getLabel().c_str() );
    }

    if (_knobs.size() == 1) {
        setText( tr("Reset %1.%2 to default").arg(holderName).arg( QString::fromUtf8( first->getLabel().c_str() ) ) );
    } else {
        setText( tr("Reset %1 to default").arg(holderName) );
    }
}

void
RestoreDefaultsCommand::undo()
{
    const UndoCommandRunning_RAII running;

    assert( _states.size() == _knobs.size() );

    std::list<SequenceTime> times;
    KnobIPtr first = _knobs.front().lock();
    KnobHolder* holder = first ? first->getHolder() : nullptr;
    AppInstancePtr app;
    if (holder) {
        app = holder->getApp();
    }
    assert(app);
    // one group of changes, which ends also if a handler (a plug-in, a Python callback) throws
    std::optional<KnobChanges_RAII> changes;
    changes.emplace(holder);
    std::list<KnobIPtr> restored;
    std::list<KnobState>::iterator itState = _states.begin();
    for (std::list<KnobIWPtr>::const_iterator it = _knobs.begin(); it != _knobs.end(); ++it, ++itState) {
        KnobIPtr itKnob = it->lock();
        if (!itKnob) {
            // The Knob probably doesn't exist anymore.
            // We won't need the clone, so we may as well release it (we own it).
            itState->copy.reset();

            continue;
        }
        if (!itState->copy) {
            assert(false); // We own the clone, so it should always be valid

            continue;
        }
        itKnob->cloneAndUpdateGui( itState->copy.get() );
        // the expressions that the reset cleared (the copy has none, see KnobState)
        const int nDims = std::min( static_cast<int>( itState->expressions.size() ), itKnob->getDimension() );
        for (int i = 0; i < nDims; ++i) {
            const std::pair<std::string, bool>& expr = itState->expressions[i];
            if ( !expr.first.empty() && ( (itKnob->getExpression(i) != expr.first) ||
                                          (itKnob->isExpressionUsingRetVariable(i) != expr.second) ) ) {
                try {
                    itKnob->setExpression(i, expr.first, expr.second, false);
                } catch (const std::exception& e) {
                    qDebug() << "Reset to default: the undo could not restore an expression:" << e.what();
                }
            }
        }
        restored.push_back(itKnob);

        if ( itKnob->getHolder() && itKnob->getHolder()->getApp() ) {
            int dim = itKnob->getDimension();
            for (int i = 0; i < dim; ++i) {
                if ( (i == _targetDim) || (_targetDim == -1) ) {
                    CurvePtr c = itKnob->getCurve(ViewIdx(0), i);
                    if (c) {
                        KeyFrameSet kfs = c->getKeyFrames_mt_safe();
                        for (KeyFrameSet::iterator it = kfs.begin(); it != kfs.end(); ++it) {
                            times.push_back( std::floor(it->getTime() + 0.5) );
                        }
                    }
                }
            }
        }
    }
    if (app) {
        app->addMultipleKeyframeIndicatorsAdded(times, true);
    }
    // the selected Roto items that kept their own value get it back (#2533)
    _itemStates.restore();

    if (holder) {
        // cloneAndUpdateGui() calls no knob changed handler: as the reset did, the holder gets one per knob, in one
        // group of changes, e.g. an OpenFX effect gets the kOfxActionInstanceChanged of the parameters that come
        // back, and the project rebuilds the layer menus of the nodes for its Default Layers (#2788). An undo is a
        // user edit (kOfxChangeUserEdited "includes undo/redos", OFX 1.5.1 ofxCore.h, kOfxActionBeginInstanceChanged).
        holder->callKnobsChangedHandlers(restored, eValueChangedReasonUserEdited, holder->getCurrentTime(), false);
        changes.reset();
        holder->incrHashAndEvaluate(true, true);
    }
    if ( app ) {
        app->redrawAllViewers();
    }
}

void
RestoreDefaultsCommand::redo()
{
    const UndoCommandRunning_RAII running(_redone);

    _redone = true;
    std::list<SequenceTime> times; // the keyframes that are removed
    KnobIPtr first = _knobs.front().lock();
    AppInstancePtr app;
    KnobHolder* holder = first ? first->getHolder() : nullptr;
    EffectInstance* isEffect = dynamic_cast<EffectInstance*>(holder);

    if (holder) {
        app = holder->getApp();
    }
    // (as in undo())
    std::optional<KnobChanges_RAII> changes;
    changes.emplace(holder);

    std::list<KnobIPtr> knobs;
    for (std::list<KnobIWPtr>::iterator it = _knobs.begin(); it != _knobs.end(); ++it) {
        KnobIPtr itKnob = it->lock();
        if (!itKnob) {
            continue;
        }
        knobs.push_back(itKnob);
        // the selected Roto items that keep their own value, which the reset replaces (#2533)
        _itemStates.record(itKnob);
        if ( itKnob->getHolder() && itKnob->getHolder()->getApp() ) {
            int dim = itKnob->getDimension();
            for (int i = 0; i < dim; ++i) {
                if ( (i == _targetDim) || (_targetDim == -1) ) {
                    CurvePtr c = itKnob->getCurve(ViewIdx(0), i);
                    if (c) {
                        KeyFrameSet kfs = c->getKeyFrames_mt_safe();
                        for (KeyFrameSet::iterator it = kfs.begin(); it != kfs.end(); ++it) {
                            times.push_back( std::floor(it->getTime() + 0.5) );
                        }
                    }
                }
            }
        }
    }

    double time = 0;
    if (app) {
        time = app->getTimeLine()->currentFrame();
    }
    if (holder) {
        // reset the values, then call the knob changed handlers (instanceChanged) once per knob, in one group of changes
        holder->resetKnobsToDefaultValues(knobs, _targetDim, time);
    } else {
        for (std::list<KnobIPtr>::iterator it = knobs.begin(); it != knobs.end(); ++it) {
            for (int d = 0; d < (*it)->getDimension(); ++d) {
                if ( (d == _targetDim) || (_targetDim == -1) ) {
                    (*it)->resetToDefaultValue(d);
                }
            }
        }
    }

    if (app) {
        app->removeMultipleKeyframeIndicator(times, true);
    }


    changes.reset();

    if (_isNodeReset && isEffect) {
        isEffect->purgeCaches();
    }

    if ( holder ) {
        holder->incrHashAndEvaluate(true, true);
        if ( app ) {
            app->redrawAllViewers();
        }
    }
} // RestoreDefaultsCommand::redo

SetExpressionCommand::SetExpressionCommand(const KnobIPtr & knob,
                                           bool hasRetVar,
                                           int dimension,
                                           const std::string& expr,
                                           QUndoCommand *parent)
    : QUndoCommand(parent)
    , _knob(knob)
    , _oldExprs()
    , _hadRetVar()
    , _newExpr(expr)
    , _hasRetVar(hasRetVar)
    , _dimension(dimension)
{
    for (int i = 0; i < knob->getDimension(); ++i) {
        _oldExprs.push_back( knob->getExpression(i) );
        _hadRetVar.push_back( knob->isExpressionUsingRetVariable(i) );
    }
    setText( expr.empty() ? tr("Clear expression") : tr("Set expression") );
}

void
SetExpressionCommand::undo()
{
    const UndoCommandRunning_RAII running;

    KnobIPtr knob = _knob.lock();

    if (!knob) {
        return;
    }
    for (int i = 0; i < knob->getDimension(); ++i) {
        try {
            knob->setExpression(i, _oldExprs[i], _hadRetVar[i], false);
        } catch (...) {
            Dialogs::errorDialog( tr("Expression").toStdString(), tr("The expression is invalid.").toStdString() );
            break;
        }
    }

    knob->evaluateValueChange(_dimension == -1 ? 0 : _dimension, knob->getCurrentTime(), ViewIdx(0), eValueChangedReasonNatronGuiEdited);
    // the selected Roto items that kept their own value and expression get them back (#2613): the node's expression
    // went to each (RotoContext::onNodeKnobExpressionChanged())
    _itemStates.restore();
}

void
SetExpressionCommand::redo()
{
    const UndoCommandRunning_RAII running(_redone);

    _redone = true;
    KnobIPtr knob = _knob.lock();

    if (!knob) {
        return;
    }
    // the selected Roto items that keep their own value and expression, which the node's expression replaces
    _itemStates.record(knob);
    if (_dimension == -1) {
        for (int i = 0; i < knob->getDimension(); ++i) {
            try {
                knob->setExpression(i, _newExpr, _hasRetVar, false);
            } catch (...) {
                Dialogs::errorDialog( tr("Expression").toStdString(), tr("The expression is invalid.").toStdString() );
                break;
            }
        }
    } else {
        try {
            knob->setExpression(_dimension, _newExpr, _hasRetVar, false);
        } catch (...) {
            Dialogs::errorDialog( tr("Expression").toStdString(), tr("The expression is invalid.").toStdString() );
        }
    }
    knob->evaluateValueChange(_dimension == -1 ? 0 : _dimension, knob->getCurrentTime(), ViewIdx(0), eValueChangedReasonNatronGuiEdited);
}

UnlinkKnobsCommand::UnlinkKnobsCommand(const KnobGuiPtr& knob,
                                       int dimension,
                                       QUndoCommand *parent)
    : QUndoCommand(parent)
    , _knob(knob)
    , _alias()
    , _aliasMaster()
    , _links()
{
    KnobIPtr internalKnob = knob->getKnob();
    if ( internalKnob->getAliasMaster() ) {
        setAlias(internalKnob);

        return;
    }
    const QString label = QString::fromUtf8( internalKnob->getLabel().c_str() );
    for (int i = 0; i < internalKnob->getDimension(); ++i) {
        if ( (dimension == -1) || (i == dimension) ) {
            const std::pair<int, KnobIPtr> master = internalKnob->getMaster(i);
            if (master.second) {
                Link l = { i, master.second, master.first };
                _links.push_back(l);
            }
        }
    }
    setText( tr("Unlink %1").arg(label) );
}

UnlinkKnobsCommand::UnlinkKnobsCommand(const KnobIPtr& alias,
                                       QUndoCommand *parent)
    : QUndoCommand(parent)
    , _knob()
    , _alias()
    , _aliasMaster()
    , _links()
{
    setAlias(alias);
}

void
UnlinkKnobsCommand::setAlias(const KnobIPtr& alias)
{
    _alias = alias;
    _aliasMaster = alias->getAliasMaster();
    setText( tr("Remove Alias link of %1").arg( QString::fromUtf8( alias->getLabel().c_str() ) ) );
}

void
UnlinkKnobsCommand::undo()
{
    const UndoCommandRunning_RAII running;

    KnobIPtr alias = _alias.lock();
    KnobIPtr aliasMaster = _aliasMaster.lock();
    if (alias && aliasMaster) {
        alias->setKnobAsAliasOfThis(aliasMaster, true);

        return;
    }
    KnobGuiPtr knobUI = _knob.lock();
    if (!knobUI) {
        return;
    }
    KnobIPtr knob = knobUI->getKnob();
    const KnobChanges_RAII changes( knob->getHolder() );
    for (std::vector<Link>::const_iterator it = _links.begin(); it != _links.end(); ++it) {
        KnobIPtr master = it->master.lock();
        if (master) {
            knob->slaveTo(it->dimension, master, it->masterDimension); // also tells the GUI (knobSlaved)
        }
    }
}

void
UnlinkKnobsCommand::redo()
{
    const UndoCommandRunning_RAII running(_redone);

    _redone = true;
    KnobIPtr alias = _alias.lock();
    KnobIPtr aliasMaster = _aliasMaster.lock();
    if (alias && aliasMaster) {
        alias->setKnobAsAliasOfThis(aliasMaster, false);

        return;
    }
    KnobGuiPtr knobUI = _knob.lock();
    if (!knobUI) {
        return;
    }
    KnobIPtr knob = knobUI->getKnob();
    const KnobChanges_RAII changes( knob->getHolder() );
    for (std::vector<Link>::const_iterator it = _links.begin(); it != _links.end(); ++it) {
        knob->onKnobUnSlaved(it->dimension); // keeps the value it had from its master
        knobUI->onKnobSlavedChanged(it->dimension, false);
    }
}

NATRON_NAMESPACE_EXIT
