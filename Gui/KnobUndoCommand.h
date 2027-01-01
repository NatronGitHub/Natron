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

#ifndef NATRON_GUI_KNOBUNDOCOMMAND_H
#define NATRON_GUI_KNOBUNDOCOMMAND_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <map>
#include <utility>
#include <vector>

#include <QDebug>
CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QUndoCommand>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Global/GlobalDefines.h"

#include "Engine/Variant.h"
#include "Engine/Curve.h"
#include "Engine/TimeLine.h"
#include "Engine/Curve.h"
#include "Engine/Knob.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/EffectInstance.h"
#include "Engine/RotoContext.h"
#include "Engine/ViewIdx.h"

#include "Gui/KnobGui.h"
#include "Gui/KnobGuiContainerHelper.h"
#include "Gui/Gui.h"
#include "Gui/CurveEditor.h"
#include "Gui/CurveWidget.h"
#include "Gui/GuiAppInstance.h"
#include "Gui/GuiFwd.h"
#include "Gui/NodeUndoHistory.h"

NATRON_NAMESPACE_ENTER

//================================================================

template<typename T>
class KnobUndoCommand
    : public QUndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(KnobUndoCommand)

public:

    KnobUndoCommand(const KnobGuiPtr& knob,
                    const T &oldValue,
                    const T &newValue,
                    int dimension = 0,
                    bool refreshGui = true,
                    QUndoCommand *parent = 0)
        : QUndoCommand(parent)
        , _dimension(dimension)
        , _oldValue()
        , _newValue()
        , _knob(knob)
        , _valueChangedReturnCode(1)
        , _newKeys(1)
        , _oldKeys(1)
        , _merge(true)
        , _refreshGuiFirstTime(refreshGui)
        , _firstRedoCalled(false)
        , _time(0.)
        , _itemStates()
    {
        _oldValue.push_back(oldValue);
        _newValue.push_back(newValue);
    }

    ///We moved from std::vector to std::list instead because std::vector<bool> expands to a bit field(std::_Bit_reference)
    ///and produces an unresolved symbol error.
    KnobUndoCommand(const KnobGuiPtr& knob,
                    const std::list<T> &oldValue,
                    const std::list<T> &newValue,
                    bool refreshGui = true,
                    QUndoCommand *parent = 0)
        : QUndoCommand(parent)
        , _dimension(-1)
        , _oldValue(oldValue)
        , _newValue(newValue)
        , _knob(knob)
        , _valueChangedReturnCode( oldValue.size() )
        , _newKeys( oldValue.size() )
        , _oldKeys( oldValue.size() )
        , _merge(true)
        , _refreshGuiFirstTime(refreshGui)
        , _firstRedoCalled(false)
        , _time(0.)
        , _itemStates()
    {
    }

    virtual ~KnobUndoCommand() OVERRIDE
    {
    }

    // A value typed in a field and committed (Return, the focus out) is its own undo step: it merges neither with
    // the step before it nor with the one after it. The steps of the arrow keys, the wheel and a slider drag merge.
    void setMergeable(bool merge)
    {
        _merge = merge;
    }

private:
    virtual void undo() OVERRIDE FINAL
    {
        const UndoCommandRunning_RAII running;
        bool modifiedKeyFrame = false;
        int i = 0;
        KnobGuiPtr knobUI = _knob.lock();

        if (!knobUI) {
            return;
        }
        KnobIPtr knob = knobUI->getKnob();

        KnobHolder* holder = knob->getHolder();

        // If the knob has several UI (one in the viewer and one in the settings panel) refreshUI
        bool refreshUI = holder ? holder->isInViewerUIKnob(knob) : false;

        const ValueChangedReasonEnum reason = !refreshUI ? eValueChangedReasonUserEdited : eValueChangedReasonNatronGuiEdited;
        const double time = ( holder && holder->getApp() ) ? holder->getApp()->getTimeLine()->currentFrame() : 0.;
        // the callback text that the edit replaced runs again as it did (KnobString::isCallbackNameOnly()): a stricter
        // rule is set before the text changes, a looser one only after
        KnobString* isString = dynamic_cast<KnobString*>( knob.get() );
        if (isString && _callbackNameOnly) {
            isString->setCallbackNameOnly(true);
        }

        KnobChanges_RAII changes( knob->getHolder() );
        // one value change for all the dimensions, reported with all the old values, as setValue() reports it: the key
        // functions below take other reasons and views, which would make it several changes
        KnobDimensionsChange_RAII change(knob, time, ViewSpec::current(), reason);

        assert( (int)_oldValue.size() == knob->getDimension() || _dimension != -1 );

        for (typename std::list<T>::iterator it = _oldValue.begin(); it != _oldValue.end(); ++it) {
            int dimension = _dimension == -1 ? i : _dimension;


            knobUI->setValue(dimension, *it, NULL, refreshUI, reason);

            if ( knob->getHolder()->getApp() ) {
                if (_valueChangedReturnCode[i] == KnobHelper::eValueChangedReturnCodeKeyframeAdded) {
                    // the value change also added a keyframe: remove it
                    try {
                        knobUI->removeKeyFrame( _newKeys[i].getTime(), dimension, ViewIdx(0) );
                    } catch (std::exception&) {
                        qDebug() << "KnobUndoCommand::undo: could not remove keyframe from knob" << knob->getName().c_str() << "at time" << _newKeys[i].getTime() << "dimension" << dimension;
                        // ignore
                    }
                    modifiedKeyFrame = true;
                } else if (_valueChangedReturnCode[i] == KnobHelper::eValueChangedReturnCodeKeyframeModified) {
                    // the value change modified a keyframe: set the old one back (setValue() above, without a key, set
                    // only the static value, which the curve hides); it replaces the key at that time
                    knobUI->setKeyframe( _oldKeys[i].getTime(), _oldKeys[i], dimension, ViewIdx(0) );
                    modifiedKeyFrame = true;
                }
            }

            ++i;
        }
        // a menu gets back its active entry, which setValue() replaced with the option of the value: a menu that was
        // never set stays so (#2744)
        _choiceEntry.restore();

        ///This will refresh all dimensions
        knobUI->onInternalValueChanged(ViewSpec::all(), -1, eValueChangedReasonNatronGuiEdited);

        change.end();
        changes.end();
        if (isString) {
            isString->setCallbackNameOnly(_callbackNameOnly);
        }
        // the selected Roto items that kept their own value get it back (#2533)
        _itemStates.restore();
        if (modifiedKeyFrame) {
            knobUI->getGui()->getCurveEditor()->getCurveWidget()->refreshSelectedKeysAndUpdate();
        }

        EffectInstance* effect = dynamic_cast<EffectInstance*>(holder);
        QString holderName;
        if (effect) {
            holderName = QString::fromUtf8( effect->getNode()->getLabel().c_str() );
        }

        setText( tr("Set value of %1.%2").arg(holderName).arg( QString::fromUtf8( knob->getLabel().c_str() ) ) );
    } // undo

    virtual void redo() OVERRIDE FINAL
    {
        const UndoCommandRunning_RAII running(_firstRedoCalled);
        double time = 0;
        KnobGuiPtr knobUI = _knob.lock();

        if (!knobUI) {
            return;
        }
        KnobIPtr knob = knobUI->getKnob();

        KnobHolder* holder = knob->getHolder();

        // If the knob has several UI (one in the viewer and one in the settings panel) refreshUI
        bool refreshUI = holder ? holder->isInViewerUIKnob(knob) : false;

        if ( holder && holder->getApp() ) {
            time = holder->getApp()->getTimeLine()->currentFrame();
        }
        // a redo after an undo sets the keys at the time of the change, which may no longer be the current time
        if (_firstRedoCalled) {
            time = _time;
        } else {
            _time = time;
            // the selected Roto items that keep their own value, which the edit replaces (#2533)
            _itemStates.record(knob);
            _choiceEntry.record(knob);
            const KnobString* isString = dynamic_cast<const KnobString*>( knob.get() );
            _callbackNameOnly = isString && isString->isCallbackNameOnly();
        }

        assert( (int)_oldValue.size() == knob->getDimension() || _dimension != -1 );

        bool modifiedKeyFrames = false;

        const ValueChangedReasonEnum reason = !refreshUI ? eValueChangedReasonUserEdited : eValueChangedReasonNatronGuiEdited;

        KnobChanges_RAII changes( knob->getHolder() );
        // as in undo()
        KnobDimensionsChange_RAII change(knob, time, ViewSpec::current(), reason);
        int i = 0;
        for (typename std::list<T>::iterator it = _newValue.begin(); it != _newValue.end(); ++it) {
            int dimension = _dimension == -1 ? i : _dimension;

            // find out if there's already an existing keyframe before calling setValue: in the curve that the GUI shows,
            // which also has the keys set during a render (Knob<T>::setValue() queues them)
            CurvePtr c = knob->getGuiCurve(ViewIdx(0), dimension);
            if (!c) {
                c = knob->getCurve(ViewIdx(0), dimension);
            }
            if (c) {
                bool found = c->getKeyFrameWithTime(time, &_oldKeys[i]);
                Q_UNUSED(found); // we don't care if it existed or not
            }

            if ( _firstRedoCalled &&
                 ( (_valueChangedReturnCode[i] == KnobHelper::eValueChangedReturnCodeKeyframeAdded) ||
                   (_valueChangedReturnCode[i] == KnobHelper::eValueChangedReturnCodeKeyframeModified) ) ) {
                // a redo after an undo: the key at the time of the change (undo() set the old key back or removed it)
                knobUI->setValueAtTime<T>(dimension, *it, time, ViewIdx(0), &_newKeys[i], refreshUI, reason);
            } else {
                _valueChangedReturnCode[i] = knobUI->setValue(dimension, *it, &_newKeys[i], refreshUI, reason);
            }
            if (_valueChangedReturnCode[i] != KnobHelper::eValueChangedReturnCodeNoKeyframeAdded) {
                modifiedKeyFrames = true;
            }

            ///if we added a keyframe, prevent this command to merge with any other command
            if (_valueChangedReturnCode[i] == KnobHelper::eValueChangedReturnCodeKeyframeAdded) {
                _merge = false;
            }
            ++i;
        }


        ///This will refresh all dimensions
        if (_firstRedoCalled || _refreshGuiFirstTime) {
            knobUI->onInternalValueChanged(ViewSpec::all(), -1, eValueChangedReasonNatronGuiEdited);
        }


        change.end();
        changes.end();
        // a callback text typed in the GUI runs as in Natron 2.5, as one that a script sets (KnobString::isCallbackNameOnly()):
        // the looser rule, set only once the text has changed
        KnobString* isString = dynamic_cast<KnobString*>( knob.get() );
        if (isString) {
            isString->setCallbackNameOnly(false);
        }

        if (modifiedKeyFrames) {
            knobUI->getGui()->getCurveEditor()->getCurveWidget()->refreshSelectedKeysAndUpdate();
        }

        EffectInstance* effect = dynamic_cast<EffectInstance*>(holder);
        QString holderName;
        if (effect) {
            holderName = QString::fromUtf8( effect->getNode()->getLabel().c_str() );
        }

        setText( tr("Set value of %1.%2").arg(holderName).arg( QString::fromUtf8( knob->getLabel().c_str() ) ) );

        _firstRedoCalled = true;
    } // redo

    virtual int id() const OVERRIDE FINAL
    {
        return kKnobUndoChangeCommandCompressionID;
    }

    virtual bool mergeWith(const QUndoCommand *command) OVERRIDE FINAL
    {
        const KnobUndoCommand *knobCommand = dynamic_cast<const KnobUndoCommand *>(command);

        if ( !knobCommand || ( command->id() != id() ) ) {
            return false;
        }

        KnobGuiPtr knob = knobCommand->_knob.lock();
        if ( (_knob.lock() != knob) || !_merge || !knobCommand->_merge || (_dimension != knobCommand->_dimension) ) {
            return false;
        }
        // the edits of keys at different times are separate steps, so that the undo of each sets its own key back
        const auto modifiesAKey = [](const std::vector<int>& codes) {
            return std::find(codes.begin(), codes.end(), static_cast<int>(KnobHelper::eValueChangedReturnCodeKeyframeModified)) != codes.end();
        };
        if ( (_time != knobCommand->_time) && ( modifiesAKey(_valueChangedReturnCode) || modifiesAKey(knobCommand->_valueChangedReturnCode) ) ) {
            return false;
        }


        _newValue = knobCommand->_newValue;

        return true;
    }

private:
    // TODO: PIMPL
    int _dimension;
    std::list<T> _oldValue;
    std::list<T> _newValue;
    KnobGuiWPtr _knob;
    std::vector<int> _valueChangedReturnCode;
    std::vector<KeyFrame> _newKeys;
    std::vector<KeyFrame>  _oldKeys;
    bool _merge;
    bool _refreshGuiFirstTime;
    bool _firstRedoCalled;
    double _time; // the time of the change: the current time at the first redo
    RotoItemKnobStates _itemStates; // the selected Roto items that kept their own value before the change
    ChoiceActiveEntryState _choiceEntry; // the active entry of a menu before the change
    bool _callbackNameOnly = false; // KnobString::isCallbackNameOnly() before the change
};


/**
 * @brief Lives while the effect holder answers an event of the user outside its overlay actions: an action of a parameter
 * interact (kOfxParamPropInteractV1), or a shortcut of one of its parameters in the viewer. The edits that it makes are
 * part of the gesture in progress, if any (MultipleKnobEditsUndoCommand::beginOverlayGesture()), as those of the overlay
 * actions (KnobHolder::isDoingInteractAction()). The main thread only.
 **/
class GestureAction_RAII
{
public:
    explicit GestureAction_RAII(const KnobHolder* holder);
    ~GestureAction_RAII();

    GestureAction_RAII(const GestureAction_RAII&) = delete;
    GestureAction_RAII& operator=(const GestureAction_RAII&) = delete;

private:
    const KnobHolder* const _previous;
};

/**
 * @brief This class is used by the internal knob when it wants to group multiple edits into a single undo/redo action.
 * It is not used by the GUI
 **/
// NodeUndoCommandI: an edit block that a plug-in makes during the first redo of an edit of the Curve Editor or of the
// Dope Sheet is kept in that editor's step (EditorUndoStepCommand), which outlives the node's panel
class MultipleKnobEditsUndoCommand
    : public QUndoCommand
    , public NodeUndoCommandI
{
    Q_DECLARE_TR_FUNCTIONS(MultipleKnobEditsUndoCommand)

private:
    struct ValueToSet
    {
        Variant newValue, oldValue;
        int dimension;
        double time;
        bool setKeyFrame;
        int setValueRetCode;
        // a deletion of the key at time (paramDeleteKey()), or of all the keys of the dimension if allKeys
        // (paramDeleteAllKeys()): the deleted keys and the static value before the deletion, recorded by the first redo
        bool deleteKey = false;
        bool allKeys = false;
        std::vector<KeyFrame> deletedKeys;
    };

    ///For each knob, the second member points to a clone of the knob before the first redo() call was made
    typedef std::map<KnobGuiWPtr, std::list<ValueToSet>, std::owner_less<KnobGuiWPtr>> ParamsMap;
    ParamsMap knobs;
    bool createNew;
    bool firstRedoCalled;
    ValueChangedReasonEnum _reason;
    unsigned int _overlayGesture; // the overlay drag that made this edit, 0 if none (see beginOverlayGesture())
    RotoItemKnobStates _itemStates; // the selected Roto items that kept their own value before the edit

public:

    /**
     * @brief An overlay drag (pen down to pen up) of the effect holder starts: until endOverlayGesture(), the
     * edits that the effect makes in its overlay actions are merged into one undo command, even when an edit
     * changes parameters that the previous ones did not change (#839). Main thread only.
     **/
    static void beginOverlayGesture(const KnobHolder* holder);
    static void endOverlayGesture();

    /**
     * @brief The same for a key (a Qt::Key) held down in the viewer or in a parameter interact of the effect holder, from
     * its key down to its key up: the edits of its repeats make one undo command. The last key pressed has the gesture,
     * and only its own key up ends it. A modifier key, or a key pressed during a drag, has none: the gesture in progress
     * goes on.
     **/
    static void beginKeyGesture(const KnobHolder* holder, int key);
    static void endKeyGesture(int key);

    /**
     * @brief Make a new command
     * @param createNew If true, this command is the first change of an edit block: it merges with the previous command
     * only if both are edits of the same gesture (see beginOverlayGesture())
     * @param setKeyFrame if true, the command will use setValueAtTime instead of setValue in the redo() command.
     * @param deleteKey if true, the change deletes the key at time (a plug-in's paramDeleteKey()): value is unused
     * @param allKeys with deleteKey, the change deletes all the keys of the dimension (a plug-in's
     * paramDeleteAllKeys()): time is unused too
     **/
    MultipleKnobEditsUndoCommand(const KnobGuiPtr& knob,
                                 ValueChangedReasonEnum reason,
                                 bool createNew,
                                 bool setKeyFrame,
                                 const Variant & value,
                                 int dimension,
                                 double time,
                                 bool deleteKey = false,
                                 bool allKeys = false);

    virtual ~MultipleKnobEditsUndoCommand();

    virtual void undo() OVERRIDE FINAL;
    virtual void redo() OVERRIDE FINAL;
    virtual int id() const OVERRIDE FINAL;
    virtual bool mergeWith(const QUndoCommand *command) OVERRIDE FINAL;
    virtual bool editsNode(const Node* node) const OVERRIDE FINAL;
    static KnobIPtr createCopyForKnob(const KnobIPtr & originalKnob);
};

struct PasteUndoCommandPrivate;
class PasteUndoCommand
    : public QUndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(PasteUndoCommand)

private:
    std::unique_ptr<PasteUndoCommandPrivate> _imp;

public:

    PasteUndoCommand(const KnobGuiPtr& knob,
                     KnobClipBoardType type,
                     int fromDimension,
                     int targetDimension,
                     const KnobIPtr& fromKnob);

    virtual ~PasteUndoCommand();

    virtual void undo() OVERRIDE FINAL;
    virtual void redo() OVERRIDE FINAL;

    void copyFrom(const KnobIPtr& fromKnob, bool isRedo);

private:
    bool _redone = false; // redo() was called
};


class RestoreDefaultsCommand
    : public QUndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(RestoreDefaultsCommand)

public:

    RestoreDefaultsCommand(bool isNodeReset,
                           const std::list<KnobIPtr> & knobs,
                           int targetDim,
                           QUndoCommand *parent = 0);
    virtual void undo();
    virtual void redo();

private:

    bool _isNodeReset;
    int _targetDim;
    std::list<KnobIWPtr> _knobs;
    // the state of each knob of _knobs before the reset: a copy (made with createKnobCopy(), owned by this) holds its
    // values and animation; the copy has no holder, so no expression: each dimension's expression, and whether it uses
    // the ret variable, are kept apart, as PythonUndoGroupCommand does
    struct KnobState
    {
        KnobIPtr copy;
        std::vector<std::pair<std::string, bool> > expressions;
    };
    std::list<KnobState> _states;
    RotoItemKnobStates _itemStates; // the selected Roto items that kept their own value before the reset
    bool _redone = false; // redo() was called
};

class SetExpressionCommand
    : public QUndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(SetExpressionCommand)

public:

    SetExpressionCommand(const KnobIPtr & knob,
                         bool hasRetVar,
                         int dimension,
                         const std::string& expr,
                         QUndoCommand *parent = 0);
    virtual void undo();
    virtual void redo();

private:

    KnobIWPtr _knob;
    std::vector<std::string> _oldExprs;
    std::vector<bool> _hadRetVar;
    std::string _newExpr;
    bool _hasRetVar;
    int _dimension;
    RotoItemKnobStates _itemStates; // the selected Roto items that kept their own value and expression before the change
    bool _redone = false; // redo() was called
};

// Unlink, or Remove Alias link (the right-click menu of a linked parameter or of an alias): its undo links the
// dimensions to their masters again, or makes the parameter an alias again
class UnlinkKnobsCommand
    : public QUndoCommand
{
    Q_DECLARE_TR_FUNCTIONS(UnlinkKnobsCommand)

public:

    UnlinkKnobsCommand(const KnobGuiPtr& knob,
                       int dimension, // -1: all the dimensions
                       QUndoCommand *parent = 0);
    // Remove alias link, from the menu of the master: the alias is another parameter
    explicit UnlinkKnobsCommand(const KnobIPtr& alias,
                                QUndoCommand *parent = 0);
    virtual void undo() OVERRIDE FINAL;
    virtual void redo() OVERRIDE FINAL;

private:

    struct Link
    {
        int dimension;
        KnobIWPtr master;
        int masterDimension;
    };

    void setAlias(const KnobIPtr& alias);

    KnobGuiWPtr _knob;
    KnobIWPtr _alias; // for Remove Alias link: the alias, and what it is an alias of
    KnobIWPtr _aliasMaster;
    std::vector<Link> _links;
    bool _redone = false; // redo() was called
};

NATRON_NAMESPACE_EXIT

#endif // NATRON_GUI_KNOBUNDOCOMMAND_H
