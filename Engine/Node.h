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

#ifndef NATRON_ENGINE_NODE_H
#define NATRON_ENGINE_NODE_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <vector>
#include <string>
#include <map>
#include <functional>
#include <list>
#include <bitset>
#include <unordered_set>

CLANG_DIAG_OFF(deprecated)
#include <QMetaType>
#include <QObject>
CLANG_DIAG_ON(deprecated)
#include <QMutex>

#include "Engine/AppManager.h"
#include "Global/KeySymbols.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/CacheEntryHolder.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"
#include "Engine/GPUApiOrder.h"
#include "Engine/Markdown.h"

#define NATRON_PARAMETER_PAGE_NAME_EXTRA "Node"
#define NATRON_PARAMETER_PAGE_NAME_INFO "Info"


#define kDisableNodeKnobName "disableNode"
#define kLifeTimeNodeKnobName "nodeLifeTime"
#define kEnableLifeTimeNodeKnobName "enableNodeLifeTime"
// the GPU API order (GPURender.h), a parameter of the nodes and of the Preferences
#define kGPUApiOrderKnobName "gpuAPIOrder"
// those of the plug-ins, a parameter of the Preferences
#define kPluginGPUApiOrderKnobName "pluginGPUAPIOrder"
#define kUserLabelKnobName "userTextArea"
#define kEnableMaskKnobName "enableMask"
#define kEnableInputKnobName "enableInput"
#define kMaskChannelKnobName "maskChannel"
#define kInputChannelKnobName "inputChannel"
#define kEnablePreviewKnobName "enablePreview"
#define kOutputChannelsKnobName "channels"

#define kNodeParamProcessAllLayers "processAllPlanes"
#define kNodeParamProcessAllLayersLabel "All Planes"
#define kNodeParamProcessAllLayersHint "When checked all planes in input will be processed and output to the same plane as in input. It is useful for example to apply a Transform effect on all planes."


#define kOfxMaskInvertParamName "maskInvert"
#define kOfxMixParamName "mix"

#define kReadOIIOAvailableViewsKnobName "availableViews"
#define kWriteOIIOParamViewsSelector "viewsSelector"


NATRON_NAMESPACE_ENTER

class Node
    : public QObject
    , public std::enable_shared_from_this<Node>
    , public CacheEntryHolder
{
    GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
    GCC_DIAG_SUGGEST_OVERRIDE_ON

public:

    struct Implementation;

public:
    // TODO: enable_shared_from_this
    // constructors should be privatized in any class that derives from std::enable_shared_from_this<>
    Node(const AppInstancePtr& app,
         const NodeCollectionPtr& group,
         Plugin* plugin);

public:
    virtual ~Node();

    NodeCollectionPtr getGroup() const;

    /**
     * @brief Returns true if this node is a "user" node. For internal invisible node, this would return false.
     * If this function returns false, the node will not be serialized.
     **/
    bool isPartOfProject() const;

    const Plugin* getPlugin() const;

    /**
     * @brief Used internally when instantiating a Python template, we first make a group and then pass a pointer
     * to the real plugin.
     **/
    void switchInternalPlugin(Plugin* plugin);

    void setPrecompNode(const PrecompNodePtr& precomp);
    PrecompNodePtr isPartOfPrecomp() const;

    /**
     * @brief Creates the EffectInstance that will be embedded into this node and set it up.
     * This function also loads all parameters. Node connections will not be setup in this method.
     **/
    void load(const CreateNodeArgs& args);


    void initNodeScriptName(const NodeSerialization* serialization, const QString& fixedName);


    ///called by load() and OfxEffectInstance, do not call this!
    // The knobs of loadedEmbeddedNode, if any, are not loaded: it is the decoder (encoder) that a Read (Write) node
    // created from the same serialization, which loaded them before its create instance action (#2407, #2408).
    // With overScriptValues, the node was made by the script of a PyPlug, and the serialization is the whole state that
    // the node had when it was saved: a knob that the serialization doesn't have gets its default value, and the
    // expressions and links that it doesn't have are removed (the alias links made by the script are kept).
    // With creatingNode, the node is being created from the serialization (a project load, a paste: load()): a Tracker
    // point that a file of Natron 2.5 didn't save gets the value that Natron 2.5 gave it (#3160).
    void loadKnobs(const NodeSerialization & serialization, bool updateKnobGui = false,
                   const NodePtr& loadedEmbeddedNode = NodePtr(), bool overScriptValues = false,
                   bool creatingNode = false);

    // The Engine part of loading a preset onto this node, and of its Redo (LoadNodePresetsCommand::redo()): loads the
    // preset's values (loadKnobs()), rebuilds the user knobs, calls afterLoad (the command's multi-instance children),
    // restores the preset's expressions and links (restoreSerializationLinks()). The decoder (encoder) of a Read (Write)
    // node is then told of the values that changed (notifyKnobChangesSince(), #2423).
    void loadPreset(const NodeSerialization & preset, const std::function<void()>& afterLoad = std::function<void()>());

    // The Engine part of the Undo of a preset (LoadNodePresetsCommand::undo()): loads before, the state of the node
    // before the preset (makeDetachedNodeSerialization() with the knobs at their defaults, so that those get their
    // values, defaults and hidden and enabled states of then back), as the whole state of the node (loadKnobs() with
    // overScriptValues: the expressions and links that before doesn't have are removed, and so are the alias links that
    // it doesn't have); then as loadPreset() (#2660).
    void loadStateBeforePreset(const NodeSerialization & before, const std::function<void()>& afterLoad = std::function<void()>());

    // Once a serialization (a preset, or the state that its Undo restores) is loaded onto this node: restores its
    // expressions and links (storeKnobsLinks(), restoreKnobsLinks()) to the active nodes of the project; a link that
    // can't be restored is skipped, as for a paste (#1612). oldNewScriptNames: the script names of the nodes that the
    // serialization's expressions and links name, which are now those of other nodes (see storeKnobsLinks()).
    void restoreSerializationLinks(const NodeSerialization & serialization,
                                   const std::map<std::string, std::string>& oldNewScriptNames = std::map<std::string, std::string>());

    // The values, expressions and links of each knob of a Read (Write) node, those of its decoder (encoder) included,
    // the values as its plug-in sees them (pluginVisibleValues() at the current frame), before values are loaded onto
    // the node; empty for another node (#2423). Not its whole state (knobStateString()): a load that only gives a knob
    // back its shown or enabled state, or its default, which the plug-in sets, doesn't tell the plug-in of it as a
    // change of the user's
    typedef std::vector<std::pair<KnobIWPtr, std::string> > KnobStates;
    KnobStates getKnobStates() const;

    // Once values are loaded onto this Read (Write) node, which exists already (a preset, its Undo and Redo, the values
    // that a project saved for a node that a PyPlug's script made): notifyKnobChanges() for each knob whose values,
    // expressions or links changed since states; loaded: the serialization that was loaded (#2423); ocioAsLoad: see notifyKnobChanges()
    void notifyKnobChangesSince(const KnobStates& states, const NodeSerialization* loaded = NULL, bool ocioAsLoad = false);

    // The values that a project saved for this node, which the script of the PyPlug that contains it made, over the
    // script's values: an archive saved by Natron 2.6 or later (NodeSerialization::isSavedByNatron26OrLater()) is the
    // whole state of the node (loadKnobs() with overScriptValues), an older one only replaces the values it has. A Read
    // (Write) node is then told of those that changed (notifyKnobChangesSince()), with its menus blocked during the
    // load, as loadPreset() does; this also happens outside a project load (a paste or a duplicate of the PyPlug),
    // where the plug-in handles the changes.
    void loadSavedValuesOverScript(const NodeSerialization & serialization);

    // Tells this Read (Write) node and its decoder (encoder) that knobs got new values, as a user edit. The file name,
    // then the decoder choice, are told first, as the user's changes of them are: a change of them may replace the
    // decoder (ReadNode::knobChanged()) and reset the choice and some of the decoder's values, so the loaded values
    // (those of loaded, else those of knobs) are loaded again after them, the choice before it is told. The decoder is
    // then told of its knobs, those that the reload set back included: kOfxActionInstanceChanged with
    // kOfxChangeUserEdited for each, between one kOfxActionBeginInstanceChanged and kOfxActionEndInstanceChanged; then
    // the node of its other knobs. A knob that is no longer one of the node is skipped. Nothing for another node
    // (#2423). With ocioAsLoad (the values that a PyPlug's script, or a load over them, set on a decoder that its
    // script created), the OpenColorIO knobs of the decoder are told as for an OpenColorIO node
    // (notifyOcioKnobsSetByScript()), not as a user edit, its configuration file whenever it isn't the
    // default one.
    void notifyKnobChanges(const std::vector<KnobIPtr>& knobs, const NodeSerialization* loaded = NULL, bool ocioAsLoad = false);


    // returns whether the serialization has a value for the knob
    bool loadKnob(const KnobIPtr & knob,
                  const NodeSerialization & serialization,
                  bool updateKnobGui = false);
    // the same, from the knobs of a serialization of a node of the given plug-in version
    bool loadKnob(const KnobIPtr & knob,
                  const std::list<KnobSerializationPtr>& knobsValues,
                  int pluginMajorVersion,
                  int pluginMinorVersion);

    // The saved knobs of a node, indexed by the names of the knobs that they load (NodePrivate.h)
    class SavedKnobs;

    // the same, from the index of the knobs of a serialization, which a caller that loads several knobs builds once
    bool loadKnob(const KnobIPtr & knob,
                  const SavedKnobs& saved,
                  int pluginMajorVersion,
                  int pluginMinorVersion);

    ///Set values for Knobs given their serialization
    void setValuesFromSerialization(const CreateNodeArgs& args);

    ///to be called once all nodes have been loaded from the project or right away after the load() function.
    ///this is so the child of a multi-instance can retrieve the pointer to it's main instance
    void fetchParentMultiInstancePointer();


    ///If the node can have a roto context, create it
    void createRotoContextConditionnally();

    void createTrackerContextConditionnally();

    ///function called by EffectInstance to create a knob
    template <class K>
    std::shared_ptr<K> createKnob(const std::string &description,
                                  int dimension = 1,
                                  bool declaredByPlugin = true)
    {
        return appPTR->getKnobFactory().createKnob<K>(getEffectInstance(), description, dimension, declaredByPlugin);
    }

    ///This cannot be done in loadKnobs as to call this all the nodes in the project must have
    ///been loaded first.
    void storeKnobsLinks(const NodeSerialization & serialization,
                         const std::map<std::string, std::string>& oldNewScriptNamesMapping);

    // Once all nodes are created, we can restore the links that were previously saved by storeKnobsLinks()
    void restoreKnobsLinks(const NodesList & allNodes,
                           const std::map<std::string, std::string>& oldNewScriptNamesMapping,
                           bool throwOnFailure);

private:

    // A node that the script of a PyPlug makes while a project loads: its OpenFX plug-in saw the values of the knobs
    // that it declared in its create instance action, and no instance changed action follows the values that the script
    // and then the project set (none while a PyPlug is created or a project loads). Records those values
    // (Node::load()).
    void recordKnobsSeenByCreateInstance();

    // Tells the plug-in of the knobs whose values differ from those that recordKnobsSeenByCreateInstance() recorded,
    // once the links and expressions are restored, and forgets them (#2796): kOfxActionInstanceChanged with
    // kOfxChangePluginEdited for each, as for the clips of a loaded project, in one bracket.
    void notifyKnobsChangedSinceCreateInstance();

    // kOfxActionInstanceChanged with kOfxChangePluginEdited for each of knobs, at time, in one bracket
    // (notifyKnobsChangedSinceCreateInstance(), notifyMenusChangedAtLoadEnd())
    void notifyKnobsChangedByLoad(const std::vector<KnobIPtr>& knobs, double time);

    // Knobs were loaded onto the instance that the plug-in has already created (a preset, the state before a preset,
    // the saved values over those of a script outside a load), and the plug-in was told: as at the end of a load, it
    // computes its clip preferences, where a menu whose missing option the load appended keeps it if the plug-in sets
    // its options, even to the same ones; the others lose it (KnobChoice::removeMissingOptionAppendedAtLoad()), and the
    // plug-in is told of their new values. A disabled instance (isNodeDisabledIgnoringLifetime()) keeps it, as at the
    // end of a load (forgetSavedChoiceOptions())
    void removeMissingOptionsNotKeptAfterLoad();

    // The choice whose value saved is, if saved is the helper string of a multi-plane choice of Natron 2.0-2.2 (the
    // name of the choice in the saved project, which may have been renamed since, plus "Choice"), or null.
    // savedChoiceName receives the name of the choice in the saved project.
    KnobChoicePtr getChoiceOfPre23PlaneHelper(const KnobSerialization& saved, std::string* savedChoiceName) const;

    // Whether saved is the saved output layer of a writer of Natron 2.0-2.2 ("outputChannelsChoice"), set to the Color
    // plane, the plane that writers write today
    bool isWriterColorLayerHelper(const KnobSerialization& saved) const;

    // The saved knob whose name differs from the name of knob by letter case only, which loadKnob() loads into knob: a
    // parameter that its plug-in renamed so (#2935). Null if a saved knob has the name of knob (exactly or through
    // filterKnobNameCompat()), if another saved knob differs from it by case only, if another knob of the node has
    // the saved name up to case, or if filterKnobNameCompat() renames the saved knob.
    KnobSerializationPtr getSavedCaseVariant(const KnobIPtr& knob, const SavedKnobs& knobsValues) const;

    // The knob of the node that saved, one of knobsValues, is the case variant of (getSavedCaseVariant()), or null
    KnobIPtr getKnobOfSavedCaseVariant(const KnobSerializationPtr& saved, const SavedKnobs& knobsValues) const;

    // A colorspace parameter (ocioInputSpace, ocioOutputSpace) of an OpenFX plug-in, not animated, that a project saves
    bool isOfxOcioColorSpaceKnob(const KnobString& knob) const;

    // While loadKnob() loads a project saved by Natron 2.5 or earlier: a colorspace parameter of an OpenColorIO plug-in
    // that names a role of the blender configuration of Natron 2.5 gets the colorspace of that role
    // (Project::restoreNatron25OcioColorSpace()). knobsValues: the saved knobs of the node.
    void restoreNatron25OcioColorSpace(KnobString& knob, const std::list<KnobSerializationPtr>& knobsValues);

    // While loadKnob() loads a project: the colorspace that a colorspace parameter of an OpenColorIO plug-in loaded,
    // before the plug-in may replace a name that its configuration doesn't have (Project::noteLoadedOcioColorSpace())
    void noteLoadedOcioColorSpace(KnobString& knob);

public:

    void restoreUserKnobs(const NodeSerialization& serialization);

    void setPagesOrder(const std::list<std::string>& pages);

    std::list<std::string> getPagesOrder() const;

    bool isNodeCreated() const;

    bool isGLFinishRequiredBeforeRender() const;

    void refreshAcceptedBitDepths();

    /**
     * @brief Quits any processing on going on this node, this call is non blocking
     **/
    void quitAnyProcessing_non_blocking();
    void quitAnyProcessing_blocking(bool allowThreadsToRestart);

    /**
     * @brief Returns true if all processing threads controlled by this node have quit
     **/
    bool areAllProcessingThreadsQuit() const;

    /* @brief Similar to quitAnyProcessing except that the threads aren't destroyed
     * This is called when a node is deleted by the user
     */
    void abortAnyProcessing_non_blocking();
    void abortAnyProcessing_blocking();

    /*Never call this yourself. This is needed by OfxEffectInstance so the pointer to the live instance
     * is set earlier.
     */
    void setEffect(const EffectInstancePtr& liveInstance);

    EffectInstancePtr getEffectInstance() const;

    /**
     * @brief Returns true if the node is a multi-instance node, that is, holding several other nodes.
     * e.g: the Tracker node.
     **/
    bool isMultiInstance() const;

    NodePtr getParentMultiInstance() const;

    ///Accessed by the serialization thread, but mt safe since never changed
    std::string getParentMultiInstanceName() const;

    void getChildrenMultiInstance(NodesList* children) const;

    /**
     * @brief Returns the hash value of the node, or 0 if it has never been computed.
     **/
    U64 getHashValue() const;

    /**
     * @brief Recomputes the hashes after a change of the inputs of this node: its own hash, the hashes downstream, and,
     * for a group, the hashes of the nodes inside it that read its inputs. While a node tree is created
     * (CreatingNodeTreeFlag_RAII: a paste, a PyPlug instance, a Python project), this is done when the outermost tree
     * creation ends (AppInstance::setIsCreatingNodeTree()), once the whole tree is connected (#1847). On project load,
     * the hashes are computed from the saved knobs ages when the input-related data are refreshed
     * (refreshAllInputRelatedData()).
     **/
    void computeHashAfterInputChange();

    virtual std::string getCacheID() const OVERRIDE FINAL;

    /**
     * @brief Forwarded to the live effect instance
     **/
    void beginEditKnobs();

    // the last editor of the node is gone (see EffectInstance::endEditKnobs())
    void endEditKnobs();

    /**
     * @brief Forwarded to the live effect instance
     **/
    const std::vector<KnobIPtr> & getKnobs() const;

    /**
     * @brief When frozen is true all the knobs of this effect read-only so the user can't interact with it.
     * @brief This function will be called on all input nodes as well
     **/
    void setKnobsFrozen(bool frozen);


    /**
     * @brief Returns the Viewers downstream of this node (this node included), each once, in the order of a depth-first
     * walk through the outputs (getOutputsWithGroupRedirection()) that visits each node once and doesn't go past a
     * Viewer. The walk is iterative (#1950). Takes the locks of getOutputsWithGroupRedirection() one call at a time, and
     * no other lock.
     **/
    std::list<ViewerInstance*> getConnectedViewers() const;

    /**
     * @brief The same for the output nodes (isOutput(): Writers, DiskCache, Viewers...) other than GroupOutput nodes: the
     * walk doesn't go past an output node.
     **/
    std::list<OutputEffectInstance*> getConnectedOutputNodes() const;

    /**
     * @brief Forwarded to the live effect instance
     **/
    int getMajorVersion() const;

    /**
     * @brief Forwarded to the live effect instance
     **/
    int getMinorVersion() const;


    /**
     * @brief Forwarded to the live effect instance
     **/
    bool isInputNode() const;

    /**
     * @brief Forwarded to the live effect instance
     **/
    bool isOutputNode() const;

    /**
     * @brief Forwarded to the live effect instance
     **/
    bool isOpenFXNode() const;

    /**
     * @brief Returns true if the node is either a roto  node
     **/
    bool isRotoNode() const;

    /**
     * @brief Returns true if this node is a tracker
     **/
    bool isTrackerNodePlugin() const;

    bool isPointTrackerNode() const;

    /**
     * @brief Returns true if this node is a backdrop
     **/
    bool isBackdropNode() const;

    /**
     * @brief Returns true if the node is a rotopaint node
     **/
    bool isRotoPaintingNode() const;

    ViewerInstance* isEffectViewer() const;
    NodeGroup* isEffectGroup() const;

    /// The decoder (encoder) of this node if it is a Read (Write) node, null if it has none yet (no file name) or for
    /// another node
    NodePtr getEmbeddedPluginNode() const;

    /**
     * @brief Returns a pointer to the rotoscoping context if the node is in the paint context, otherwise NULL.
     **/
    RotoContextPtr getRotoContext() const;
    TrackerContextPtr getTrackerContext() const;

    U64 getRotoAge() const;

    /**
     * @brief Forwarded to the live effect instance
     **/
    int getNInputs() const;

    /// Whether the inputs exist (Node::initializeInputs()): before, during the creation of the effect, none is
    /// connected, and getInput() must not be asked. A multi-instance child answers for its parent, whose inputs
    /// getInput() gives it.
    bool areInputsInitialized() const;

    /**
     * @brief Returns true if the given input supports the given components. If inputNb equals -1
     * then this function will check whether the effect can produce the given components.
     **/
    bool isSupportedComponent(int inputNb, const ImagePlaneDesc& comp) const;

    /**
     * @brief Returns the most appropriate components that can be supported by the inputNb.
     * If inputNb equals -1 then this function will check the output components.
     **/
    ImagePlaneDesc findClosestSupportedComponents(int inputNb, const ImagePlaneDesc& comp) const;
    static ImagePlaneDesc findClosestInList(const ImagePlaneDesc& comp,
                                            const std::list<ImagePlaneDesc> &components,
                                            bool multiPlanar);

    ImageBitDepthEnum getBestSupportedBitDepth() const;
    bool isSupportedBitDepth(ImageBitDepthEnum depth) const;
    ImageBitDepthEnum getClosestSupportedBitDepth(ImageBitDepthEnum depth);

    /**
     * @brief Returns the components and index of the channel to use to produce the mask.
     * None = -1
     * R = 0
     * G = 1
     * B = 2
     * A = 3
     **/
    int getMaskChannel(int inputNb, const std::list<ImagePlaneDesc>& availableLayers, ImagePlaneDesc* comps) const;

    int isMaskChannelKnob(const KnobI* knob) const;

    /**
     * @brief The checkbox of the mask (or channel selector) of the input inputNb, null if it has none
     **/
    KnobBoolPtr getMaskEnabledKnob(int inputNb) const;

    /**
     * @brief Returns whether masking is enabled or not
     **/
    bool isMaskEnabled(int inputNb) const;

    // A mask clip of an OpenFX effect that is not optional (kOfxImageClipPropIsMask without kOfxImageClipPropOptional):
    // always enabled, with no checkbox, and required for a render
    bool isRequiredMask(int inputNb) const;

    /**
     * @brief Returns a pointer to the input Node at index 'index'
     * or NULL if it couldn't find such node.
     * MT-safe
     * This function uses thread-local storage because several render thread can be rendering concurrently
     * and we want the rendering of a frame to have a "snap-shot" of the tree throughout the rendering of the
     * frame.
     *
     * DO NOT CALL THIS ON THE SERIALIZATION THREAD, INSTEAD PREFER USING getInputNames()
     **/
    NodePtr getInput(int index) const;

    /**
     * @brief Returns the input as seen on the gui. This is not necessarily the same as the value returned by getInput.
     **/
    NodePtr getGuiInput(int index) const;

    /**
     * @brief Same as getInput except that it doesn't do group redirections for Inputs/Outputs
     **/
    NodePtr getRealInput(int index) const;

    NodePtr getRealGuiInput(int index) const;

private:

    NodePtr getInputInternal(bool useGuiInput, bool useGroupRedirections, int index) const;

public:

    /**
     * @brief Returns the input index of the node if it is an input of this node, -1 otherwise.
     **/
    int getInputIndex(const Node* node) const;

    /**
     * @brief Returns true if the node is currently executing the onInputChanged handler.
     **/
    bool duringInputChangedAction() const;

    /**
     *@brief Returns the inputs of the node as the Gui just set them.
     * The vector might be different from what getInputs_other_thread() could return.
     * This can only be called by the main thread.
     **/
    const std::vector<NodeWPtr> & getInputs() const WARN_UNUSED_RETURN;
    const std::vector<NodeWPtr> & getGuiInputs() const WARN_UNUSED_RETURN;
    std::vector<NodeWPtr> getInputs_copy() const WARN_UNUSED_RETURN;

    /**
     * @brief Returns the input that the node n is connected to in the graph (getGuiInputs()), for an edit of it,
     * -1 if none.
     **/
    int inputIndex(const NodePtr& n) const;

    const std::vector<std::string> & getInputLabels() const;
    std::string getInputLabel(int inputNb) const;

    std::string getInputHint(int inputNb) const;

    void setInputLabel(int inputNb, const std::string& label);

    void setInputHint(int inputNb, const std::string& hint);

    bool isInputVisible(int inputNb) const;

    void setInputVisible(int inputNb, bool visible);

    int getInputNumberFromLabel(const std::string& inputLabel) const;

    bool isInputOnlyAlpha(int inputNb) const;

    bool isInputConnected(int inputNb) const;

    bool hasOutputConnected() const;

    bool hasInputConnected() const;

    bool hasOverlay() const;

    bool hasMandatoryInputDisconnected() const;

    bool hasAllInputsConnected() const;

    /**
     * @brief This is used by the auto-connection algorithm.
     * When connecting nodes together this function helps determine
     * on which input it should connect a new node.
     * It returns the first non optional empty input or the first optional
     * empty input if they are all optionals, or -1 if nothing matches the 2 first conditions..
     * if all inputs are connected (in the graph: getGuiInputs()). getPreferredInput(), which renders call, returns a
     * connected input of the render.
     **/
    virtual int getPreferredInputForConnection()  const;
    virtual int getPreferredInput() const;

    NodePtr getPreferredInputNode() const;

    void setRenderThreadSafety(RenderSafetyEnum safety);
    RenderSafetyEnum getCurrentRenderThreadSafety() const;

    /**
     * @brief The render thread safety to use for a plug-in whose own safety is pluginSafety, when
     * multithreading is enabled or disabled for it in the preferences. Disabling multithreading can
     * only make rendering safer: it turns FullySafe into InstanceSafe, but an Unsafe plug-in stays
     * Unsafe, so that it keeps its per-plug-in render lock (kOfxImageEffectRenderUnsafe).
     **/
    static RenderSafetyEnum applyMultiThreadingPreference(RenderSafetyEnum pluginSafety, bool multiThreadingEnabled);
    void revertToPluginThreadSafety();

    void setCurrentOpenGLRenderSupport(PluginOpenGLRenderSupport support);

    /// enableGPURendering allows the GPU APIs
    bool isGPURenderingAllowedByNode() const;
    /// The GPU API order of this node, as a list (GPUApiList): its own, else its plug-in's in the Preferences, else the
    /// Preferences'. *level (if not null): which one. inherited: without its own, what an empty one gives.
    std::string getGPUApiOrderList(GPUApiOrderLevel* level = nullptr, bool inherited = false) const;
    /// that list as the APIs that this node may render with: it depends on whether its plug-in can render on the CPU
    GPUApiOrder getGPUApiOrder() const;
    /// Why the node can't render, if its plug-in can't render on the CPU and its GPU API order names none of the GPU APIs
    /// that the plug-in supports (a list set by a script); "" otherwise
    QString getGPUApisNotInOrderMessage() const;
    /// what allows api for a render of this node, the device excepted (chooseGPUApi())
    GPUApiLevels getGPUApiLevels(GPUApi api) const;
    /// This node renders on the GPU only between nodes that render there (GPUOnlyInChain.h): its plug-in asks for it, it
    /// can render on the CPU, and the user gave no GPU API order to the node or to its plug-in, which is followed as it is
    bool isGPUOnlyInChain() const;
    PluginOpenGLRenderSupport getCurrentOpenGLRenderSupport() const;

    /**
     * @brief Attaching an OpenGL context to the effect failed (kOfxActionOpenGLContextAttached returned
     * kOfxStatFailed): the effect is not rendered with OpenGL any more (getCurrentOpenGLRenderSupport()
     * returns ePluginOpenGLRenderSupportNone, or the render fails if it needs OpenGL), until it changes
     * its OpenGL render support.
     **/
    // returns true if it was not set before
    bool setOpenGLContextAttachFailed();
    bool hasOpenGLContextAttachFailed() const;

    /**
     * @brief The plug-in of the node returned kOfxStatUnlicensed from kOfxImageEffectActionBeginSequenceRender or
     * kOfxImageEffectActionRender, which Natron calls with kOfxImageEffectPropBehaviourWhenUnlicensed set to
     * kOfxUnlicensedContinue: it rendered, "typically watermarked or a placeholder" (ofxImageEffect.h, OFX after
     * 1.5.1). Kept while its images may stay in the cache: a render to disk of a node downstream warns that its frames
     * may be degraded or watermarked (DefaultScheduler::onRenderStopped()). Reset when every cache is cleared
     * (AppManager::clearAllCaches()), not when only this node's images are removed (removeAllImagesFromCache()): the
     * images of the nodes downstream may keep its watermark. The next unlicensed render sets it again. Not saved: images
     * of a DiskCache node restored in a later session don't warn. Thread-safe.
     **/
    void setRenderedUnlicensed();
    void resetRenderedUnlicensed();
    bool hasRenderedUnlicensed() const;

    /**
     * @brief If the plug-in, or its instance (CPU "false" with OpenGL "true"), needs OpenGL rendering and this
     * process can't render with OpenGL, the reason, for the user. Empty otherwise.
     **/
    QString getOpenGLRenderUnavailableMessage() const;

    SequentialPreferenceEnum getCurrentSequentialRenderSupport() const;

    void setCurrentCanTransform(bool support);
    bool getCurrentCanTransform() const;

    void setCurrentSupportTiles(bool support);
    bool getCurrentSupportTiles() const;

    void refreshDynamicProperties();

    bool isRenderScaleSupportEnabledForPlugin() const;

    bool isMultiThreadingSupportEnabledForPlugin() const;

    //////////////////////ROTO-PAINT related functionalities//////////////////////
    //////////////////////////////////////////////////////////////////////////////

    void prepareForNextPaintStrokeRender();

    //Used by nodes below the rotopaint tree to optimize the RoI
    void setLastPaintStrokeDataNoRotopaint();
    void invalidateLastPaintStrokeDataNoRotopaint();

    void getPaintStrokeRoD(double time, RectD* bbox) const;
    RectD getPaintStrokeRoD_duringPainting() const;

    bool isLastPaintStrokeBitmapCleared() const;
    void clearLastPaintStrokeRoD();
    void getLastPaintStrokePoints(double time,
                                  unsigned int mipmapLevel,
                                  std::list<std::list<std::pair<Point, double> > >* strokes,
                                  int* strokeIndex) const;
    ImagePtr getOrRenderLastStrokeImage(unsigned int mipmapLevel,
                                        double par,
                                        const ImagePlaneDesc& components,
                                        ImageBitDepthEnum depth) const;

    void setWhileCreatingPaintStroke(bool creating);
    bool isDuringPaintStrokeCreation() const;
    ////////////////////////////////////////////////////////////////////////////////////
    ////////////////////////////////////////////////////////////////////////////////////

    void setProcessChannelsValues(bool doR, bool doG, bool doB, bool doA);

private:

    int getPreferredInputInternal(bool connected) const;

public:


    /**
     * @brief Returns in 'outputs' one (output node, input number) pair per link
     * from this node to an output node. An output node connected to this node
     * through several of its inputs appears once per input (#1168).
     **/
    void getOutputsConnectedToThisNode(std::list<std::pair<NodePtr, int> >* outputs);

    /**
     * @brief The same for the links that the graph shows, which differ from those of the render while a change made
     * during a render waits for its end (dequeueActions()): an edit of the graph uses these. Main thread only.
     **/
    std::vector<std::pair<NodePtr, int> > getGuiOutputLinks() const;

    const NodesWList & getOutputs() const;
    const NodesWList & getGuiOutputs() const;
    void getOutputs_mt_safe(NodesWList& outputs) const;

    /**
     * @brief Same as above but enters into subgroups
     **/
    void getOutputsWithGroupRedirection(NodesList& outputs) const;

    // The nodes that the walks of the input-related data (markInputRelatedDataDirtyRecursive(),
    // refreshInputRelatedDataRecursiveInternal(), EffectInstance::refreshMetadata_recursive()) visit after this one:
    // its outputs, one node at a time. Unlike
    // getOutputsWithGroupRedirection(), they don't jump over the containers: from a Group node, its Input nodes; from
    // an Output node (or the output node of a Precomp), the outputs of its Group (or Precomp) node; else the outputs
    // of this node, Group nodes included (#2100). The outputs of a Group node are not listed: their data depends on
    // the inputs of the Group only through its Input nodes, so a Group without Input nodes, or whose Input nodes lead
    // to nothing, doesn't reach them, which is correct.
    void getInputRelatedDataOutputs(NodesList& outputs) const;

    /**
     * @brief Each input name is appended to the vector, in the same order
     * as they are in the internal inputs vector. Disconnected inputs are
     * represented as empty strings.
     **/
    void getInputNames(std::map<std::string, std::string> & inputNames) const;

    enum CanConnectInputReturnValue
    {
        eCanConnectInput_ok = 0,
        eCanConnectInput_indexOutOfRange,
        eCanConnectInput_inputAlreadyConnected,
        eCanConnectInput_givenNodeNotConnectable,
        eCanConnectInput_groupHasNoOutput,
        eCanConnectInput_graphCycles,
        eCanConnectInput_differentPars,
        eCanConnectInput_differentFPS,
        eCanConnectInput_multiResNotSupported,
    };

    /**
     * @brief Returns true if a connection is possible for the given input number of the current node
     * to the given input.
     **/
    Node::CanConnectInputReturnValue canConnectInput(const NodePtr& input, int inputNumber) const;


    /** @brief Adds the node parent to the input inputNumber of the
     * node. Returns true if it succeeded, false otherwise.
     * When returning false, this means an input was already
     * connected for this inputNumber. It should be removed
     * beforehand.
     */
    virtual bool connectInput(const NodePtr& input, int inputNumber);

    bool connectInputBase(const NodePtr& input,
                          int inputNumber)
    {
        return Node::connectInput(input, inputNumber);
    }

    /** @brief Removes the node connected to the input inputNumber of the
     * node. Returns the inputNumber if it could remove it, otherwise returns
       -1.
     */
    virtual int disconnectInput(int inputNumber);

    /** @brief Removes the node input of the
     * node inputs. Returns the inputNumber if it could remove it, otherwise returns
       -1.*/
    virtual int disconnectInput(Node* input);

    /**
     * @brief Same as:
       disconnectInput(inputNumber);
       connectInput(input,inputNumber);
     * Except that it is atomic
     **/
    bool replaceInput(const NodePtr& input, int inputNumber);

    /**
     * @brief replaceInput() for a connection that the graph already had (an undo, a change that is taken back): a node
     * that doesn't support multi-resolution doesn't check the size of input again, which may have changed since.
     **/
    bool restoreInput(const NodePtr& input, int inputNumber);

    void setNodeGuiPointer(const NodeGuiIPtr& gui);

    NodeGuiIPtr getNodeGui() const;

    bool isSettingsPanelVisible() const;

    bool isSettingsPanelMinimized() const;

    void onOpenGLEnabledKnobChangedOnProject(bool activated);

private:

    bool replaceInputInternal(const NodePtr& input, int inputNumber, bool useGuiValues, bool checkSize = true);

    int disconnectInputInternal(Node* input, bool useGuiInputs);

    void disconnectInputInternal(int inputNumber, bool useGuiInputs);


    bool isSettingsPanelVisibleInternal(std::set<const Node*>& recursionList) const;

public:

    bool isUserSelected() const;

    bool shouldCacheOutput(bool isFrameVaryingOrAnimated, double time, ViewIdx view, int visitsCount) const;

    /**
     * @brief Sets the position of the node on the nodegraph. Without a NodeGui (an application without a GUI,
     * NatronRenderer), the position, size and colour are kept by the node (see getGuiDataWithoutGui()).
     **/
    void setPosition(double x, double y);
    void getPosition(double *x, double *y) const;

    void setSize(double w, double h);
    void getSize(double* w, double* h) const;

    /**
     * @brief Get the colour of the node as it appears on the nodegraph. False if it has none: without a NodeGui,
     * if neither its project file nor setColor() gave it one.
     **/
    bool getColor(double* r, double *g, double* b) const;
    void setColor(double r, double g, double b);

    /**
     * @brief The colour of a new node on the nodegraph, from its kind (reader, writer...) or the group of its plug-in, as
     * set in the preferences.
     **/
    void getDefaultColor(double* r, double* g, double* b) const;

    /**
     * @brief Whether the node has GUI data: a NodeGui, or without one, the data of getGuiDataWithoutGui().
     **/
    bool hasGuiData() const;

    /**
     * @brief Without a NodeGui (an application without a GUI: NatronRenderer, natron-python), the GUI data that the
     * project file (setGuiDataWithoutGui()) or setPosition(), setSize() and setColor() gave the node, so that saving
     * the project keeps them (see Project::saveProjectInternal()). A copy, without children; null if there are none,
     * or if the node has a NodeGui.
     **/
    NodeGuiSerializationPtr getGuiDataWithoutGui() const;
    void setGuiDataWithoutGui(const NodeGuiSerialization& data);


    // the node's callbacks; nameOnly (if not null): KnobString::isCallbackNameOnly()
    std::string getKnobChangedCallback(bool* nameOnly = 0) const;
    std::string getInputChangedCallback(bool* nameOnly = 0) const;

    /**
     * @brief This is used exclusively by nodes in the underlying graph of the implementation of the RotoPaint.
     * Do not use that anywhere else.
     **/
    void attachRotoItem(const RotoDrawableItemPtr& stroke);
    RotoDrawableItemPtr getAttachedRotoItem() const;


    //This flag is used for the Roto plug-in and for the Merge inside the rotopaint tree
    //so that if the input of the roto node is RGB, it gets converted with alpha = 0, otherwise the user
    //won't be able to paint the alpha channel
    bool usesAlpha0ToConvertFromRGBToRGBA() const;
    void setUseAlpha0ToConvertFromRGBToRGBA(bool use);

protected:

    void runInputChangedCallback(int index);

private:

    /**
     * @brief Adds this node once to the render outputs of renderInput and once to the GUI outputs of guiInput (either
     * may be null, or both the same node). The render outputs of a node list the nodes that have it in their render
     * inputs, its GUI outputs those that have it in their GUI inputs, once per input: each list follows its own inputs,
     * which differ while a connection made during a render waits for dequeueActions().
     **/
    void addToOutputsOf(const NodePtr& renderInput, const NodePtr& guiInput);

    // Removes this node once from the render outputs of renderInput and once from the GUI outputs of guiInput.
    void removeFromOutputsOf(const NodePtr& renderInput, const NodePtr& guiInput);

    /**
     * @brief Follows the label of input (onInputLabelChanged()), or stops following it unless it is still in a slot of
     * the GUI inputs: one connection per node, however many slots it holds (two inputs of a viewer, A and B of a
     * Merge). Call them after the slots changed, without inputsMutex.
     **/
    void followInputLabel(const NodePtr& input);
    void stopFollowingInputLabelUnlessInput(const NodePtr& input);

public:

    /**
     * @brief Switches the 2 first inputs that are not a mask, if and only if they have compatible components/bitdepths
     **/
    void switchInput0And1();
    /*============================*/

    /**
     * @brief Forwarded to the live effect instance
     **/
    std::string getPluginID() const;


    /**
     * @brief Forwarded to the live effect instance
     **/
    std::string getPluginLabel() const;

    /**
     * @brief Returns the path to where the resources are stored for this plug-in
     **/
    std::string getPluginResourcesPath() const;

    void getPluginGrouping(std::list<std::string>* grouping) const;

    /**
     * @brief Forwarded to the live effect instance
     **/
    std::string getPluginDescription() const;

    /**
     * @brief Returns the absolute file-path to the plug-in icon.
     **/
    std::string getPluginIconFilePath() const;

    // These functions are gone in Natron 2.2
    std::string getPyPlugID() const;
    std::string getPyPlugLabel() const;
    std::string getPyPlugDescription() const;
    void getPyPlugGrouping(std::list<std::string>* grouping) const;
    // the grouping as the PyPlug scripts and the project files write it: "Other/My Tools"
    std::string getPyPlugGroupingString() const;
    std::string getPyPlugIconFilePath() const;
    int getPyPlugMajorVersion() const;

    /*============================*/
    AppInstancePtr getApp() const;

    /* @brief Make this node inactive. It will appear
       as if it was removed from the graph editor
       but the object still lives to allow
       undo/redo operations.
       @param outputsToDisconnect A list of the outputs whose inputs must be disconnected
       @param disconnectAll If set to true the parameter outputsToDisconnect is ignored and all outputs' inputs are disconnected
       @param reconnect If set to true Natron will attempt to re-connect disconnected output to an input of this node
       @param hideGui When true, the node gui will be notified so it gets hidden
     */
    void deactivate(const std::list<NodePtr> & outputsToDisconnect = std::list<NodePtr>(),
                    bool disconnectAll = true,
                    bool reconnect = true,
                    bool hideGui = true,
                    bool triggerRender = true,
                    bool unslaveKnobs = true);

    /**
     * @brief Unlinks listener, a parameter of another node (its expressions' holder is listenerEffect), from knob, a
     * parameter of this node, which is deleted: its dimensions linked to knob are unlinked, keeping their values, its
     * expressions are invalid ("Missing node"), and it is no longer an alias of knob. With recordForActivate, the links
     * removed are recorded for activate(), which restores them (an undo of the deletion).
     */
    void unlinkListenerOfDeletedKnob(EffectInstance* listenerEffect,
                                     const KnobIPtr& listener,
                                     const KnobIPtr& knob,
                                     bool recordForActivate);


    /* @brief Make this node active. It will appear
       again on the node graph.
       WARNING: this function can only be called
       after a call to deactivate() has been made.
     *
     * @param outputsToRestore Only the outputs specified that were previously connected to the node prior to the call to
     * deactivate() will be reconnected as output to this node.
     * @param restoreAll If true, the parameter outputsToRestore will be ignored.
     */
    void activate(const std::list<NodePtr> & outputsToRestore = std::list<NodePtr>(),
                  bool restoreAll = true,
                  bool triggerRender = true);

    /**
     * @brief Calls deactivate() and then remove the node from the project. The object will be destroyed
     * when the caller releases the reference to this Node
     * @param blockingDestroy If false, the destruction is deferred while the node, or a node in it, processes (until a
     * watcher thread has quit the processing, see stopDeferredDestruction_blocking()) or while a Python callback runs.
     * In background mode, where no event loop would end it, a destruction that only the processing defers is done at
     * once on the main thread, after the processing is quit.
     * @param autoReconnect If set to true, outputs connected to this node will try to connect to the input of this node automatically.
     **/
    void destroyNode(bool blockingDestroy, bool autoReconnect);

    /* If a destroyNode(false) deferred the destruction (the node or a node in it was processing), quits the
       processing of the node and of the nodes in it, stops the watcher thread that was quitting it, and drops the
       watcher: destroyNode(true) then ends the destruction. Called before the nodes of a group are destroyed, since
       the watcher of the group quits them too. Returns at once if no destruction is pending. Main thread only. */
    void stopDeferredDestruction_blocking();

    /* Marks the run of a Python callback of a node (onParamChanged, onInputChanged, onNodeCreated,
       onNodeDeletion) in this thread: while one runs, destroyNode(false) doesn't destroy the node at once,
       since the code that runs the callback may still use the node it destroys. */
    class PythonCallbackScope
    {
    public:
        PythonCallbackScope();
        ~PythonCallbackScope();
        PythonCallbackScope(const PythonCallbackScope&) = delete;
        PythonCallbackScope& operator=(const PythonCallbackScope&) = delete;

        static bool isRunning();
    };

    /**
     * @brief Marks the node for a deletion that the main thread does later (Effect.destroyLater(), called from a
     * render callback or another thread): from now on, no render of the node starts (a Write node's render, a
     * preview), until unmarkDestroyPending(). Any thread.
     * @returns False if the node was marked already: the deletion is pending.
     **/
    bool markDestroyPending();

    /**
     * @brief Called on the main thread once the deletion that markDestroyPending() announced was done (or is not
     * needed any more): the node is then deleted (destroyed, or deactivated in an undo group, which undo may revert).
     **/
    void unmarkDestroyPending();

    /// Whether markDestroyPending() was called and the main thread has not done the deletion yet. Any thread.
    bool isDestroyPending() const;

    /**
     * @brief While an object of this class exists, a render callback of the node (beforeRender, beforeFrameRender,
     * afterFrameRender, afterRender) runs, on any thread: the deletion that Effect.destroyLater() queued waits until
     * the callbacks of the node it deletes, and the callback that called it, have returned.
     **/
    class RenderCallbackScope
    {
        const NodePtr _node;
        // Alive while the callback runs (see runningCallbackOfThread())
        const std::shared_ptr<int> _running;
        const RenderCallbackScope* const _previous;

    public:
        explicit RenderCallbackScope(const NodePtr& node);
        ~RenderCallbackScope();
        RenderCallbackScope(const RenderCallbackScope&) = delete;
        RenderCallbackScope& operator=(const RenderCallbackScope&) = delete;

        /// The innermost render callback that runs on this thread: the pointer expires when it returns (it is
        /// expired at once if no render callback runs on this thread).
        static std::weak_ptr<int> runningCallbackOfThread();
    };

    /// Whether a render callback of the node runs (see RenderCallbackScope). Any thread.
    bool isRenderCallbackRunning() const;

private:

    void doDestroyNodeInternalEnd(bool autoReconnect);

public:


    /**
     * @brief Forwarded to the live effect instance
     **/
    KnobIPtr getKnobByName(const std::string & name) const;

    // The only knob of the node whose name (KnobI::getName()) equals name up to letter case, the exact name included;
    // null if none or several do. A parameter that its plug-in renamed by letter case only (#2935): loadKnob() and
    // Effect.getParam() find it so.
    KnobIPtr getKnobByNameUpToCase(const std::string& name) const;

    // Writes "Warning: parameter <savedName> loaded as <the name of knob>." in the error log, and prints it: loadKnob()
    // or Effect.getParam() mapped the saved parameter savedName to knob by letter case (#2964)
    void warnKnobLoadedByCase(const KnobI& knob, const std::string& savedName) const;

    /*@brief The derived class should query this to abort any long process
       in the engine function.*/
    bool aborted() const;

    bool makePreviewByDefault() const;

    void togglePreview();

    bool isPreviewEnabled() const;

    /**
     * @brief Makes a small 8bits preview image of size width x height of format ARGB32.
     * Pre-condition:
     *  - buf has been allocated for the correct amount of memory needed to fill the buffer.
     * Post-condition:
     *  - buf must not be freed or overflown.
     * It will serve as a preview on the node's graphical user interface.
     * This function is called directly by the GUI to display the preview.
     * In order to notify the GUI that you want to refresh the preview, just
     * call refreshPreviewImage(time).
     *
     * The width and height might be modified by the function, so their value can
     * be queried at the end of the function
     **/
    bool makePreviewImage(SequenceTime time, int *width, int *height, unsigned int* buf);

    /**
     * @brief Returns true if the node is currently rendering a preview image.
     **/
    bool isRenderingPreview() const;

    // No preview of this node starts until the matching allowPreviews() (the calls nest): this waits for the preview
    // being computed, if any, to end (previews are not interrupted)
    void forbidPreviews_blocking();
    void allowPreviews();


    /**
     * @brief Returns true if the node is active for use in the graph editor. MT-safe
     **/
    bool isActivated() const;

    /**
     * @brief Whether the node was deleted: deactivate() took it out of the graph, and it is kept only so that undo can
     * activate it again. A multi-instance node deactivated without hiding its GUI (the main instance of a Natron 1
     * tracker) stays in the graph and is not deleted, nor is a node that is not part of the project (the internal nodes
     * of a Roto item). Any thread (the Python API checks it, e.g. in an expression evaluated by a render).
     **/
    bool isDeleted() const;

    /**
     * @brief While an object of this class exists on the thread, the changes that a deleted node refuses
     * (refuseChangeIfDeleted()) are allowed: undo and redo change the inputs of deleted nodes while they restore the
     * graph (activate(), deactivate(), the undo commands). This is for the Engine's own work only: the Python API
     * checks every deleted node inside it too, and the callbacks that it runs on a deleted node run under a
     * CallbackUsesNode_RAII.
     **/
    class DeletedNodeChangesAllowed_RAII
    {
    public:
        DeletedNodeChangesAllowed_RAII();
        ~DeletedNodeChangesAllowed_RAII();
        DeletedNodeChangesAllowed_RAII(const DeletedNodeChangesAllowed_RAII&) = delete;
        DeletedNodeChangesAllowed_RAII& operator=(const DeletedNodeChangesAllowed_RAII&) = delete;
    };

    /**
     * @brief While a Python callback of a deleted node runs (its beforeNodeRemoval callback, which deactivate() runs
     * once the node is out of the graph), the Python API lets the callback use that node: the node of the innermost
     * such scope of the thread, or the deleted Group being removed that contains it, and every node inside it, are not
     * checked (see raiseIfNodeDeleted()). Every other deleted
     * node is, and the changes that a deleted node refuses (refuseChangeIfDeleted()) are refused in the callback,
     * also inside a DeletedNodeChangesAllowed_RAII.
     **/
    class CallbackUsesNode_RAII
    {
        const Node* _previousNode;
        int _previousAllowed;

    public:
        explicit CallbackUsesNode_RAII(const Node* node);
        ~CallbackUsesNode_RAII();
        CallbackUsesNode_RAII(const CallbackUsesNode_RAII&) = delete;
        CallbackUsesNode_RAII& operator=(const CallbackUsesNode_RAII&) = delete;
    };

    // Whether node is in what the running callback of the thread removes: the deleted Group being removed (the
    // outermost deleted Group that contains the callback's node, or that node) and every node inside it (see
    // CallbackUsesNode_RAII)
    static bool isNodeOfRunningCallback(const Node* node);

private:
    /**
     * @brief Whether a change of this node (its inputs, its script-name) must be refused because it was deleted, or
     * because input (if not null) was: then it writes "Node <name> was deleted" to the error log. A deleted node
     * refuses every change to its state; undo and redo restore it (see DeletedNodeChangesAllowed_RAII).
     **/
    bool refuseChangeIfDeleted(const Node* input = 0) const;

public:


    /**
     * @brief Use this function to post a transient message to the user. It will be displayed using
     * a dialog. The message can be of 4 types...
     * INFORMATION_MESSAGE : you just want to inform the user about something.
     * eMessageTypeWarning : you want to inform the user that something important happened.
     * eMessageTypeError : you want to inform the user an error occurred.
     * eMessageTypeQuestion : you want to ask the user about something.
     * The function will return true always except for a message of type eMessageTypeQuestion, in which
     * case it returns true only if the user pressed the 'Yes' button: false if the user answered 'No', or could not
     * be asked (use question() to tell these apart).
     * @param content The message you want to pass.
     **/
    bool message(MessageTypeEnum type, const std::string & content) const;

    /**
     * @brief Ask the user a yes/no question, in a modal dialog. Returns eStandardButtonYes or eStandardButtonNo,
     * the user's answer, or eStandardButtonNoButton if the user could not be asked: in background mode, from a
     * thread other than the main thread or one that holds an OpenGL context, or while the node is aborted.
     * message(eMessageTypeQuestion, content) is question(content) == eStandardButtonYes.
     **/
    StandardButtonEnum question(const std::string & content) const;

    /**
     * @brief Use this function to post a persistent message to the user. It will be displayed on the
     * node's graphical interface and on any connected viewer. The message can be of 3 types...
     * INFORMATION_MESSAGE : you just want to inform the user about something.
     * eMessageTypeWarning : you want to inform the user that something important happened.
     * eMessageTypeError : you want to inform the user an error occurred.
     * @param content The message you want to pass.
     **/
    void setPersistentMessage(MessageTypeEnum type, const std::string & content);

    /**
     * @brief Clears any message posted previously by setPersistentMessage.
     * This function will also be called on all inputs
     **/
    void clearPersistentMessage(bool recurse);

    /**
     * @brief The error of a render to disk tells why it failed: it stays until a parameter or a connection of the node
     * changes, or the next render to disk starts. clearErrorOfRenderToDisk() clears only such an error, and
     * clearMessageBeforePreview() any other message. clearMessageOfPlugin(), for a plug-in that clears its message, does the
     * same in a render (each render of a reader does, and another frame may be fine), but clears any message when the
     * plug-in is told of a change of its parameters.
     **/
    void clearErrorOfRenderToDisk(bool recurse);
    void clearMessageOfPlugin();
    void clearMessageBeforePreview();

private:

    enum MessageOriginEnum
    {
        eMessageOriginShown, // a viewer, a preview, or what the application asks, e.g. the region of definition
        eMessageOriginParamChange, // the action that tells the plug-in of a change of its parameters
        eMessageOriginRenderToDisk,
    };

    MessageOriginEnum getMessageOrigin() const; // of a message that this thread sets
    void setPersistentMessageFrom(MessageOriginEnum origin, MessageTypeEnum type, const std::string & content);

    enum ClearedMessageEnum
    {
        eClearedMessageAny,
        eClearedMessageErrorOfRenderToDisk, // only such an error
        eClearedMessageOther, // any message but such an error
    };

    void clearPersistentMessageUpstream(ClearedMessageEnum which);

    void clearPersistentMessageInternal(ClearedMessageEnum which);

public:


    void purgeAllInstancesCaches();

    bool notifyInputNIsRendering(int inputNb);

    void notifyInputNIsFinishedRendering(int inputNb);

    bool notifyRenderingStarted();

    void notifyRenderingEnded();

    int getIsInputNRenderingCounter(int inputNb) const;

    int getIsNodeRenderingCounter() const;

    /**
     * @brief forwarded to the live instance
     **/
    void setOutputFilesForWriter(const std::string & pattern);


    ///called by EffectInstance
    void registerPluginMemory(size_t nBytes);

    ///called by EffectInstance
    void unregisterPluginMemory(size_t nBytes);

    //see eRenderSafetyInstanceSafe in EffectInstance::renderRoI
    //only 1 clone can render at any time
    QMutex & getRenderInstancesSharedMutex();

    void refreshPreviewsRecursivelyDownstream(double time);

    void incrementKnobsAge();

    void incrementKnobsAge_internal();

public:


    U64 getKnobsAge() const;
    // and whether it was drawn in this session (a change of the node since its creation or its load, #1124)
    U64 getKnobsAge(bool* uniqueToSession) const;

    /**
     * @brief Gives this node the keys of its images in the caches that a project saved (its cache ID and its knobs
     * age), so that reopening the project reuses them, as Node::load() does for a .ntp (Effect.setCacheKeys(), which
     * a Python project calls once its nodes are made, #2004). The knobs age is given only if valuesDigest is the
     * digest of the values that the node has (getCacheKeysValuesDigest()): a node whose values are not the saved ones
     * (a script edited by hand, a plug-in that changed them) keeps its own age, so that it doesn't get the images of
     * the saved values. The cache ID is kept if another node has the given one (see initNodeScriptName()). While the
     * script of a Python project runs, the project sets them at the end of the load instead
     * (Project::noteCacheKeysOfPythonProject()). Main thread only.
     **/
    void setCacheKeys(const std::string& cacheID, U64 knobsAge, U64 valuesDigest);

private:

    // Gives this node the cache ID that a project saved, unless another node has it or another project gave it (see
    // setCacheKeys()); the images cached under its current ID are removed. Main thread only.
    void adoptSavedCacheID(const std::string& cacheID);

public:

    /**
     * @brief A digest of the values of the node, as a Python project writes them (exportAllNodeKnobs()), without the
     * state of its parameters (visible, enabled), which it saves with the knobs age of the node (see setCacheKeys()).
     * Main thread only.
     **/
    U64 getCacheKeysValuesDigest();

    /**
     * @brief The active nodes (internal nodes included) with a parameter that reads a parameter of this node, or of a
     * node inside it, by an expression or a link (KnobI::getListeners()): their images depend on its values, although
     * they may not be downstream of it.
     **/
    NodesList getNodesReadingKnobs();

    /// The same for the given parameters (those of the project, for example), without the nodes inside it
    static NodesList getNodesReadingKnobs(const KnobsVec& knobs);

    /**
     * @brief The two steps of the end of a Python project load that give the nodes the cache IDs that the script asked
     * for: first every node gives its ID back, then each one takes the one it asked for, so that the ID that a node
     * got when it was made, e.g. "Group1" for a Group renamed later, doesn't keep another node of the project from
     * getting its own ID. A node whose ID another node of this process holds gets the one it had, or another one.
     **/
    void releaseCacheIDForPythonProject();
    void reserveCacheIDForPythonProject(const std::string& cacheID);

    void onAllKnobsSlaved(bool isSlave, KnobHolder* master);

    void onKnobSlaved(const KnobIPtr& slave, const KnobIPtr& master, int dimension, bool isSlave);

    NodePtr getMasterNode() const;

    //When creating a Reader or Writer node, this is a pointer to the "bundle" node that the user actually see.
    NodePtr getIOContainer() const;
    // The effect of getIOContainer(), null if none, which the render threads use: a render through the Read or Write
    // node holds that effect, also once the Read or Write node has let it go (it is being destroyed, while its decoder
    // or encoder still renders for it, see ReadNode::destroyEmbeddedReader())
    EffectInstancePtr getIOContainerEffect() const;

    /**
     * @brief Attempts to lock an image for render. If it successfully obtained the lock,
     * the thread can continue and render normally. If another thread is currently
     * rendering that image, this function will wait until the image is available for render again.
     * This is used internally by EffectInstance::renderRoI
     **/
    void lock(const ImagePtr& entry);
    bool tryLock(const ImagePtr& entry);
    void unlock(const ImagePtr& entry);


    void beginInputEdition();

    void endInputEdition(bool triggerRender);

    /**
     * @param isInputA Whether a Viewer shows the input as A, or as B.
     * @param byUser Whether the user connected the input: otherwise a node tree creation did, while the node was being
     * rendered (see dequeueActions()), and as in a node tree creation, the plug-in is told of its inputs as after a
     * project load, and a Viewer still shows the inputs that it showed.
     **/
    void onInputChanged(int inputNb, bool isInputA = true, bool byUser = true);

    /**
     * @brief Called once on each node of a project that was just loaded, when all its nodes, links and input
     * connections are restored and the clip preferences are computed, before the first render: tells the plug-in of
     * the knobs that changed since its create instance action, in a node that a PyPlug's script made
     * (notifyKnobsChangedSinceCreateInstance()), then calls
     * EffectInstance::onInputsRestoredAfterProjectLoad() if EffectInstance::wantsInputsRestoredAfterProjectLoad(), with
     * the render thread storage of the caller if it covers this node (see createRenderArgsForInstanceChanged()).
     * The knob changed handlers aren't called while a project is loading: the caller records the holders whose knob
     * values change meanwhile (the effect, and those that follow its knobs through links and expressions) with a
     * KnobHolder::ValueChangesRecorder, and gives their nodes a new age and refreshes their input related data.
     **/
    void onInputsRestoredAfterProjectLoad();

    /**
     * @brief Whether onInputsRestoredAfterProjectLoad() does something:
     * EffectInstance::wantsInputsRestoredAfterProjectLoad(), or the values that the plug-in saw in its create instance
     * action, in a node that a PyPlug's script made while the project loaded (recordKnobsSeenByCreateInstance()).
     **/
    bool wantsInputsRestoredAfterProjectLoad() const WARN_UNUSED_RETURN;

    // Forgets the values recorded by recordKnobsSeenByCreateInstance(): the load ended without telling the plug-in
    void forgetKnobsSeenByCreateInstance();

    /**
     * @brief The load that restored the knobs (a project, a node tree created from a serialization) has finished:
     * the menus restored by their saved index forget their saved option (KnobChoice::forgetSavedOption()), and the
     * mask checkboxes restored from a file of Natron 2.6 follow their inputs again (refreshMaskEnabledNess()). The
     * plug-in is told of the menus whose value that changes (notifyMenusChangedAtLoadEnd()).
     **/
    void forgetSavedChoiceOptions();

    /**
     * @brief The load gave the plug-in, which has created its instance, other values of knobs (menus that lost the
     * missing option that the load appended, KnobChoice::removeMissingOptionAppendedAtLoad()) without telling it: it
     * gets kOfxActionInstanceChanged for each, in one bracket, and the node gets a new age and refreshes its input
     * related data, which the plug-in computed from the old values. The reason is kOfxChangePluginEdited, as for the
     * knobs of a loaded project (notifyKnobsChangedSinceCreateInstance()), not kOfxChangeUserEdited, which a preset's
     * values get (notifyKnobChanges()): the value is the host's restoration of the loaded one, not a user's choice,
     * and plug-ins apply a user edit's side effects (resetting other parameters) on kOfxChangeUserEdited. The values
     * that the plug-in changes then are recorded by the caller's KnobHolder::ValueChangesRecorder, if any (the
     * restoration itself is not: it is the loaded value). An exception from the plug-in's actions is logged, not
     * thrown: the callers run at the end of a load, some in a destructor
     * (AppInstance::notifyInputsConnectedInNodeTree()), and the next nodes are told all the same.
     **/
    void notifyMenusChangedAtLoadEnd(const std::vector<KnobIPtr>& knobs);

    /**
     * @brief A render thread storage on the tree of this node, at the current frame, as for an instance changed action
     * (see onInputChanged()): set while the returned object exists.
     **/
    ParallelRenderArgsSetterPtr createRenderArgsForInstanceChanged();

    bool onEffectKnobValueChanged(KnobI* what, ValueChangedReasonEnum reason);

    /**
     * @brief A script chose the option chosenIndex of the choice knob (ChoiceParam.set(), setValue(),
     * setValueAtTime()), whether the value changed or not: a mask channel that a project of Natron 2.5 left at None
     * with its checkbox checked is then unchecked when None is chosen, as a set of None did in Natron 2.5.0. Any
     * thread; the change is made on the main thread.
     **/
    void onMaskChannelChosenByScript(const KnobIPtr& knob, int chosenIndex);

    // Not rendered at the current frame: disabled (its Disable parameter, its plug-in unavailable, or a disabled Group
    // or Read or Write node that contains it), or outside its lifetime
    bool isNodeDisabled() const;

    /**
     * @brief The node can't render on this host: a placeholder (PlaceholderNode), or a node of a plug-in that is not
     * offered (Plugin::isOffered(): it needs a GPU API that the host has no device for). It is disabled, whatever its
     * Disable parameter, which keeps its value (a project saves it), and its persistent message says why
     * (getPersistentMessage()) from the load on, without a render (#2800).
     **/
    bool isPluginUnavailable() const;

    /**
     * @brief Updates isPluginUnavailable() and its message, once the node is made, and after the plug-ins offered
     * changed (AppManager::refreshOfferedPlugins()): a change of state changes the hash of the node, as a change of its
     * Disable parameter does, and tells the GUI; the caller renders the viewers again. Returns whether the state
     * changed. Main thread.
     **/
    bool refreshPluginAvailability();

    // Disabled at every frame (isNodeDisabled() without the lifetime): the metadata, which doesn't depend on the
    // frame, is the plug-in's only if this is false (EffectInstance::getPreferredMetadata_public())
    bool isNodeDisabledIgnoringLifetime() const;

    void setNodeDisabled(bool disabled);

    KnobBoolPtr getDisabledKnob() const;

    bool isLifetimeActivated(int *firstFrame, int *lastFrame) const;

    std::string getNodeExtraLabel() const;

    /**
     * @brief Show keyframe markers on the timeline. The signal to refresh the timeline's gui
     * will be emitted only if emitSignal is set to true.
     * Calling this function without calling hideKeyframesFromTimeline() has no effect.
     **/
    void showKeyframesOnTimeline(bool emitSignal);

    /**
     * @brief Hide keyframe markers on the timeline. The signal to refresh the timeline's gui
     * will be emitted only if emitSignal is set to true.
     * Calling this function without calling showKeyframesOnTimeline() has no effect.
     **/
    void hideKeyframesFromTimeline(bool emitSignal);

    bool areKeyframesVisibleOnTimeline() const;

    /**
     * @brief The given label is appended in the node's label but will not be editable
     * by the user from the settings panel.
     * If a custom data tag is found, it will replace any custom data.
     **/
    void replaceCustomDataInlabel(const QString & data);

    // Writes the text of the node (its sublabel, e.g. the file of a Read) in a label that doesn't have it, as when
    // the node is loaded
    void restoreSublabel();

    /**
     * @brief The nodes on the paths from this node up to target through the inputs (getInput(), with the group
     * redirections), this node and target included, or none if target is neither this node nor upstream of it. The
     * walk doesn't go upstream of target. The nodes are in the order in which the recursion
     *     visit(n) { if (n leads to target) { add n; if (n != target) { for (input : inputs of n) visit(input); } } }
     * first reaches them, but each node is visited once: that recursion is exponential on chains of diamonds (#1628).
     * Takes the locks of getInput() one at a time, and no other lock.
     **/
    NodesList getNodesOnPathsUpstreamTo(const Node* target) const;


    /**
     * @brief Updates the sub label knob: e.g for the Merge node it corresponds to the
     * operation name currently used and visible on the node
     **/
    void updateEffectLabelKnob(const QString & name);

    /**
     * @brief Returns true if an effect should be able to connect this node.
     **/
    bool canOthersConnectToThisNode() const;

    /**
     * @brief Clears any pointer referring to the last rendered image
     **/
    void clearLastRenderedImage();

    struct KnobLink
    {
        ///The knob being slaved
        KnobIWPtr slave;
        KnobIWPtr master;

        ///The master node to which the knob is slaved to
        NodeWPtr masterNode;

        ///The dimension being slaved, -1 if irrelevant
        int dimension;
    };

    void getKnobsLinks(std::list<KnobLink> & links) const;

    /*Initialises inputs*/
    void initializeInputs();

    /**
     * @brief Forwarded to the live effect instance
     **/
    void initializeKnobs(bool loadingSerialization);

    void checkForPremultWarningAndCheckboxes();

    void findPluginFormatKnobs();

private:

    // isNodeDisabled(), with the lifetime at the current frame or without
    bool isNodeDisabled_internal(bool atCurrentFrame) const;

    void initializeDefaultKnobs(bool loadingSerialization);

    void findPluginFormatKnobs(const KnobsVec & knobs, bool loadingSerialization);

    void findRightClickMenuKnob(const KnobsVec& knobs);

    void createNodePage(const KnobPagePtr& settingsPage);

    void createInfoPage();

    void createHostMixKnob(const KnobPagePtr& mainPage);

    void createMaskSelectors(const std::vector<std::pair<bool, bool> >& hasMaskChannelSelector,
                             const std::vector<std::string>& inputLabels,
                             const KnobPagePtr& mainPage,
                             bool addNewLineOnLastMask,
                             KnobIPtr* lastKnobCreated);

    KnobPagePtr getOrCreateMainPage();

    void createLabelKnob(const KnobPagePtr& settingsPage, const std::string& label);

    void findOrCreateChannelEnabled(const KnobPagePtr& mainPage);

    void createChannelSelectors(const std::vector<std::pair<bool, bool> >& hasMaskChannelSelector,
                                const std::vector<std::string>& inputLabels,
                                const KnobPagePtr& mainPage,
                                KnobIPtr* lastKnobBeforeAdvancedOption);

public:


    void onSetSupportRenderScaleMaybeSet(int support);

    bool useScaleOneImagesWhenRenderScaleSupportIsDisabled() const;

    /**
     * @brief Fills keyframes with all different keyframes time that all parameters of this
     * node have. Some keyframes might appear several times.
     **/
    void getAllKnobsKeyframes(std::list<SequenceTime>* keyframes);


    void setNodeIsRendering(std::list<NodeWPtr>& nodes);
    void unsetNodeIsRendering();

    /**
     * @brief Returns true if the parallel render args thread-storage is set
     **/
    bool isNodeRendering() const;

    // (in a render to disk, only true for an error of a render to disk: Natron sets the error of a render only if the node
    // has no message, and the other messages don't say why this render failed. hasAnyPersistentMessage() is for any message)
    bool hasPersistentMessage() const;

    // Persistent messages are stamped in the order they are set: nextPersistentMessageStamp() gives a stamp later than
    // those of the messages set so far, and hasPersistentMessageSetBefore(stamp) tells whether the node whose message
    // hasPersistentMessage() reads (the Read or Write node of a decoder or encoder) has one that was set before it
    // (EffectInstance::clearPersistentMessage()).
    static U64 nextPersistentMessageStamp();

    bool hasPersistentMessageSetBefore(U64 stamp) const;

    bool hasAnyPersistentMessage() const;

    void getPersistentMessage(QString* message, int* type, bool prefixLabelAndType = true) const;


    /**
     * @brief Attempts to detect cycles considering input being an input of this node.
     * Returns true if it couldn't detect any cycle, false otherwise.
     **/
    bool checkIfConnectingInputIsOk(Node* input) const;

    /**
     * @brief The number of nodes that the cycle checks of checkIfConnectingInputIsOk() visited since the start, for the
     * tests that check that connecting a node costs the same whatever the size of the graph.
     **/
    static unsigned long long getCycleCheckVisitsCount();

    bool isForceCachingEnabled() const;


    /**
     * @brief Declares to Python all parameters as attribute of the variable representing this node.
     **/
    void declarePythonFields();

private:
    /**
     * @brief Declares to Python all parameters, roto, tracking attributes
     * This is called in activate() whenever the node was deleted
     **/
    void declareAllPythonAttributes();

public:
    /**
     * @brief Set the node name.
     * Throws a run-time error with the message in case of error
     **/
    void setScriptName(const std::string & name);

    void setScriptName_no_error_check(const std::string & name);


    /**
     * @brief The node unique name.
     **/
    const std::string & getScriptName() const;
    std::string getScriptName_mt_safe() const;

    /**
       @brief Returns the name of the node, prepended by the name of all the group containing it, e.g:
     * - a node in the "root" project would be: Blur1
     * - a node within the group 1 of the project would be : <g>group1</g>Blur1
     * - a node within the group 1 of the group 1 of the project would be : <g>group1</g><g>group1</g>Blur1
     **/
    std::string getFullyQualifiedName() const;

    void setLabel(const std::string& label);

    const std::string& getLabel() const;
    std::string getLabel_mt_safe() const;
    // the node's callbacks; nameOnly (if not null): KnobString::isCallbackNameOnly()
    std::string getBeforeRenderCallback(bool* nameOnly = 0) const;
    std::string getBeforeFrameRenderCallback(bool* nameOnly = 0) const;
    std::string getAfterRenderCallback(bool* nameOnly = 0) const;
    std::string getAfterFrameRenderCallback(bool* nameOnly = 0) const;
    std::string getAfterNodeCreatedCallback(bool* nameOnly = 0) const;
    std::string getBeforeNodeRemovalCallback(bool* nameOnly = 0) const;

    void onFileNameParameterChanged(KnobI* fileKnob);

    /**
     * @brief For writers: hide the Views parameter of WriteOIIO if the file name has a %v or %V view
     * pattern (each view is written to its own file, see OutputEffectInstance::renderFullSequence()).
     * Otherwise its visibility is left as the plug-in set it: WriteOIIO shows it only for the formats
     * that can hold several views in a single file (EXR).
     **/
    void refreshViewsSelectorVisibility();

    static void getOriginalFrameRangeForReader(const std::string& pluginID, const std::string& canonicalFileName, int* firstFrame, int* lastFrame);

    void computeFrameRangeForReader(KnobI* fileKnob);

    bool getOverlayColor(double* r, double* g, double* b) const;

    bool canHandleRenderScaleForOverlays() const;

    /**
     * @brief Push a new undo command to the undo/redo stack associated to this node.
     * The stack takes ownership of the shared pointer, so you should not hold a strong reference to the passed pointer.
     * If no undo/redo stack is present, the command will just be redone once then destroyed.
     **/
    void pushUndoCommand(const UndoCommandPtr& command);


    /**
     * @brief Set the cursor to be one of the default cursor.
     * @returns True if it successfully set the cursor, false otherwise.
     * Note: this can only be called during an overlay interact action.
     **/
    void setCurrentCursor(CursorEnum defaultCursor);
    bool setCurrentCursor(const QString& customCursorFilePath);

    bool shouldDrawOverlay() const;


    void drawHostOverlay(double time,
                         const RenderScale& renderScale,
                         ViewIdx view);

    bool onOverlayPenDownDefault(double time,
                                 const RenderScale& renderScale,
                                 ViewIdx view, const QPointF & viewportPos, const QPointF & pos, double pressure) WARN_UNUSED_RETURN;

    bool onOverlayPenDoubleClickedDefault(double time,
                                          const RenderScale& renderScale,
                                          ViewIdx view, const QPointF & viewportPos, const QPointF & pos) WARN_UNUSED_RETURN;


    bool onOverlayPenMotionDefault(double time,
                                   const RenderScale& renderScale,
                                   ViewIdx view, const QPointF & viewportPos, const QPointF & pos, double pressure) WARN_UNUSED_RETURN;

    bool onOverlayPenUpDefault(double time,
                               const RenderScale& renderScale,
                               ViewIdx view, const QPointF & viewportPos, const QPointF & pos, double pressure) WARN_UNUSED_RETURN;

    bool onOverlayKeyDownDefault(double time,
                                 const RenderScale& renderScale,
                                 ViewIdx view, Key key, KeyboardModifiers modifiers) WARN_UNUSED_RETURN;

    bool onOverlayKeyUpDefault(double time,
                               const RenderScale& renderScale,
                               ViewIdx view, Key key, KeyboardModifiers modifiers) WARN_UNUSED_RETURN;

    bool onOverlayKeyRepeatDefault(double time,
                                   const RenderScale& renderScale,
                                   ViewIdx view, Key key, KeyboardModifiers modifiers) WARN_UNUSED_RETURN;

    bool onOverlayFocusGainedDefault(double time,
                                     const RenderScale& renderScale,
                                     ViewIdx view) WARN_UNUSED_RETURN;

    bool onOverlayFocusLostDefault(double time,
                                   const RenderScale& renderScale,
                                   ViewIdx view) WARN_UNUSED_RETURN;

    void addPositionInteract(const KnobDoublePtr& position,
                             const KnobBoolPtr& interactive);

    void addTransformInteract(const KnobDoublePtr& translate,
                              const KnobDoublePtr& scale,
                              const KnobBoolPtr& scaleUniform,
                              const KnobDoublePtr& rotate,
                              const KnobDoublePtr& skewX,
                              const KnobDoublePtr& skewY,
                              const KnobChoicePtr& skewOrder,
                              const KnobDoublePtr& center,
                              const KnobBoolPtr& invert,
                              const KnobBoolPtr& interactive);

    void addCornerPinInteract(const KnobDoublePtr& from1,
                              const KnobDoublePtr& from2,
                              const KnobDoublePtr& from3,
                              const KnobDoublePtr& from4,
                              const KnobDoublePtr& to1,
                              const KnobDoublePtr& to2,
                              const KnobDoublePtr& to3,
                              const KnobDoublePtr& to4,
                              const KnobBoolPtr& enable1,
                              const KnobBoolPtr& enable2,
                              const KnobBoolPtr& enable3,
                              const KnobBoolPtr& enable4,
                              const KnobChoicePtr& overlayPoints,
                              const KnobBoolPtr& invert,
                              const KnobBoolPtr& interactive);

    void removePositionHostOverlay(KnobI* knob);

    void initializeHostOverlays();

    bool hasHostOverlay() const;

    void setCurrentViewportForHostOverlays(OverlaySupport* viewPort);

    bool hasHostOverlayForParam(const KnobI* knob) const;

    void setPluginIDAndVersionForGui(const std::list<std::string>& grouping,
                                     const std::string& pluginLabel,
                                     const std::string& pluginID,
                                     const std::string& pluginDesc,
                                     const std::string& pluginIconFilePath,
                                     unsigned int version);

    void setPluginPythonModule(const std::string& pythonModule);

    bool hasPyPlugBeenEdited() const;
    void setPyPlugEdited(bool edited);

    bool isPyPlug() const;

    /**
     * @brief Whether this PyPlug is made of the nodes that a project or a copy saved for it, not by its installed
     * script: its installed version is another one, or it is not installed (#2950). Its nodes are then saved and
     * exported with it, as a Group's. setPluginIDAndVersionForGui() clears it.
     **/
    bool isPyPlugFromSavedGroup() const;
    void setPyPlugFromSavedGroup(bool fromSavedGroup);

    std::string getPluginPythonModule() const;

    //Returns true if changed
    bool refreshChannelSelectors();

    bool isPluginUsingHostChannelSelectors() const;

    bool getProcessChannel(int channelIndex) const;

    KnobChoicePtr getChannelSelectorKnob(int inputNb) const;

    KnobBoolPtr getProcessAllLayersKnob() const;

    bool getSelectedLayer(int inputNb, const std::list<ImagePlaneDesc>& availableLayers, std::bitset<4> *processChannels, bool* isAll, ImagePlaneDesc *layer) const;

    /**
     * @brief Creates the plane comps on the node, which the plug-in sees in kNatronOfxExtraCreatedPlanes, and selects it
     * in layerMenu, if it is a menu of the node to which the host can add options (kNatronOfxParamPropChoiceHostCanAddOptions:
     * the menu where the user picked "New"), else in the output plane menu (kNatronOfxParamOutputChannels or the output
     * channel selector), if any: the option whose ID is the plane ID, else the one of its first channel
     * (<planeID>.<channel>); a menu that has neither stays as it is. False if the node has neither such a menu nor an
     * output plane menu, or already has a plane with the same ID.
     **/
    bool addUserComponents(const ImagePlaneDesc& comps, const KnobChoicePtr& layerMenu = KnobChoicePtr());

    // The output plane menu, where addUserComponents() selects a new plane by default: kNatronOfxParamOutputChannels,
    // else the output channel selector; null if the node has neither
    KnobChoicePtr getOutputPlaneMenu() const;

    void getUserCreatedComponents(std::list<ImagePlaneDesc>* comps);

    bool hasAtLeastOneChannelToProcess() const;

    void removeParameterFromPython(const std::string& parameterName);

    enum PythonAttributeEnum
    {
        ePythonAttributeNone = 0, // no attribute, or no Python object of the node (no script name yet, no Python)
        ePythonAttributeParam, // a parameter (Param) whose script name is the one given (any parameter if it is empty)
        ePythonAttributeOther // another attribute: a node of the group, a method of Effect, another parameter...
    };

    /**
     * @brief What the Python attribute attrName of this node is. The Python object of the node, e.g. app1.Group1.Blur1,
     * is that of its container for the decoder or encoder of a Read or Write node, as in declarePythonFields().
     **/
    PythonAttributeEnum getPythonAttribute(const std::string& attrName, const std::string& paramScriptName) const;

    /**
     * @brief Moves the Python attribute oldAttrName of this node, if it is the parameter whose script name is
     * paramScriptName, to newAttrName, or deletes it if newAttrName is empty. Nothing happens otherwise.
     **/
    void movePythonAttributeOfParam(const std::string& oldAttrName, const std::string& newAttrName, const std::string& paramScriptName);

    double getHostMixingValue(double time, ViewIdx view) const;

    void removeAllImagesFromCacheWithMatchingIDAndDifferentKey(U64 nodeHashKey);
    // Returns false if the entries are not removed (there is no app, or the project is closing or loading)
    bool removeAllImagesFromCache(bool blocking);

    bool isDraftModeUsed() const;
    bool isInputRelatedDataDirty() const;

    void forceRefreshAllInputRelatedData();

    void markAllInputRelatedDataDirty();

    bool getSelectedLayerChoiceRaw(int inputNb, std::string& layer) const;

    const std::vector<std::string>& getCreatedViews() const;

    void refreshCreatedViews(bool silent);

    void refreshIdentityState();

    bool getHideInputsKnobValue() const;
    void setHideInputsKnobValue(bool hidden);

    int getFrameStepKnobValue() const;

    void refreshFormatParamChoice(const std::vector<ChoiceOption>& entries, int defValue, bool loadingProject);

    bool handleFormatKnob(KnobI* knob);

    QString makeDocumentation(bool genHTML) const;

    void refreshPreviewsAfterProjectLoad();

    enum StreamWarningEnum
    {
        //A bitdepth conversion occurs and converts to a lower bitdepth the stream,
        //inducing a quality loss
        eStreamWarningBitdepth,

        //The node has inputs with different aspect ratios but does not handle it
        eStreamWarningPixelAspectRatio,

        //The node has inputs with different frame rates which may produce unwanted results
        eStreamWarningFrameRate,
    };

    void setStreamWarning(StreamWarningEnum warning, const QString& message);
    void setStreamWarnings(const std::map<StreamWarningEnum, QString>& warnings);
    void clearStreamWarning(StreamWarningEnum warning);
    void getStreamWarnings(std::map<StreamWarningEnum, QString>* warnings) const;

    void refreshEnabledKnobsLabel(const ImagePlaneDesc& layer);

    /**
     * @brief After a script (a Python project, a PyPlug, a toolset) during which Node::onEffectKnobValueChanged()
     * didn't derive these states from the values that it set: gives the knobs whose state the script didn't set
     * (stateSetByScript() false) the states that the handlers derive from the final values: the enabled state of the
     * checkbox of each mask (disabled when its channel is None), the hidden state of the R, G, B, A checkboxes (all
     * hidden when the output is All, else those of the channels that the output layer lacks) and, when the output is
     * All, of the layer menus (the output's and the inputs'); not when All is at its default (processAllPlanes is All
     * by default for a plug-in that renders all the requested planes) and the script set neither All nor the output
     * layer menu, as a script that Natron 2.5 exported for them at their defaults: Natron 2.5 then changed none of
     * these states. A script that Natron 2.6 or later wrote sets these states, also the default ones
     * (exportKnobValues() in NodeGroup.cpp, getStateDerivedFromSelectors()), so that they are those that an .ntp load
     * restores; one that Natron 2.5 exported (a PyPlug), or a hand-written one, doesn't (#3026). A knob counts as set
     * by the script if the script set its visible or its enabled state. The labels of the R, G, B, A checkboxes come
     * from the metadata (refreshEnabledKnobsLabel()). Values don't change.
     **/
    void refreshStatesDerivedFromSelectors(const std::function<bool(const KnobIPtr&)>& stateSetByScript);

    /// Which state of a knob refreshStatesDerivedFromSelectors() derives
    enum DerivedStateEnum
    {
        eDerivedStateNone, // none: not one of these knobs
        eDerivedStateVisible, // the hidden state: a R, G, B, A checkbox, a layer menu
        eDerivedStateEnabled, // the enabled state: the checkbox of a mask
    };

    /// The state of knob that refreshStatesDerivedFromSelectors() derives
    DerivedStateEnum getStateDerivedFromSelectors(const KnobI* knob) const;

private:

    bool setStreamWarningInternal(StreamWarningEnum warning, const QString& message);

    /**
     * @brief Recomputes the hash of this node and, if it changed, of the nodes downstream, except those in marked.
     * Adds the nodes whose hash it computes to marked.
     **/
    void computeHashDownstream(std::unordered_set<const Node*>& marked);

    /**
     * @brief Recomputes the hash of this node. Returns the nodes whose hash must be recomputed next, in order: its outputs
     * and the nodes of its RotoPaint tree if its hash changed, nothing otherwise.
     **/
    NodesList computeHashOfThisNode();

    /**
     * @brief Refreshes the node hash depending on its context (knobs age, inputs etc...)
     * @return True if the hash has changed, false otherwise
     **/
    bool computeHashInternal() WARN_UNUSED_RETURN;

    void refreshCreatedViews(KnobI* knob, bool silent);

    // The nodes already reached by a refresh of the input-related data: visited by the walk downstream
    // (refreshInputRelatedDataRecursiveInternal()), and refreshed by the walk upstream through the dirty inputs
    // (refreshInputRelatedDataInternal()). A node refreshed upstream is still visited downstream, so that its other
    // outputs are refreshed too (#1951).
    struct InputRelatedDataRefresh
    {
        std::set<Node*> visitedDownstream;
        std::set<Node*> refreshedUpstream;
    };

    void refreshInputRelatedDataRecursiveInternal(InputRelatedDataRefresh& refresh);

    void refreshInputRelatedDataRecursive();

    void refreshAllInputRelatedData(bool canChangeValues);

    bool refreshMaskEnabledNess(int inpubNb);

    bool refreshLayersChoiceSecretness(int inpubNb);

    void markInputRelatedDataDirtyRecursive();

    bool refreshAllInputRelatedData(bool hasSerializationData, const std::vector<NodeWPtr>& inputs);

    void refreshInputRelatedDataInternal(InputRelatedDataRefresh& refresh);

    bool refreshDraftFlagInternal(const std::vector<NodeWPtr>& inputs);

    void setNameInternal(const std::string& name, bool throwErrors);

    std::string getFullyQualifiedNameInternal(const std::string& scriptName) const;

    void s_outputLayerChanged() { Q_EMIT outputLayerChanged(); }

public Q_SLOTS:


    void onProcessingQuitInDestroyNodeInternal(int taskID, const GenericWatcherCallerArgsPtr& args);

    void onRefreshIdentityStateRequestReceived();

    void setKnobsAge(U64 newAge);


    void doRefreshEdgesGUI()
    {
        Q_EMIT refreshEdgesGUI();
    }

    /*will force a preview re-computation not matter of the project's preview mode*/
    void computePreviewImage(double time)
    {
        Q_EMIT previewRefreshRequested(time);
    }

    /*will refresh the preview only if the project is in auto-preview mode*/
    void refreshPreviewImage(double time)
    {
        Q_EMIT previewImageChanged(time);
    }

    void onMasterNodeDeactivated();

    void onInputLabelChanged(const QString & name);

    void notifySettingsPanelClosed(bool closed )
    {
        Q_EMIT settingsPanelClosed(closed);
    }

    void dequeueActions();

    void onParentMultiInstanceInputChanged(int input);

    void doComputeHashOnMainThread();

Q_SIGNALS:

    void rightClickMenuKnobPopulated();

    void s_refreshPreviewsAfterProjectLoadRequested();

    void hideInputsKnobChanged(bool hidden);

    void refreshIdentityStateRequested();

    void availableViewsChanged();

    void outputLayerChanged();

    void mustComputeHashOnMainThread();

    void settingsPanelClosed(bool);

    void knobsAgeChanged(U64 age);

    void persistentMessageChanged();

    void inputsInitialized();

    void inputLabelChanged(int, QString);

    void knobsInitialized();

    /*
     * @brief Emitted whenever an input changed on the GUI. Note that at the time this signal is emitted, the value returned by
     * getInput() is not necessarily the same as the value returned by getGuiInput() since the node might still be rendering.
     */
    void inputChanged(int);

    void outputsChanged();

    void activated(bool triggerRender);

    void deactivated(bool triggerRender);

    void canUndoChanged(bool);

    void canRedoChanged(bool);

    void labelChanged(QString);
    void scriptNameChanged(QString);
    void inputEdgeLabelChanged(int, QString);

    void inputVisibilityChanged(int);

    void refreshEdgesGUI();

    void previewImageChanged(double);

    void previewRefreshRequested(double);

    void inputNIsRendering(int inputNb);

    void inputNIsFinishedRendering(int inputNb);

    void renderingStarted();

    void renderingEnded();

    ///how much has just changed, this not the new value but the difference between the new value
    ///and the old value
    void pluginMemoryUsageChanged(qint64 mem);

    void allKnobsSlaved(bool b);

    ///Called when a knob is either slaved or unslaved
    void knobsLinksChanged();

    void knobSlaved();

    void previewKnobToggled();

    void disabledKnobToggled(bool disabled);

    void streamWarningsChanged();
    void nodeExtraLabelChanged(QString);


    void mustDequeueActions();

public:

    /**
     * @brief Recompute the hash value of this node and notify all the clone effects that the values they store in their
     * knobs is dirty and that they should refresh it by cloning the live instance.
     **/
    void computeHash();

private:


    void declareRotoPythonField();
    void declareTrackerPythonField();

    std::string makeCacheInfo() const;
    std::string makeInfoForInput(int inputNumber) const;

    void setNodeIsRenderingInternal(std::list<NodeWPtr>& markedNodes);


    /**
     * @brief Whether this node is upstream of output: through the render and GUI inputs, not through a deactivated
     * node. Each node is visited at most once; the cost is that of the shorter of a walk upstream of output and a walk
     * downstream of this node.
     **/
    bool isUpstreamOf(const Node* output) const;

    void declareNodeVariableToPython(const std::string& nodeName);
    void setNodeVariableToPython(const std::string& oldName, const std::string& newName);
    void deleteNodeVariableToPython(const std::string& nodeName);

    std::unique_ptr<Implementation> _imp;
};

/**
 * @brief An InspectorNode is a type of node that is able to have a dynamic number of inputs.
 * Only 1 input is considered to be the "active" input of the InspectorNode, but several inputs
 * can be connected. This Node is suitable for effects that take only 1 input in parameter.
 * This is used for example by the Viewer, to be able to switch quickly from several inputs
 * while still having 1 input active.
 **/
class InspectorNode
    : public Node
{
    GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
    GCC_DIAG_SUGGEST_OVERRIDE_ON

public:

    InspectorNode(const AppInstancePtr& app,
                  const NodeCollectionPtr& group,
                  Plugin* plugin);

    virtual ~InspectorNode();


    /**
     * @brief Same as connectInputBase but if another input is already connected to 'input' then
     * it will disconnect it prior to connecting the input of the given number.
     **/
    virtual bool connectInput(const NodePtr& input, int inputNumber) OVERRIDE;
    virtual int getPreferredInputForConnection() const OVERRIDE FINAL;
    virtual int getPreferredInput() const OVERRIDE FINAL;

    void refreshActiveInputs(int inputNbChanged, bool isASide);

    void setInputA(int inputNb);

    void setInputB(int inputNb);

    void getActiveInputs(int & a, int &b) const;

    /**
     * @brief Shows the inputs a and b (-1: none) again, as getActiveInputs() gave them before the inputs changed.
     **/
    void setActiveInputs(int a, int b);

    void setActiveInputAndRefresh(int inputNb, bool isASide);

Q_SIGNALS:

    void refreshOptionalState();

    void activeInputsChanged();

private:

    int getPreferredInputInternal(bool connected) const;


    mutable QMutex _activeInputsMutex; //< protects _activeInputs; not held while refreshOptionalState() is emitted
    int _activeInputs[2]; //< indexes of the inputs used for the wipe
};


class RenderingFlagSetter
{
    NodeWPtr node;
    std::list<NodeWPtr> nodes;

public:

    RenderingFlagSetter(const NodePtr& n);

    ~RenderingFlagSetter();
};

// While the holder of a knob renders (in the GUI: a preview, a viewer, the metadata), a value that its plug-in sets is
// queued, and set when the node dequeues it (Knob<T>::setValue(), KnobHolder::isSetValueCurrentlyPossible(),
// Node::dequeueActions()), so after a load that sets the knob at once (Node::loadKnob()), which it would override.
// Around such a load (the values that a script set, given back by restoreSavedKnobs(); a preset, its Undo and Redo,
// after the file was told, Node::notifyKnobChanges()):
// - before it, setQueuedValuesBeforeLoad() sets the values still queued from a render that has ended (the node
//   dequeues them later, from the event loop), without telling the plug-in of them: the load replaces them at once,
//   and the plug-in then learns the loaded values as without a queue (told of them, or as an .ntp load);
// - after it, queueLoadedValues() queues the values that the load set (not animated; a menu keeps the option that the
//   load set) while the holder still renders, after the plug-in's, with the value changes blocked, so that they are
//   set last, untold; if the render has ended since setQueuedValuesBeforeLoad(), it sets the queued values first.
void setQueuedValuesBeforeLoad(const KnobIPtr& knob);
void queueLoadedValues(const KnobIPtr& knob);

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_NODE_H
