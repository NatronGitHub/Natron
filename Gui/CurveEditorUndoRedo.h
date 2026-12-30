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

#ifndef CURVEEDITORUNDOREDO_H
#define CURVEEDITORUNDOREDO_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <map>
#include <vector>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QCoreApplication>
#include <QUndoCommand> // QtWidgets (Qt5), QtGui (Qt6)
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/Curve.h"
#include "Engine/KnobTypes.h"
#include "Engine/RotoContext.h"
#include "Engine/Transform.h"

#include "Gui/GuiFwd.h"
#include "Gui/NodeUndoHistory.h"
#include "Gui/UndoMergeGroup.h"

NATRON_NAMESPACE_ENTER

class SelectedKey
{
public:
    CurveGuiPtr curve;
    KeyFrame key, prevKey, nextKey;
    bool hasPrevious;
    bool hasNext;
    std::pair<double, double> leftTan, rightTan;

    SelectedKey()
        : hasPrevious(false)
        , hasNext(false)
    {
    }

    SelectedKey(const CurveGuiPtr& c,
                const KeyFrame & k,
                const bool hasPrevious,
                const KeyFrame & previous,
                const bool hasNext,
                const KeyFrame & next)
        : curve(c)
        , key(k)
        , prevKey(previous)
        , nextKey(next)
        , hasPrevious(hasPrevious)
        , hasNext(hasNext)
    {
    }

    SelectedKey(const SelectedKey & o)
        : curve(o.curve)
        , key(o.key)
        , prevKey(o.prevKey)
        , nextKey(o.nextKey)
        , hasPrevious(o.hasPrevious)
        , hasNext(o.hasNext)
        , leftTan(o.leftTan)
        , rightTan(o.rightTan)
    {
    }
};

struct SelectedKey_compare_time
{
    bool operator() (const SelectedKey & lhs,
                     const SelectedKey & rhs) const
    {
        return lhs.key.getTime() < rhs.key.getTime();
    }
};

typedef SelectedKeyPtr KeyPtr;
typedef std::map<CurveGuiPtr, std::list<KeyPtr> > SelectedKeys;

// The undo commands of the Curve Editor hold the curves that they edit: CurveEditor::forgetUndoHistoryOf() drops the
// history when a command edits a curve of a node whose curves go away. Their editsNode() (NodeUndoCommandI) says
// whether the command edits a curve of that node (or a curve whose parameter is gone).


//////////////////////////////ADD MULTIPLE KEYS COMMAND//////////////////////////////////////////////

class AddKeysCommand
    : public QUndoCommand
    , public NodeUndoCommandI
{
    Q_DECLARE_TR_FUNCTIONS(AddKeysCommand)

public:

    virtual bool editsNode(const Node* node) const OVERRIDE;

    struct KeyToAdd
    {
        CurveGuiPtr curveUI;
        KnobGuiWPtr knobUI;
        int dimension;
        std::vector<KeyFrame> keyframes;
        // the options that keyframes pasted to a choice param get, by keyframe time (KnobChoice::pasteKeyframeOptions())
        KnobChoice::KeyframeOptions options;
    };

    typedef std::list<KeyToAdd > KeysToAddList;

    AddKeysCommand(CurveWidget *editor,
                   const KeysToAddList & keys,
                   QUndoCommand *parent = 0);

    AddKeysCommand(CurveWidget *editor,
                   const CurveGuiPtr& curve,
                   const std::vector<KeyFrame> & keys,
                   const KnobChoice::KeyframeOptions& options = KnobChoice::KeyframeOptions(),
                   QUndoCommand *parent = 0);

    virtual ~AddKeysCommand() OVERRIDE
    {
    }

protected:

    void addOrRemoveKeyframe(bool isSetKeyCommand, bool add);

    // records the parameters of the keys for the selected Roto items that keep their own value (#2533), and the shapes
    void recordItemStates();

    virtual void undo() OVERRIDE;
    virtual void redo() OVERRIDE;

    RotoItemKnobStates _itemStates; // the selected Roto items that kept their own value before the keys
    BezierShapeStates _shapes; // the shapes of the keys, with their keyframes and points before the keys
    bool _redone = false; // redo() ran once: the later calls are an undo command that runs (UndoCommandRunning_RAII)

private:
    // the keyframes of the params that the keys replaced, which the undo brings back: one list per item of _keys
    void recordReplacedKeys();
    void restoreReplacedKeys();

    KeysToAddList _keys;
    std::vector<std::vector<KeyFrame> > _replaced;
    ChoiceKeyframeOptionStates _replacedOptions; // the missing options that the keyframes of the params kept
    CurveWidget *_curveWidget;
};


class SetKeysCommand
    : public AddKeysCommand
{
public:


    SetKeysCommand(CurveWidget *editor,
                   const AddKeysCommand::KeysToAddList & keys,
                   QUndoCommand *parent = 0);

    SetKeysCommand(CurveWidget *editor,
                   const CurveGuiPtr& curve,
                   const std::vector<KeyFrame> & keys,
                   QUndoCommand *parent = 0);

    virtual ~SetKeysCommand() OVERRIDE
    {
    }

private:
    virtual void undo() OVERRIDE FINAL;
    virtual void redo() OVERRIDE FINAL;

private:
    CurveGuiPtr _guiCurve;
    CurvePtr _oldCurve;
    ChoiceKeyframeOptionStates _oldOptions; // the missing options that the keyframes of _oldCurve keep
};

//////////////////////////////REMOVE  MULTIPLE KEYS COMMAND//////////////////////////////////////////////

class RemoveKeysCommand
    : public QUndoCommand
    , public NodeUndoCommandI
{
    Q_DECLARE_TR_FUNCTIONS(RemoveKeysCommand)

public:

    virtual bool editsNode(const Node* node) const OVERRIDE;
    RemoveKeysCommand(CurveWidget* editor,
                      const std::map<CurveGuiPtr, std::vector<KeyFrame> > & curveEditorElement
                      ,
                      QUndoCommand *parent = 0);
    virtual ~RemoveKeysCommand() OVERRIDE
    {
    }

private:
    virtual void undo() OVERRIDE FINAL;
    virtual void redo() OVERRIDE FINAL;

    void addOrRemoveKeyframe(bool add);

private:
    std::map<CurveGuiPtr, std::vector<KeyFrame> > _keys;
    CurveWidget* _curveWidget;
    RotoItemKnobStates _itemStates; // the selected Roto items that kept their own value before the removal
    ChoiceKeyframeOptionStates _options; // the missing options that the removed keyframes kept
    BezierShapeStates _shapes; // the shapes whose keyframes are removed, with their points at those keyframes
    bool _redone = false; // redo() ran once: the later calls are an undo command that runs (UndoCommandRunning_RAII)
};

//////////////////////////////MOVE KEY COMMAND//////////////////////////////////////////////

class MoveKeysCommand
    : public QUndoCommand
    , public NodeUndoCommandI
    , public UndoMergeGroupMember
{
    Q_DECLARE_TR_FUNCTIONS(MoveKeysCommand)

public:

    virtual bool editsNode(const Node* node) const OVERRIDE;

    struct KeyToMove
    {
        KeyPtr key;
        bool prevIsSelected, nextIsSelected;
    };

    MoveKeysCommand(CurveWidget* widget,
                    const std::map<CurveGuiPtr, std::vector<MoveKeysCommand::KeyToMove> > & keys,
                    double dt,
                    double dv,
                    bool updateOnFirstRedo,
                    QUndoCommand *parent = 0);
    virtual ~MoveKeysCommand() OVERRIDE
    {
    }

private:
    virtual void undo() OVERRIDE FINAL;
    virtual void redo() OVERRIDE FINAL;
    virtual int id() const OVERRIDE FINAL;
    virtual bool mergeWith(const QUndoCommand * command) OVERRIDE FINAL;

    void move(double dt, double dv);

private:
    bool _firstRedoCalled;
    bool _updateOnFirstRedo;
    double _dt;
    double _dv;
    std::map<CurveGuiPtr, std::vector<MoveKeysCommand::KeyToMove> > _keys;
    CurveWidget* _widget;
};


//////////////////////////////SET MULTIPLE KEYS INTERPOLATION COMMAND//////////////////////////////////////////////

struct KeyInterpolationChange
{
    KeyframeTypeEnum oldInterp;
    KeyframeTypeEnum newInterp;
    KeyPtr key;


    KeyInterpolationChange(KeyframeTypeEnum oldType,
                           KeyframeTypeEnum newType,
                           const KeyPtr & k)
        : oldInterp(oldType)
        , newInterp(newType)
        , key(k)
    {
    }
};


class SetKeysInterpolationCommand
    : public QUndoCommand
    , public NodeUndoCommandI
{
    Q_DECLARE_TR_FUNCTIONS(SetKeysInterpolationCommand)

public:

    virtual bool editsNode(const Node* node) const OVERRIDE;

    SetKeysInterpolationCommand(CurveWidget* widget,
                                const std::list<KeyInterpolationChange > & keys,
                                QUndoCommand *parent = 0);
    virtual ~SetKeysInterpolationCommand() OVERRIDE
    {
    }

private:
    virtual void undo() OVERRIDE FINAL;
    virtual void redo() OVERRIDE FINAL;


    void setNewInterpolation(bool undo);

private:
    std::list<KeyInterpolationChange > _keys;
    CurveWidget* _widget;
    bool _redone = false; // redo() ran once: the later calls are an undo command that runs (UndoCommandRunning_RAII)
};

class MoveTangentCommand
    : public QUndoCommand
    , public NodeUndoCommandI
    , public UndoMergeGroupMember
{
    Q_DECLARE_TR_FUNCTIONS(MoveTangentCommand)

public:

    virtual bool editsNode(const Node* node) const OVERRIDE;

    enum SelectedTangentEnum
    {
        eSelectedTangentLeft = 0,
        eSelectedTangentRight
    };


    MoveTangentCommand(CurveWidget* widget,
                       SelectedTangentEnum deriv,
                       const KeyPtr& key,
                       double dx,
                       double dy,
                       bool updateOnFirstRedo,
                       QUndoCommand *parent = 0);

    MoveTangentCommand(CurveWidget* widget,
                       SelectedTangentEnum deriv,
                       const KeyPtr& key,
                       double derivative,
                       QUndoCommand *parent = 0);

    virtual ~MoveTangentCommand() OVERRIDE
    {
    }

private:

    virtual void undo() OVERRIDE FINAL;
    virtual void redo() OVERRIDE FINAL;
    virtual int id() const OVERRIDE FINAL;
    virtual bool mergeWith(const QUndoCommand * command) OVERRIDE FINAL;

    void setNewDerivatives(bool undo);

private:

    CurveWidget* _widget;
    KeyPtr _key;
    SelectedTangentEnum _deriv;
    KeyframeTypeEnum _oldInterp, _newInterp;
    double _oldLeft, _oldRight, _newLeft, _newRight;
    bool _setBoth;
    bool _updateOnFirstRedo;
    bool _firstRedoCalled;
};

class TransformKeysCommand
    : public QUndoCommand
    , public NodeUndoCommandI
    , public UndoMergeGroupMember
{
public:

    virtual bool editsNode(const Node* node) const OVERRIDE;

    TransformKeysCommand(CurveWidget* widget,
                         const SelectedKeys & keys,
                         double centerX,
                         double centerY,
                         double tx,
                         double ty,
                         double sx,
                         double sy,
                         bool updateOnFirstRedo,
                         QUndoCommand *parent = 0);
    virtual ~TransformKeysCommand();

private:
    virtual void undo() OVERRIDE FINAL;
    virtual void redo() OVERRIDE FINAL;
    virtual int id() const OVERRIDE FINAL;
    virtual bool mergeWith(const QUndoCommand * command) OVERRIDE FINAL;


    // undo (redo after an undo): the curves of the parameters and the shapes get back their keyframes before
    // (after) the transform, as applying the inverse transform (or the merged transforms of a drag) is not exact;
    // the parametric curves get the transform
    void transformKeys(const Transform::Matrix3x3& matrix, bool undo);

private:
    bool _firstRedoCalled;
    bool _updateOnFirstRedo;
    SelectedKeys _keys;
    CurveWidget* _widget;
    Transform::Matrix3x3 _matrix, _invMatrix;
    std::map<CurveGuiPtr, CurvePtr> _oldCurves; // the curves of the parameters before the transform
    std::list<std::pair<KeyPtr, KeyFrame> > _oldKeys; // the selected keyframes before the transform
    ChoiceKeyframeOptionStates _oldOptions; // the missing options that the keyframes of _oldCurves keep
    // after the transform (saved at the first undo), so that a redo gives them back exactly too
    std::map<CurveGuiPtr, CurvePtr> _newCurves;
    std::list<std::pair<KeyPtr, KeyFrame> > _newKeys;
    ChoiceKeyframeOptionStates _newOptions;
    BezierShapeStates _oldShapes, _newShapes; // the shapes of the Roto keyframes before and after the transform
};

NATRON_NAMESPACE_EXIT

#endif // CURVEEDITORUNDOREDO_H
