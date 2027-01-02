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

#ifndef Engine_Knob_h
#define Engine_Knob_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <chrono>
#include <functional>
#include <vector>
#include <string>
#include <set>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <tuple> // tie

#include <QReadWriteLock>
#include <QMutex>
#include <QString>
#include <QCoreApplication>
#include <QRecursiveMutex>

#include "Engine/Variant.h"
#include "Engine/Mutex.h"
#include "Engine/AppManager.h" // for AppManager::createKnob
#include "Engine/OverlaySupport.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"


#define NATRON_USER_MANAGED_KNOBS_PAGE_LABEL "User"
#define NATRON_USER_MANAGED_KNOBS_PAGE "userNatron"

NATRON_NAMESPACE_ENTER

class KnobSignalSlotHandler
    : public QObject
{
    Q_OBJECT

    KnobIWPtr k;

public:

    KnobSignalSlotHandler(const KnobIPtr &knob);

    KnobIPtr getKnob() const
    {
        return k.lock();
    }

    void s_animationLevelChanged(ViewSpec view,
                                 int dim)
    {
        Q_EMIT animationLevelChanged(view, dim);
    }

    void s_valueChanged(ViewSpec view,
                        int dimension,
                        int reason)
    {
        Q_EMIT valueChanged(view, dimension, reason);
    }

    void s_secretChanged()
    {
        Q_EMIT secretChanged();
    }

    void s_viewerContextSecretChanged()
    {
        Q_EMIT viewerContextSecretChanged();
    }

    void s_enabledChanged()
    {
        Q_EMIT enabledChanged();
    }

    void s_keyFrameSet(double time,
                       ViewSpec view,
                       int dimension,
                       int reason,
                       bool added)
    {
        Q_EMIT keyFrameSet(time, view, dimension, reason, added);
    }

    void s_keyFrameRemoved(double time,
                           ViewSpec view,
                           int dimension,
                           int reason)
    {
        Q_EMIT keyFrameRemoved(time, view, dimension, reason);
    }

    void s_multipleKeyFramesSet(const std::list<double>& keys,
                                ViewSpec view,
                                int dimension,
                                int reason)
    {
        Q_EMIT multipleKeyFramesSet(keys, view,  dimension, reason);
    }

    void s_multipleKeyFramesRemoved(const std::list<double>& keys,
                                    ViewSpec view,
                                    int dimension,
                                    int reason)
    {
        Q_EMIT multipleKeyFramesRemoved(keys, view,  dimension, reason);
    }

    void s_animationAboutToBeRemoved(ViewSpec view,
                                     int dimension)
    {
        Q_EMIT animationAboutToBeRemoved(view, dimension);
    }

    void s_animationRemoved(ViewSpec view,
                            int dimension)
    {
        Q_EMIT animationRemoved(view, dimension);
    }

    void s_knobSlaved(int dim,
                      bool slaved)
    {
        Q_EMIT knobSlaved(dim, slaved);
    }

    void s_setValueWithUndoStack(const Variant& v,
                                 ViewSpec view,
                                 int dim)
    {
        Q_EMIT setValueWithUndoStack(v, view, dim);
    }

    void s_appendParamEditChange(Natron::ValueChangedReasonEnum reason,
                                 Variant v,
                                 ViewSpec view,
                                 int dim,
                                 double time,
                                 bool createNewCommand,
                                 bool setKeyFrame)
    {
        Q_EMIT appendParamEditChange( (int)reason, v, view,  dim, time, createNewCommand, setKeyFrame );
    }

    void s_appendParamEditKeyDeleted(ViewSpec view,
                                     int dim,
                                     double time,
                                     bool createNewCommand,
                                     bool allKeys)
    {
        Q_EMIT appendParamEditKeyDeleted(view, dim, time, createNewCommand, allKeys);
    }

    void s_setDirty(bool b)
    {
        Q_EMIT dirty(b);
    }

    void s_setFrozen(bool f)
    {
        Q_EMIT frozenChanged(f);
    }

    void s_keyFrameMoved(ViewSpec view,
                         int dimension,
                         double oldTime,
                         double newTime)
    {
        Q_EMIT keyFrameMoved(view, dimension, oldTime, newTime);
    }

    void s_redrawGuiCurve(Natron::CurveChangeReason reason,
                          ViewSpec view,
                          int dimension)
    {
        Q_EMIT redrawGuiCurve( (int)reason, view, dimension );
    }

    void s_minMaxChanged(double mini,
                         double maxi,
                         int index)
    {
        Q_EMIT minMaxChanged(mini, maxi, index);
    }

    void s_displayMinMaxChanged(double mini,
                                double maxi,
                                int index)
    {
        Q_EMIT displayMinMaxChanged(mini, maxi, index);
    }

    void s_helpChanged()
    {
        Q_EMIT helpChanged();
    }

    void s_expressionChanged(int dimension)
    {
        Q_EMIT expressionChanged(dimension);
    }

    void s_derivativeMoved(double time,
                           ViewSpec view,
                           int dimension)
    {
        Q_EMIT derivativeMoved(time, view, dimension);
    }

    void s_keyFrameInterpolationChanged(double time,
                                        ViewSpec view,
                                        int dimension)
    {
        Q_EMIT keyFrameInterpolationChanged(time, view, dimension);
    }

    void s_hasModificationsChanged()
    {
        Q_EMIT hasModificationsChanged();
    }

    void s_labelChanged()
    {
        Q_EMIT labelChanged();
    }

    void s_inViewerContextLabelChanged()
    {
        Q_EMIT inViewerContextLabelChanged();
    }

    void s_evaluateOnChangeChanged(bool value)
    {
        Q_EMIT evaluateOnChangeChanged(value);
    }

    void s_dimensionNameChanged(int dimension)
    {
        Q_EMIT dimensionNameChanged(dimension);
    }

public Q_SLOTS:

    /**
     * @brief Calls KnobI::onAnimationRemoved
     **/
    void onAnimationRemoved(ViewSpec view, int dimension);

    void onMasterKeyFrameSet(double time, ViewSpec view, int dimension, int reason, bool added);

    void onMasterKeyFrameRemoved(double time, ViewSpec view, int dimension, int reason);

    void onMasterKeyFrameMoved(ViewSpec view, int dimension, double oldTime, double newTime);

    void onMasterAnimationRemoved(ViewSpec view, int dimension);


Q_SIGNALS:

    void evaluateOnChangeChanged(bool value);

    ///emitted whenever setAnimationLevel is called. It is meant to notify
    ///openfx params whether it is auto-keying or not.
    void animationLevelChanged(ViewSpec view, int dimension);

    ///Emitted when the value is changed with a reason different than eValueChangedReasonUserEdited
    ///This can happen as the result of a setValue() call from the plug-in or by
    ///a slaved knob whose master's value changed. The reason is passed in parameter.
    void valueChanged(ViewSpec view, int dimension, int reason);

    ///Emitted when the secret state of the knob changed
    void secretChanged();

    ///Emitted when the secret state of the knob changed in the viewer context
    void viewerContextSecretChanged();

    ///Emitted when a dimension enabled state changed
    void enabledChanged();

    ///This is called to notify the gui that the knob shouldn't be editable.
    ///Basically this is used when rendering with a Writer or for Trackers while tracking is active.
    void frozenChanged(bool frozen);

    ///Emitted whenever a keyframe is set with a reason different of eValueChangedReasonUserEdited
    ///@param added True if this is the first time that the keyframe was set
    void keyFrameSet(double time, ViewSpec view, int dimension, int reason, bool added);

    void multipleKeyFramesSet(std::list<double>, ViewSpec view, int dimension, int reason);

    void multipleKeyFramesRemoved(std::list<double>, ViewSpec view, int dimension, int reason);

    ///Emitted whenever a keyframe is removed with a reason different of eValueChangedReasonUserEdited
    void keyFrameRemoved(double time,  ViewSpec view, int dimension, int reason);

    void keyFrameMoved( ViewSpec view, int dimension, double oldTime, double newTime);

    void derivativeMoved(double time, ViewSpec view, int dimension);

    void keyFrameInterpolationChanged(double time, ViewSpec view, int dimension);

    /// Emitted when the gui curve has been cloned
    void redrawGuiCurve(int reason,  ViewSpec view, int dimension);

    ///Emitted whenever all keyframes of a dimension are about removed with a reason different of eValueChangedReasonUserEdited
    void animationAboutToBeRemoved(ViewSpec view, int dimension);

    ///Emitted whenever all keyframes of a dimension are effectively removed
    void animationRemoved(ViewSpec view, int dimension);

    ///Emitted whenever a knob is slaved via the slaveTo function with a reason of eValueChangedReasonPluginEdited.
    void knobSlaved(int dimension, bool slaved);

    ///Emitted whenever the GUI should set the value using the undo stack. This is
    ///only to address the problem of interacts that should use the undo/redo stack.
    void setValueWithUndoStack(Variant v,  ViewSpec view, int dim);

    ///Same as setValueWithUndoStack except that the value change will be compressed
    ///in a multiple edit undo/redo action
    void appendParamEditChange(int reason, Variant v, ViewSpec view, int dim, double time, bool createNewCommand, bool setKeyFrame);

    ///Same as appendParamEditChange, for the deletion of the key at time by the plug-in (paramDeleteKey()), or of all
    ///the keys of the dimension if allKeys (paramDeleteAllKeys(); time is then unused)
    void appendParamEditKeyDeleted(ViewSpec view, int dim, double time, bool createNewCommand, bool allKeys);

    ///Emitted whenever the knob is dirty, @see KnobI::setDirty(bool)
    void dirty(bool);

    void minMaxChanged(double mini, double maxi, int index);

    void displayMinMaxChanged(double mini, double maxi, int index);

    void helpChanged();

    void expressionChanged(int dimension);

    void hasModificationsChanged();

    void labelChanged();

    void inViewerContextLabelChanged();

    void dimensionNameChanged(int dimension);
};

struct KnobChange
{
    KnobIPtr knob;
    Natron::ValueChangedReasonEnum reason, originalReason;
    bool originatedFromMainThread;
    bool refreshGui;
    double time;
    ViewSpec view;
    std::set<int> dimensionChanged;
    bool valueChangeBlocked;
    bool unchangedValue = false; // the change leaves the project as it was (KnobHolder::UnchangedValuesScope)
};

typedef std::list<KnobChange> KnobChanges;


class KnobI
    : public OverlaySupport
    , public std::enable_shared_from_this<KnobI>
{
    friend class KnobHolder;

public:
    // TODO: enable_shared_from_this
    // constructors should be privatized in any class that derives from std::enable_shared_from_this<>

    KnobI()
    {
    }

public:

    // dtor
    virtual ~KnobI()
    {
    }

protected:
    /**
     * @brief Deletes this knob permanently
     **/
    virtual void deleteKnob() = 0;

public:

    struct ListenerDim
    {
        bool isExpr;
        bool isListening;
        int targetDim;
        ListenerDim()
            : isExpr(false), isListening(false), targetDim(-1) {}
    };

    typedef std::map<KnobIWPtr, std::vector<ListenerDim>, std::owner_less<KnobIWPtr>> ListenerDimsMap;

    /**
     * @brief Do not call this. It is called right away after the constructor by the factory
     * to initialize curves and values. This is separated from the constructor as we need RTTI
     * for Curve.
     **/
    virtual void populate() = 0;
    virtual void setKnobGuiPointer(const std::shared_ptr<KnobGuiI>& ptr) = 0;
    virtual std::shared_ptr<KnobGuiI> getKnobGuiPointer() const = 0;
    virtual bool getAllDimensionVisible() const = 0;
    static bool areTypesCompatibleForSlave(KnobI* lhs, KnobI* rhs);

    /**
     * @brief Whether the two parameters belong to the projects of two different application instances (app1, app2...),
     * or one to a project and the other to an application-global holder (a holder without an application instance:
     * the preferences, Settings). Such parameters cannot be linked: slaveTo() and setKnobAsAliasOfThis() refuse it,
     * and getLinkExpression() is empty. False if a parameter has no holder, and for two application-global parameters.
     **/
    static bool areOfDifferentApps(const KnobI* lhs, const KnobI* rhs);

    /**
     * @brief The expression that Ctrl+Shift+drag of source onto target writes on target: the value of the dimension
     * sourceDimension of source (-1: the same dimension) times the animation of the dimension targetDimension of
     * target (-1: all dimensions). The node of source gets the shortest name that the scope of the expression
     * resolves (see the scope of an expression in Documentation/source/devel/paramExpressions.rst), else thisApp and its
     * path from the project. Empty if source is not a parameter of a node, or is in another instance (areOfDifferentApps()),
     * or if target is neither a parameter of a node nor of the project settings (e.g. of a Python panel, or a preference).
     **/
    static std::string getLinkExpression(const KnobIPtr& source, int sourceDimension, const KnobIPtr& target, int targetDimension);

    /**
     * @brief Returns the knob was created by a plugin or added automatically by Natron (e.g like mask knobs)
     **/
    virtual bool isDeclaredByPlugin() const = 0;

    /**
     * @brief Must flag that the knob was dynamically created to warn the gui it should handle it correctly
     **/
    virtual void setDynamicallyCreated() = 0;
    virtual bool isDynamicallyCreated() const = 0;

    /**
     * @brief A user knob is a knob created by the user by the gui
     **/
    virtual void setAsUserKnob(bool b) = 0;
    virtual bool isUserKnob() const = 0;


    /**
     * @brief Must return the type name of the knob. This name will be used by the KnobFactory
     * to create an instance of this knob.
     **/
    virtual const std::string & typeName() const = 0;

    /**
     * @brief Must return true if this knob can animate (i.e: if we can set different values depending on the time)
     * Some parameters cannot animate, for example a file selector.
     **/
    virtual bool canAnimate() const = 0;

    /**
     * @brief Returns true if the knob has had modifications
     **/
    virtual bool hasModifications() const = 0;
    virtual bool hasModifications(int dimension) const = 0;
    virtual bool hasModificationsForSerialization() const = 0;
    virtual void computeHasModifications() = 0;
    virtual void checkAnimationLevel(ViewSpec view, int dimension) = 0;

    /**
     * @brief If the parameter is multidimensional, this is the label that will be displayed for a dimension.
     **/
    virtual std::string getDimensionName(int dimension) const = 0;
    virtual void setDimensionName(int dim, const std::string & name) = 0;


    /**
     * @brief When set to true the evaluate (render) action will not be called
     * when issuing value changes. Internally it maintains a counter, when it reaches 0 the evaluation is unblocked.
     **/
    virtual void beginChanges() = 0;

    /**
     * @brief To be called to reactivate evaluation. Internally it maintains a counter, when it reaches 0 the evaluation is unblocked.
     **/
    virtual void endChanges() = 0;

    /**
     * @brief Starts a bracket of changes of the curves of the knob (Curve::beginChanges()): its animation curves,
     * and the control point curves of a parametric knob. Until the outermost bracket ends, the automatic derivatives
     * of their keyframes are refreshed once, when a curve is read or at the end, instead of at each keyframe set,
     * and the value changes of the knob that the thread that opened the bracket makes are one change, reported at
     * the end (its knobChanged handler, e.g. the instance changed action of an OpenFX plug-in or a Python callback,
     * is called once). Every bracket must be ended: a bracket left open defers every later change of the knob by
     * that thread, user edits included, until it is ended.
     **/
    virtual void beginCurvesChanges() = 0;
    /// returns false if no bracket was open
    virtual bool endCurvesChanges() = 0;
    virtual void blockValueChanges() = 0;
    virtual void unblockValueChanges() = 0;
    virtual bool isValueChangesBlocked() const = 0;
    virtual void blockListenersNotification() = 0;
    virtual void unblockListenersNotification() = 0;
    virtual bool isListenersNotificationBlocked() const = 0;

    /**
     * @brief Called by setValue to refresh the GUI, call the instanceChanged action on the plugin and
     * evaluate the new value (cause a render).
     * @returns true if the knobChanged handler was called once for this knob
     **/
    virtual bool evaluateValueChange(int dimension, double time, ViewSpec view, Natron::ValueChangedReasonEnum reason) = 0;

    /**
     * @brief Reports a change of several dimensions of this knob, already set, as one change: the knobChanged handler
     * (an OpenFX effect's kOfxActionInstanceChanged, Python's onParamChanged) is called once, with all the new values,
     * and the widget and the listeners (links, expressions) are refreshed for all these dimensions.
     * @returns true if the knobChanged handler was called once for this knob
     **/
    virtual bool evaluateValueChanges(const std::set<int>& dimensions, double time, ViewSpec view, Natron::ValueChangedReasonEnum reason) = 0;

    /**
     * @brief Copies all the values, animations and extra data the other knob might have
     * to this knob. This function calls cloneExtraData.
     * The evaluateValueChange function will not be called as a result of the clone.
     * However a valueChanged signal will be emitted by the KnobSignalSlotHandler if there's any.
     *
     * @param dimension If -1 all dimensions will be cloned, otherwise you can clone only a specific dimension
     *
     * WARNING: This knob and 'other' MUST have the same dimension as well as the same type.
     **/
    virtual void clone(KnobI* other, int dimension = -1, int otherDimension = -1) = 0;
    virtual void clone(const KnobIPtr & other,
                       int dimension = -1,
                       int otherDimension = -1)
    {
        clone( other.get(), dimension, otherDimension );
    }

    /**
     * @brief Performs the same as clone but also refresh any gui it has.
     **/
    virtual void cloneAndUpdateGui(KnobI* other, int dimension = -1, int otherDimension = -1) = 0;
    virtual void cloneDefaultValues(KnobI* other) = 0;

    /**
     * @brief Same as clone but returns whether the knob state changed as the result of the clone operation
     **/
    virtual bool cloneAndCheckIfChanged(KnobI* other, int dimension = -1, int otherDimension = -1) = 0;

    /**
     * @brief Same as clone(const KnobIPtr& ) except that the given offset is applied
     * on the keyframes time and only the keyframes within the given range are copied.
     * If the range is NULL everything will be copied.
     *
     * Note that unlike the other version of clone, this version is more relaxed and accept parameters
     * with different dimensions, but only the intersection of the dimension of the 2 parameters will be copied.
     * The restriction on types still apply.
     **/
    virtual void clone(KnobI* other, double offset, const RangeD* range, int dimension = -1, int otherDimension = -1) = 0;
    virtual void clone(const KnobIPtr & other,
                       double offset,
                       const RangeD* range,
                       int dimension = -1,
                       int otherDimension = -1)
    {
        clone(other.get(), offset, range, dimension, otherDimension);
    }

    /**
     * @brief Must return the curve used by the GUI of the parameter
     **/
    virtual std::shared_ptr<Curve> getGuiCurve(ViewSpec view, int dimension, bool byPassMaster = false) const = 0;
    virtual double random(double min, double max, double time, unsigned int seed = 0) const = 0;
    virtual double random(double min = 0., double max = 1.) const = 0;
    virtual int randomInt(int min, int max, double time, unsigned int seed = 0) const = 0;
    virtual int randomInt(int min, int max) const = 0;

    /**
     * @brief Evaluates the curve at the given dimension and at the given time. This returns the value of the curve directly.
     * If the knob is holding a string, it will return the index.
     **/
    virtual double getRawCurveValueAt(double time, ViewSpec view, int dimension)  = 0;

    /**
     * @brief Same as getRawCurveValueAt, but first check if an expression is present. The expression should return a PoD.
     **/
    virtual double getValueAtWithExpression(double time, ViewSpec view, int dimension) = 0;

protected:


    /**
     * @brief Removes all the keyframes in the given dimension.
     **/
    virtual void removeAnimationWithReason(ViewSpec view, int dimension, Natron::ValueChangedReasonEnum reason) = 0;

public:

    /**
     * @brief Removes the keyframe at the given time and dimension if it matches any.
     **/
    virtual void deleteValueAtTime(Natron::CurveChangeReason curveChangeReason, double time, ViewSpec view, int dimension, bool copyCurveValueAtTimeToInternalValue) = 0;
    virtual void deleteValuesAtTime(Natron::CurveChangeReason curveChangeReason, const std::list<double>& times, ViewSpec view, int dimension, bool copyCurveValueAtTimeToInternalValue) = 0;

    /**
     * @brief The same as deleteValueAtTime() and removeAnimation(), for an OpenFX plug-in (paramDeleteKey and
     * paramDeleteAllKeys): the change is reported with eValueChangedReasonPluginEdited, so that the plug-in's
     * kOfxActionInstanceChanged gets kOfxChangePluginEdited: "the plugin itself has changed the value of the instance in
     * some action" (ofxCore.h).
     **/
    virtual void deleteValueAtTimeFromPlugin(double time, ViewSpec view, int dimension) = 0;
    virtual void removeAnimationFromPlugin(ViewSpec view, int dimension) = 0;


    /**
     * @brief Moves a keyframe by a given delta and emits the signal keyframeMoved
     **/
    virtual bool moveValueAtTime(Natron::CurveChangeReason reason, double time, ViewSpec view,  int dimension, double dt, double dv, KeyFrame* newKey) = 0;
    virtual bool moveValuesAtTime(Natron::CurveChangeReason reason, ViewSpec view,  int dimension, double dt, double dv, std::vector<KeyFrame>* keyframes) = 0;

    /**
     * @brief Transforms a keyframe by a given matrix. The matrix must not contain any skew or rotation.
     **/
    virtual bool transformValueAtTime(Natron::CurveChangeReason curveChangeReason, double time, ViewSpec view,  int dimension, const Transform::Matrix3x3& matrix, KeyFrame* newKey) = 0;
    virtual bool transformValuesAtTime(Natron::CurveChangeReason curveChangeReason, ViewSpec view,  int dimension, const Transform::Matrix3x3& matrix, std::vector<KeyFrame>* keyframes) = 0;

    /**
     * @brief Copies all the animation of *curve* into the animation curve at the given dimension.
     **/
    virtual void cloneCurve(ViewSpec view, int dimension, const Curve& curve) = 0;

    /**
     * @brief Changes the interpolation type for the given keyframe
     **/
    virtual bool setInterpolationAtTime(Natron::CurveChangeReason reason, ViewSpec view, int dimension, double time, Natron::KeyframeTypeEnum interpolation, KeyFrame* newKey) = 0;

    /**
     * @brief Set the left/right derivatives of the control point at the given time.
     **/
    virtual bool moveDerivativesAtTime(Natron::CurveChangeReason reason, ViewSpec view, int dimension, double time, double left, double right) = 0;
    virtual bool moveDerivativeAtTime(Natron::CurveChangeReason reason, ViewSpec view, int dimension, double time, double derivative, bool isLeft) = 0;

    /**
     * @brief Removes animation before the given time and dimension. If the reason is different than eValueChangedReasonUserEdited
     * a signal will be emitted
     **/
    virtual void deleteAnimationBeforeTime(double time, ViewSpec view, int dimension, Natron::ValueChangedReasonEnum reason) = 0;

    /**
     * @brief Removes animation before the given time and dimension. If the reason is different than eValueChangedReasonUserEdited
     * a signal will be emitted
     **/
    virtual void deleteAnimationAfterTime(double time, ViewSpec view, int dimension, Natron::ValueChangedReasonEnum reason) = 0;

    /**
     * @brief Calls removeAnimation with a reason of eValueChangedReasonNatronInternalEdited.
     **/
    void removeAnimation(ViewSpec view, int dimension);

    /**
     * @brief If the knob doesn't animate (isAnimationEnabled() is false) but has keyframes, e.g. those of a project
     * saved when it animated, or copied from an animated knob, removes them: the value of each dimension becomes the
     * value of its first keyframe.
     **/
    virtual void dropKeyFramesIfNotAnimating() = 0;

    /**
     * @brief Calls deleteValueAtTime with a reason of eValueChangedReasonUserEdited
     **/
    virtual void onKeyFrameRemoved(double time, ViewSpec view, int dimension, bool copyCurveValueAtTimeToInternalValue) = 0;

    /**
     * @brief Calls removeAnimation with a reason of eValueChangedReasonUserEdited
     **/
    void onAnimationRemoved(ViewSpec view, int dimension);

    /**
     * @brief Set an expression on the knob. If this expression is invalid, this function throws an excecption with the error from the
     * Python interpreter.
     * @param hasRetVariable If true the expression is expected to be multi-line and have its return value set to the variable "ret", otherwise
     * the expression is expected to be single-line.
     * @param force If set to true, this function will not check if the expression is valid nor will it attempt to compile/evaluate it, it will
     * just store it. This flag is used for serialisation, you should always pass false
     **/

protected:
    virtual void setExpressionInternal(int dimension, const std::string& expression, bool hasRetVariable, bool clearResults, bool failIfInvalid) = 0;

public:

    void restoreExpression(int dimension,
                           const std::string& expression,
                           bool hasRetVariable)
    {
        setExpressionInternal(dimension, expression, hasRetVariable, false, false);
    }

    void setExpression(int dimension,
                       const std::string& expression,
                       bool hasRetVariable,
                       bool failIfInvalid)
    {
        setExpressionInternal(dimension, expression, hasRetVariable, true, failIfInvalid);
    }

    /**
     * @brief Tries to re-apply invalid expressions, returns true if they are all valid
     **/
    virtual bool checkInvalidExpressions() = 0;
    virtual bool isExpressionValid(int dimension, std::string* error) const = 0;
    virtual void setExpressionInvalid(int dimension, bool valid, const std::string& error) = 0;


    /**
     * @brief For each dimension, try to find in the expression, if set, the node name "oldName" and replace
     * it by "newName"
     **/
    virtual void replaceNodeNameInExpression(int dimension,
                                             const std::string& oldName,
                                             const std::string& newName) = 0;
    virtual void clearExpressionsResults(int dimension) = 0;
    virtual void clearExpression(int dimension, bool clearResults) = 0;
    virtual std::string getExpression(int dimension) const = 0;

    /**
     * @brief Checks that the given expr for the given dimension will produce a correct behaviour.
     * On success this function returns correctly, otherwise an exception is thrown with the error.
     * This function also declares some extra python variables via the declareCurrentKnobVariable_Python function.
     * The new expression is returned.
     * @param resultAsString[out] The result of the execution of the expression will be written to the string.
     * @returns The definition of the Python function that the expression became, def expressionN(frame, view), which
     * declares the variables of the expression and returns its 'ret' variable.
     **/
    virtual std::string validateExpression(const std::string& expression, int dimension, bool hasRetVariable,
                                           std::string* resultAsString) = 0;

    // Refreshes the listeners of this knob (the knobs linked to it, the expressions that read it), as a change of its
    // value does, for a change that didn't (KnobHolder::endChanges() skips them for a change made while the value
    // changes of the knob were blocked, see Node::loadPreset())
    virtual void refreshListenersAfterValueChange(ViewSpec view, Natron::ValueChangedReasonEnum reason, int dimension) = 0;

protected:

    // Clears the cached expression results of the knobs that listen to this one, and of their listeners: what
    // refreshListenersAfterValueChange() clears, without refreshing them. KnobHolder::endChanges() calls it on another
    // thread than the main one, which refreshes the listeners later (#2698).
    virtual void clearListenersExpressionsResults(int dimension) = 0;

public:

    /**
     * @brief Returns whether the expr at the given dimension uses the ret variable to assign to the return value or not
     **/
    virtual bool isExpressionUsingRetVariable(int dimension = 0) const = 0;

    /**
     * @brief Returns in dependencies a list of all the knobs used in the expression at the given dimension
     * @returns True on success, false if no expression is set.
     **/
    virtual bool getExpressionDependencies(int dimension, std::list<std::pair<KnobIWPtr, int> >& dependencies) const = 0;


    /**
     * @brief Calls setValueAtTime with a reason of eValueChangedReasonUserEdited.
     **/
    virtual bool onKeyFrameSet(double time, ViewSpec view, int dimension) = 0;
    virtual bool onKeyFrameSet(double time, ViewSpec view, const KeyFrame& key, int dimension) = 0;
    virtual bool setKeyFrame(const KeyFrame& key, ViewSpec view,  int dimension, Natron::ValueChangedReasonEnum reason) = 0;

    /**
     * @brief The curve that setKeyFrame() and onKeyFrameSet() edit: during a render (or a render to disk that listens
     * to this parameter), the GUI curve of a parameter that has a GUI, whose keyframes go to the internal curve when
     * the render ends; else the internal curve. A command that sets keyframes reads there the keyframes that it
     * replaces. Outside a render, it first sets the values queued during the last render
     * (setQueuedValuesBeforeKeyframeEdit()), as setKeyFrame() does.
     **/
    virtual std::shared_ptr<Curve> getCurveForKeyFrameSet(ViewSpec view, int dimension) = 0;

    /**
     * @brief The keyframe that Set Key makes at time in dimension (onKeyFrameSet(), the menus' Set Key): the value
     * at that time, with the interpolation and tangents that keyFrameForValue() gives on getCurveForKeyFrameSet()
     * (which first sets the values queued during the last render, outside a render).
     **/
    virtual KeyFrame keyFrameForSetKey(double time, ViewSpec view, int dimension) = 0;

    /**
     * @brief Called when the current time of the timeline changes.
     * It must get the value at the given time and notify  the gui it must
     * update the value displayed.
     **/
    virtual void onTimeChanged(bool isPlayback, double time) = 0;

    /**
     * @brief Compute the derivative at time as a double
     **/
    virtual double getDerivativeAtTime(double time, ViewSpec view, int dimension = 0)  = 0;

    /**
     * @brief Compute the integral of dimension from time1 to time2 as a double
     **/
    virtual double getIntegrateFromTimeToTime(double time1, double time2, ViewSpec view, int dimension = 0)  = 0;

    /**
     * @brief Places in time the keyframe time at the given index.
     * If it exists the function returns true, false otherwise.
     **/
    virtual bool getKeyFrameTime(ViewSpec view, int index, int dimension, double* time) const = 0;

    /**
     * @brief Convenience function, does the same as getKeyFrameWithIndex but returns the last
     * keyframe.
     **/
    virtual bool getLastKeyFrameTime(ViewSpec view, int dimension, double* time) const = 0;

    /**
     * @brief Convenience function, does the same as getKeyFrameWithIndex but returns the first
     * keyframe.
     **/
    virtual bool getFirstKeyFrameTime(ViewSpec view, int dimension, double* time) const = 0;

    /**
     * @brief Returns the count of keyframes in the given dimension.
     **/
    virtual int getKeyFramesCount(ViewSpec view, int dimension) const = 0;

    /**
     * @brief Returns the nearest keyframe time if it was found.
     * Returns true if it succeeded, false otherwise.
     **/
    virtual bool getNearestKeyFrameTime(ViewSpec view, int dimension, double time, double* nearestTime) const = 0;

    /**
     * @brief Returns the keyframe index if there's any keyframe in the curve
     * at the given dimension and the given time. -1 otherwise.
     **/
    virtual int getKeyFrameIndex(ViewSpec view, int dimension, double time) const = 0;

    /**
     * @brief Returns a pointer to the curve in the given dimension.
     * It cannot be a null pointer.
     **/
    virtual std::shared_ptr<Curve> getCurve(ViewSpec view, int dimension, bool byPassMaster = false) const = 0;

    /**
     * @brief Returns true if the dimension is animated with keyframes.
     **/
    virtual bool isAnimated( int dimension, ViewSpec view = ViewSpec::current() ) const = 0;

    /**
     * @brief Returns true if at least 1 dimension is animated. MT-Safe
     **/
    virtual bool hasAnimation() const = 0;

    /**
     * @brief Returns a const ref to the curves held by this knob. This is MT-safe as they're
     * never deleted (except on program exit).
     **/
    virtual const std::vector<std::shared_ptr<Curve>  > & getCurves() const = 0;

    /**
     * @brief Activates or deactivates the animation for this parameter. On the GUI side that means
     * the user can never interact with the animation curves nor can he/she set any keyframe.
     **/
    virtual void setAnimationEnabled(bool val) = 0;

    /**
     * @brief Returns true if the animation is enabled for this knob. A return value of
     * true doesn't necessarily means that the knob is animated at all.
     **/
    virtual bool isAnimationEnabled() const = 0;

    /**
     * @brief Sets the interpolation of the keyframes added to this parameter from now on, by the user, a plug-in
     * or Python: the value of the plug-in's kOfxParamInterpType. Each keyframe keeps its own interpolation, which
     * the user can still change, and a project keeps it. Without it, new keyframes get Natron's default
     * (getKeyFrameInterpolationForNewKey()).
     **/
    virtual void setDefaultKeyFrameInterpolation(Natron::KeyframeTypeEnum interp) = 0;

    /**
     * @brief Returns true and sets *interp if setDefaultKeyFrameInterpolation() was called; false otherwise.
     **/
    virtual bool getDefaultKeyFrameInterpolation(Natron::KeyframeTypeEnum* interp) const = 0;

    /**
     * @brief True for an interpolation that setDefaultKeyFrameInterpolation() takes: one that a keyframe can have
     * without tangents of its own (not Free, Broken or None).
     **/
    static bool isDefaultKeyFrameInterpolation(Natron::KeyframeTypeEnum interp);

    /**
     * @brief Natron's interpolation of the keyframes added to a parameter without setDefaultKeyFrameInterpolation():
     * Constant on an integer parameter, Smooth on the others.
     **/
    Natron::KeyframeTypeEnum getBaseKeyFrameInterpolation() const;

    /**
     * @brief The interpolation of a keyframe added to this parameter: the one setDefaultKeyFrameInterpolation() set,
     * else getBaseKeyFrameInterpolation(). While the script of a PyPlug that Natron 2.5 or earlier exported runs
     * (AppInstance::isCreatingPyPlugExportedBefore26()), always getBaseKeyFrameInterpolation(): its keyframes keep
     * the interpolation that they had there. (Curve::addKeyFrame() makes the keyframes of a bool, string or choice
     * parameter Constant.)
     **/
    Natron::KeyframeTypeEnum getKeyFrameInterpolationForNewKey() const;

    /**
     * @brief The keyframe that a value at time makes on curve (a curve of this parameter), whoever sets it: a value
     * at a time, Set Key, Set key on all parameters. It keeps the interpolation and tangents of the keyframe that
     * curve has at that time, which the user may have set in the Curve Editor; a new keyframe gets
     * getKeyFrameInterpolationForNewKey() and flat tangents. The value is taken as it is.
     **/
    KeyFrame keyFrameForValue(const Curve& curve, double time, double value) const;

    /**
     * @brief Get the knob label, that is the label next to the knob on the user interface.
     * This function is MT-safe as it the label can only be changed by the main thread.
     **/
    virtual std::string getLabel() const = 0;
    virtual void setLabel(const std::string& label) = 0;

    void setLabel(const QString & label)
    {
        setLabel( label.toStdString() );
    }

    /**
     * @brief Set an icon instead of the text label for this knob
     * @param modeOff If true, this icon will be used when the parameter is an unchecked state (only relevant for
     * buttons/booleans parameters), otherwise the icon will be used when the parameter is in a checked state
     **/
    virtual void setIconLabel(const std::string& iconFilePath, bool checked = false) = 0;
    virtual const std::string& getIconLabel(bool checked = false) const = 0;

    /**
     * @brief Returns a pointer to the holder owning the knob.
     **/
    virtual KnobHolder* getHolder() const = 0;
    virtual void setHolder(KnobHolder* holder) = 0;

    /**
     * @brief The holder in whose context the expressions of this knob are evaluated (thisNode, the time and view of a
     * render): its holder, or for a parameter of a Roto shape or paint stroke, which has none, its Roto node's effect
     * (see KnobHelper::setExpressionItem()). NULL if the knob can't have an expression.
     **/
    virtual KnobHolder* getExpressionHolder() const = 0;

    /**
     * @brief The Roto shape or paint stroke of a parameter that has no holder, NULL for any other knob (see
     * KnobHelper::setExpressionItem()). To compare or test only: the item may be destroyed on another thread (a
     * render holds the items that it renders), which getExpressionItemScriptName() allows for.
     **/
    virtual RotoDrawableItem* getExpressionItem() const = 0;

    /**
     * @brief The script-name of getExpressionItem() into *name, read while the item can't go (its destructor clears
     * the knob's item first, under the same lock); false, and *name unchanged, if there is no item.
     **/
    virtual bool getExpressionItemScriptName(std::string* name) const = 0;

    /**
     * @brief Whether the expressions of this knob are only shown, never compiled nor evaluated, saved or exported: those
     * of a parameter of a Roto node that the selected shapes follow, which shows the expression of the selected shape
     * and gives the one set on it to the selected shapes, where each is evaluated (RotoContext::onNodeKnobExpressionChanged()).
     **/
    virtual bool areExpressionsShownOnly() const = 0;

    /**
     * @brief Get the knob dimension. MT-safe as it is static and never changes.
     **/
    virtual int getDimension() const = 0;

    /**
     * @brief Any GUI representing this parameter should represent the next parameter on the same line as this parameter.
     **/
    virtual void setAddNewLine(bool newLine) = 0;
    virtual void setAddSeparator(bool addSep) = 0;

    /**
     * @brief Any GUI representing this parameter should represent the next parameter on the same line as this parameter.
     **/
    virtual bool isNewLineActivated() const = 0;
    virtual bool isSeparatorActivated() const = 0;

    /**
     * @brief GUI-related
     **/
    virtual void setSpacingBetweenItems(int spacing) = 0;
    virtual int getSpacingBetweenitems() const = 0;

    /**
     * @brief Set the label of the knob on the viewer
     **/
    virtual std::string getInViewerContextLabel() const = 0;
    virtual void setInViewerContextLabel(const QString& label) = 0;

    /**
     * @brief Determines whether this knob can be assigned a shortcut or not via the shortcut editor.
     * If true, Natron will look for a shortcut in the shortcuts database with an ID matching the name of this
     * parameter. To set default values for shortcuts, implement EffectInstance::getPluginShortcuts(...)
     **/
    virtual void setInViewerContextCanHaveShortcut(bool haveShortcut) = 0;
    virtual bool getInViewerContextHasShortcut() const = 0;

    /**
     * @brief Returns whether this type of knob can be instantiated in the viewer UI
     **/
    virtual bool supportsInViewerContext() const
    {
        return false;
    }

    /**
     * @brief Set how much space (in pixels) to leave between the current parameter and the next parameter in horizontal layouts.
     **/
    virtual void setInViewerContextItemSpacing(int spacing) = 0;
    virtual int  getInViewerContextItemSpacing() const = 0;

    /**
     * @brief Set whether the knob should have a vertical separator after or not in the viewer
     **/
    virtual void setInViewerContextAddSeparator(bool addSeparator) = 0;
    virtual bool  getInViewerContextAddSeparator() const = 0;

    /**
     * @brief Set whether the viewer UI should create a new line after this parameter or not
     **/
    virtual void setInViewerContextNewLineActivated(bool activated) = 0;
    virtual bool  getInViewerContextNewLineActivated() const = 0;

    /**
     * @brief Set whether the knob should have its viewer GUI secret or not
     **/
    virtual void setInViewerContextSecret(bool secret) = 0;
    virtual bool  getInViewerContextSecret() const = 0;

    /**
     * @brief Enables/disables user interaction with the given dimension.
     **/
    virtual void setEnabled(int dimension, bool b) = 0;
    virtual void setDefaultEnabled(int dimension, bool b) = 0;

    /**
     * @brief Is the dimension enabled ?
     **/
    virtual bool isEnabled(int dimension) const = 0;
    virtual bool isDefaultEnabled(int dimension) const = 0;

    /**
     * @brief Convenience function, same as calling setEnabled(int,bool) for all dimensions.
     **/
    virtual void setAllDimensionsEnabled(bool b) = 0;
    virtual void setDefaultAllDimensionsEnabled(bool b) = 0;

    /**
     * @brief Set the knob visible/invisible on the GUI representing it.
     **/
    virtual void setSecret(bool b) = 0;
    virtual void setSecretByDefault(bool b) = 0;

    /**
     * @brief Is the knob visible to the user ?
     **/
    virtual bool getIsSecret() const = 0;
    virtual bool getDefaultIsSecret() const = 0;

    /**
     * @brief Restores the hidden state of the saved knob (of a project), and its enabled states if it has the same
     * dimension, as a project load does.
     **/
    void restoreSecretAndEnabled(const KnobI& saved);

    /**
     * @brief Returns true if a knob is secret because it is either itself secret or one of its parent, recursively
     **/
    virtual bool getIsSecretRecursive() const = 0;

    /**
     * @biref This is called to notify the gui that the knob shouldn't be editable.
     * Basically this is used when rendering with a Writer or for Trackers while tracking is active.
     **/
    virtual void setIsFrozen(bool frozen) = 0;
    virtual bool evaluateValueChangeOnTimeChange() const { return false; }

    /**
     * @brief When dirty, the knob is actually representing several elements that do not hold the same value.
     * For example for the roto node, a knob actually represent the value of the opacity of the selected curve.
     * If they're multiple curves selected,then the value of the knob is dirty
     * since we have no means to know the specifics values for each curve.
     * This is purely a GUI stuff and should only be called when the GUI is created. This is here just for means to
     * notify the GUI.
     **/
    virtual void setDirty(bool d) = 0;

    /**
     * @brief Call this to change the knob name. The name is not the text label displayed on
     * the GUI but what Natron uses internally to identify knobs from each other. By default the
     * name is the same as the getLabel(i.e: the text label).
     */
    virtual void setName(const std::string & name, bool throwExceptions = false) = 0;

    /**
     * @brief Returns the knob name. By default the
     * name is the same as the getLabel(i.e: the text label).
     */
    virtual const std::string & getName() const = 0;

    /**
     * @brief Returns the name passed to setName(). This might be different than getName() if
     * the name passed to setName() was not python compliant.
     **/
    virtual const std::string & getOriginalName() const = 0;

    /**
     * @brief The name Python gives the knob: the script name of an OFX parameter (kOfxParamPropScriptName) when it
     * differs from getName(), else getName(). Python attributes, Effect.getParam() and expressions answer to both
     * names; projects save getName(). An empty name resets it to getName().
     **/
    virtual void setPythonName(const std::string & name) = 0;
    virtual const std::string & getPythonName() const = 0;

    /**
     * @brief Set the given knob as the parent of this knob.
     * @param knob It must be a tab or group knob.
     */
    virtual void setParentKnob(KnobIPtr knob) = 0;
    virtual void resetParent() = 0;

    /**
     * @brief Returns a pointer to the parent knob if any.
     */
    virtual KnobIPtr getParentKnob() const = 0;

    /**
     * @brief Returns the hierarchy level of this knob.
     * By default it is 0, however a knob with a parent will
     * have a hierarchy level of 1, etc...
     **/
    virtual int determineHierarchySize() const = 0;

    /**
     * @brief If a knob is evaluating on change, that means
     * every time a value changes, the knob will call the
     * evaluate function on the KnobHolder holding it.
     * By default this is set to true.
     **/
    virtual void setEvaluateOnChange(bool b) = 0;

    /**
     * @brief Does the knob evaluates on change ?
     **/
    virtual bool getEvaluateOnChange() const = 0;


    /**
     * @brief Should the knob be saved in the project ? This is MT-safe
     * because it never changes throughout the object's life-time.
     **/
    virtual bool getIsPersistent() const = 0;

    /**
     * @brief Should the knob be saved in the project ?
     * By default this is set to true.
     **/
    virtual void setIsPersistent(bool b) = 0;

    /**
     * @brief Whether the changes of the knob are put on the undo/redo stack (e.g. kOfxParamPropCanUndo for the OpenFX
     * parameters). By default, see getCanUndo().
     **/
    virtual void setCanUndo(bool val) = 0;

    /**
     * @brief Can the knob use undo/redo actions ?
     * If setCanUndo() was never called, only the knobs that evaluate on change (getEvaluateOnChange()) can.
     **/
    virtual bool getCanUndo() const = 0;

    /**
     * @brief When a knob is clip preferences slaves, when its value changes, checkOFXClipPreferences will be called on the
     * holder effect
     **/
    virtual void setIsMetadataSlave(bool slave) = 0;
    virtual bool getIsMetadataSlave() const = 0;

    /**
     * @brief Set the text displayed by the tooltip when
     * the user hovers the knob with the mouse.
     **/
    virtual void setHintToolTip(const std::string & hint) = 0;

    void setHintToolTip(const QString & hint)
    {
        setHintToolTip( hint.toStdString() );
    }

    //void setHintToolTip(const char* hint)
    //{
    //    setHintToolTip(std::string(hint));
    //}

    /**
     * @brief Get the tooltip text.
     **/
    virtual const std::string & getHintToolTip() const = 0;

    /**
     * @brief Returns whether the hint is encoded in markdown or not
     **/
    virtual bool isHintInMarkdown() const = 0;
    virtual void setHintIsMarkdown(bool b) = 0;

    /**
     * @brief Call this to set a custom interact entry point, replacing any existing gui.
     **/
    virtual void setCustomInteract(const std::shared_ptr<OfxParamOverlayInteract> & interactDesc) = 0;
    virtual std::shared_ptr<OfxParamOverlayInteract> getCustomInteract() const = 0;
    virtual void swapOpenGLBuffers() OVERRIDE = 0;
    virtual void redraw() OVERRIDE = 0;
    virtual void getViewportSize(double &width, double &height) const OVERRIDE = 0;
    virtual void getPixelScale(double & xScale, double & yScale) const OVERRIDE = 0;
#ifdef OFX_EXTENSIONS_NATRON
    virtual double getScreenPixelRatio() const OVERRIDE = 0;
#endif
    virtual void getBackgroundColour(double &r, double &g, double &b) const OVERRIDE = 0;

    virtual RectD getViewportRect() const OVERRIDE = 0;
    virtual void getCursorPosition(double& x, double& y) const OVERRIDE = 0;
    virtual void saveOpenGLContext() OVERRIDE = 0;
    virtual void restoreOpenGLContext() OVERRIDE = 0;

    /**
     * @brief Returns whether any interact associated to this knob should be drawn or not
     **/
    bool shouldDrawOverlayInteract() const;

    /**
     * @brief Converts the given (x,y) coordinates which are in OpenGL canonical coordinates to widget coordinates.
     **/
    virtual void toWidgetCoordinates(double *x, double *y) const OVERRIDE = 0;

    /**
     * @brief Converts the given (x,y) coordinates which are in widget coordinates to OpenGL canonical coordinates
     **/
    virtual void toCanonicalCoordinates(double *x, double *y) const OVERRIDE = 0;

    /**
     * @brief Returns the font height, i.e: the height of the highest letter for this font
     **/
    virtual int getWidgetFontHeight() const OVERRIDE = 0;

    /**
     * @brief Returns for a string the estimated pixel size it would take on the widget
     **/
    virtual int getStringWidthForCurrentFont(const std::string& string) const OVERRIDE = 0;

    /**
     * @brief If this is an openfx param, this is the pointer to the handle.
     **/
    virtual void setOfxParamHandle(void* ofxParamHandle) = 0;
    virtual void* getOfxParamHandle() const = 0;

    /**
     * @brief For MultiInstance effects, flagging a knob as instance specific will make it appear in the table of the instances
     * instead as the regular way of showing knobs.
     * Not MT-safe, should be called right away after creation.
     **/
    virtual void setAsInstanceSpecific() = 0;
    virtual bool isInstanceSpecific() const = 0;

    /**
     * @brief If this knob has a gui view, then the gui view should set the animation of this knob on the application's knob clipboard.
     **/
    virtual void copyAnimationToClipboard() const = 0;

    /**
     * @brief Dequeues any setValue/setValueAtTime calls that were queued in the queue.
     * @returns true if any value was dequeued
     **/
    virtual bool dequeueValuesSet(bool disableEvaluation) = 0;

    // Whether values set while they couldn't be (during a render) wait for dequeueValuesSet()
    virtual bool hasQueuedValues() const = 0;

    // The curve of dimension as it will be once the render ends (Knob<T>::getCurveWithQueuedKeys())
    virtual CurvePtr getCurveWithQueuedKeys(int dimension) const = 0;

    // Forgets the keys queued at time on dimension during a render (Knob<T>::removeQueuedKeyFrames())
    virtual void removeQueuedKeyFrames(int dimension, double time) = 0;

    /**
     * @brief Returns the current time if attached to a timeline or the time being rendered
     **/
    virtual double getCurrentTime() const = 0;

    /**
     * @brief Returns the current view being rendered
     **/
    virtual ViewIdx getCurrentView() const = 0;
    virtual std::shared_ptr<KnobSignalSlotHandler> getSignalSlotHandler() const = 0;

    /**
     * @brief Adds a new listener to this knob. This is just a pure notification about the fact that the given knob
     * is now listening to the values/keyframes of "this" either via a hard-link (slave/master) or via its expressions
     * @param isExpression Is this listener listening through expressions or via a slave/master link
     * @param listenerDimension The dimension of the listener that is listening to this knob
     * @param listenedDimension The dimension of this knob that is listened to by the listener
     **/
    virtual void addListener(const bool isExpression,
                             const int listenerDimension,
                             const int listenedToDimension,
                             const KnobIPtr& listener) = 0;
    virtual void getAllExpressionDependenciesRecursive(std::set<NodePtr>& nodes) const = 0;

private:
    virtual void removeListener(KnobI* listener, int listenerDimension) = 0;

public:

    virtual bool useHostOverlayHandle() const { return false; }

protected:

    virtual bool setHasModifications(int dimension, bool value, bool lock) = 0;

    /**
     * @brief Slaves the value for the given dimension to the curve
     * at the same dimension for the knob 'other'.
     * In case of success, this function returns true, otherwise false.
     **/
    virtual bool slaveToInternal(int dimension, const KnobIPtr &  other, int otherDimension, Natron::ValueChangedReasonEnum reason,
                                 bool ignoreMasterPersistence) = 0;

    /**
     * @brief Unslaves a previously slaved dimension. The implementation should assert that
     * the dimension was really slaved.
     **/
    virtual void unSlaveInternal(int dimension, Natron::ValueChangedReasonEnum reason, bool copyState) = 0;

public:

    virtual void onKnobAboutToAlias(const KnobIPtr& /*slave*/) {}


    /**
     * @brief Calls slaveTo with a value changed reason of eValueChangedReasonNatronInternalEdited.
     * @param ignoreMasterPersistence If true the master will not be serialized.
     **/
    bool slaveTo(int dimension, const KnobIPtr & other, int otherDimension, bool ignoreMasterPersistence = false);


    void storeLink(int slaveDimension,
                   const std::string& nodeNameFull,
                   const std::string& nodeName,
                   const std::string& trackName,
                   const std::string& knobName,
                   int dimension)
    {
        _links.push_back(Link(slaveDimension, nodeNameFull, nodeName, trackName, knobName, dimension));
    }

    void restoreLinks(const NodesList & allNodes,
                      const std::map<std::string, std::string>& oldNewScriptNamesMapping,
                      bool throwOnFailure);

private:
    struct Link {
        int slaveDimension;
        std::string nodeNameFull;
        std::string nodeName;
        std::string trackName;
        std::string knobName;
        int dimension; // -1 means alias

        Link(int slaveDimension_,
             const std::string& nodeNameFull_,
             const std::string& nodeName_,
             const std::string& trackName_,
             const std::string& knobName_,
             int dimension_)
            : slaveDimension(slaveDimension_)
            , nodeNameFull(nodeNameFull_)
            , nodeName(nodeName_)
            , trackName(trackName_)
            , knobName(knobName_)
            , dimension(dimension_)
        {}
    };

    std::vector<Link> _links;

public:

    virtual bool isMastersPersistenceIgnored() const = 0;

    /**
     * @brief Creates a copy of this parameter on otherHolder, named newScriptName (an alias of this parameter if
     * makeAlias, else a link: this parameter gets an expression that reads the copy).
     * @returns The copy. If otherHolder already has a parameter named newScriptName of the same type, with as many
     * or more dimensions, it is reused. NULL if it has one of another type or with fewer dimensions (the reason is
     * reported in the Script Editor and the error log), or if this type of parameter cannot be copied.
     **/
    virtual KnobIPtr createDuplicateOnHolder(KnobHolder* otherHolder,
                                             const std::shared_ptr<KnobPage>& page,
                                             const std::shared_ptr<KnobGroup>& group,
                                             int indexInParent,
                                             bool makeAlias,
                                             const std::string& newScriptName,
                                             const std::string& newLabel,
                                             const std::string& newToolTip,
                                             bool refreshParams,
                                             bool isUserKnob) = 0;

    /**
     * @brief If a knob was created using createDuplicateOnHolder(effect,true), this function will return true
     **/
    virtual KnobIPtr getAliasMaster() const = 0;
    /**
     * @brief The knob that this one is an alias of (setKnobAsAliasOfThis()): the one whose getAliasMaster() is this
     * one, among all the knobs that read this one (getListeners(): the expressions and links too), or null.
     **/
    virtual KnobIPtr getAliasedKnob() const = 0;
    virtual bool setKnobAsAliasOfThis(const KnobIPtr& master, bool doAlias) = 0;

    /**
     * @brief Calls slaveTo with a value changed reason of eValueChangedReasonUserEdited.
     **/
    void onKnobSlavedTo(int dimension, const KnobIPtr& other, int otherDimension);


    /**
     * @brief Calls unSlave with a value changed reason of eValueChangedReasonNatronInternalEdited.
     **/
    void unSlave(int dimension, bool copyState);

    /**
     * @brief Returns a list of all the knobs whose value depends upon this knob.
     **/
    virtual void getListeners(ListenerDimsMap & listeners) const = 0;

    /**
     * @brief Calls unSlave with a value changed reason of eValueChangedReasonUserEdited.
     **/
    void onKnobUnSlaved(int dimension);

    /**
     * @brief Returns a valid pointer to a knob if the value at
     * the given dimension is slaved.
     **/
    virtual std::pair<int, KnobIPtr> getMaster(int dimension) const = 0;

    /**
     * @brief Returns true if the value at the given dimension is slave to another parameter
     **/
    virtual bool isSlave(int dimension) const = 0;

    /**
     * @brief Get the current animation level.
     **/
    virtual Natron::AnimationLevelEnum getAnimationLevel(int dimension) const = 0;

    /**
     * @brief Restores the default value
     **/
    virtual void resetToDefaultValue(int dimension) = 0;
    virtual void resetToDefaultValueWithoutSecretNessAndEnabledNess(int dimension) = 0;

    /**
     * @brief Must return true if this Lnob holds a POD (plain old data) type, i.e. int, bool, or double.
     **/
    virtual bool isTypePOD() const = 0;

    /**
     * @brief Must return true if the other knobs type can convert to this knob's type.
     **/
    virtual bool isTypeCompatible(const KnobIPtr & other) const = 0;
    std::shared_ptr<KnobPage> getTopLevelPage() const;
};


///Skins the API of KnobI by implementing most of the functions in a non templated manner.
struct KnobHelperPrivate;
class KnobHelper
    : public KnobI
{
    Q_DECLARE_TR_FUNCTIONS(KnobHelper)

    // friends
    friend class KnobHolder;

public:

    enum ValueChangedReturnCodeEnum
    {
        eValueChangedReturnCodeNoKeyframeAdded = 0,
        eValueChangedReturnCodeKeyframeModified,
        eValueChangedReturnCodeKeyframeAdded,
        eValueChangedReturnCodeNothingChanged,
    };

    /**
     * @brief Creates a new Knob that belongs to the given holder, with the given label.
     * The name of the knob will be equal to the label, you can change it by calling setName()
     * The dimension parameter indicates how many dimension the knob should have.
     * If declaredByPlugin is false then Natron will never call onKnobValueChanged on the holder.
     **/
    KnobHelper(KnobHolder*  holder,
               const std::string &label,
               int dimension = 1,
               bool declaredByPlugin = true);

    virtual ~KnobHelper();

    /**
     * @brief Runs read, which reads several dimensions of the knob, so that it sees none of them half set by another
     * thread, as a seqlock reader: a writer of several dimensions (KnobDimensionsChange_RAII, e.g. Knob<T>::setValues()
     * and the set() of a multi-dimension Python parameter; MultiDimensionWriteScope) marks its writes
     * (beginMultiDimensionWrite(), endMultiDimensionWrite()), and read runs again while another thread writes the knob or
     * the masters of its linked dimensions (and theirs), or if a write began or ended during it. A thread's own writes don't make it
     * wait, and a thread that holds the Python GIL releases it while it waits (the writer may need it), for the Python
     * getters as for the OpenFX ones: read may then run without the GIL, and must not use the Python API except through
     * a PythonGILLocker. read must read each dimension under its lock, as getValue() does; the values of expressions are
     * not covered.
     * The OpenFX parameters of 2 to 4 dimensions read their values this way: a render read the red of a new color and
     * the green and blue of the old one, set by a Python callback during the render.
     * Returns false if another thread was still writing after patience (e.g. a writer whose handler, called between two
     * of its writes, waits for this thread): read then ran once more, its values may come from two changes, and a
     * warning was logged (error log and stderr). No lock is held while read runs: it may read other knobs, and an
     * exception it throws goes through.
     **/
    bool readDimensionsAsOne( const std::function<void()>& read,
                              std::chrono::milliseconds patience = std::chrono::seconds(1) ) const;

    // For KnobDimensionsChange_RAII and MultiDimensionWriteScope: the writes of several dimensions of this thread (see
    // readDimensionsAsOne())
    void beginMultiDimensionWrite();
    void endMultiDimensionWrite();

    // Marks the writes of several dimensions of a knob made in its scope that no KnobDimensionsChange_RAII collects
    // (e.g. the queued values set when a render ends, a copy of all the values or curves), for readDimensionsAsOne().
    // Nothing in its scope may read the knob with readDimensionsAsOne() on the same thread, which doesn't see this mark
    // as its own: the read would wait for the whole patience. Nothing in it calls handlers; the signals it emits (the
    // animation level of a curve copy) go to slots that don't read the knob's values.
    class MultiDimensionWriteScope
    {
        KnobHelper* const _knob;

    public:
        explicit MultiDimensionWriteScope(KnobHelper* knob)
            : _knob(knob)
        {
            _knob->beginMultiDimensionWrite();
        }

        ~MultiDimensionWriteScope()
        {
            _knob->endMultiDimensionWrite();
        }

        MultiDimensionWriteScope(const MultiDimensionWriteScope&) = delete;
        MultiDimensionWriteScope& operator=(const MultiDimensionWriteScope&) = delete;
    };

private:
    virtual void deleteKnob() OVERRIDE FINAL;

public:

    struct KnobTLSData
    {
        int expressionRecursionLevel;

        KnobTLSData()
            : expressionRecursionLevel(0)
        {
        }
    };

    typedef std::shared_ptr<KnobTLSData> KnobDataTLSPtr;

    virtual void setKnobGuiPointer(const std::shared_ptr<KnobGuiI>& ptr) OVERRIDE FINAL;
    virtual std::shared_ptr<KnobGuiI> getKnobGuiPointer() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool getAllDimensionVisible() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    /**
     * @brief Returns the knob was created by a plugin or added automatically by Natron (e.g like mask knobs)
     **/
    virtual bool isDeclaredByPlugin() const OVERRIDE FINAL;
    virtual void setAsInstanceSpecific() OVERRIDE FINAL;
    virtual bool isInstanceSpecific() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setDynamicallyCreated() OVERRIDE FINAL;
    virtual bool isDynamicallyCreated() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setAsUserKnob(bool b) OVERRIDE FINAL;
    virtual bool isUserKnob() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    /**
     * @brief Set a shared ptr to the signal slot handler, that will live as long as the knob lives.
     * It is set by the factory, do not call it yourself.
     **/
    void setSignalSlotHandler(const std::shared_ptr<KnobSignalSlotHandler> & handler);

    virtual std::shared_ptr<KnobSignalSlotHandler> getSignalSlotHandler() const OVERRIDE FINAL WARN_UNUSED_RETURN
    {
        return _signalSlotHandler;
    }

    //////////////////////////////////////////////////////////////////////
    ///////////////////////////////////
    /////////////////////////////////// Implementation of KnobI
    //////////////////////////////////////////////////////////////////////

    ///Populates for each dimension: the enabled state, the curve and the animation level
    virtual void populate() OVERRIDE;
    virtual void beginChanges() OVERRIDE FINAL;
    virtual void endChanges() OVERRIDE FINAL;
    virtual void beginCurvesChanges() OVERRIDE;
    virtual bool endCurvesChanges() OVERRIDE;
    virtual void blockValueChanges() OVERRIDE FINAL;
    virtual void unblockValueChanges() OVERRIDE FINAL;
    virtual bool isValueChangesBlocked() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void blockListenersNotification() OVERRIDE FINAL;
    virtual void unblockListenersNotification() OVERRIDE FINAL;
    virtual bool isListenersNotificationBlocked() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool evaluateValueChange(int dimension, double time, ViewSpec view,  Natron::ValueChangedReasonEnum reason) OVERRIDE FINAL;
    virtual bool evaluateValueChanges(const std::set<int>& dimensions, double time, ViewSpec view, Natron::ValueChangedReasonEnum reason) OVERRIDE FINAL;

protected:
    // Returns true if the knobChanged handler was called
    bool evaluateValueChangeInternal(int dimension,
                                     double time,
                                     ViewSpec view,
                                     Natron::ValueChangedReasonEnum reason,
                                     Natron::ValueChangedReasonEnum originalReason);

private:
    friend class KnobDimensionsChange_RAII;

    // For KnobDimensionsChange_RAII, the recursion level of Knob<T>::setValue() (see there), which it holds up while
    // it reports the changes that it collected inside a setValue(): the handler runs at the level at which it ran
    // before they were collected. isInsideSetValue(): the level is not 0.
    virtual bool isInsideSetValue() const
    {
        return false;
    }

    virtual void addToSetValueRecursionLevel(int /*delta*/)
    {
    }

    // The value change of the dimensions (-1: all), after onInternalValueChanged(): one entry of the holder's
    // changes, or the refreshes themselves without a holder. Returns true if the knobChanged handler was called.
    // In a bracket of changes of the curves (beginCurvesChanges()) of the thread that opened it, the change is
    // reported when the outermost bracket ends.
    bool reportValueChange(const std::set<int>& dimensions,
                           double time,
                           ViewSpec view,
                           Natron::ValueChangedReasonEnum reason,
                           Natron::ValueChangedReasonEnum originalReason);

private:
    bool reportValueChangeNow(const std::set<int>& dimensions,
                              double time,
                              ViewSpec view,
                              Natron::ValueChangedReasonEnum reason,
                              Natron::ValueChangedReasonEnum originalReason);

    // collects a value change in a bracket of changes of the curves (see reportValueChange()): false if there is none
    bool collectCurvesChange(const std::set<int>& dimensions,
                             double time,
                             ViewSpec view,
                             Natron::ValueChangedReasonEnum reason,
                             Natron::ValueChangedReasonEnum originalReason);

protected:

    virtual void onInternalValueChanged(int /*dimension*/,
                                        double /*time*/,
                                        ViewSpec /*view*/)
    {
    }

public:


    virtual double random(double min, double max, double time, unsigned int seed = 0) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual double random(double min = 0., double max = 1.) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int randomInt(int min, int max, double time, unsigned int seed = 0) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int randomInt(int min, int max) const OVERRIDE FINAL WARN_UNUSED_RETURN;

protected:


    void randomSeed(double time, unsigned int seed) const;

#ifdef DEBUG
    //Helper to set breakpoints in templated code
    void debugHook();
#endif

private:


    virtual void removeAnimationWithReason(ViewSpec view, int dimension, Natron::ValueChangedReasonEnum reason) OVERRIDE FINAL;
    virtual void deleteValueAtTime(Natron::CurveChangeReason curveChangeReason, double time, ViewSpec view,  int dimension, bool copyCurveValueAtTimeToInternalValue) OVERRIDE FINAL;
    virtual void deleteValueAtTimeFromPlugin(double time, ViewSpec view, int dimension) OVERRIDE FINAL;
    virtual void removeAnimationFromPlugin(ViewSpec view, int dimension) OVERRIDE FINAL;
    // In an edit block of the plug-in, on the main thread, with a GUI: hands the deletion of the key at time, or of all
    // the keys of the dimension, to the GUI, which makes it a change of the block's undo command, and returns true
    bool appendKeyDeletionToEditBlock(double time, ViewSpec view, int dimension, bool allKeys);
    void deleteValueAtTimeWithReason(Natron::CurveChangeReason curveChangeReason, double time, ViewSpec view, int dimension,
                                     bool copyCurveValueAtTimeToInternalValue, Natron::ValueChangedReasonEnum reason);
    virtual void deleteValuesAtTime(Natron::CurveChangeReason curveChangeReason, const std::list<double>& times, ViewSpec view, int dimension, bool copyCurveValueAtTimeToInternalValue) OVERRIDE FINAL;

public:

    virtual void onKeyFrameRemoved(double time, ViewSpec view, int dimension, bool copyCurveValueAtTimeToInternalValue) OVERRIDE FINAL;
    virtual bool moveValueAtTime(Natron::CurveChangeReason reason, double time, ViewSpec view, int dimension, double dt, double dv, KeyFrame* newKey) OVERRIDE FINAL;
    virtual bool moveValuesAtTime(Natron::CurveChangeReason reason, ViewSpec view,  int dimension, double dt, double dv, std::vector<KeyFrame>* keyframes) OVERRIDE FINAL;

private:
    bool moveValueAtTimeInternal(bool useGuiCurve, double time, ViewSpec view, int dimension, double dt, double dv, KeyFrame* newKey);

public:


    virtual bool transformValueAtTime(Natron::CurveChangeReason curveChangeReason, double time, ViewSpec view, int dimension, const Transform::Matrix3x3& matrix, KeyFrame* newKey) OVERRIDE FINAL;
    virtual bool transformValuesAtTime(Natron::CurveChangeReason curveChangeReason, ViewSpec view,  int dimension, const Transform::Matrix3x3& matrix, std::vector<KeyFrame>* keyframes) OVERRIDE FINAL;

private:
    bool transformValueAtTimeInternal(bool useGuiCurve, double time, ViewSpec view, int dimension, const Transform::Matrix3x3& matrix, KeyFrame* newKey);

public:

    virtual void cloneCurve(ViewSpec view, int dimension, const Curve& curve) OVERRIDE FINAL;
    virtual bool setInterpolationAtTime(Natron::CurveChangeReason reason, ViewSpec view, int dimension, double time, Natron::KeyframeTypeEnum interpolation, KeyFrame* newKey) OVERRIDE FINAL;
    virtual bool moveDerivativesAtTime(Natron::CurveChangeReason reason, ViewSpec view, int dimension, double time, double left, double right)  OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool moveDerivativeAtTime(Natron::CurveChangeReason reason, ViewSpec view, int dimension, double time, double derivative, bool isLeft) OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void deleteAnimationBeforeTime(double time, ViewSpec view, int dimension, Natron::ValueChangedReasonEnum reason) OVERRIDE FINAL;
    virtual void deleteAnimationAfterTime(double time, ViewSpec view, int dimension, Natron::ValueChangedReasonEnum reason) OVERRIDE FINAL;

private:

    void deleteAnimationConditional(double time, ViewSpec view, int dimension, Natron::ValueChangedReasonEnum reason, bool before);

public:


    virtual bool getKeyFrameTime(ViewSpec view, int index, int dimension, double* time) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool getLastKeyFrameTime(ViewSpec view, int dimension, double* time) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool getFirstKeyFrameTime(ViewSpec view, int dimension, double* time) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int getKeyFramesCount(ViewSpec view, int dimension) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool getNearestKeyFrameTime(ViewSpec view, int dimension, double time, double* nearestTime) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int getKeyFrameIndex(ViewSpec view, int dimension, double time) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual std::shared_ptr<Curve> getCurve(ViewSpec view, int dimension, bool byPassMaster = false) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool isAnimated( int dimension, ViewSpec view = ViewSpec::current() ) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool hasAnimation() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool checkInvalidExpressions() OVERRIDE FINAL;
    virtual bool isExpressionValid(int dimension, std::string* error) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setExpressionInvalid(int dimension, bool valid, const std::string& error) OVERRIDE FINAL;

protected:

public:

    virtual void setExpressionInternal(int dimension, const std::string& expression, bool hasRetVariable, bool clearResults, bool failIfInvalid) OVERRIDE FINAL;
    virtual void replaceNodeNameInExpression(int dimension,
                                             const std::string& oldName,
                                             const std::string& newName) OVERRIDE FINAL;
    virtual void clearExpression(int dimension, bool clearResults) OVERRIDE FINAL;
    virtual std::string validateExpression(const std::string& expression, int dimension, bool hasRetVariable,
                                           std::string* resultAsString) OVERRIDE FINAL WARN_UNUSED_RETURN;

private:

    // validateExpression(), and with install, if the expression is valid, makes its function the one that the
    // dimension's expression calls (setExpressionInternal()). Without install, the expression is only checked: the
    // function of the expression that the dimension has stays (#2840). With install and evaluationError, an expression
    // whose function is defined but fails its trial evaluation (at the current frame) is installed all the same: the
    // error goes to *evaluationError, resultAsString is left as it is, and the function's script is returned.
    std::string validateExpressionInternal(const std::string& expression, int dimension, bool hasRetVariable,
                                           std::string* resultAsString, bool install,
                                           std::string* evaluationError = nullptr);

protected:

    template <typename T>
    static T pyObjectToType(PyObject* o);

    virtual void refreshListenersAfterValueChange(ViewSpec view, Natron::ValueChangedReasonEnum reason, int dimension) OVERRIDE FINAL;
    virtual void clearListenersExpressionsResults(int dimension) OVERRIDE FINAL;

public:

    virtual bool isExpressionUsingRetVariable(int dimension = 0) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool getExpressionDependencies(int dimension, std::list<std::pair<KnobIWPtr, int> >& dependencies) const OVERRIDE FINAL;
    virtual std::string getExpression(int dimension) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual const std::vector<std::shared_ptr<Curve>  > & getCurves() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setAnimationEnabled(bool val) OVERRIDE FINAL;
    virtual bool isAnimationEnabled() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setDefaultKeyFrameInterpolation(Natron::KeyframeTypeEnum interp) OVERRIDE FINAL;
    virtual bool getDefaultKeyFrameInterpolation(Natron::KeyframeTypeEnum* interp) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual std::string  getLabel() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    void setLabel(const std::string& label) OVERRIDE FINAL;
    void setLabel(const QString & label) { setLabel( label.toStdString() ); }

    virtual void setIconLabel(const std::string& iconFilePath, bool checked = false) OVERRIDE FINAL;
    virtual const std::string& getIconLabel(bool checked = false) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual KnobHolder* getHolder() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setHolder(KnobHolder* holder) OVERRIDE FINAL;
    virtual KnobHolder* getExpressionHolder() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual RotoDrawableItem* getExpressionItem() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool getExpressionItemScriptName(std::string* name) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool areExpressionsShownOnly() const OVERRIDE FINAL WARN_UNUSED_RETURN;

    /**
     * @brief Makes this knob, which has no holder, a parameter of the Roto shape or paint stroke item of context: its
     * expressions are evaluated in the context of the Roto node, whose effect is the knob's expression holder, with
     * thisNode the node and thisItem the item. Called before the knob is used by other threads (the item's
     * constructor, RotoDrawableItem::addKnob()). NULL (the item's destructor) makes it a knob without expressions
     * again: the render threads use the context only, never the item.
     **/
    void setExpressionItem(RotoDrawableItem* item, const RotoContextPtr& context);

    /**
     * @brief Releases the compiled functions of the expressions, which keep their text, as an invalid expression does:
     * setExpression() compiles them again. Those of a Roto item's parameter hold the item (thisItem, its argument), which
     * holds the knob: its node releases them when it removes the item or is destroyed, so that the item can be freed.
     **/
    void releaseExpressionFunctions();

    // Whether the expression of dimension has a compiled function (the one that an evaluation calls)
    bool hasExpressionFunction(int dimension) const WARN_UNUSED_RETURN;

    /// See KnobI::areExpressionsShownOnly(). Called once, when the knob is made (RotoContext::RotoContext()).
    void setExpressionsShownOnly(bool shownOnly);

    /// From now on, a clone (Knob::clone(), and slaveTo(), which clones the master) copies no expression: for a
    /// parameter of an internal node of a Roto item that follows a parameter of the item, whose expression is
    /// evaluated with the item (thisItem), which a copy compiled with the internal node would not know.
    void setClonesNoExpressions();

    /// The parameter of the selected Roto item whose expression this knob shows (areExpressionsShownOnly()), which gives
    /// its value, evaluated with the item; none on another thread than the main thread (the panel, a script), or if none
    /// is shown. With anyExpression, the parameter of the first selected item, whatever its expression: the one in whose
    /// context an expression set on this knob is validated (validateExpression()).
    KnobIPtr getExpressionShownFrom(bool anyExpression = false) const;
    virtual int getDimension() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setAddNewLine(bool newLine) OVERRIDE FINAL;
    virtual void setAddSeparator(bool addSep) OVERRIDE FINAL;
    virtual bool isNewLineActivated() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool isSeparatorActivated() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setSpacingBetweenItems(int spacing) OVERRIDE FINAL;
    virtual int getSpacingBetweenitems() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual std::string getInViewerContextLabel() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setInViewerContextLabel(const QString& label) OVERRIDE FINAL;
    virtual void setInViewerContextCanHaveShortcut(bool haveShortcut) OVERRIDE FINAL;
    virtual bool getInViewerContextHasShortcut() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setInViewerContextItemSpacing(int spacing) OVERRIDE FINAL;
    virtual int  getInViewerContextItemSpacing() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setInViewerContextAddSeparator(bool addSeparator) OVERRIDE FINAL;
    virtual bool  getInViewerContextAddSeparator() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setInViewerContextNewLineActivated(bool activated) OVERRIDE FINAL;
    virtual bool  getInViewerContextNewLineActivated() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setInViewerContextSecret(bool secret) OVERRIDE FINAL;
    virtual bool  getInViewerContextSecret() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setEnabled(int dimension, bool b) OVERRIDE FINAL;
    virtual void setDefaultEnabled(int dimension, bool b) OVERRIDE FINAL;
    virtual bool isEnabled(int dimension) const OVERRIDE FINAL;
    virtual bool isDefaultEnabled(int dimension) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setAllDimensionsEnabled(bool b) OVERRIDE FINAL;
    virtual void setDefaultAllDimensionsEnabled(bool b) OVERRIDE FINAL;
    virtual void setSecret(bool b) OVERRIDE FINAL;
    virtual void setSecretByDefault(bool b) OVERRIDE FINAL;
    virtual bool getIsSecret() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool getIsSecretRecursive() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool getDefaultIsSecret() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    // The plug-in has set the visible or enabled state of the parameter (an OpenFX plug-in, through its properties),
    // e.g. from the values of its parameters when its instance is created, which it doesn't do for the values that
    // a Python project sets: the project writes the state of such a parameter, also the default one
    // (exportKnobValues())
    void setStateSetByPlugin();
    bool isStateSetByPlugin() const WARN_UNUSED_RETURN;
    // The enabled state that the plug-in set (an OpenFX plug-in's kOfxParamPropEnabled), for every dimension. Natron
    // keeps it apart from the state it sets itself, so that the knob gets it back where Natron would otherwise enable
    // it or give it its default state: when a link to another knob is removed (Unlink, Declone; a link disables the
    // knob) and when the knob is reset to its default. Emits enabledChanged when the plug-in's state changes, even if
    // the knob's state doesn't (a linked knob stays disabled), so that the host can follow it (the premult warning of
    // Node::checkForPremultWarningAndCheckboxes()).
    void setEnabledByPlugin(bool b);
    // the enabled state that the plug-in set with setEnabledByPlugin(), or defaultValue if it never set one
    bool getEnabledByPlugin(bool defaultValue) const WARN_UNUSED_RETURN;
    virtual void setIsFrozen(bool frozen) OVERRIDE FINAL;
    virtual void setDirty(bool d) OVERRIDE FINAL;
    virtual void setName(const std::string & name, bool throwExceptions = false) OVERRIDE FINAL;
    virtual const std::string & getName() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual const std::string & getOriginalName() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setPythonName(const std::string & name) OVERRIDE FINAL;
    virtual const std::string & getPythonName() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setParentKnob(KnobIPtr knob) OVERRIDE FINAL;
    virtual void resetParent() OVERRIDE FINAL;
    virtual KnobIPtr getParentKnob() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int determineHierarchySize() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setEvaluateOnChange(bool b) OVERRIDE FINAL;
    virtual bool getEvaluateOnChange() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool getIsPersistent() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setIsPersistent(bool b) OVERRIDE FINAL;
    virtual void setCanUndo(bool val) OVERRIDE FINAL;
    virtual bool getCanUndo() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setIsMetadataSlave(bool slave) OVERRIDE FINAL;
    virtual bool getIsMetadataSlave() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setHintToolTip(const std::string & hint) OVERRIDE FINAL;
    void setHintToolTip(const QString & hint) { setHintToolTip( hint.toStdString() ); }

    //void setHintToolTip(const char* hint) { setHintToolTip(std::string(hint)); }
    virtual const std::string & getHintToolTip() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool isHintInMarkdown() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setHintIsMarkdown(bool b) OVERRIDE FINAL;
    virtual void setCustomInteract(const std::shared_ptr<OfxParamOverlayInteract> & interactDesc) OVERRIDE FINAL;
    virtual std::shared_ptr<OfxParamOverlayInteract> getCustomInteract() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void swapOpenGLBuffers() OVERRIDE FINAL;
    virtual void redraw() OVERRIDE FINAL;
    virtual void getViewportSize(double &width, double &height) const OVERRIDE FINAL;
    virtual void getPixelScale(double & xScale, double & yScale) const OVERRIDE FINAL;
#ifdef OFX_EXTENSIONS_NATRON
    virtual double getScreenPixelRatio() const OVERRIDE FINAL;
#endif
    virtual void getBackgroundColour(double &r, double &g, double &b) const OVERRIDE FINAL;
    virtual RectD getViewportRect() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void getCursorPosition(double& x, double& y) const OVERRIDE FINAL;
    virtual void saveOpenGLContext() OVERRIDE FINAL;
    virtual void restoreOpenGLContext() OVERRIDE FINAL;
    virtual void toWidgetCoordinates(double *x, double *y) const OVERRIDE FINAL;
    virtual void toCanonicalCoordinates(double *x, double *y) const OVERRIDE FINAL;
    virtual int getWidgetFontHeight() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual int getStringWidthForCurrentFont(const std::string& string) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setOfxParamHandle(void* ofxParamHandle) OVERRIDE FINAL;
    virtual void* getOfxParamHandle() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool isMastersPersistenceIgnored() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void copyAnimationToClipboard() const OVERRIDE FINAL;
    virtual double getCurrentTime() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual ViewIdx getCurrentView() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual std::string getDimensionName(int dimension) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void setDimensionName(int dim, const std::string & name) OVERRIDE FINAL;
    virtual bool hasModifications() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool hasModifications(int dimension) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool hasModificationsForSerialization() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual void checkAnimationLevel(ViewSpec view, int dimension) OVERRIDE FINAL;
    virtual KnobIPtr createDuplicateOnHolder(KnobHolder* otherHolder,
                                             const std::shared_ptr<KnobPage>& page,
                                             const std::shared_ptr<KnobGroup>& group,
                                             int indexInParent,
                                             bool makeAlias,
                                             const std::string& newScriptName,
                                             const std::string& newLabel,
                                             const std::string& newToolTip,
                                             bool refreshParams,
                                             bool isUserKnob) OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual KnobIPtr getAliasMaster() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual KnobIPtr getAliasedKnob() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool setKnobAsAliasOfThis(const KnobIPtr& master, bool doAlias) OVERRIDE FINAL;

private:


    virtual bool slaveToInternal(int dimension, const KnobIPtr &  other, int otherDimension, Natron::ValueChangedReasonEnum reason
                                 , bool ignoreMasterPersistence) OVERRIDE FINAL WARN_UNUSED_RETURN;

public:
    // Whether the default of this dimension is not the one the knob was created with, e.g. one an .ntp file
    // restored (see the Python project exporter, exportKnobValues())
    virtual bool hasDefaultValueChanged(int dimension) const = 0;

protected:

    // Throws std::invalid_argument("<function>(): Dimension out of range") unless 0 <= dimension < getDimension()
    void checkDimension(int dimension, const char* function) const;

    virtual bool setHasModifications(int dimension, bool value, bool lock) OVERRIDE FINAL;
    /**
     * @brief Protected so the implementation of unSlave can actually use this to reset the master pointer
     **/
    void resetMaster(int dimension);

    ///The return value must be Py_DECRREF
    /// The Python GIL must be held before calling this, so the the PyObject remains valid.
    bool executeExpression(double time, ViewIdx view, int dimension, PyObject** ret, std::string* error) const;

public:

    /// The return value must be Py_DECRREF
    /// The expression must put its result in the Python variable named "ret"
    /// The Python GIL must be held before calling this, so the the PyObject remains valid.
    static bool executeExpression(const std::string& expr, PyObject** ret, std::string* error);

    /**
     * @brief The number of nodes declared in the scopes of the expressions compiled since the start (see
     * KnobHelperPrivate::declarePythonVariables()), for the tests that check that an expression costs the same
     * whatever the number of nodes of its group.
     **/
    static unsigned long long getExpressionScopeNodesCount();

    virtual std::pair<int, KnobIPtr> getMaster(int dimension) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool isSlave(int dimension) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual Natron::AnimationLevelEnum getAnimationLevel(int dimension) const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool isTypeCompatible(const KnobIPtr & other) const OVERRIDE WARN_UNUSED_RETURN = 0;

    /**
     * @brief Adds a new listener to this knob. This is just a pure notification about the fact that the given knob
     * is listening to the values/keyframes of "this". It could be call addSlave but it will also be use for expressions.
     **/
    virtual void addListener(bool isFromExpr, int fromExprDimension, int thisDimension, const KnobIPtr& knob) OVERRIDE FINAL;
    virtual void removeListener(KnobI* listener, int listenerDimension) OVERRIDE FINAL;
    // The expressions of the listeners no longer depend on this knob, which goes for good (deleteKnob(),
    // Node::destroyNode(), the destruction of a Roto item or a track), as clearExpression() would do: a dependency
    // would outlive it. They keep their text.
    void removeDependenciesOfListeners();
    virtual void getAllExpressionDependenciesRecursive(std::set<NodePtr>& nodes) const OVERRIDE FINAL;
    virtual void getListeners(KnobI::ListenerDimsMap& listeners) const OVERRIDE FINAL;

    /**
     * @brief Whether a parameter that listens to this one (a link, an alias or an expression), directly or through
     * others, is one of a node that renders to disk (KnobHolder::isDiskRenderInProgress()): a value set on this one
     * would change it during the render. Such a value is held as those of that node until the render ends.
     **/
    bool isListenedToByDiskRender() const WARN_UNUSED_RETURN;

    /**
     * @brief The parameters whose values were held because of isListenedToByDiskRender(), and which no render to disk
     * listens to any more: their values are to be set now (EffectInstance::applyValuesQueuedDuringDiskRender()).
     **/
    static std::vector<KnobIPtr> takeKnobsHeldForDiskRender();

    /**
     * @brief Whether a value is held because of isListenedToByDiskRender(), for any render to disk.
     **/
    static bool hasKnobsHeldForDiskRender() WARN_UNUSED_RETURN;

    /**
     * @brief Counts the renders to disk in progress (EffectInstance::setDiskRenderInProgress()): while there is none,
     * isListenedToByDiskRender() is false at once, without walking the listeners.
     **/
    static void countDiskRender(bool started);

protected:
    // isListenedToByDiskRender(), and if so, remember this parameter for takeKnobsHeldForDiskRender()
    bool holdForDiskRender();

public:
    virtual void clearExpressionsResults(int /*dimension*/) OVERRIDE {}

    void incrementExpressionRecursionLevel() const;

    void decrementExpressionRecursionLevel() const;

    int getExpressionRecursionLevel() const;

    /// Whether this thread is evaluating the expression of a knob (any knob: an expression reads other knobs)
    static bool isEvaluatingExpression();

    class ExprRecursionLevel_RAII
    {
        const KnobHelper* _k;

    public:

        ExprRecursionLevel_RAII(const KnobHelper* k)
            : _k(k)
        {
            k->incrementExpressionRecursionLevel();
        }

        ~ExprRecursionLevel_RAII()
        {
            _k->decrementExpressionRecursionLevel();
        }
    };

protected:

    virtual void copyValuesFromCurve(int /*dim*/) {}


    virtual void handleSignalSlotsForAliasLink(const KnobIPtr& /*alias*/,
                                               bool /*connect*/)
    {
    }

    /**
     * @brief Called when you must copy any extra data you maintain from the other knob.
     * The other knob is guaranteed to be of the same type.
     **/
    virtual void cloneExtraData(KnobI* /*other*/,
                                int dimension = -1,
                                int otherDimension = -1)
    {
        Q_UNUSED(dimension);
        Q_UNUSED(otherDimension);
    }

    virtual bool cloneExtraDataAndCheckIfChanged(KnobI* /*other*/,
                                                 int dimension = -1,
                                                 int otherDimension = -1)
    {
        Q_UNUSED(dimension);
        Q_UNUSED(otherDimension);

        return false;
    }

    virtual void cloneExtraData(KnobI* /*other*/,
                                double /*offset*/,
                                const RangeD* /*range*/,
                                int dimension = -1,
                                int otherDimension = -1)
    {
        Q_UNUSED(dimension);
        Q_UNUSED(otherDimension);
    }

    // false when other only shows the expressions of a Roto item, and this is not such a parameter nor an item's
    bool takesExpressionsOf(const KnobI& other) const;
    void cloneExpressions(KnobI* other, int dimension = -1, int otherDimension = -1);
    bool cloneExpressionsAndCheckIfChanged(KnobI* other, int dimension = -1, int otherDimension = -1);

    virtual void cloneExpressionsResults(KnobI* /*other*/,
                                         int /*dimension = -1*/,
                                         int /*otherDimension = -1*/) {}

    void cloneOneCurve(KnobI* other, double offset, const RangeD* range, int dimension, int otherDimension);
    bool cloneOneCurveAndCheckIfChanged(KnobI* other, bool updateGui, int dimension, int otherDimension);

    void cloneCurves(KnobI* other, double offset, const RangeD* range, int dimension = -1, int otherDimension = -1);
    bool cloneCurvesAndCheckIfChanged(KnobI* other, bool updateGui, int dimension = -1, int otherDimension = -1);


    /**
     * @brief Called when a keyframe is removed.
     * Derived knobs can use it to refresh any data structure related to keyframes it may have.
     **/
    virtual void keyframeRemoved_virtual(int /*dimension*/,
                                         double /*time*/)
    {
    }

    /**
     * @brief Called when all keyframes are removed
     * Derived knobs can use it to refresh any data structure related to keyframes it may have.
     **/
    virtual void animationRemoved_virtual(int /*dimension*/)
    {
    }

    /**
     * @brief Called when a keyframe is set at time (setValueAtTime(), setKeyFrame()), whatever its value, also when
     * the set is queued (isSetValueCurrentlyPossible()).
     * Derived knobs can use it to refresh any data structure related to keyframes it may have.
     **/
    virtual void keyframeSet_virtual(int /*dimension*/,
                                     double /*time*/)
    {
    }

    /**
     * @brief Called when the keyframe at time oldTime is moved or transformed: it is now newKey.
     * Derived knobs can use it to refresh any data structure related to keyframes it may have.
     **/
    virtual void keyframeMoved_virtual(int /*dimension*/,
                                       double /*oldTime*/,
                                       const KeyFrame& /*newKey*/)
    {
    }

    /**
     * @brief Called when the keyframes of dimension were replaced by those of curve (cloneCurve(), e.g. an undo).
     * Derived knobs can use it to refresh any data structure related to keyframes it may have.
     **/
    virtual void keyframesCloned_virtual(int /*dimension*/,
                                         const Curve& /*curve*/)
    {
    }

    void cloneGuiCurvesIfNeeded(std::map<int, Natron::ValueChangedReasonEnum>& modifiedDimensions);

    // The GUI curve of dimension if it was edited during a render, which cloneGuiCurvesIfNeeded() copies to the internal
    // curve when the render ends; else null
    CurvePtr guiCurveEditedDuringRender(int dimension) const;

    void cloneInternalCurvesIfNeeded(std::map<int, Natron::ValueChangedReasonEnum>& modifiedDimensions);

    void setInternalCurveHasChanged(ViewSpec view, int dimension, bool changed);

    void guiCurveCloneInternalCurve(Natron::CurveChangeReason curveChangeReason, ViewSpec view, int dimension, Natron::ValueChangedReasonEnum reason);

    virtual std::shared_ptr<Curve> getGuiCurve(ViewSpec view, int dimension, bool byPassMaster = false) const OVERRIDE FINAL;

    void setGuiCurveHasChanged(ViewSpec view, int dimension, bool changed);
    bool hasGuiCurveChanged(ViewSpec view, int dimension) const;

    /**
     * @brief Whether an edit of the keyframes changes the GUI curve (during a render, or during a render to disk that
     * listens to this parameter: holdForDiskRender()) rather than the internal one.
     * Before an edit of the internal curve, the values queued during the last render are set when a set would set
     * them (setQueuedValuesBeforeKeyframeEdit(), as Knob<T>::setValue()): they are applied after the render, when the
     * main thread handles Node::dequeueActions(), and would otherwise be applied after the edit (#1955).
     **/
    bool useGuiCurveForKeyframeEdit();

    /**
     * @brief The same for Knob<T>::setKeyFrame() and onKeyFrameSet() (Set Key, a pasted key), which also use the GUI
     * curve of a knob without a holder.
     **/
    bool useGuiCurveForKeyFrameSet();

public:
    // public, as in KnobI
    virtual std::shared_ptr<Curve> getCurveForKeyFrameSet(ViewSpec view, int dimension) OVERRIDE FINAL;

protected:
    /**
     * @brief Sets the values queued during the last render (dequeueValuesSet()) before an edit of the internal curve,
     * when a set would set them: not during a render (a parameter without a GUI edits its internal curve then).
     **/
    void setQueuedValuesBeforeKeyframeEdit();

    /**
     * @brief Whether the curve that a keyframe edit changes (the GUI curve if useGuiCurve, see
     * useGuiCurveForKeyframeEdit(), else the internal one) is animated.
     **/
    bool isEditedCurveAnimated(bool useGuiCurve, ViewSpec view, int dimension) const;

    void clearExpressionsResultsIfNeeded(std::map<int, Natron::ValueChangedReasonEnum>& modifiedDimensions);

    /**
     * @brief The key of a cached expression result (#1578): the frame and view the expression is evaluated at, and
     * the frames and views at which get() without a frame reads the parameters: the holder's current time and view,
     * for the parameters of this node (during its render actions, the time and view of that action), and the time
     * and view of the render (the ParallelRenderArgs of this thread), for those of the other nodes, outside a render
     * the timeline's frame and view 0.
     * This covers the nodes that the render setup gives these render args, i.e. those the expressions are known to
     * depend on, while they are not in a render action of their own on this thread (another node of the tree read
     * while it renders at another time, e.g. FrameBlend upstream of a TimeOffset, is read at that time instead), and
     * not the nodes that an expression finds by itself (e.g. with app.getNode()), nor the deactivated nodes and those
     * of another project (Precomp), which get no render args and are read at the timeline's frame.
     **/
    struct ExpressionResultKey
    {
        double time = 0.;
        ViewIdx view;
        double holderTime = 0.;
        ViewIdx holderView;
        double renderTime = 0.;
        ViewIdx renderView;

        auto tied() const
        {
            return std::tie(time, view, holderTime, holderView, renderTime, renderView);
        }

        friend bool operator<(const ExpressionResultKey& a,
                              const ExpressionResultKey& b)
        {
            return a.tied() < b.tied();
        }

        friend bool operator==(const ExpressionResultKey& a,
                               const ExpressionResultKey& b)
        {
            return a.tied() == b.tied();
        }

        friend bool operator!=(const ExpressionResultKey& a,
                               const ExpressionResultKey& b)
        {
            return !(a == b);
        }
    };

    /**
     * @brief The key under which the result of the expression evaluated at time and view is cached, or nothing if it
     * must not be cached: if the holder is not a node (it cannot tell whether this thread is rendering), and, outside
     * a render, if time is not the timeline's frame (else the cache would grow with each frame the timeline is at,
     * times each frame drawn, e.g. by the curve editor).
     **/
    std::optional<ExpressionResultKey> getExpressionResultKey(double time, ViewIdx view) const WARN_UNUSED_RETURN;


    std::shared_ptr<KnobSignalSlotHandler> _signalSlotHandler;

private:

    void expressionChanged(int dimension);

    // getAllExpressionDependenciesRecursive(), following each parameter once: expressions may read each other in a cycle
    void getAllExpressionDependenciesRecursiveInternal(std::set<NodePtr>& nodes, std::set<const KnobHelper*>& visitedKnobs) const;

    std::unique_ptr<KnobHelperPrivate> _imp;
};

/**
 * @brief A Knob is a parameter, templated by a data type.
 * The template parameter is meant to be used with POD types or strings,
 * not complex classes or structures.
 **/
template <typename T>
class Knob
    : public KnobHelper
{
public:

    typedef T DataType;


    /*
       For each dimension, the results of the expressions, by frame and view evaluated and by the frames and views
       at which get() reads the parameters (see KnobHelper::ExpressionResultKey), so that we're able to get the same
       value again for the same render. They are not saved in the project.
     */
    typedef std::map<ExpressionResultKey, T> FrameValueMap;
    typedef std::vector<FrameValueMap> ExprResults;


    /**
     * @brief Make a knob for the given KnobHolder with the given label (the label displayed on
     * its interface) and with the given dimension. The dimension parameter is used for example for the
     * KnobColor which has 4 doubles (r,g,b,a), hence 4 dimensions.
     **/
    Knob(KnobHolder*  holder,
         const std::string & label,
         int dimension = 1,
         bool declaredByPlugin = true);

    virtual ~Knob();


    virtual void computeHasModifications() OVERRIDE FINAL;

protected:

    virtual bool computeValuesHaveModifications(int dimension,
                                                const T& value,
                                                const T& defaultValue) const;
    virtual bool hasModificationsVirtual(int /*dimension*/) const { return false; }

public:

    /**
     * @brief Get the current value of the knob for the given dimension.
     * If it is animated, it will return the value at the current time.
     **/
    T getValue(int dimension = 0, ViewSpec view = ViewSpec::current(), bool clampToMinMax = true) WARN_UNUSED_RETURN;


    /**
     * @brief Returns the value of the knob at the given time and for the given dimension.
     * If it is not animated, it will call getValue for that dimension and return the result.
     *
     * This function is overloaded by the KnobString which can have its custom interpolation
     * but this should be the only knob which should ever need to overload it.
     **/
    T getValueAtTime(double time, int dimension = 0, ViewSpec view = ViewSpec::current(), bool clampToMinMax = true, bool byPassMaster = false)  WARN_UNUSED_RETURN;

    virtual double getRawCurveValueAt(double time, ViewSpec view,  int dimension)  OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual double getValueAtWithExpression(double time, ViewSpec view, int dimension)  OVERRIDE FINAL WARN_UNUSED_RETURN;

private:


    virtual void unSlaveInternal(int dimension,
                                 Natron::ValueChangedReasonEnum reason,
                                 bool copyState) OVERRIDE FINAL;

public:


    /**
     * @brief Set the value of the knob at the given time and for the given dimension with the given reason.
     * @param newKey[out] The keyframe that was added if the return value is true.
     * @returns True if a keyframe was successfully added, false otherwise.
     **/
    ValueChangedReturnCodeEnum setValueAtTime(double time,
                                              const T & v,
                                              ViewSpec view,
                                              int dimension,
                                              Natron::ValueChangedReasonEnum reason,
                                              KeyFrame* newKey,
                                              bool hasChanged = false); //!< set to true if any previous dimension of the same knob have changed

    virtual bool setKeyFrame(const KeyFrame& key, ViewSpec view, int dimension, Natron::ValueChangedReasonEnum reason) OVERRIDE FINAL;

    /**
     * @brief Set the value of the knob in the given dimension with the given reason.
     * @param newKey If not NULL and the animation level of the knob is eAnimationLevelInterpolatedValue
     * then a new keyframe will be set at the current time.
     **/
    ValueChangedReturnCodeEnum setValue(const T & v,
                                        ViewSpec view,
                                        int dimension,
                                        Natron::ValueChangedReasonEnum reason,
                                        KeyFrame* newKey,
                                        bool hasChanged = false); //!< set to true if any previous dimension of the same knob have changed


    /**
     * @brief Calls setValue with a reason of eValueChangedReasonNatronInternalEdited.
     * @param turnOffAutoKeying If set to true, the underlying call to setValue will
     * not set a new keyframe.
     **/
    ValueChangedReturnCodeEnum setValue(const T & value,
                                        ViewSpec view = ViewSpec::all(),
                                        int dimension = 0,
                                        bool turnOffAutoKeying = false);

    void setValues(const T& value0,
                   const T& value1,
                   ViewSpec view,
                   Natron::ValueChangedReasonEnum reason);

    void setValues(const T& value0,
                   const T& value1,
                   ViewSpec view,
                   Natron::ValueChangedReasonEnum reason,
                   int dimensionOffset);

    void setValues(const T& value0,
                   const T& value1,
                   const T& value2,
                   ViewSpec view,
                   Natron::ValueChangedReasonEnum reason);

    void setValues(const T& value0,
                   const T& value1,
                   const T& value2,
                   ViewSpec view,
                   Natron::ValueChangedReasonEnum reason,
                   int dimensionOffset);


    void setValues(const T& value0,
                   const T& value1,
                   const T& value2,
                   const T& value3,
                   ViewSpec view,
                   Natron::ValueChangedReasonEnum reason);

    /**
     * @brief Calls setValue
     * @param reason Can either be eValueChangedReasonUserEdited or eValueChangedReasonNatronGuiEdited
     * @param newKey[out] The keyframe that was added if the return value is true.
     * @returns A status according to the operation that was made to the keyframe.
     * @see ValueChangedReturnCodeEnum
     **/
    ValueChangedReturnCodeEnum onValueChanged(const T & v,
                                              ViewSpec view,
                                              int dimension,
                                              Natron::ValueChangedReasonEnum reason,
                                              KeyFrame* newKey);

    /**
     * @brief Calls setValue with a reason of eValueChangedReasonPluginEdited.
     **/
    ValueChangedReturnCodeEnum setValueFromPlugin(const T & value,
                                                  ViewSpec view,
                                                  int dimension);


    /**
     * @brief Calls setValueAtTime with a reason of eValueChangedReasonNatronInternalEdited.
     **/
    void setValueAtTime(double time,
                        const T & v,
                        ViewSpec view,
                        int dimension);

    /**
     * @brief Calls setValueAtTime with a reason of eValueChangedReasonPluginEdited.
     **/
    void setValueAtTimeFromPlugin(double time,
                                  const T & v,
                                  ViewSpec view,
                                  int dimension);

    void setValuesAtTime(double time,
                         const T& value0,
                         const T& value1,
                         ViewSpec view,
                         Natron::ValueChangedReasonEnum reason);

    void setValuesAtTime(double time,
                         const T& value0,
                         const T& value1,
                         ViewSpec view,
                         Natron::ValueChangedReasonEnum reason,
                         int dimensionOffset);

    void setValuesAtTime(double time,
                         const T& value0,
                         const T& value1,
                         const T& value2,
                         ViewSpec view,
                         Natron::ValueChangedReasonEnum reason);

    void setValuesAtTime(double time,
                         const T& value0,
                         const T& value1,
                         const T& value2,
                         ViewSpec view,
                         Natron::ValueChangedReasonEnum reason,
                         int dimensionOffset);

    void setValuesAtTime(double time,
                         const T& value0,
                         const T& value1,
                         const T& value2,
                         const T& value3,
                         ViewSpec view,
                         Natron::ValueChangedReasonEnum reason);

    /**
     * @brief Unlike getValueAtTime this function doesn't interpolate the values.
     * Instead the true value of the keyframe at the given index will be returned.
     * @returns True if a keyframe was found at the given index and for the given dimension,
     * false otherwise.
     **/
    T getKeyFrameValueByIndex(ViewSpec view,
                              int dimension,
                              int index,
                              bool* ok) const WARN_UNUSED_RETURN;

    /**
     * @brief Same as getValueForEachDimension() but MT thread-safe.
     **/
    std::vector<T> getValueForEachDimension_mt_safe_vector() const WARN_UNUSED_RETURN;
    std::list<T> getValueForEachDimension_mt_safe() const WARN_UNUSED_RETURN;

    T getRawValue(int dimension) const WARN_UNUSED_RETURN;

    /**
     * @brief The value that getValue() returns once the sets queued during a render (setValue()) are set, on any
     * thread: the value of the last set queued for that dimension, if any, else getValue(), or, for an animated
     * dimension whose keys the render's edits all removed, its value without animation (getRawValue(), clamped). On the
     * main thread, getValue() reads the GUI value, which has the sets queued on the main thread but not those queued by
     * another thread (a Python callback, a plug-in's render, a save from another thread). A project save writes it, in
     * both formats, and computes from it the file paths that follow the project's folder
     * (NodeCollection::fixRelativeFilePaths(), fixPathName()): the render to disk of a node, or a node that a Viewer
     * renders, keeps their values queued while the save runs (#3143). Not for an animated dimension, nor one with an
     * expression or a link, whose value is that of getValue(), except the one whose keys the render's edits all removed
     * (getCurveWithQueuedKeys()).
     **/
    T getValueWithQueuedSets(int dimension) WARN_UNUSED_RETURN;

    /**
     * @brief The curve of the dimension (view 0, its own, not its master's) as it will be once the render that queued
     * keys on it ends: a copy with the keys queued by setValueAtTime() and setKeyFrame() during the render (on any
     * thread) and the edits of the GUI curve during the render (keys moved, removed, interpolations changed on the
     * main thread, cloneGuiCurvesIfNeeded()); the curve itself if there are none. A project save writes it, in both
     * formats.
     **/
    virtual CurvePtr getCurveWithQueuedKeys(int dimension) const OVERRIDE FINAL WARN_UNUSED_RETURN;

    /**
     * @brief Forgets the keys queued on the dimension at time (within NATRON_CURVE_X_SPACING_EPSILON) during a render
     * (those of getCurveWithQueuedKeys()), but not those on the GUI curve, which a deletion edits during a render: a key
     * deleted on the internal curve while the render runs (without a GUI, e.g. in NatronRenderer) doesn't come back
     * when it ends. A deleted key that was only queued was never applied: its deletion changes no value, and the
     * holder (the plug-in's instanceChanged) is not told of it.
     **/
    virtual void removeQueuedKeyFrames(int dimension, double time) OVERRIDE FINAL;

    /**
     * @brief Get Default values
     **/
    std::vector<T> getDefaultValues_mt_safe() const WARN_UNUSED_RETURN;
    T getDefaultValue(int dimension) const WARN_UNUSED_RETURN;

    bool isDefaultValueSet(int dimension) const WARN_UNUSED_RETURN;

    /**
     * @brief Set a default value and set the knob value to it for the particular dimension.
     **/
    void setDefaultValue(const T & v, int dimension = 0);
    void setDefaultValueWithoutApplying(const T& v, int dimension = 0);
    void setDefaultValuesWithoutApplying(const T& v1, const T& v2);
    void setDefaultValuesWithoutApplying(const T& v1, const T& v2, const T& v3);
    void setDefaultValuesWithoutApplying(const T& v1, const T& v2, const T& v3, const T& v4);


    //////////////////////////////////////////////////////////////////////
    ///////////////////////////////////
    /////////////////////////////////// Implementation of KnobI
    //////////////////////////////////////////////////////////////////////

    ///Populates for each dimension: the default value and the value member. The implementation MUST call
    /// the KnobHelper version.
    virtual void populate() OVERRIDE FINAL;

    /// You must implement it
    virtual const std::string & typeName() const OVERRIDE;

    /// You must implement it
    virtual bool canAnimate() const OVERRIDE;
    virtual bool isTypePOD() const OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool isTypeCompatible(const KnobIPtr & other) const OVERRIDE FINAL WARN_UNUSED_RETURN;

    ///Cannot be overloaded by KnobHelper as it requires setValueAtTime
    virtual bool onKeyFrameSet(double time, ViewSpec view, int dimension) OVERRIDE FINAL;
    virtual bool onKeyFrameSet(double time, ViewSpec view, const KeyFrame& key, int dimension) OVERRIDE FINAL;
    virtual KeyFrame keyFrameForSetKey(double time, ViewSpec view, int dimension) OVERRIDE FINAL;

    ///Cannot be overloaded by KnobHelper as it requires setValue
    virtual void onTimeChanged(bool isPlayback, double time) OVERRIDE FINAL;

    ///Cannot be overloaded by KnobHelper as it requires the value member
    virtual double getDerivativeAtTime(double time, ViewSpec view, int dimension = 0)  OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual double getIntegrateFromTimeToTime(double time1, double time2, ViewSpec view, int dimension = 0)  OVERRIDE FINAL WARN_UNUSED_RETURN;
    double getIntegrateFromTimeToTimeSimpson(double time1, double time2, ViewSpec view, int dimension = 0);

    ///Cannot be overloaded by KnobHelper as it requires setValue
    virtual void resetToDefaultValue(int dimension) OVERRIDE FINAL;
    virtual void resetToDefaultValueWithoutSecretNessAndEnabledNess(int dimension) OVERRIDE FINAL;
    virtual void clone(KnobI* other, int dimension = -1, int otherDimension = -1)  OVERRIDE FINAL;
    virtual void clone(KnobI* other, double offset, const RangeD* range, int dimension = -1, int otherDimension = -1) OVERRIDE FINAL;
    virtual void cloneAndUpdateGui(KnobI* other, int dimension = -1, int otherDimension = -1) OVERRIDE FINAL;
    virtual void cloneDefaultValues(KnobI* other) OVERRIDE FINAL;
    virtual bool cloneAndCheckIfChanged(KnobI* other, int dimension = -1, int otherDimension = -1) OVERRIDE FINAL WARN_UNUSED_RETURN;
    virtual bool dequeueValuesSet(bool disableEvaluation) OVERRIDE FINAL;
    virtual bool hasQueuedValues() const OVERRIDE FINAL
    {
        return getQueuedValuesCount() > 0;
    }

    ///MT-safe
    void setMinimum(const T& mini, int dimension = 0);
    void setMaximum(const T& maxi, int dimension = 0);
    void setDisplayMinimum(const T& mini, int dimension = 0);
    void setDisplayMaximum(const T& maxi, int dimension = 0);
    void setMinimumsAndMaximums(const std::vector<T> &minis, const std::vector<T> &maxis);
    void setDisplayMinimumsAndMaximums(const std::vector<T> &minis, const std::vector<T> &maxis);


    ///Not MT-SAFE, can only be called from main thread
    const std::vector<T> &getMinimums() const;
    const std::vector<T> &getMaximums() const;
    const std::vector<T> &getDisplayMinimums() const;
    const std::vector<T> &getDisplayMaximums() const;

    /// MT-SAFE
    T getMinimum(int dimension = 0) const;
    T getMaximum(int dimension = 0) const;
    T getDisplayMinimum(int dimension = 0) const;
    T getDisplayMaximum(int dimension = 0) const;

    void getExpressionResults(int dim,
                              FrameValueMap& map)
    {
        std::lock_guard<std::mutex> k(_exprResMutex);

        map = _exprRes[dim];
    }

    T getValueFromMasterAt(double time, ViewSpec view, int dimension, KnobI* master);
    T getValueFromMaster(ViewSpec view, int dimension, KnobI* master, bool clamp);

    bool getValueFromCurve(double time, ViewSpec view, int dimension, bool useGuiCurve, bool byPassMaster, bool clamp, T* ret);

protected:

    virtual void resetExtraToDefaultValue(int /*dimension*/) {}

    // called by a reset to the default (also the one of setDefaultValue()) after it has set the default value
    virtual void onDefaultValueRestored(int /*dimension*/) {}

public:

    // the number of values set while they can't be (during a render), which dequeueValuesSet() sets afterwards
    std::size_t getQueuedValuesCount() const;

protected:

    // called by dequeueValuesSet() after it has set and evaluated the queuedCount values that were queued
    virtual void onQueuedValuesDequeued(std::size_t /*queuedCount*/) {}

    // the GUI curve that gets the keys of the sets queued during a render (KnobImpl.h)
    CurvePtr guiCurveForQueuedKeys(ViewSpec view, int dimension) const;

private:

    virtual void copyValuesFromCurve(int dim) OVERRIDE FINAL;

public:
    virtual void dropKeyFramesIfNotAnimating() OVERRIDE FINAL;

private:

    virtual bool hasDefaultValueChanged(int dimension) const OVERRIDE FINAL;

    void initMinMax();

    // Adds the key of a set queued during a render (see isSetValueCurrentlyPossible()) to the GUI curve, on the main
    // thread; returns true if it did, and *added tells whether the GUI curve had no key at that time
    bool addQueuedKeyFrameToGuiCurve(const KeyFrame& key, ViewSpec view, int dimension, Natron::ValueChangedReasonEnum reason, bool* added);

    T clampToMinMax(const T& value, int dimension) const;

    void signalMinMaxChanged(const T& mini, const T& maxi, int dimension);
    void signalDisplayMinMaxChanged(const T& mini, const T& maxi, int dimension);

    template <typename OTHERTYPE>
    void copyValueForType(Knob<OTHERTYPE>* other, int dimension, int otherDimension);

    template <typename OTHERTYPE>
    bool copyValueForTypeAndCheckIfChanged(Knob<OTHERTYPE>* other, int dimension, int otherDimension);

    void cloneValues(KnobI* other, int dimension, int otherDimension);

    bool cloneValuesAndCheckIfChanged(KnobI* other, int dimension, int otherDimension);

    virtual void cloneExpressionsResults(KnobI* other, int dimension = -1, int otherDimension = -1) OVERRIDE FINAL;

    void valueToVariant(const T & v, Variant* vari);

    int get_SetValueRecursionLevel() const
    {
        std::lock_guard<std::recursive_mutex> l(_setValueRecursionLevelMutex);

        return _setValueRecursionLevel;
    }

    virtual bool isInsideSetValue() const OVERRIDE FINAL
    {
        return get_SetValueRecursionLevel() > 0;
    }

    virtual void addToSetValueRecursionLevel(int delta) OVERRIDE FINAL
    {
        std::lock_guard<std::recursive_mutex> l(_setValueRecursionLevelMutex);

        _setValueRecursionLevel += delta;
        assert(_setValueRecursionLevel >= 0);
    }

    void makeKeyFrame(Curve* curve, double time, ViewSpec view, const T& v, KeyFrame* key);

    virtual void clearExpressionsResults(int dimension) OVERRIDE FINAL
    {
        std::lock_guard<std::mutex> k(_exprResMutex);

        _exprRes[dimension].clear();
        ++_exprResGeneration;
    }


public:
    /// This static publicly-available function is useful to evaluate simple python expressions that evaluate to a double, int or string value.
    /// The expression must put its result in the Python variable named "ret"
    static bool evaluateExpression(const std::string& expr, T* ret, std::string* error);

private:

    bool evaluateExpression(double time, ViewIdx view, int dimension, T* ret, std::string* error);

    /*
     * @brief Same as evaluateExpression but expects it to return a PoD
     */
    bool evaluateExpression_pod(double time, ViewIdx view, int dimension, double* value, std::string* error);


    bool getValueFromExpression(double time, ViewIdx view, int dimension, bool clamp, T* ret);

    bool getValueFromExpression_pod(double time, ViewIdx view, int dimension, bool clamp, double* ret);

    struct CachedExpressionResult
    {
        std::optional<T> value; // the result cached under the key, if any
        unsigned int generation = 0; // if not, the generation of the cache, to pass to cacheExpressionResult()
    };

    CachedExpressionResult getCachedExpressionResult(int dimension, const ExpressionResultKey& key) const;

    /// Stores the result of the expression of dimension, evaluated at time and view under key, unless the cache was
    /// cleared since getCachedExpressionResult() returned generation (a parameter it reads changed meanwhile), or the
    /// key changed during the evaluation (e.g. the timeline moved during a playback).
    void cacheExpressionResult(int dimension, double time, ViewIdx view, const ExpressionResultKey& key, unsigned int generation, const T& value) const;

    //////////////////////////////////////////////////////////////////////
    /////////////////////////////////// End implementation of KnobI
    //////////////////////////////////////////////////////////////////////
public:
    /**
     * @brief While it exists, the values that the knob queues are those that a project load gives back
     * (queueLoadedValues() in Node.cpp): QueuedSetValue::isLoadedValue(). Main thread only.
     **/
    class LoadedValuesScope
    {
        Knob<T>* const _knob;

    public:
        explicit LoadedValuesScope(Knob<T>* knob)
            : _knob(knob)
        {
            _knob->_queueingLoadedValues = true;
        }

        ~LoadedValuesScope()
        {
            _knob->_queueingLoadedValues = false;
        }

        LoadedValuesScope(const LoadedValuesScope&) = delete;
        LoadedValuesScope& operator=(const LoadedValuesScope&) = delete;
    };

private:
    struct QueuedSetValuePrivate;
    class QueuedSetValue
    {
    public:
        QueuedSetValue(ViewSpec view,
                       int dimension,
                       const T& value,
                       const KeyFrame& key,
                       bool useKey,
                       Natron::ValueChangedReasonEnum reason,
                       bool valueChangesBlocked);

        virtual bool isSetValueAtTime() const { return false; }

        virtual ~QueuedSetValue();

        int dimension() const;

        ViewSpec view() const;

        const T& value() const;
        const KeyFrame& key() const;

        bool useKey() const;

        Natron::ValueChangedReasonEnum reason() const;

        bool valueChangesBlocked() const;

        // the holder was told of it already, or never will be (setValue() on the main thread):
        // dequeueValuesSet() evaluates it without telling the holder
        bool valueChangeTold() const;
        void setValueChangeTold();

        // the key is on the GUI curve too (addQueuedKeyFrameToGuiCurve())
        bool keyOnGuiCurve() const;
        void setKeyOnGuiCurve();

        // a value of a project load: set on the main thread while the project loads, by the load itself and
        // outside the plug-in actions that it judges (KnobHolder::ValueChangesRecorder, whose changes mark the
        // project, ProjectPrivate::restoreFromSerialization()), or given back by it (queueLoadedValues() in Node.cpp,
        // LoadedValuesScope): dequeued, it doesn't mark the project modified (dequeueValuesSet()). A value that a
        // render thread set during the load, or that a plug-in action under a recorder set, is not one.
        bool isLoadedValue() const;
        void setLoadedValue();

        // set in a KnobHolder::UnchangedValuesScope
        bool isUnchangedValue() const;
        void setUnchangedValue();

    private:
        std::unique_ptr<QueuedSetValuePrivate> _imp;
    };

    typedef std::shared_ptr<QueuedSetValue> QueuedSetValuePtr;

    class QueuedSetValueAtTime
        : public QueuedSetValue
    {
    public:
        QueuedSetValueAtTime(double time,
                             ViewSpec view,
                             int dimension,
                             const T& value,
                             const KeyFrame& key,
                             Natron::ValueChangedReasonEnum reason,
                             bool valueChangesBlocked)
            : QueuedSetValue(view, dimension, value, key, true, reason, valueChangesBlocked)
            , _time(time)
        {
        }

        virtual bool isSetValueAtTime() const { return true; }

        virtual ~QueuedSetValueAtTime() {}

        double time() const { return _time; };

    private:
        double _time;
    };

    typedef std::shared_ptr<QueuedSetValueAtTime> QueuedSetValueAtTimePtr;

    ///Here is all the stuff we couldn't get rid of the template parameter
    // The value mutexes are std::recursive_mutex (RecursiveMutex) rather than QRecursiveMutex: render threads
    // lock them on every getValue(), and the non-futex QMutex of Qt 5 (macOS) can lose a
    // wake-up on arm64 (#1451).
    // _valueMutex protects _values, _guiValues and _defaultValues. Lock order: _setValuesQueueMutex, then
    // _valueMutex, then a curve's _lock, then _exprResMutex. Never two knobs' _valueMutex at once
    // (copyValueForType() reads the other knob's values first), and never held while an expression is evaluated
    // (it takes the GIL, see getValueFromExpression())
    mutable RecursiveMutex _valueMutex;

    std::vector<T> _values, _guiValues;

    struct DefaultValue
    {
        T initialValue, value;
        bool defaultValueSet;
    };
    std::vector<DefaultValue> _defaultValues;
    // _exprRes and _exprResGeneration are protected by _exprResMutex, not _valueMutex: Curve calls
    // clearExpressionsResults() with its own lock held, and the knob calls into its curves with
    // _valueMutex held (e.g. dequeueValuesSet()), so taking _valueMutex there could deadlock (#1543).
    // _exprResMutex is a leaf lock: nothing else is locked or called while it is held.
    mutable std::mutex _exprResMutex;
    mutable ExprResults _exprRes;
    // Incremented whenever _exprRes is cleared or replaced: a result computed
    // from the values before that must not be stored (see getValueFromExpression())
    mutable unsigned int _exprResGeneration;

    //Only for double and int
    mutable QReadWriteLock _minMaxMutex; // protects the four vectors below; a leaf
    std::vector<T>  _minimums, _maximums, _displayMins, _displayMaxs;
    // protects _setValuesQueue (the values that setValue() queues while the holder renders, applied by
    // dequeueValuesSet()); taken before _valueMutex
    mutable RecursiveMutex _setValuesQueueMutex;

    std::list<std::shared_ptr<QueuedSetValue> > _setValuesQueue;
    bool _queueingLoadedValues = false; // (main thread only, LoadedValuesScope)

    ///this flag is to avoid recursive setValue calls
    mutable RecursiveMutex _setValueRecursionLevelMutex; // protects _setValueRecursionLevel; held only to change it

    int _setValueRecursionLevel;
};


typedef Knob<bool> KnobBoolBase;
typedef Knob<double> KnobDoubleBase;
typedef Knob<int> KnobIntBase;
typedef Knob<std::string> KnobStringBase;

typedef std::shared_ptr<KnobBoolBase> KnobBoolBasePtr;
typedef std::shared_ptr<KnobDoubleBase> KnobDoubleBasePtr;
typedef std::shared_ptr<KnobIntBase> KnobIntBasePtr;
typedef std::shared_ptr<KnobStringBase> KnobStringBasePtr;

typedef std::weak_ptr<KnobBoolBase> KnobBoolBaseWPtr;
typedef std::weak_ptr<KnobDoubleBase> KnobDoubleBaseWPtr;
typedef std::weak_ptr<KnobIntBase> KnobIntBaseWPtr;
typedef std::weak_ptr<KnobStringBase> KnobStringBaseWPtr;

/// The string of each keyframe of each dimension of a knob, by keyframe time, as projects save them ("KeyframeStrings"):
/// the strings of a String knob (AnimatingKnobStringHelper::saveAnimation()), the option IDs of a choice
/// (KnobChoice::getKeyframeOptionIDs())
typedef std::vector<std::map<double, std::string> > KeyframeStrings;

class AnimatingKnobStringHelper
    : public KnobStringBase
{
public:

    AnimatingKnobStringHelper(KnobHolder* holder,
                              const std::string &label,
                              int dimension,
                              bool declaredByPlugin = true);

    virtual ~AnimatingKnobStringHelper();

    /**
     * @brief Returns in returnValue the value of a keyframe holding the string v.
     * See StringAnimationManager: the value only depends on v.
     **/
    void stringToKeyFrameValue(double time, ViewSpec view, const std::string & v, double* returnValue);

    //for integration of openfx custom params
    typedef OfxStatus (*customParamInterpolationV1Entry_t)(const void*            handleRaw,
                                                           OfxPropertySetHandle inArgsRaw,
                                                           OfxPropertySetHandle outArgsRaw);

    /**
     * @brief Set the strings of the keyframes from the strings saved by saveAnimation().
     * The curves must already be loaded: their keyframe values are replaced by the values of the strings saved at
     * the same times.
     **/
    void loadAnimation(const KeyframeStrings& keyframes);

    /**
     * @brief loadAnimation() from the strings of the first dimension that projects older than
     * KNOB_SERIALIZATION_NATRON26 saved, by time truncated to an integer ("StringsAnimation").
     **/
    void loadLegacyAnimation(const std::map<int, std::string> & keyframes);

    /**
     * @brief Returns the string of each keyframe of each dimension, by time; empty if no dimension is animated.
     **/
    void saveAnimation(KeyframeStrings* keyframes) const;

    /**
     * @brief Returns in curve a copy of the curve of the given dimension in which the value of each keyframe is
     * its index, as saved in projects. See saveAnimation().
     **/
    void getCurveForSerialization(int dimension, Curve* curve) const;

    void setCustomInterpolation(customParamInterpolationV1Entry_t func, void* ofxParamSetHandle);

    /**
     * @brief Returns in returnValue the string held by a keyframe value, or false if the value does not hold a string.
     **/
    bool stringFromKeyFrameValue(double value, std::string* returnValue) const;

    /**
     * @brief Returns in ret the string of the given curve of this knob at the given time, or false if the curve
     * has no keyframe.
     **/
    bool getStringFromCurve(const Curve& curve, double time, std::string* ret) const;

private:
    std::unique_ptr<StringAnimationManager> _animation;
};


/**
 * @brief A Knob holder is a class that stores Knobs and interact with them in some way.
 * It serves 2 purpose:
 * 1) It is a "factory" for knobs: it creates and destroys them.
 * 2) It calls a set of begin/end valueChanged whenever a knob value changed. It also
 * calls evaluate() which should then trigger an evaluation of the freshly changed value
 * (i.e force a new render).
 **/
class KnobHolder
    : public QObject
{
    GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
    GCC_DIAG_SUGGEST_OVERRIDE_ON

    friend class RecursionLevelRAII;
    struct KnobHolderPrivate;
    std::unique_ptr<KnobHolderPrivate> _imp;

public:

    enum MultipleParamsEditEnum
    {
        eMultipleParamsEditOff = 0, //< The knob should not use multiple edits command
        eMultipleParamsEditOnCreateNewCommand, //< The knob should use multiple edits command and create a new one that will not merge with others
        eMultipleParamsEditOn //< The knob should use multiple edits command and merge it with priors command (if any)
    };

    /**
     *@brief A holder is a class managing a bunch of knobs and interacting with an appInstance.
     * When appInstance is NULL the holder will be considered "application global" in which case
     * the knob holder will interact directly with the AppManager singleton.
     **/
    KnobHolder(const AppInstancePtr& appInstance);

    KnobHolder(const KnobHolder& other);

    virtual ~KnobHolder();

    void setPanelPointer(DockablePanelI* gui);

    void discardPanelPointer();

    /**
     * @brief Wipe all user-knobs GUI and re-create it to synchronize it to the current internal state.
     * This may only be called on the main-thread. This is an expensive operation.
     **/
    void recreateUserKnobs(bool keepCurPageIndex);

    /**
     * @brief Wipe all knobs GUI and re-create it to synchronize it to the current internal state.
     * This may only be called on the main-thread. This is an expensive operation.
     **/
    void recreateKnobs(bool keepCurPageIndex);

    /**
     * @brief Dynamically removes a knob. Can only be called on the main-thread.
     * @param knob The knob to remove
     * @param alsoDeleteGui If true, then the knob gui will be removed before returning from this function
     * In case of removing multiple knobs, it may be more efficient to set alsoDeleteGui to false and to call
     * recreateKnobs() when finished
     **/
    void deleteKnob(KnobI* knob, bool alsoDeleteGui);

    //To re-arrange user knobs only, does nothing if knob->isUserKnob() returns false
    bool moveKnobOneStepUp(KnobI* knob);
    bool moveKnobOneStepDown(KnobI* knob);


    template<typename K>
    std::shared_ptr<K> createKnob(const std::string &label, int dimension = 1) const WARN_UNUSED_RETURN;
    AppInstancePtr getApp() const WARN_UNUSED_RETURN;
    KnobIPtr getKnobByName(const std::string & name) const WARN_UNUSED_RETURN;
    // the knob that Python names name (KnobI::getPythonName()): getKnobByName(name), else the knob whose OFX script name
    // is name
    KnobIPtr getKnobByPythonName(const std::string & name) const WARN_UNUSED_RETURN;
    KnobIPtr getOtherKnobByName(const std::string & name, const KnobI* caller) const WARN_UNUSED_RETURN;

    template <typename TYPE>
    std::shared_ptr<TYPE> getKnobByNameAndType(const std::string & name) const
    {
        // the first knob of that name (getKnobByName(), which finds it without a pass over the knobs), if a TYPE
        return std::dynamic_pointer_cast<TYPE>( getKnobByName(name) );
    }

    const std::vector<KnobIPtr> & getKnobs() const WARN_UNUSED_RETURN;
    std::vector<KnobIPtr>  getKnobs_mt_safe() const WARN_UNUSED_RETURN;
    // The number of knobs that getKnobs_mt_safe() copied, in all the holders, since the start of the process
    // (thread-safe): the tests check with it that an edit of a parameter doesn't copy all the knobs of its holder
    static unsigned long long knobsCopied();
    // The parametric knobs of the holder, and its knobs with a custom interact (KnobI::getCustomInteract()), in their
    // order; found again only after the knobs or an interact changed (getKnobsWithCustomInteract(): main thread)
    std::vector<KnobParametricPtr> getParametricKnobs() const WARN_UNUSED_RETURN;
    KnobsVec getKnobsWithCustomInteract() const WARN_UNUSED_RETURN;
    // A knob of the holder got a custom interact (KnobHelper::setCustomInteract() tells the knob's holder; the effect
    // that creates the interact tells itself, if it lists the knob without holding it). The list may keep a knob whose
    // interact was removed: its interact is read each time.
    void onKnobCustomInteractChanged();

    void refreshAfterTimeChange(bool isPlayback, double time);

    /**
     * @brief Same as refreshAfterTimeChange but refreshes only the knobs
     * whose function evaluateValueChangeOnTimeChange() return true so that
     * after a playback their state is correct
     **/
    void refreshAfterTimeChangeOnlyKnobsWithTimeEvaluation(double time);

    void setIsInitializingKnobs(bool b);
    bool isInitializingKnobs() const;

    void addKnobToViewerUI(const KnobIPtr& knob);
    bool isInViewerUIKnob(const KnobIPtr& knob) const;
    KnobsVec getViewerUIKnobs() const;

protected:

    virtual void refreshExtraStateAfterTimeChanged(bool /*isPlayback*/,
                                                   double /*time*/) {}

public:

    void refreshInstanceSpecificKnobsOnly(bool isPlayback, double time);
    KnobHolder::MultipleParamsEditEnum getMultipleParamsEditLevel() const;

    /**
     * @brief Start (eMultipleParamsEditOnCreateNewCommand) or end (eMultipleParamsEditOff) a block of changes that are
     * one undo command, e.g. paramEditBegin()/paramEditEnd() of an OpenFX effect. Blocks may be nested: the
     * outermost one is the undo command, and label, if not empty, is attached to the text of its undo command.
     **/
    void setMultipleParamsEditLevel(KnobHolder::MultipleParamsEditEnum level, const std::string& label = std::string());

    /**
     * @brief The label attached to the text of the undo command of the block of changes in progress, or empty.
     **/
    std::string getMultipleParamsEditLabel() const;

    /**
     * @brief Returns the level of the block of changes in progress, and if it is eMultipleParamsEditOnCreateNewCommand,
     * sets it to eMultipleParamsEditOn, atomically: the caller makes the first change of the block, which creates its
     * undo command.
     **/
    KnobHolder::MultipleParamsEditEnum takeMultipleParamsEditCreateNewCommand();

    virtual bool isProject() const
    {
        return false;
    }

    /**
     * @brief If false, all knobs within this container cannot animate
     **/
    virtual bool canKnobsAnimate() const
    {
        return true;
    }

    /**
     * @brief Restore all knobs to their default values
     **/
    void restoreDefaultValues();

    /**
     * @brief Reset the given knobs (of this holder) to their default values, in all their dimensions if dimension is -1,
     * then call the knob changed handler once per knob, in one group of value changes (Restore Defaults).
     **/
    void resetKnobsToDefaultValues(const std::list<KnobIPtr>& knobs, int dimension, double time);

    /**
     * @brief Call the knob changed handler of each of the given knobs (of this holder), once per knob, with reason, in
     * one group of value changes: an OpenFX effect gets one kOfxActionBeginInstanceChanged/kOfxActionEndInstanceChanged
     * pair around their kOfxActionInstanceChanged actions. For knobs that got their values without it, e.g. from
     * cloneAndUpdateGui(). If refreshListeners, the listeners of each knob (slaves, expressions) are refreshed too, for
     * dimension (-1: all).
     **/
    void callKnobsChangedHandlers(const std::list<KnobIPtr>& knobs, Natron::ValueChangedReasonEnum reason, double time,
                                  bool refreshListeners, int dimension = -1);
    virtual void aboutToRestoreDefaultValues()
    {
    }

    /**
     * @brief When frozen is true all the knobs of this effect read-only so the user can't interact with it.
     **/
    void setKnobsFrozen(bool frozen);

    bool areKnobsFrozen() const;

    /**
     * @brief Makes all output nodes connected downstream to this node abort any rendering.
     * Should be called prior to changing the state of the user interface that could impact the
     * final image.
     **/
    virtual void abortAnyEvaluation(bool keepOldestRender = true) { Q_UNUSED(keepOldestRender); }

    /**
     * @brief Like abortAnyEvaluation(), for a change of a value of this holder: the renders to disk (Write nodes) go on,
     * and their frames that start after the change use the new value, as with an animated parameter. A change of the
     * graph (a connection, a deactivated node) still aborts them, with abortAnyEvaluation().
     **/
    virtual void abortAnyEvaluationForValueChange() {}

    /**
     * @brief Dequeues all values set in the queues for all knobs
     **/
    bool dequeueValuesSet();

    bool isDequeueingValuesSet() const;

    /**
     * @brief While it exists, the changes of the knob that this thread makes leave the project as it was: values that a
     * render queued (Knob<T>::dequeueValuesSet()), or the project's folder and the file paths relative to it, which a
     * save changes (ProjectPrivate::autoSetProjectDirectory()). They are evaluated (the plug-in is told, the node hash
     * changes) but don't mark the project modified (endChanges()), also when they are handled later: made on another
     * thread than the main one, or queued during a render. The changes of the other knobs, e.g. those that the plug-in
     * or a Python callback makes in response, still do.
     **/
    class UnchangedValuesScope
    {
    public:
        explicit UnchangedValuesScope(const KnobI* knob);
        ~UnchangedValuesScope();

        // whether this thread is in such a scope of the knob
        static bool contains(const KnobI* knob);

        UnchangedValuesScope(const UnchangedValuesScope&) = delete;
        UnchangedValuesScope& operator=(const UnchangedValuesScope&) = delete;
    };

    /**
     * @brief Returns true if at least a parameter is animated
     **/
    bool getHasAnimation() const;

    /**
     * @brief Set the hasAnimation flag
     **/
    void setHasAnimation(bool hasAnimation);

    /**
     * @brief Auto-compute the animation flag by checking the animation state of all curves of all parameters held
     **/
    void updateHasAnimation();

    //////////////////////////////////////////////////////////////////////////////////////////
    std::shared_ptr<KnobPage> getOrCreateUserPageKnob();
    std::shared_ptr<KnobPage> getUserPageKnob() const;

    /**
     * @brief These functions below are dynamic in a sense that they can be called at any time (on the main-thread)
     * to create knobs on the fly. Their gui will be properly created. In order to notify the GUI that new parameters were
     * created, you must call refreshKnobs() that will re-scan for new parameters
     **/
    std::shared_ptr<KnobInt> createIntKnob(const std::string& name, const std::string& label, int dimension, bool userKnob = true);
    std::shared_ptr<KnobDouble> createDoubleKnob(const std::string& name, const std::string& label, int dimension, bool userKnob = true);
    std::shared_ptr<KnobColor> createColorKnob(const std::string& name, const std::string& label, int dimension, bool userKnob = true);
    std::shared_ptr<KnobBool> createBoolKnob(const std::string& name, const std::string& label, bool userKnob = true);
    /// dimension: 1, or 2 for a copy of an OpenFX view pair (OfxViewPairInstance), a menu per dimension
    std::shared_ptr<KnobChoice> createChoiceKnob(const std::string& name, const std::string& label, bool userKnob = true, int dimension = 1);
    std::shared_ptr<KnobButton> createButtonKnob(const std::string& name, const std::string& label, bool userKnob = true);
    std::shared_ptr<KnobSeparator> createSeparatorKnob(const std::string& name, const std::string& label, bool userKnob = true);

    //Type corresponds to the Type enum defined in StringParamBase in Parameter.h
    std::shared_ptr<KnobString> createStringKnob(const std::string& name, const std::string& label, bool userKnob = true);
    std::shared_ptr<KnobFile> createFileKnob(const std::string& name, const std::string& label, bool userKnob = true);
    std::shared_ptr<KnobOutputFile> createOuptutFileKnob(const std::string& name, const std::string& label, bool userKnob = true);
    std::shared_ptr<KnobPath> createPathKnob(const std::string& name, const std::string& label, bool userKnob = true);
    std::shared_ptr<KnobPage> createPageKnob(const std::string& name, const std::string& label, bool userKnob = true);
    std::shared_ptr<KnobGroup> createGroupKnob(const std::string& name, const std::string& label, bool userKnob = true);
    std::shared_ptr<KnobParametric> createParametricKnob(const std::string& name, const std::string& label, int nbCurves, bool userKnob = true);
    virtual bool isDoingInteractAction() const { return false; }

    bool isEvaluationBlocked() const;

    void appendValueChange(const KnobIPtr& knob,
                           int dimension,
                           bool refreshGui,
                           double time,
                           ViewSpec view,
                           Natron::ValueChangedReasonEnum originalReason,
                           Natron::ValueChangedReasonEnum reason);

    /**
     * @brief The holders whose knob values changed while a ValueChangesRecorder existed.
     **/
    struct ValueChanges
    {
        // a knob that affects the render or the metadata changed (KnobI::getEvaluateOnChange(),
        // KnobI::getIsMetadataSlave(), as in endChanges()): the node needs a new age and its metadata refreshed
        std::set<KnobHolder*> significant;
        // a saved knob changed (KnobI::getIsPersistent()): the values are not the ones of the project file
        std::set<KnobHolder*> persistent;
        // a saved knob that is animated got a static value only (no keyframe is set while a project is loading,
        // see Knob<T>::setValue()): the effective value did not change, and the write is lost
        std::set<KnobHolder*> animatedNotSet;

        // adds the holders of other (e.g. the changes of a recording nested in this one: recordings don't forward)
        void merge(const ValueChanges& other)
        {
            significant.insert( other.significant.begin(), other.significant.end() );
            persistent.insert( other.persistent.begin(), other.persistent.end() );
            animatedNotSet.insert( other.animatedNotSet.begin(), other.animatedNotSet.end() );
        }
    };

    /**
     * @brief While an object of this class exists, the holders whose knob values change on this thread
     * (appendValueChange()) are added to the given ValueChanges. This includes the knobs that follow them
     * through links and expressions, and the changes made while a project is loading, whose knob changed handlers
     * are not called. NULL stops the recording until the object is destroyed, e.g. for a write that does not change
     * the effective value of a knob. Objects nest.
     **/
    class ValueChangesRecorder
    {
        ValueChanges* _previous;

    public:
        explicit ValueChangesRecorder(ValueChanges* changes);
        ~ValueChangesRecorder();

        // the ValueChanges recorded on this thread, or NULL
        static ValueChanges* current();
    };

    bool isSetValueCurrentlyPossible() const;

    // Whether a change of knob, set on the main thread while its value is held (isSetValueCurrentlyPossible()), is told
    // to this holder when the value is set (Knob<T>::dequeueValuesSet()), rather than at once with the value still held:
    // e.g. the file of a Write node during its render to disk, whose change replaces its encoder (WriteNode)
    virtual bool tellsHeldChangeAtRenderEnd(const KnobI* /*knob*/) const
    {
        return false;
    }

    // Whether this holder (an effect) renders to disk (EffectInstance::setDiskRenderInProgress())
    virtual bool isDiskRenderInProgress() const
    {
        return false;
    }

    void getAllExpressionDependenciesRecursive(std::set<NodePtr>& nodes) const;

    // Called by a parameter of this holder each time it gets an expression that reads another parameter, or a
    // master (only the first call matters): until then getAllExpressionDependenciesRecursive() has nothing to look at.
    void onKnobMayReadOtherParameters();

    /**
     * @brief The number of holders whose parameters getAllExpressionDependenciesRecursive() went through, and of
     * parameters whose expression dependencies and masters it read, since the program started: the cost of the
     * expression dependencies in the render args set-up, for the tests (#2224). A diagnostic only, which no logic may
     * depend on.
     **/
    static unsigned long long getExpressionDependenciesHoldersWalkedCount();
    static unsigned long long getExpressionDependenciesKnobsWalkedCount();


protected:

    //////////////////////////////////////////////////////////////////////////////////////////

    /**
     * @brief Can be overridden to prevent values to be set directly.
     * Instead the setValue/setValueAtTime actions are queued up
     * They will be dequeued when dequeueValuesSet will be called.
     **/
    virtual bool canSetValue() const { return true; }


    /**
     * @brief Equivalent to assert(actionsRecursionLevel == 0).
     * In release mode an exception is thrown instead.
     * This should be called in all actions except in the following recursive actions...
     *
     * kOfxActionBeginInstanceChanged
     * kOfxActionInstanceChanged
     * kOfxActionEndInstanceChanged
     * kOfxImageEffectActionGetClipPreferences
     * kOfxInteractActionDraw
     *
     * We also allow recursion in some other actions such as getRegionOfDefinition or isIdentity
     **/
    virtual void assertActionIsNotRecursive() const {}

    /**
     * @brief Should be called in the beginning of an action.
     * Right after assertActionIsNotRecursive() for non recursive actions.
     **/
    virtual void incrementRecursionLevel() {}

    /**
     * @brief Should be called at the end of an action.
     **/
    virtual void decrementRecursionLevel() {}

public:

    virtual int getRecursionLevel() const { return 0; }


    /**
     * @brief Use this to bracket setValue() calls: the evaluate() (clip preferences, render) of their changes runs once,
     * when the outermost endChanges() is called. It does not group the knobChanged handler calls (instanceChanged):
     * each setValue() opens and closes its own bracket, whose endChanges() calls them. To report the dimensions of one
     * knob as one change, use KnobI::evaluateValueChanges() or KnobDimensionsChange_RAII.
     **/
    void beginChanges();

    // The outermost endChanges() refreshes the metadata, as after a change of a knob that is a metadata slave, for a
    // change evaluated with its value changes blocked because the holder was told of it already
    // (Knob<T>::dequeueValuesSet())
    void requestMetadataRefresh();

    // Returns true if at least 1 knob changed handler was called. On another thread than the main one, it closes the
    // bracket there and posts the changes it collected to the main thread, where the knob changed handlers (an OpenFX
    // effect's kOfxActionInstanceChanged, a main-thread action) and the evaluate() must run, and returns true (#2698).
    bool endChanges(bool discardRendering = false);

    /**
     * @brief Handles now, on the main thread, the changes that endChanges() posted to it from other threads, and the
     * calls that postToMainThread() posted. The event loop handles them; a main thread that waits for something
     * without running its event loop, such as a blocking render (AppInstance::startWritersRendering()), calls this
     * while it waits.
     **/
    static void handleChangesPostedToMainThread();

    /**
     * @brief Runs call on the main thread, after the events posted to it before, as an event that
     * handleChangesPostedToMainThread() handles too: a blocking render runs it while it waits. Dropped with the holder.
     **/
    void postToMainThread(const std::function<void()>& call);


    /**
     * @brief The virtual portion of notifyProjectBeginValuesChanged(). This is called by the project
     * You should NEVER CALL THIS YOURSELF as it would break the bracketing system.
     * You can overload this to prepare yourself to a lot of value changes.
     **/
    void beginKnobsValuesChanged_public(Natron::ValueChangedReasonEnum reason);

    /**
     * @brief The virtual portion of notifyProjectEndKnobsValuesChanged(). This is called by the project
     * You should NEVER CALL THIS YOURSELF as it would break the bracketing system.
     * You can overload this to finish a serie of value changes, thus limiting the amount of changes to do.
     **/
    void endKnobsValuesChanged_public(Natron::ValueChangedReasonEnum reason);


    /**
     * @brief The virtual portion of notifyProjectEvaluationRequested(). This is called by the project
     * You should NEVER CALL THIS YOURSELF as it would break the bracketing system.
     * You can overload this to do things when a value is changed. Bear in mind that you can compress
     * the change by using the begin/end[ValueChanges] to optimize the changes.
     **/
    virtual bool onKnobValueChanged_public(KnobI* k, Natron::ValueChangedReasonEnum reason, double time, ViewSpec view,
                                           bool originatedFromMainThread);

protected:

    /**
     * @brief A callback that a walk of the listeners runs (onKnobValueChanged_public() and its overrides,
     * endKnobsValuesChanged_public()) starts a walk of its own, on a new path, until the end of the scope: a value that it
     * sets on a knob of the walk's path is passed on in full (KnobHelper::refreshListenersAfterValueChange()).
     **/
    class NewListenerPath
    {
    public:
        NewListenerPath();
        ~NewListenerPath();
        NewListenerPath(const NewListenerPath&) = delete;
        NewListenerPath& operator=(const NewListenerPath&) = delete;

    private:
        std::vector<std::pair<const KnobHelper*, int> > _saved;
    };

public:


    /**
     * @brief To be called after each function that modifies actionsRecursionLevel that is not
     * onKnobChanged or begin/endKnobValueChange.
     * If actionsRecursionLevel drops to 1 and there was some evaluate requested, it
     * will call evaluate_public
     **/
    void checkIfRenderNeeded();

    /**
     * Call this if getRecursionLevel > 1 to compress overlay redraws
     **/
    void incrementRedrawNeededCounter();

    /**
     * @brief Returns true if the overlay should be redrawn. This should be called once the recursion level reaches 0
     * This will reset the overlay redraw needed counter to 0.
     **/
    bool checkIfOverlayRedrawNeeded();


    /*Add a knob to the vector. This is called by the
       Knob class. Don't call this*/
    void addKnob(const KnobIPtr& k);

    void insertKnob(int idx, const KnobIPtr& k);
    void removeKnobFromList(const KnobI* knob);
    // KnobHelper::setName() renamed knob, one of the knobs of the holder or not yet, from oldName
    void onKnobRenamed(const KnobI* knob, const std::string& oldName);

    // Keeps knob alive until this holder is destroyed, after it was removed from another holder's list or deleted
    // (e.g. a parameter of a Read node's decoder, which the renders of the decoder read until they end). Main thread.
    void retireKnob(const KnobIPtr& knob);


    void initializeKnobsPublic();

    bool isSlave() const;

    ///Slave all the knobs of this holder to the other holder.
    void slaveAllKnobs(KnobHolder* other, bool restore);

    void unslaveAllKnobs();

    /**
     * @brief Returns the local current time of the timeline
     **/
    virtual double getCurrentTime() const;

    /**
     * @brief Returns the local current view being rendered or 0
     **/
    virtual ViewIdx getCurrentView() const
    {
        return ViewIdx(0);
    }

    int getPageIndex(const KnobPage* page) const;


    //Calls onSignificantEvaluateAboutToBeCalled + evaluate
    void incrHashAndEvaluate(bool isSignificant, bool refreshMetadata);


    /**
     * @brief Return a list of all the internal pages which were created by the user
     **/
    void getUserPages(std::list<KnobPage*>& userPages) const;

protected:


    /**
     * @brief Must be implemented to evaluate a value change
     * made to a knob(e.g: force a new render).
     * @param knob[in] The knob whose value changed.
     **/
    virtual void evaluate(bool /*isSignificant*/,
                          bool /*refreshMetadata*/) {}

    /**
     * @brief The virtual portion of notifyProjectBeginValuesChanged(). This is called by the project
     * You should NEVER CALL THIS YOURSELF as it would break the bracketing system.
     * You can overload this to prepare yourself to a lot of value changes.
     **/
    virtual void beginKnobsValuesChanged(Natron::ValueChangedReasonEnum reason)
    {
        Q_UNUSED(reason);
    }

    /**
     * @brief The virtual portion of notifyProjectEndKnobsValuesChanged(). This is called by the project
     * You should NEVER CALL THIS YOURSELF as it would break the bracketing system.
     * You can overload this to finish a serie of value changes, thus limiting the amount of changes to do.
     **/
    virtual void endKnobsValuesChanged(Natron::ValueChangedReasonEnum reason)
    {
        Q_UNUSED(reason);
    }

    /**
     * @brief The virtual portion of notifyProjectEvaluationRequested(). This is called by the project
     * You should NEVER CALL THIS YOURSELF as it would break the bracketing system.
     * You can overload this to do things when a value is changed. Bear in mind that you can compress
     * the change by using the begin/end[ValueChanges] to optimize the changes.
     **/
    virtual bool onKnobValueChanged(KnobI* /*k*/,
                                    Natron::ValueChangedReasonEnum /*reason*/,
                                    double /*time*/,
                                    ViewSpec /*view*/,
                                    bool /*originatedFromMainThread*/)
    {
        return false;
    }

    // marksProjectModified: the change is one of the project (not only of values that leave it as it was, see
    // UnchangedValuesScope, or of the knobs that follow a link or an expression, whose saved state is the link).
    // hasNewValues: the same, but also true for the knobs that follow a link or an expression
    virtual void onSignificantEvaluateAboutToBeCalled(KnobI* /*knob*/, bool /*marksProjectModified*/, bool /*hasNewValues*/) {}

    /**
     * @brief Called when the knobHolder is made slave or unslaved.
     * @param master The master knobHolder.
     * @param isSlave Whether this KnobHolder is now slaved or not.
     * If false, master will be NULL.
     **/
    virtual void onAllKnobsSlaved(bool /*isSlave*/,
                                  KnobHolder* /*master*/)
    {
    }

public:

    /**
     * @brief Same as onAllKnobsSlaved but called when only 1 knob is slaved
     **/
    virtual void onKnobSlaved(const KnobIPtr& /*slave*/,
                              const KnobIPtr& /*master*/,
                              int /*dimension*/,
                              bool /*isSlave*/)
    {
    }

protected:

    // handles the changes that endChanges() posted from another thread
    virtual bool event(QEvent* e) OVERRIDE;

private:

    void endChangesOnAnotherThread(bool discardRendering);


    /**
     * @brief Must be implemented to initialize any knob using the
     * KnobFactory.
     **/
    virtual void initializeKnobs() = 0;
};


/**
 * @brief A small class to help managing the recursion level
 * that can also that an action is not recursive.
 **/
class RecursionLevelRAII
{
    KnobHolder* effect;

public:

    RecursionLevelRAII(KnobHolder* effect,
                       bool assertNotRecursive)
        : effect(effect)
    {
        if (assertNotRecursive) {
            effect->assertActionIsNotRecursive();
        }
        effect->incrementRecursionLevel();
    }

    ~RecursionLevelRAII()
    {
        effect->decrementRecursionLevel();
    }
};

/**
 * @macro This special macro creates an object that will increment the recursion level in the constructor and decrement it in the
 * destructor.
 * @param assertNonRecursive If true then it will check that the recursion level is 0 and otherwise print a warning indicating that
 * this action was called recursively.
 **/
#define MANAGE_RECURSION(assertNonRecursive) RecursionLevelRAII actionRecursionManager(this, assertNonRecursive)

/**
 * @brief Should be called in the beginning of any action that cannot be called recursively.
 **/
#define NON_RECURSIVE_ACTION() MANAGE_RECURSION(true)

/**
 * @brief Should be called in the beginning of any action that can be called recursively
 **/
#define RECURSIVE_ACTION() MANAGE_RECURSION(false)

/**
 * @brief A group of value changes with the same reason of a holder (beginKnobsValuesChanged_public()/
 * endKnobsValuesChanged_public(), main thread only): setReason() starts it, or ends it and starts another one if the
 * reason changes. It is ended by end(), or at the latest by the destructor, also on exceptions.
 **/
class KnobsValuesChangedGroup_RAII
{
    KnobHolder* _holder;
    bool _inGroup;
    ValueChangedReasonEnum _reason;

public:
    explicit KnobsValuesChangedGroup_RAII(KnobHolder* holder)
        : _holder(holder)
        , _inGroup(false)
        , _reason(eValueChangedReasonUserEdited)
    {
    }

    ~KnobsValuesChangedGroup_RAII()
    {
        end();
    }

    void setReason(ValueChangedReasonEnum reason)
    {
        if ( _inGroup && (reason == _reason) ) {
            return;
        }
        end();
        _reason = reason;
        _inGroup = true;
        _holder->beginKnobsValuesChanged_public(reason);
    }

    void end()
    {
        if (_inGroup) {
            _inGroup = false;
            _holder->endKnobsValuesChanged_public(_reason);
        }
    }
};



/**
 * @brief A beginChanges()/endChanges() block of a holder (none if nullptr), ended by end() or at the latest by the
 * destructor, also on exceptions and early returns (E.6, #2105): the values set in the block are evaluated (clip
 * preferences, render) when the outermost block of the holder ends. discardRendering is given to endChanges().
 * endChanges() must not throw (C.36, C.37: the destructor is noexcept): the plug-ins' exceptions are caught by
 * HostSupport, and the Python errors by the code that runs the callbacks.
 **/
class KnobChanges_RAII
{
    KnobHolder* _holder;
    const bool _discardRendering;

public:
    explicit KnobChanges_RAII(KnobHolder* holder,
                              bool discardRendering = false)
        : _holder(holder)
        , _discardRendering(discardRendering)
    {
        if (_holder) {
            _holder->beginChanges();
        }
    }

    ~KnobChanges_RAII()
    {
        end();
    }

    // Ends the block now, before the end of the scope (e.g. before the destruction of a scope object declared after
    // this one, or before code that must run outside the block), with the discardRendering of the constructor or the
    // one given; the second call does nothing. Returns what endChanges() returns, false if the block was ended already.
    bool end()
    {
        return end(_discardRendering);
    }

    bool end(bool discardRendering)
    {
        KnobHolder* const holder = _holder;

        _holder = nullptr;

        return holder ? holder->endChanges(discardRendering) : false;
    }

    KnobChanges_RAII(const KnobChanges_RAII&) = delete;
    KnobChanges_RAII& operator=(const KnobChanges_RAII&) = delete;
};

/**
 * @brief Makes the value changes of a knob (none if nullptr) one change: while it lives, the value changes of the
 * knob made by this thread are collected, and end(), or at the latest the destructor, reports them with
 * KnobI::evaluateValueChanges(), so that the knobChanged handler sees all the new values at once. It is used by the
 * writers of several dimensions (Knob<T>::setValues(), the paste and the undo of a value). Consecutive changes with
 * the same reasons and view are merged; a change with other ones reports the changes collected before it first,
 * unless the constructor is given the time, view and reason of the change: all the changes of the knob are then one
 * change, reported with them (an operation that sets values and keys, whose key functions take other reasons and views,
 * e.g. the undo of a value edit on an animated knob).
 * A change made while the knob's changes are reported (e.g. the plug-in corrects the value in its handler) is reported
 * at once. Inside another one for the same knob, it does nothing, except mark its own writes if that one has ended its
 * writes (endWrites()). As KnobChanges_RAII, it must be ended on the thread that made it, and the reports run in the
 * destructor (C.36, C.37). The collectors of a thread nest: they must end in the reverse order of their construction
 * (LIFO), as scoped objects do. The handlers must not throw, as for KnobChanges_RAII. If one does in an explicit end(),
 * the exception leaves the collector ended, with its knob's recursion level restored (E.6); the changes not reported
 * yet are lost, and the writer's own beginChanges() bracket is not ended. A throw while the destructor reports
 * terminates (the destructor is noexcept): the writers call end().
 * The changes are reported as Knob<T>::setValue() reports them: under the KnobHolder::ValueChangesRecorder that was
 * current when they were collected (a recorded change wins over one that setValue() does not record, e.g. the static
 * value of an animated dimension while a project loads), and, if a change was collected inside a setValue(), with the
 * knob's setValue() recursion level held up, so that the handler's writes to the knob push no undo command.
 * collect() ignores isValueChangesBlocked(): a blocked change of the knob, made inside the scope, is reported unblocked
 * at end() (the holder reads the block state when it gets the change). No caller makes one.
 **/
class KnobDimensionsChange_RAII
{
public:
    explicit KnobDimensionsChange_RAII(KnobI* knob);
    explicit KnobDimensionsChange_RAII(const KnobIPtr& knob)
        : KnobDimensionsChange_RAII( knob.get() )
    {
    }

    KnobDimensionsChange_RAII(const KnobIPtr& knob, double time, ViewSpec view, ValueChangedReasonEnum reason);

    ~KnobDimensionsChange_RAII();

    KnobDimensionsChange_RAII(const KnobDimensionsChange_RAII&) = delete;
    KnobDimensionsChange_RAII& operator=(const KnobDimensionsChange_RAII&) = delete;

    void end();

    // The knob's values are all set: its writes are no longer marked for readDimensionsAsOne(), so that another thread
    // reads them at once, while the changes are still collected and reported at end(). A later write of the knob by
    // this thread is still collected; one made through a KnobDimensionsChange_RAII of its own (Knob<T>::setValues(),
    // e.g. by the handler of another knob's change reported before this one ends) is marked by that one. For a writer
    // of many knobs that reports all their changes at its end, e.g. the undo of a plug-in's edit of many parameters,
    // whose readers would otherwise wait for the whole writer.
    void endWrites();

    // For KnobHelper and Knob<T>: collect the value change of a dimension (KnobHelper::evaluateValueChange()), or
    // the knobChanged handler call of a change queued while the holder can't take it (Knob<T>::setValue()), if a
    // KnobDimensionsChange_RAII of this thread collects the changes of the knob. They return false if the caller
    // reports the change itself.
    static bool collect(KnobHelper* knob, int dimension, double time, ViewSpec view,
                        ValueChangedReasonEnum reason, ValueChangedReasonEnum originalReason);
    static bool collectQueued(KnobHelper* knob, double time, ViewSpec view, ValueChangedReasonEnum reason);

    // For KnobHelper::readDimensionsAsOne(): whether this thread is writing several dimensions of the knob
    static bool marksWrites(const KnobHelper* knob);

private:
    class ReportingScope;

    // the mark of the writes for readDimensionsAsOne(): from the construction to end(), whose reports run unmarked
    void beginMark();
    void endMark();

    static KnobDimensionsChange_RAII* find(const KnobHelper* knob);
    void reportCollected();
    void reportQueued();

    KnobHelper* _knob; // null once ended normally, or if another one collects the changes of the knob
    // the knob whose writes it marks while another one, which has ended its writes (endWrites()), collects its changes
    KnobHelper* _marksOnly;
    KnobDimensionsChange_RAII* _previous;
    bool _ended; // end() was called: the destructor does not call it again, also if it threw
    bool _reporting;
    bool _marking; // its writes are marked (KnobHelper::beginMultiDimensionWrite())
    bool _oneChange; // the changes are reported with the time, view and reason given to the constructor
    std::set<int> _dimensions;
    KnobHolder::ValueChanges* _recording; // the recorder of the collected changes (see reportCollected())
    bool _inSetValue; // a collected change was made inside Knob<T>::setValue()
    double _time;
    ViewSpec _view;
    ValueChangedReasonEnum _reason;
    ValueChangedReasonEnum _originalReason;
    bool _queued;
    double _queuedTime;
    ViewSpec _queuedView;
    ValueChangedReasonEnum _queuedReason;
    KnobHolder::ValueChanges* _queuedRecording;
};

/**
 * @brief The value changes of several knobs that a writer sets one after the other, e.g. the undo or the redo of an
 * edit of many parameters: each knob's are one change (KnobDimensionsChange_RAII, with the time, view and reason given
 * for it), and all are reported once all the knobs are set (end(), or at the latest the destructor), in the reverse
 * order of the knobs. Each knob's collector is made at its own turn (Writes), and its writes are marked for the readers
 * on other threads (KnobHelper::readDimensionsAsOne()) only while its own values are set: a reader of a knob waits
 * neither for the knobs set before it nor for the reports at the end. Same thread rules as KnobDimensionsChange_RAII.
 **/
class KnobDimensionsChanges
{
public:
    // In the writer's loop over the knobs: collects the changes of knob, whose values are set in its scope, and marks
    // its writes until the end of the scope. Does nothing if changes is null.
    class Writes
    {
    public:
        Writes(KnobDimensionsChanges* changes, const KnobIPtr& knob, double time, ViewSpec view,
               ValueChangedReasonEnum reason);
        ~Writes();

        Writes(const Writes&) = delete;
        Writes& operator=(const Writes&) = delete;

    private:
        KnobDimensionsChange_RAII* const _collector;
    };

    KnobDimensionsChanges() = default;
    ~KnobDimensionsChanges();

    KnobDimensionsChanges(const KnobDimensionsChanges&) = delete;
    KnobDimensionsChanges& operator=(const KnobDimensionsChanges&) = delete;

    void end();

private:
    KnobDimensionsChange_RAII* add(const KnobIPtr& knob, double time, ViewSpec view, ValueChangedReasonEnum reason);

    std::vector<std::unique_ptr<KnobDimensionsChange_RAII>> _changes;
};

class InitializeKnobsFlag_RAII
{
    KnobHolder* _h;

public:

    InitializeKnobsFlag_RAII(KnobHolder* h)
        : _h(h)
    {
        h->setIsInitializingKnobs(true);
    }

    ~InitializeKnobsFlag_RAII()
    {
        _h->setIsInitializingKnobs(false);
    }
};

////Common interface for EffectInstance and backdrops
class NamedKnobHolder
    : public KnobHolder
{
public:

    NamedKnobHolder(const AppInstancePtr& instance)
        : KnobHolder(instance)
    {
    }

    NamedKnobHolder(const NamedKnobHolder& other)
        : KnobHolder(other)
    {
    }


    virtual ~NamedKnobHolder()
    {
    }

    virtual std::string getScriptName_mt_safe() const = 0;

    virtual std::string getFullyQualifiedName() const = 0;
};


template<typename K>
std::shared_ptr<K> KnobHolder::createKnob(const std::string &label,
                                          int dimension) const
{
    return AppManager::createKnob<K>(this, label, dimension);
}

/**
 * @brief Whether knob is a parameter of a deleted node (being destroyed, or kept for an undo), of a track of a deleted
 * Tracker, or of a node inside a deleted Group, or of a node that was destroyed (its knobs have no holder, ~KnobHolder()).
 * Its expression can't be valid, since the Python variable of the node is gone (Node::deactivate() deletes it), and a
 * project file doesn't have the node: a link to it is saved as no link. A parameter of a Roto shape or stroke has no
 * holder either: a link to it is saved as no link too, and its expression is its Roto node's
 * (isExpressionOfDeletedNode()).
 **/
bool isKnobOfDeletedNode(const KnobI& knob);

/**
 * @brief Whether the expression of knob is evaluated in the context of a deleted node (isKnobOfDeletedNode()): the
 * holder of a node's parameter, or the Roto node of a parameter of a shape or stroke (KnobI::getExpressionHolder()),
 * also while the node is kept for undo.
 **/
bool isExpressionOfDeletedNode(const KnobI& knob);

/**
 * @brief Whether knob is an alias of a knob that is not a knob of a deleted node (isKnobOfDeletedNode()): an alias that
 * a project file saves.
 **/
bool isAliasOfAKnobInTheProject(const KnobI& knob);

/**
 * @brief Gives dimension of knob the expression (none if empty), unless it has it already: the undo of a change, which
 * restores the expressions recorded apart from a copy of the knob, which has none (RotoItemKnobStates,
 * PythonUndoGroupCommand). An invalid expression is kept as such. Returns whether the expression changed.
 **/
bool setKnobExpressionIfDifferent(KnobI& knob, int dimension, const std::string& expression, bool hasRetVariable);

NATRON_NAMESPACE_EXIT

#endif // Engine_Knob_h
