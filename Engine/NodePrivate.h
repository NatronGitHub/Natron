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

#ifndef NATRON_ENGINE_NODE_PRIVATE_H
#define NATRON_ENGINE_NODE_PRIVATE_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <array>
#include <atomic>
#include <list>
#include <string>
#include <unordered_map>
#include <vector>

#include "Node.h"
#include "Timer.h" // gettimeofday()

#include <QWaitCondition>
#include <QReadWriteLock>
#include <QMutex>

#include "Engine/Hash64.h"

NATRON_NAMESPACE_ENTER

/*The output node was connected from inputNumber to this...
  One entry per link: an output node may be connected to several of its inputs.*/
typedef std::vector<std::pair<NodeWPtr, int32_t> > DeactivatedState;
typedef std::list<Node::KnobLink> KnobLinkList;
typedef std::vector<NodeWPtr> InputsV;


class ChannelSelector
{
public:

    KnobChoiceWPtr layer;


    ChannelSelector()
        : layer()
    {
    }

    ChannelSelector(const ChannelSelector& other)
    {
        *this = other;
    }

    void operator=(const ChannelSelector& other)
    {
        layer = other.layer;
    }
};

class MaskSelector
{
public:

    KnobBoolWPtr enabled;
    KnobChoiceWPtr channel;
    mutable QMutex compsMutex; //< protects compsAvailable
    //Stores the components available at build time of the choice menu
    std::vector<std::pair<ImagePlaneDesc, NodeWPtr> > compsAvailable;
    // the channel was left at its default by a project older than Natron 2.6: it is the 5th entry of the menu, as in
    // Natron 2.5 (None when the menu has none), not Color.A (Node::refreshChannelSelectors()). Not saved: it stays set
    // during the session, so that an input connected or changed later gets the channel that Natron 2.5 gave it, until
    // the menu first has a 5th entry (Color.A of an RGBA input, which the mask then keeps, also on an alpha-only input,
    // as in Natron 2.5) or the user or a script chooses a channel (Node::onEffectKnobValueChanged(); a reset to the
    // default keeps it).
    bool natron25Default;
    // the checkbox was restored from a project or a copy saved by Natron 2.6 or later (Node::loadKnobs()): the inputs
    // that the load connects don't change it (Node::refreshMaskEnabledNess()), so that a mask whose channel is None
    // stays unchecked, as it was saved. Cleared when the load has finished (Node::forgetSavedChoiceOptions()). A
    // project saved by Natron 2.5 checks every connected mask, as Natron 2.5 does. Not saved.
    bool keepRestoredEnabled;

    MaskSelector()
        : enabled()
        , channel()
        , compsMutex()
        , compsAvailable()
        , natron25Default(false)
        , keepRestoredEnabled(false)
    {
    }

    MaskSelector(const MaskSelector& other)
    {
        *this = other;
    }

    void operator=(const MaskSelector& other)
    {
        enabled = other.enabled;
        channel = other.channel;
        natron25Default = other.natron25Default;
        keepRestoredEnabled = other.keepRestoredEnabled;
        QMutexLocker k(&compsMutex);
        compsAvailable = other.compsAvailable;
    }
};


struct PyPlugInfo
{
    std::string pluginPythonModule; // the absolute filename of the python script

    //Set to true when the user has edited a PyPlug
    bool isPyPlug;
    std::string pyPlugID; //< if this is a pyplug, this is the ID of the Plug-in. This is because the plugin handle will be the one of the Group
    std::string pyPlugLabel;
    std::string pyPlugDesc;
    std::string pyPlugIconFilePath;
    std::list<std::string> pyPlugGrouping;
    int pyPlugVersion;
    // a PyPlug made from the nodes that a project or a copy saved for it, not by its script (#2950)
    bool fromSavedGroup;

    PyPlugInfo()
    : isPyPlug(false)
    , pyPlugVersion(0)
    , fromSavedGroup(false)
    {

    }
};

struct FormatKnob
{
    KnobIntWPtr size;
    KnobDoubleWPtr par;
    KnobChoiceWPtr formatChoice;
};


// The saved knobs of a node (NodeSerialization::getKnobsValues()), indexed once by the names under which loadKnob()
// may load each: its saved name, the name that filterKnobNameCompat() gives it, and its name up to letter case
// (StrUtils::iequals()). With it, loading the knobs of a node costs one lookup per knob, instead of one pass over the
// saved knobs per knob, which made the load of a node with thousands of parameters take seconds. The filters are those
// of the node and of the project being loaded when it is built.
class Node::SavedKnobs
{
public:
    SavedKnobs(const Node& node, const std::list<KnobSerializationPtr>& values);

    // the saved knobs, in their saved order
    const std::list<KnobSerializationPtr>& values() const
    {
        return *_values;
    }

    // The saved knobs that loadKnob() may load into a knob named name, in their saved order: those saved under name,
    // those that filterKnobNameCompat() renames to name, and caseVariant (getSavedCaseVariant()), if not null
    std::vector<KnobSerializationPtr> candidates(const std::string& name, const KnobSerializationPtr& caseVariant) const;

    // whether a saved knob has the name, exactly
    bool hasName(const std::string& name) const
    {
        return _byName.count(name) != 0;
    }

    // whether filterKnobNameCompat() renames a saved knob to name
    bool isRenamedTo(const std::string& name) const
    {
        return _byCompatName.count(name) != 0;
    }

    // The only saved knob whose name equals name up to letter case, or null if none or several do; renamed: whether
    // filterKnobNameCompat() renames it
    KnobSerializationPtr onlyUpToCase(const std::string& name, bool* renamed) const;

private:
    typedef std::unordered_map<std::string, std::vector<std::size_t> > Positions;

    struct Entry
    {
        KnobSerializationPtr saved;
        bool renamed; // by filterKnobNameCompat()
    };

    const std::list<KnobSerializationPtr>* _values; // the caller's, which outlives this index
    std::vector<Entry> _entries; // in the order of _values
    Positions _byName, _byCompatName, _byLowerCaseName;
    std::unordered_map<const KnobSerialization*, std::size_t> _position; // in _entries
};


struct Node::Implementation
{
    Q_DECLARE_TR_FUNCTIONS(Node)

public:
    Implementation(Node* publicInterface,
                   const AppInstancePtr& app_,
                   const NodeCollectionPtr& collection,
                   Plugin* plugin_)
        : _publicInterface(publicInterface)
        , group(collection)
        , precomp()
        , app(app_)
        , isPartOfProject(true)
        , knobsInitialized(false)
        , inputsInitialized(false)
        , outputsMutex()
        , outputs()
        , guiOutputs()
        , inputsMutex()
        , inputs()
        , guiInputs()
        , effect()
        , inputsComponents()
        , outputComponents()
        , inputsLabelsMutex()
        , inputLabels()
        , scriptName()
        , label()
        , cacheID()
        , cacheIDReserved(false)
        , deactivatedState()
        , removedFromInputsOutputs(false)
        , nodesDeactivatedWithGroup()
        , activatedMutex()
        , activated(true)
        , plugin(plugin_)
        , pyPluginInfoMutex()
        , pyPlugInfo()
        , computingPreview(false)
        , previewThreadQuit(false)
        , previewsForbidden(0)
        , computingPreviewMutex()
        , computingPreviewCond()
        , pluginInstanceMemoryUsed(0)
        , memoryUsedMutex()
        , renderInstancesSharedMutex()
        , knobsAge(0)
        , knobsAgeIsUniqueToSession(false)
        , knobsAgeMutex()
        , masterNodeMutex()
        , masterNode()
        , nodeLinks()
        , ioContainer()
        , nodeSettingsPage()
        , nodeLabelKnob()
        , previewEnabledKnob()
        , disableNodeKnob()
        , infoPage()
        , nodeInfos()
        , refreshInfoButton()
        , useFullScaleImagesWhenRenderScaleUnsupported()
        , forceCaching()
        , hideInputs()
        , beforeFrameRender()
        , beforeRender()
        , afterFrameRender()
        , afterRender()
        , enabledChan()
        , channelsSelectors()
        , maskSelectors()
        , rotoContext()
        , trackContext()
        , imagesBeingRenderedMutex()
        , imagesBeingRenderedCond()
        , imagesBeingRendered()
        , supportedDepths()
        , isMultiInstance(false)
        , multiInstanceParent()
        , childrenMutex()
        , children()
        , multiInstanceParentName()
        , keyframesDisplayedOnTimeline(false)
        , lastRenderStartedMutex()
        , lastRenderStartedSlotCallTime()
        , renderStartedCounter(0)
        , inputIsRenderingCounter(0)
        , lastInputNRenderStartedSlotCallTime()
        , nodeIsDequeuing(false)
        , nodeIsDequeuingMutex()
        , nodeIsDequeuingCond()
        , nodeIsRendering(0)
        , nodeIsRenderingMutex()
        , persistentMessage()
        , persistentMessageType(0)
        , persistentMessageStamp(0)
        , persistentMessageMutex()
        , guiPointer()
        , nativeOverlays()
        , nodeCreated(false)
        , wasCreatedSilently(false)
        , createdComponentsMutex()
        , createdComponents()
        , paintStroke()
        , pluginsPropMutex()
        , pluginSafety(eRenderSafetyInstanceSafe)
        , currentThreadSafety(eRenderSafetyInstanceSafe)
        , currentSupportTiles(false)
        , currentSupportOpenGLRender(ePluginOpenGLRenderSupportNone)
        , openGLContextAttachFailed(false)
        , renderedUnlicensed(false)
        , currentCanTransform(false)
        , draftModeUsed(false)
        , mustComputeInputRelatedData(true)
        , duringPaintStrokeCreation(false)
        , lastStrokeMovementMutex()
        , strokeBitmapCleared(false)
        , useAlpha0ToConvertFromRGBToRGBA(false)
        , isBeingDestroyedMutex()
        , isBeingDestroyed(false)
        , inputModifiedRecursion(0)
        , inputsModified()
        , refreshIdentityStateRequestsCount(0)
        , isRefreshingInputRelatedData(false)
        , streamWarnings()
        , requiresGLFinishBeforeRender(false)
        , hostChannelSelectorEnabled(false)
    {
        ///Initialize timers
        gettimeofday(&lastRenderStartedSlotCallTime, 0);
        gettimeofday(&lastInputNRenderStartedSlotCallTime, 0);
    }

    // Waits for the preview being computed to end (previews are not interrupted), then allows or
    // forbids the next ones.
    void abortPreview_blocking(bool allowPreviewRenders);

    // makePreviewImage() calls these around the computation of a preview; tryBeginPreview() returns
    // false (and the preview must not be computed) if previews are forbidden.
    bool tryBeginPreview();
    void endPreview();

    // No preview starts after this (destroyNode())
    void forbidPreviews()
    {
        QMutexLocker l(&computingPreviewMutex);

        previewThreadQuit = true;
    }

    void restoreUserKnobsRecursive(const std::list<KnobSerializationBasePtr>& knobs,
                                   const KnobGroupPtr& group,
                                   const KnobPagePtr& page);

    void storeKnobLinksRecursive(const GroupKnobSerialization* group,
                                 const std::map<std::string, std::string>& oldNewScriptNamesMapping);

    void restoreKnobLinksRecursive(const NodesList & allNodes,
                                   const KnobGroupPtr& group,
                                   const std::map<std::string, std::string>& oldNewScriptNamesMapping,
                                   bool throwOnFailure);

    void ifGroupForceHashChangeOfInputs();

    // Just before a change of the input inputNumber, a valid one, that nothing refuses any more: records whether it
    // waits for Node::dequeueActions() (queued) and is made in a node tree creation (see inputsQueuedInNodeTree).
    // Takes inputsMutex.
    void recordInputChange(int inputNumber, bool queued);

    void runOnNodeCreatedCB(bool userEdited);

    void runOnNodeDeleteCB();

    void runOnNodeCreatedCBInternal(const std::string& cb, bool userEdited, bool nameOnly);

    void runOnNodeDeleteCBInternal(const std::string& cb, bool nameOnly);


    void appendChild(const NodePtr& child);

    void runInputChangedCallback(int index, const std::string& script);

    void createChannelSelector(int inputNb, const std::string & inputName, bool isOutput, const KnobPagePtr& page, KnobIPtr* lastKnobBeforeAdvancedOption);

    void onLayerChanged(int inputNb, const ChannelSelector& selector);

    void onMaskSelectorChanged(int inputNb, const MaskSelector& selector);

    ImagePlaneDesc getSelectedLayerInternal(int inputNb, const std::list<ImagePlaneDesc>& availableLayers, const ChannelSelector& selector) const;


    Node* _publicInterface;
    NodeCollectionWPtr group;
    PrecompNodeWPtr precomp;
    AppInstanceWPtr app; // pointer to the app: needed to access the application's default-project's format
    bool isPartOfProject;
    bool knobsInitialized;
    // the values of the knobs that the OpenFX plug-in declared, as it saw them in its create instance action, in a node
    // that a PyPlug's script made while a project loaded: it is told of those that differ once the inputs are restored
    // (Node::recordKnobsSeenByCreateInstance(), main thread only, #2796)
    std::vector<std::pair<KnobIWPtr, std::string> > knobsSeenByCreateInstance;
    std::atomic<bool> inputsInitialized; // written by the main thread, read by render threads
    mutable QMutex outputsMutex; //< protects outputs and guiOutputs
    NodesWList outputs, guiOutputs;
    // protects inputs, guiInputs, inputsVisibility, inputsComponents and outputComponents. Taken before the group's
    // nodesLock (NodeGroup.cpp); the input redirections are applied without it (Node::getInputInternal())
    mutable QMutex inputsMutex;

    ///The  inputs are the ones used while rendering and guiInputs the ones used by the gui whenever
    ///the node is currently rendering. Once the render is finished, inputs are refreshed automatically to the value of
    ///guiInputs
    InputsV inputs, guiInputs;

    //to the inputs in a thread-safe manner.
    EffectInstancePtr effect;  //< the effect hosted by this node
    // protects effect: render threads copy it (Node::getEffectInstance()) while the main thread may reset it
    // (Node::destroyNode())
    mutable QMutex effectMutex;

    ///The accepted components in input and in output of the plug-in
    ///These two are also protected by inputsMutex
    std::vector<std::list<ImagePlaneDesc> > inputsComponents;
    std::list<ImagePlaneDesc> outputComponents;
    mutable QMutex nameMutex; //< protects scriptName, label, cacheID and cacheIDReserved
    mutable QMutex inputsLabelsMutex; //< protects inputLabels and inputHints
    std::vector<std::string> inputLabels; // inputs name, protected by inputsLabelsMutex
    std::vector<std::string> inputHints; // protected by inputsLabelsMutex
    std::vector<bool> inputsVisibility; // protected by inputsMutex
    std::string scriptName; //node name internally and as visible to python
    std::string label; // node label as visible in the GUI

    ///The cacheID is the first fully qualified name that was given to a node, after the prefix of its project
    ///(Project::getCacheIDPrefix(), #2173); it is then used in the cache to identify images that belong to this node
    ///In order for the cache to be persistent, the cacheID is serialized with the node
    ///and 2 live nodes of this process (in any group or project) cannot have the same cacheID. A node is never
    ///assigned a retired cacheID either: that of a node destroyed by this process while its project was open
    ///(see AppManager::reserveCacheID() and AppManager::releaseCacheID()).
    std::string cacheID; // protected by nameMutex
    bool cacheIDReserved; // cacheID was given by AppManager::reserveCacheID() and not released yet, protected by nameMutex
    DeactivatedState deactivatedState;
    // deactivate() removed the node from the outputs of its inputs (always, except for a multi-instance node
    // deactivated without hiding its GUI): it is not part of the graph until activate() (written by the main thread)
    // atomic: isDeleted() reads it on any thread (the Python API, in expressions evaluated by renders)
    std::atomic<bool> removedFromInputsOutputs;
    // For a group: the nodes in it that were active when deactivate() deactivated them with the
    // group, i.e. the nodes that activate() activates again. Main thread only.
    NodesWList nodesDeactivatedWithGroup;
    // The links of the knobs of other nodes to the knobs of this node that deactivate() removed, which activate()
    // restores (an undo of the deletion): a dimension linked to one (masterDimension >= 0), or an alias of one
    // (masterDimension == -1, every dimension). Main thread only.
    struct RemovedLink
    {
        KnobIWPtr listener;
        int dimension;
        KnobIWPtr master;
        int masterDimension;
    };
    std::vector<RemovedLink> linksRemovedByDeactivate;
    // The clones of this node that deactivate() made independent (onMasterNodeDeactivated()), which activate() makes
    // its clones again. Main thread only.
    NodesWList clonesMadeIndependentByDeactivate;
    mutable QMutex activatedMutex; //< protects activated
    bool activated;
    Plugin* plugin; //< the plugin which stores the function to instantiate the effect
    mutable QMutex pyPluginInfoMutex; //< protects pyPlugInfo
    PyPlugInfo pyPlugInfo;
    // The preview state, guarded by computingPreviewMutex: computingPreview is true while
    // makePreviewImage() computes a preview, previewThreadQuit is true while no preview may start;
    // previewsForbidden counts the forbidPreviews_blocking() not yet matched by allowPreviews(), during which no
    // preview starts either; computingPreviewCond is signalled when computingPreview becomes false.
    bool computingPreview;
    bool previewThreadQuit;
    int previewsForbidden;
    mutable QMutex computingPreviewMutex;
    QWaitCondition computingPreviewCond;
    size_t pluginInstanceMemoryUsed; //< global count on all EffectInstance's of the memory they use.
    QMutex memoryUsedMutex; //< protects pluginInstanceMemoryUsed
    // The node's render lock (Node::getRenderInstancesSharedMutex(), see eRenderSafetyInstanceSafe in
    // EffectInstance::renderRoI): held for the whole render action of an Unsafe or Instance-safe effect, so that only 1
    // clone renders at any time. First in the lock order of a render (the threading chapter of the Maintainer Guide):
    // before the plug-in lock, the GPU queue or context, the clip preferences and the GIL; along the graph, from
    // downstream to upstream
    QMutex renderInstancesSharedMutex;
    U64 knobsAge; //< the age of the knobs in this effect. It gets incremented every times the effect has its evaluate() function called.
    // False while knobsAge is a value that was loaded (from a project, a clipboard or a master node) or the initial 0:
    // that value may also have been reached in another session with different parameter values (see #1124).
    // The first increment after that jumps to a random value, so that the ages (and hashes) reached by edits in this
    // session can never be those of another session, which matters for the persistent disk and viewer caches.
    bool knobsAgeIsUniqueToSession;
    mutable QReadWriteLock knobsAgeMutex; //< protects knobsAge and hash
    Hash64 hash; //< recomputed every time knobsAge is changed.
    mutable QMutex masterNodeMutex; //< protects masterNode and nodeLinks
    NodeWPtr masterNode; //< this points to the master when the node is a clone
    KnobLinkList nodeLinks; //< these point to the parents of the params links

    //When creating a Reader or Writer node, this is a pointer to the "bundle" node that the user actually see.
    NodeWPtr ioContainer;
    // Its effect, set with it (see Node::getIOContainerEffect())
    EffectInstanceWPtr ioContainerEffect;

    KnobPageWPtr nodeSettingsPage;
    KnobStringWPtr nodeLabelKnob;
    KnobBoolWPtr previewEnabledKnob;
    KnobBoolWPtr disableNodeKnob;
    KnobChoiceWPtr openglRenderingEnabledKnob;
    /// the node's GPU API order (gpuAPIOrder), empty for the one of the Preferences
    KnobStringWPtr gpuApiOrderKnob;
    KnobIntWPtr lifeTimeKnob;
    KnobBoolWPtr enableLifeTimeKnob;
    KnobStringWPtr knobChangedCallback;
    KnobStringWPtr inputChangedCallback;
    KnobStringWPtr nodeCreatedCallback;
    KnobStringWPtr nodeRemovalCallback;
    KnobPageWPtr infoPage;
    KnobStringWPtr nodeInfos;
    KnobButtonWPtr refreshInfoButton;
    KnobBoolWPtr useFullScaleImagesWhenRenderScaleUnsupported;
    KnobBoolWPtr forceCaching;
    KnobBoolWPtr hideInputs;
    KnobStringWPtr beforeFrameRender;
    KnobStringWPtr beforeRender;
    KnobStringWPtr afterFrameRender;
    KnobStringWPtr afterRender;
    KnobBoolWPtr enabledChan[4];
    KnobStringWPtr premultWarning;
    KnobDoubleWPtr mixWithSource;
    KnobButtonWPtr renderButton; //< render button for writers
    FormatKnob pluginFormatKnobs;
    KnobBoolWPtr processAllLayersKnob;
    std::map<int, ChannelSelector> channelsSelectors;
    // While a script runs (Node::onEffectKnobValueChanged()), until refreshStatesDerivedFromSelectors(): the script set
    // processAllLayersKnob or the output layer menu, whose handler, which didn't run, hid the R, G, B, A checkboxes and the
    // layer menus with All on, as Natron 2.5's did (#3026). Set only when the node is listed for the derivation
    // (AppInstance::addNodeWithStatesNotDerived()), on the main thread.
    bool outputSelectorSetByScript = false;
    std::map<int, MaskSelector> maskSelectors;
    // The menus loaded from a project of Natron 2.5 or older (Node::loadKnob()), which keep their value when their
    // option is missing: on a node whose inputs are connected, they select the option at it when the load has finished
    // (Node::forgetSavedChoiceOptions()). Cleared then.
    std::vector<KnobChoiceWPtr> olderProjectChoices;
    RotoContextPtr rotoContext; //< valid when the node has a rotoscoping context (i.e: paint context)
    TrackerContextPtr trackContext;
    // protects imagesBeingRendered, the images that a thread holds through Node::lock() (ImageLocker): another
    // lock() of the same image waits on imagesBeingRenderedCond until unlock()
    mutable QMutex imagesBeingRenderedMutex;
    QWaitCondition imagesBeingRenderedCond;
    std::list<ImagePtr> imagesBeingRendered; ///< a list of all the images being rendered simultaneously
    std::list<ImageBitDepthEnum> supportedDepths;

    ///True when several effect instances are represented under the same node.
    bool isMultiInstance;
    NodeWPtr multiInstanceParent;
    mutable QMutex childrenMutex; //< protects children
    NodesWList children;

    ///the name of the parent at the time this node was created
    std::string multiInstanceParentName;
    bool keyframesDisplayedOnTimeline;

    ///This is to avoid the slots connected to the main-thread to be called too much
    // protects lastRenderStartedSlotCallTime, renderStartedCounter, inputIsRenderingCounter and
    // lastInputNRenderStartedSlotCallTime
    QMutex lastRenderStartedMutex;
    timeval lastRenderStartedSlotCallTime;
    int renderStartedCounter;
    std::vector<int> inputIsRenderingCounter;
    timeval lastInputNRenderStartedSlotCallTime;

    ///True when the node is dequeuing the connectionQueue and no render should be started 'til it is empty
    bool nodeIsDequeuing;
    QMutex nodeIsDequeuingMutex; //< protects nodeIsDequeuing (nodeIsDequeuingCond: it became false)
    QWaitCondition nodeIsDequeuingCond;

    ///Counter counting how many parallel renders are active on the node
    int nodeIsRendering;
    mutable QMutex nodeIsRenderingMutex; //< protects nodeIsRendering
    QString persistentMessage;
    int persistentMessageType;
    Node::MessageOriginEnum persistentMessageOrigin = Node::eMessageOriginShown;
    U64 persistentMessageStamp; // nextPersistentMessageStamp() when it was set
    // protects persistentMessage, persistentMessageType, persistentMessageOrigin and persistentMessageStamp
    mutable QMutex persistentMessageMutex;
    // Whether the message is one that Node::clearErrorOfRenderToDisk() clears. With persistentMessageMutex locked.
    bool hasErrorOfRenderToDisk() const
    {
        return !persistentMessage.isEmpty() && (persistentMessageOrigin == Node::eMessageOriginRenderToDisk) &&
               (persistentMessageType == eMessageTypeError);
    }

    // Node::isPluginUnavailable() (an atomic, set by refreshPluginAvailability() outside the lock), and why (protected
    // by persistentMessageMutex): the message of the node when it has no other one
    std::atomic<bool> pluginUnavailable{false};
    QString pluginUnavailableMessage;
    NodeGuiIWPtr guiPointer;
    // Without a NodeGui (an application without a GUI), the GUI data of the node, null if it has none (see
    // Node::getGuiDataWithoutGui()). Protected by guiDataMutex.
    NodeGuiSerializationPtr guiDataWithoutGui;
    mutable QMutex guiDataMutex; //< protects guiDataWithoutGui
    std::list<HostOverlayKnobsPtr> nativeOverlays;
    // Set on the main thread at the end of Node::load(); atomic: other threads read it (e.g. the Read and Write
    // nodes, to hide a decoder or encoder that is published before it is created, see ReadNode::getEmbeddedReader())
    std::atomic<bool> nodeCreated;
    bool wasCreatedSilently;
    mutable QMutex createdComponentsMutex; //< protects createdComponents
    std::list<ImagePlaneDesc> createdComponents; // comps created by the user
    RotoDrawableItemWPtr paintStroke;

    // These are dynamic props, protected by pluginsPropMutex: pluginSafety, currentThreadSafety, currentSupportTiles,
    // currentSupportOpenGLRender, openGLContextAttachFailed, currentCanTransform, draftModeUsed and
    // mustComputeInputRelatedData
    mutable QMutex pluginsPropMutex;
    RenderSafetyEnum pluginSafety, currentThreadSafety;
    bool currentSupportTiles;
    PluginOpenGLRenderSupport currentSupportOpenGLRender;
    // kOfxActionOpenGLContextAttached failed: "the host should not attempt to run the plug-in in OpenGL
    // render mode" (until the instance changes its OpenGL render support)
    bool openGLContextAttachFailed;
    // the plug-in returned kOfxStatUnlicensed from a render action (Node::setRenderedUnlicensed())
    std::atomic<bool> renderedUnlicensed;
    bool currentCanTransform;
    bool draftModeUsed, mustComputeInputRelatedData;
    bool duringPaintStrokeCreation; // protected by lastStrokeMovementMutex
    mutable QMutex lastStrokeMovementMutex; //< protects duringPaintStrokeCreation and strokeBitmapCleared
    bool strokeBitmapCleared;


    //This flag is used for the Roto plug-in and for the Merge inside the rotopaint tree
    //so that if the input of the roto node is RGB, it gets converted with alpha = 0, otherwise the user
    //won't be able to paint the alpha channel
    bool useAlpha0ToConvertFromRGBToRGBA;
    mutable QMutex isBeingDestroyedMutex; //< protects isBeingDestroyed
    bool isBeingDestroyed;

    // A decoder or encoder that its Read or Write node has destroyed (ReadNodePrivate::destroyReadNode()), which a
    // render that still runs it may make post messages: they no longer concern the Read or Write node, which drops them
    bool isDetachedFromIOContainer() const
    {
        QMutexLocker k(&isBeingDestroyedMutex);

        return isBeingDestroyed && !ioContainer.expired();
    }

    // Effect.destroyLater() was called: the main thread deletes the node later (see Node::markDestroyPending())
    std::atomic<bool> destroyPending{false};
    // The number of render callbacks of the node that run (Node::RenderCallbackScope)
    std::atomic<int> renderCallbacksRunning{0};
    NodeRenderWatcherPtr renderWatcher;
    /*
       Used to block render emitions while modifying nodes links
       MT-safe: only accessed/used on main thread
     */
    int inputModifiedRecursion;
    std::set<int> inputsModified;

    // The inputs whose change, made while the node was being rendered, waits for Node::dequeueActions(), and was made
    // while a node tree was created (an upgrade, the replacement of a node, a paste): the effect isn't told of them as
    // of inputs that the user connects. Only used on the main thread.
    std::set<int> inputsQueuedInNodeTree;

    //For readers, this is the name of the views in the file
    std::vector<std::string> createdViews;

    //To concatenate calls to refreshIdentityState, accessed only on main-thread
    int refreshIdentityStateRequestsCount;
    int isRefreshingInputRelatedData; // only used by the main thread
    std::map<Node::StreamWarningEnum, QString> streamWarnings;

    // Some plug-ins (mainly Hitfilm Ignite detected for now) use their own OpenGL context that is sharing resources with our OpenGL contexT.
    // as a result if we don't call glFinish() before calling the render action, the plug-in context might use textures that were not finished yet.
    bool requiresGLFinishBeforeRender;

    bool hostChannelSelectorEnabled;
};


NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_NODE_PRIVATE_H
