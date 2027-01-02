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

#ifndef NODEWRAPPER_H
#define NODEWRAPPER_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

/**
 * @brief Simple wrap for the EffectInstance and Node class that is the API we want to expose to the Python
 * Engine module.
 **/

#include <cstddef>
#include <list>

#include "Engine/ImagePlaneDesc.h"
#include "Engine/Knob.h" // KnobI
#include "Engine/NodeUpgrade.h"
#include "Engine/PyNodeGroup.h" // Group
#include "Engine/RectD.h"
#include "Engine/EngineFwd.h"

NATRON_NAMESPACE_ENTER;
NATRON_PYTHON_NAMESPACE_ENTER;

class ImageLayer
{
    QString _layerName;
    QString _componentsPrettyName;
    QStringList _componentsName;
    ImagePlaneDescPtr _comps;

public:

    ImageLayer(const QString& layerName,
               const QString& componentsPrettyName,
               const QStringList& componentsName);

    ImageLayer(const ImagePlaneDesc& comps);

    const ImagePlaneDesc& getInternalComps() const
    {
        return *_comps;
    }

    ~ImageLayer() {}

    static int getHash(const ImageLayer& layer);

    bool isColorPlane() const;

    int getNumComponents() const;

    const QString& getLayerName() const;
    const QStringList& getComponentsNames() const;
    const QString& getComponentsPrettyName() const;

    bool operator==(const ImageLayer& other) const;

    bool operator!=(const ImageLayer& other) const
    {
        return !(*this == other);
    }

    //For std::map
    bool operator<(const ImageLayer& other) const;

    /*
     * These are default presets image components
     */
    static ImageLayer getNoneComponents();
    static ImageLayer getRGBAComponents();
    static ImageLayer getRGBComponents();
    static ImageLayer getAlphaComponents();
    static ImageLayer getBackwardMotionComponents();
    static ImageLayer getForwardMotionComponents();
    static ImageLayer getDisparityLeftComponents();
    static ImageLayer getDisparityRightComponents();
};

class UserParamHolder
{
    KnobHolder* _holder;

public:

    UserParamHolder();

    UserParamHolder(KnobHolder* holder);

    virtual ~UserParamHolder() {}

    void setHolder(KnobHolder* holder);

    /////////////Functions to create custom parameters//////////////////////////
    ///////////////////////////////////////////////////////////////////////////
    //////////// A parameter may have some properties set after creation, though most of them are not dynamic:
    //////////// they need to be set before calling refreshUserParamsGUI() which will create the GUI for these parameters.
    //////////// Here's a list of the properties and whether they must be set before refreshUserParamsGUI() or can be set
    //////////// dynamically after refreshUserParamsGUI() was called. A non-dynamic property can no longer be changed once
    //////////// refreshUserParamsGUI() has been called.
    //////////// If a Setter function contains a (*) that means it can only be called for user parameters,
    //////////// it has no effect on already declared non-user parameters.
    ////////////
    //////////// Name:              Type:           Dynamic:            Setter:                 Getter:               Default:
    ////////////
    //////////// name               string          no                  None                    getScriptName         ""
    //////////// label              string          no                  None                    getLabel              ""
    //////////// help               string          yes                 setHelp(*)              getHelp               ""
    //////////// addNewLine         bool            no                  setAddNewLine(*)        getAddNewLine         True
    //////////// persistent         bool            yes                 setPersistent(*)        getIsPersistent       True
    //////////// evaluatesOnChange  bool            yes                 setEvaluateOnChange(*)  getEvaluateOnChange   True
    //////////// animates           bool            no                  setAnimationEnabled(*)  getIsAnimationEnabled (1)
    //////////// visible            bool            yes                 setVisible              getIsVisible          True
    //////////// enabled            bool            yes                 setEnabled              getIsEnabled          True
    ////////////
    //////////// Properties on IntParam, Int2DParam, Int3DParam, DoubleParam, Double2DParam, Double3DParam, ColorParam only:
    ////////////
    //////////// min                int/double      yes                 setMinimum(*)            getMinimum            INT_MIN
    //////////// max                int/double      yes                 setMaximum(*)            getMaximum            INT_MAX
    //////////// displayMin         int/double      yes                 setDisplayMinimum(*)     getDisplayMinimum     INT_MIN
    //////////// displayMax         int/double      yes                 setDisplayMaximum(*)     getDisplayMaximum     INT_MAX
    ////////////
    //////////// Properties on ChoiceParam only:
    ////////////
    //////////// options            list<string>    yes                 setOptions/addOption(*)  getOption             empty list
    ////////////
    //////////// Properties on FileParam, OutputFileParam only:
    ////////////
    //////////// sequenceDialog     bool            yes                 setSequenceEnabled(*)    None                  False
    ////////////
    //////////// Properties on StringParam only:
    ////////////
    //////////// type               TypeEnum        no                  setType(*)               None                  eStringTypeDefault
    ////////////
    //////////// Properties on PathParam only:
    ////////////
    //////////// multiPathTable     bool            no                  setAsMultiPathTable(*)   None                  False
    ////////////
    ////////////
    //////////// Properties on GroupParam only:
    ////////////
    //////////// isTab              bool            no                  setAsTab(*)              None                   False
    ////////////
    ////////////
    ////////////  (1): animates is set to True by default only if it is one of the following parameters:
    ////////////  IntParam Int2DParam Int3DParam
    ////////////  DoubleParam Double2DParam Double3DParam
    ////////////  ColorParam
    ////////////
    ////////////  Note that ParametricParam , GroupParam, PageParam, ButtonParam, FileParam, OutputFileParam,
    ////////////  PathParam cannot animate at all.

    // dimension: the number of values, e.g. 4 for a rectangle (2 or 3: as createInt2DParam(), createInt3DParam())
    IntParam* createIntParam(const QString& name, const QString& label, int dimension = 1);
    Int2DParam* createInt2DParam(const QString& name, const QString& label);
    Int3DParam* createInt3DParam(const QString& name, const QString& label);
    // dimension: as createIntParam()
    DoubleParam* createDoubleParam(const QString& name, const QString& label, int dimension = 1);
    Double2DParam* createDouble2DParam(const QString& name, const QString& label);
    Double3DParam* createDouble3DParam(const QString& name, const QString& label);
    BooleanParam* createBooleanParam(const QString& name, const QString& label);
    // dimension: 1, or 2 for the menus of an OpenFX view pair
    ChoiceParam* createChoiceParam(const QString& name, const QString& label, int dimension = 1);
    ColorParam* createColorParam(const QString& name, const QString& label, bool useAlpha);
    StringParam* createStringParam(const QString& name, const QString& label);
    FileParam* createFileParam(const QString& name, const QString& label);
    OutputFileParam* createOutputFileParam(const QString& name, const QString& label);
    PathParam* createPathParam(const QString& name, const QString& label);
    ButtonParam* createButtonParam(const QString& name, const QString& label);
    SeparatorParam* createSeparatorParam(const QString& name, const QString& label);
    GroupParam* createGroupParam(const QString& name, const QString& label);
    PageParam* createPageParam(const QString& name, const QString& label);
    ParametricParam* createParametricParam(const QString& name, const QString& label, int nbCurves);

    bool removeParam(Param* param);

    /**
     * @brief To be called once you have added or removed any user parameter to update the GUI with the changes.
     * This may be expensive so try to minimize the number of calls to this function.
     **/
    void refreshUserParamsGUI();

    virtual bool onKnobValueChanged(KnobI* k,
                                    Natron::ValueChangedReasonEnum reason,
                                    double time,
                                    ViewSpec view,
                                    bool originatedFromMainThread)
    {
        Q_UNUSED(k);
        Q_UNUSED(reason);
        Q_UNUSED(time);
        Q_UNUSED(view);
        Q_UNUSED(originatedFromMainThread);

        return false;
    }
};

class Effect;

/**
 * @brief What Effect.upgradeToLatestVersion() and App.upgradeAllNodes() did to a node (NodeUpgradeResult).
 **/
class NodeUpgradeReport
{
    NodeUpgradeResult _result;

public:

    NodeUpgradeReport() = default;
    explicit NodeUpgradeReport(const NodeUpgradeResult& result);

    /// the fully qualified script name of the node, which the new node has too
    QString getNodeName() const;
    /// the plug-in ID (of the decoder or encoder of a Read or Write node)
    QString getPluginID() const;
    /// the major version of the node before the upgrade
    int getOldVersion() const;
    /// the latest installed major version
    int getNewVersion() const;
    bool isUpgraded() const;
    /// why the node was not upgraded; empty if it was, or if it had the latest version
    QString getReason() const;
    /// the parameters of the old version that the new one lacks or declares otherwise, with why
    std::list<QString> getParamsNotCarriedOver() const;
    /// the parameters that the new version declares with another type, whose values were converted, with both types
    std::list<QString> getParamsConverted() const;
    /// the parameters of the new version that the old one lacks, at their defaults
    std::list<QString> getNewParams() const;
    /// the parameters at their defaults whose defaults changed between the two versions, with both defaults
    std::list<QString> getDefaultsChanged() const;
    /// the links and expressions, of other nodes or of the node itself, that the upgrade could not restore
    std::list<QString> getLinksNotRestored() const;
    /// the inputs of the old node that the new one lacks, and those of other nodes that refuse the new one for its size
    std::list<QString> getInputsNotReconnected() const;
    /// the node now (the new node if it was upgraded), None if it was deleted since; the caller owns it
    Effect* getNode() const;
    /// the report as NatronRenderer --upgrade-nodes prints it
    QString getDescription() const;
};

class Effect
    : public Group, public UserParamHolder
{
    NodeWPtr _node;
    // The address of the node when the Effect was created, for hashEffect(): the hash of an Effect must not change
    // when its node is destroyed (#777). Only used as a number, never dereferenced.
    const Node* _nodeAddress;

    friend std::size_t hashEffect(const Effect* effect);

public:

    Effect(const NodePtr& node);

    ~Effect();

    NodePtr getInternalNode() const;

    /**
     * @brief Two Effects are equal if they refer to the same node: each call that returns a node from Python
     * (e.g. App.getNode(), Group.getChildren()) creates a new Effect (#777).
     * An Effect whose node was destroyed is only equal to itself.
     **/
    bool operator==(const Effect& other) const;
    bool operator!=(const Effect& other) const;

    bool isReaderNode();

    bool isWriterNode();

    bool isOutputNode();

    /**
     * @brief Removes the node from the project. It will no longer be possible to use it. Main thread only: raises
     * RuntimeError on another thread (e.g. in a render callback), where destroyLater() must be used.
     * @param autoReconnect If set to true, outputs connected to this node will try to connect to the input of this node automatically.
     **/
    void destroy(bool autoReconnect = true);

    /**
     * @brief As destroy(), from any thread: on another thread than the main thread, or in a render callback of the
     * node, no render of the node starts any more, and the main thread destroys the node once it runs its events and
     * the render callbacks of the node have returned. Otherwise, it is destroy(). Only the renders of the node
     * itself are refused: a render that is already running keeps the node until it ends, and other renders go
     * through it until it is deleted.
     * A second call, or destroy() while the deletion is pending, does nothing.
     **/
    void destroyLater(bool autoReconnect = true);

    /**
     * @brief connectInput(), disconnectInput(), setScriptName() and setLabel(), from any thread. They raise
     * RuntimeError at once if this node or the input was destroyed. On the main thread, outside a render callback,
     * when no queued edit waits, they make the edit at once (and raise its errors). Otherwise they queue it, as
     * destroyLater() does: the main thread makes it once it runs its events and the render callback that called
     * this has returned, in the order of the calls, and prints its errors (a failed connection or renaming, a node
     * deleted meanwhile). The edit of a node freed meanwhile, or of a project that closes, is dropped.
     **/
    void connectInputLater(int inputNumber, const Effect* input);
    void disconnectInputLater(int inputNumber);
    void setScriptNameLater(const QString& scriptName);
    void setLabelLater(const QString& label);

    /**
     * @brief Returns the maximum number of inputs that can be connected to the node.
     **/
    int getMaxInputCount() const;

    /**
     * @brief Determines whether a connection is possible for the given node at the given input number.
     * False for an input whose pixel aspect ratio differs from the other inputs' on a node that doesn't support
     * it, as connectInput() raises then (except while a project or PyPlug script runs, or a node tree is created).
     **/
    bool canConnectInput(int inputNumber, const Effect* node) const;

    /**
     * @brief Attempts to connect the Effect 'input' to the given inputNumber.
     * This function uses canSetInput(int,Effect) to determine whether a connection is possible.
     * There's no auto-magic behind this function: you must explicitly disconnect any already connected Effect
     * to the given inputNumber otherwise this function will return false.
     * If this node doesn't support inputs with different pixel aspect ratios and the PAR of input differs from the
     * PAR of its other connected inputs, and the connection is possible otherwise, it raises ValueError (see
     * connectInputWithReformat()), except while a project or PyPlug script runs or a node tree is created, which
     * connects them as saved (the node shows its PAR warning once the tree is refreshed).
     **/
    bool connectInput(int inputNumber, const Effect* input);

    /**
     * @brief As connectInput(), but if this node doesn't support inputs with different pixel aspect ratios and
     * the PAR of input differs from the PAR of its other connected inputs, it inserts a Reformat node (openfx-misc)
     * between them that resamples input to that PAR, keeping its displayed size. Returns the Reformat, or None if
     * none was needed (input is then connected directly). Raises ValueError if the connection is not possible,
     * and RuntimeError if a Reformat is needed and the plug-in is not available.
     **/
    Effect* connectInputWithReformat(int inputNumber, const Effect* input);

    /**
     * @brief Disconnects any Effect connected to the given inputNumber.
     **/
    void disconnectInput(int inputNumber);

    /**
     * @brief Returns the Effect connected to the given inputNumber
     * @returns Pointer to an Effect, the caller is responsible for freeing it.
     **/
    Effect* getInput(int inputNumber) const;
    Effect* getInput(const QString& inputLabel) const;

    /**
     * @brief Returns the Effects connected to an output of this node, each one once, in the order of the
     * connections. The caller is responsible for freeing them.
     **/
    std::list<Effect*> getOutputs() const;

    /**
     * @brief Returns the group that contains this node: the group node (an Effect) for a node inside a group,
     * or the App for a node at the top level of the project. The caller is responsible for freeing it.
     **/
    Group* getContainerGroup() const;

    /**
     * @brief Makes this node a clone of original, as Clone Nodes in the Node Graph (None: Declone). See
     * Effect.rst (Effect.setCloneOf()) for the conditions.
     * @returns False if this node can't be a clone of original, True otherwise.
     **/
    bool setCloneOf(const Effect* original);

    /**
     * @brief Returns the node of which this node is a clone, or None. The caller is responsible for freeing it.
     **/
    Effect* getCloneOf() const;

    /**
     * @brief Returns the name of the Effect as used internally
     **/
    QString getScriptName() const;

    /**
     * @brief Set the internal script name of the effect
     * @returns False upon failure, True upon success.
     **/
    bool setScriptName(const QString& scriptName);

    /**
     * @brief Returns the name of the Effect as displayed on the GUI
     **/
    QString getLabel() const;

    /**
     * @brief Set the name of the Effect as used on the GUI
     **/
    void setLabel(const QString& name);

    /**
     * @brief Returns the ID of the plug-in embedded into the Effect
     **/
    QString getPluginID() const;

    /**
     * @brief The major version of the plug-in of the node: the one it was created with, which a project keeps (see
     * PyCoreApplication.getPluginMajorVersions() for the installed ones).
     **/
    int getPluginMajorVersion() const;

    /**
     * @brief Replaces the node with a node of the latest installed major version of its plug-in, which gets its name,
     * label, position, colour, connections, the parameters that both versions have and its user parameters (see
     * Engine/NodeUpgrade.h). This Effect then refers to a deleted node: NodeUpgradeReport.getNode() is the new one.
     * Nothing changes if the node has the latest version, or can't be upgraded (the report says why). Main thread
     * only; it can't be undone.
     **/
    NodeUpgradeReport upgradeToLatestVersion();

    /**
     * @brief Returns the label of the input at the given index
     **/
    QString getInputLabel(int inputNumber);

    /**
     * @brief Returns a list of all parameters for the Effect. These are the parameters located in the settings panel
     * on the GUI.
     **/
    std::list<Param*> getParams() const;

    /**
     * @brief Returns a pointer to the Param named after the given name or NULL if no parameter with the given name could be found.
     **/
    Param* getParam(const QString& name) const;

    /**
     * @brief Starts a bracket that delays the renders of the parameter changes until endChanges() ends the outermost
     * one. The callbacks (onParamChanged, an OpenFX plug-in's instance changed action) are still called at each change.
     **/
    void beginChanges();

    void endChanges();

    /**
     * @brief Get the current time on the timeline or the time of the frame being rendered by the caller thread if a render
     * is ongoing in that thread.
     **/
    int getCurrentTime() const;

    /**
     * @brief Set the position of the top left corner of the node in the nodegraph. This is ignored in background mode.
     **/
    void setPosition(double x, double y);
    void getPosition(double* x, double* y) const;

    /**
     * @brief Set the size of the bounding box of the node in the nodegraph. This is ignored in background mode.
     **/
    void setSize(double w, double h);
    void getSize(double* w, double* h) const;

    /**
     * @brief Get the colour of the node as it appears on the nodegraph.
     **/
    void getColor(double* r, double *g, double* b) const;
    void setColor(double r, double g, double b);

    /**
     * @brief Returns true if the node is selected in the nodegraph
     **/
    bool isNodeSelected() const;

    /**
     * @brief Get the user page param. Note that user created params (with the function above) may only be added to user created pages,
     * that is, the page returned by getUserPageParam() or in any page created by createPageParam().
     * This function never returns NULL, it will ensure that the User page exists.
     **/
    PageParam* getUserPageParam() const;
    ////////////////////////////////////////////////////////////////////////////

    /**
     * @brief Get the roto context for this node if it has any. At the time of writing only the Roto node has a roto context.
     **/
    Roto* getRotoContext() const;

    /**
     * @brief Get the tracker context for this node if it has any. Currently only Tracker has one.
     **/
    Tracker* getTrackerContext() const;

    RectD getRegionOfDefinition(double time, int /* Python API: do not use ViewIdx */ view) const;

    static Param* createParamWrapperForKnob(const KnobIPtr& knob);

    void setSubGraphEditable(bool editable);

    bool addUserPlane(const QString& planeName, const QStringList& channels);

    /**
     * @brief Returns the layers available in input inputNb of the node (in its output if inputNb is -1),
     * at the current frame of the timeline and in the first view.
     **/
    std::list<ImageLayer> getAvailableLayers(int inputNb) const;

    /**
     * @brief Same as getAvailableLayers(inputNb), at the given time and view.
     **/
    std::list<ImageLayer> getAvailableLayers(int inputNb, double time, int /* Python API: do not use ViewIdx */ view = 0) const;

    /**
     * @brief Returns the frame range (first, last) of the node, which is infinite if the node has no frame range
     * and no input.
     **/
    std::pair<double, double> getFrameRange() const;

    RectI getOutputFormat() const;

    double getFrameRate() const;

    double getPixelAspectRatio() const;

    Natron::ImageBitDepthEnum getBitDepth() const;
    Natron::ImagePremultiplicationEnum getPremult() const;

    void setPagesOrder(const QStringList& pages);

    // A Group converted from a PyPlug ("Convert to Group"): the PyPlug it was, which Export as PyPlug proposes. The
    // grouping is like "Other/My Tools". Python projects call it, as .ntp projects save them.
    void setConvertedPyPlugInfo(const QString& pluginID,
                                int version,
                                const QString& label = QString(),
                                const QString& grouping = QString(),
                                const QString& description = QString(),
                                const QString& iconFilePath = QString());

    // A Group with the nodes that a project saved for a PyPlug that its installed script doesn't make (another
    // version, or not installed): it becomes that PyPlug, of that version (#2950). Python projects call it once its
    // nodes are created, as .ntp projects save them.
    void setSavedGroupPyPlug(const QString& pluginID,
                             int version,
                             const QString& pythonModule);

    // The keys of the node's images in the disk and viewer caches, as a project saved them, with the digest of the
    // values that they are the images of (Node::setCacheKeys()): Python projects call it once the project's nodes are
    // made, so that reopening the project reuses its cached images, as with a .ntp project (#2004)
    void setCacheKeys(const QString& cacheID,
                      unsigned long long knobsAge,
                      unsigned long long valuesDigest);

private:

    // before the input inputNumber changes: records the inputs for an undo group (App.beginUndoGroup())
    void recordInputsForUndoGroup(int inputNumber);
};

/**
 * @brief The functions of the Effect of a destroyed node (freed, e.g. by Effect.destroy() outside an undo group) or of
 * a deleted one (kept for undo) refuse to run: raiseIfNodeDeleted() for the node of effect, a destroyed node included.
 * False if effect is null: not a node (e.g. the App, as a Group: Group::getNode()). identity: false for a deleted node,
 * whose getScriptName(), getLabel() and getPluginID() still answer. The GIL must be held.
 **/
bool raiseIfEffectDeleted(const Effect* effect, bool identity = false);

/**
 * @brief The hash of an Effect in Python (hash-function in typesystem_engine.xml): Effects that are equal
 * (they refer to the same node) have the same hash, so that they can be used in sets and as dict keys (#777).
 **/
std::size_t hashEffect(const Effect* effect);
inline std::size_t
hashEffect(const Effect& effect)
{
    return hashEffect(&effect);
}

NATRON_PYTHON_NAMESPACE_EXIT
NATRON_NAMESPACE_EXIT

#endif // NODEWRAPPER_H
