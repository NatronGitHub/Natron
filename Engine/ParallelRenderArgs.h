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

#ifndef PARALLELRENDERARGS_H
#define PARALLELRENDERARGS_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <atomic>
#include <set>
#include <map>
#include <list>
#include <functional>
#include <memory>
#include <optional>
#include <thread>

#include <QMutex>

#include "Global/GlobalDefines.h"

#include "Engine/RectD.h"
#include "Engine/RenderScale.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"
#include "Engine/GPUApiOrder.h"


//This controls how many frames a plug-in can pre-fetch (per view and per input)
//This is to avoid cases where the user would for example use the FrameBlend node with a huge amount of frames so that they
//do not all stick altogether in memory
#define NATRON_MAX_FRAMES_NEEDED_PRE_FETCHING 4

NATRON_NAMESPACE_ENTER

typedef std::map<EffectInstancePtr, RectD> RoIMap; // RoIs are in canonical coordinates
typedef std::map<ViewIdx, std::vector<RangeD> > FrameRangesMap;
typedef std::map<int, FrameRangesMap> FramesNeededMap;
typedef std::shared_ptr<FramesNeededMap> FramesNeededMapPtr;

struct InputMatrix
{
    EffectInstancePtr newInputEffect;
    Transform::Matrix3x3Ptr cat;
    int newInputNbToFetchFrom;
    // the edge handling of the folded transforms (kNatronOfxImageEffectPropTransformEdges, ofxNatron.h): the value
    // of the folded node closest to the source that isn't 0 (none), or 0
    int transformEdges = 0;
    // whether the effect that receives the folded transform repeats the edges of the source: the folded value is
    // Extend Edges, or it is 0 and that effect's transform action succeeds with an edge handling that isn't Black
    // Outside, or it is 0 and that effect only applies transforms (a masked Transform) and its transform action fails
    // (its edge handling isn't known). Its region of interest, mapped by the inverse of the folded matrix, is then
    // clamped into the source instead of intersected with it (EffectInstance::transformInputRois(), in the request
    // pass and in a render without one; EffectInstance::clampRoIToSourceEdges()), so that a region that misses the
    // source still gets the edge pixels it repeats. A transform that doesn't report its edge handling
    // (openfx-supportext before the edge-handling extension) reads as 0, so it counts as repeating even with Black
    // Outside: its output is the same, at the cost of rendering that strip
    bool repeatsEdges = false;
};

typedef std::map<int, InputMatrix> InputMatrixMap;
typedef std::shared_ptr<InputMatrixMap> InputMatrixMapPtr;


class NodeFrameRequest;

/**
 * @brief Thread-local arguments given to render a frame by the tree.
 * This is different than the RenderArgs because it is not local to a
 * renderRoI call but to the rendering of a whole frame.
 **/
class ParallelRenderArgs
{
public:
    // Developer note: a new field must also be copied by EffectInstance::pushParallelRenderArgsTLS(), which copies
    // these field by field.
    // Developer note: the fields were reordered to optimize packing.
    // see http://www.catb.org/esr/structure-packing/

    ///The initial time requested to render.
    ///This may be different than the time held in RenderArgs
    ///which are local to a renderRoI call whilst this is local
    ///to a frame being rendered by the tree.
    double time;

    ///To check the current time on the timeline
    const TimeLine* timeline;

    ///The hash of the node at the time we started rendering
    U64 nodeHash;

    ///If set, contains data for all frame/view pair that are going to be computed
    ///for this frame/view pair with the overall RoI to avoid rendering several times with this node.
    NodeFrameRequestPtr request;

    ///The initial view requested to render.
    ///This may be different than the view held in RenderArgs
    ///which are local to a renderRoI call whilst this is local
    ///to a frame being rendered by the tree.
    ViewIdx view;

    ///A number identifying the current frame render to determine if we can really abort for abortable renders
    AbortableRenderInfoWPtr abortInfo;

    ///A pointer to the node that requested the current render.
    NodePtr treeRoot;

    ///In the tree originating from the root treeRoot, how many times this node is visited ? this is used to determine
    ///if we should cache the output and whether we should do GPU rendering or not
    int visitsCount;

    ///List of the nodes in the rotopaint tree
    NodesList rotoPaintNodes;

    ///Various stats local to the render of a frame
    RenderStatsPtr stats;

    ///The OpenGL slot of the render of this frame (owned by its ParallelRenderArgsSetter): its OpenGL actions take
    ///their context from it (OpenGLActionContext). nullptr if none
    const OpenGLFrameLease* openGLLease;

    ///A plug-in that can't render on the CPU (it needs OpenGL, or another GPU API: EffectInstance::canRenderOnCPU())
    ///is upstream of this node in the frame: the node renders its tiles and the thread functions of its plug-in on the
    ///frame's thread, one after the other, where the GPU APIs may render (OpenGLParallelWork, #1927)
    bool upstreamNeedsGPU;

    ///The texture index of the viewer being rendered, only useful for abortable renders
    int textureIndex;

    ///Current thread safety: it might change in the case of the rotopaint: while drawing, the safety is instance safe,
    ///whereas afterwards we revert back to the plug-in thread safety
    RenderSafetyEnum currentThreadSafety;

    ///Current OpenGL support: it might change during instanceChanged action
    PluginOpenGLRenderSupport currentOpenglSupport;

    ///The GPU API order of the node when the render of this frame started (Node::getGPUApiOrder())
    GPUApiOrder gpuApiOrder;

    ///The color channels of an alpha-only image converted to RGB or RGBA, from the project when the render started
    ///(Project::getAlphaToColor())
    AlphaToColorEnum alphaToColor;

    ///What unlicensed OpenFX plug-ins are told to do (kOfxImageEffectPropBehaviourWhenUnlicensed), from the preferences
    ///when the render of this frame started (Settings::isUnlicensedRenderContinued()): true for kOfxUnlicensedContinue
    bool unlicensedRenderContinued;

    /// is this a render due to user interaction ? Generally this is true when rendering because
    /// of a user parameter tweek or timeline seek, or more generally by calling RenderEngine::renderCurrentFrame
    bool isRenderResponseToUserInteraction : 1;

    /// Is this render sequential ? True for Viewer playback or a sequential writer such as WriteFFMPEG
    bool isSequentialRender : 1;

    /// Set if the frames of this sequential render are rendered one at a time, in frame order (see
    /// OutputSchedulerThread::getFrameOrderRender()): only then do OFX plug-ins get
    /// kOfxImageEffectPropSequentialRenderStatus=1 (the Writer of the render, and Readers, always get it).
    FrameOrderRenderPtr frameOrderRender;

    ///Was the render started in the instanceChangedAction (knobChanged)
    bool isAnalysis : 1;

    ///If true, the attached paint stroke is being drawn currently
    bool isDuringPaintStrokeCreation : 1;

    ///When true, all NaNs will be converted to 1
    bool doNansHandling : 1;

    ///When true, this is a hint for plug-ins that the render will be used for draft such as previewing while scrubbing the timeline
    bool draftMode : 1;

    ///Set on the root of the render of a node preview (Node::makePreviewImage()) when it is an OpenFX effect: the render
    ///of its output is a thumbnail (OFX 1.5.1 kOfxImageEffectPropThumbnailRender, "a low-resolution image for use in the
    ///host's user interface"). The nodes upstream render ordinary images. The plug-in may answer its actions differently
    ///then (render a badge, be an identity, need fewer frames): their results and its images are cached apart.
    bool isThumbnailRender : 1;

    ///The support for tiles is local to a render and may change depending on GPU usage or other parameters
    bool tilesSupported : 1;

    ///The result of EffectInstance::isFrameVaryingOrAnimated_Recursive() for this node in this render: -1 until it is
    ///computed, then 0 or 1. Atomic, not a bit-field: the render args may be shared by the threads of the render.
    std::atomic<signed char> frameVaryingOrAnimatedRecursive;

    ParallelRenderArgs();

    bool isCurrentFrameRenderNotAbortable() const;
};

/**
 * @brief The state of a render on disk that renders one frame at a time, in frame order, because a node can only be
 * rendered sequentially (kOfxImageEffectInstancePropSequentialRender=1). It is shared by all the frames of the render.
 *
 * The frames of the affected nodes (the sequential nodes and the nodes downstream of them, in the tree of the
 * render) may have been rendered and cached out of order before, e.g. in the Viewer: "If eventually rendering the
 * sequence, the host *must* ignore all frames rendered out of order and not cache them for use in the final result".
 * They are only taken from the cache if they were rendered during this render, which renders them in frame order
 * (e.g. the frames t-1..t+1 that a temporal node downstream fetches at each frame).
 *
 * The first render of an image (a key) of an affected node in this render claims it (claimFirstRender()), which
 * removes the cache entries rendered out of order with that key; the threads that need the same image at the same
 * time then use the image of the claimer through the cache (and the trimap). The claim becomes "rendered"
 * (setRendered()) when the claimer rendered it, or is released (releaseClaim()) if its render was aborted, failed,
 * or rendered nothing, as the bitmap of the image is.
 **/
class FrameOrderRender
{
public:
    explicit FrameOrderRender(const std::set<const Node*>& affectedNodes);

    /// true if node can only be rendered sequentially, or is downstream of such a node, in this render
    bool isAffected(const Node* node) const;

    /// Claim the first render by this render of the image with this key (ImageKey::getHash()) of an affected node.
    /// Returns true for exactly one caller, after calling onClaim() (e.g. removing the cache entries with this key),
    /// before any other call to claimFirstRender() or isClaimed() with this key returns.
    bool claimFirstRender(U64 keyHash, const std::function<void()>& onClaim);

    /// The claimer rendered the image with this key: it stays claimed until the end of the render.
    void setRendered(U64 keyHash);

    /// The claimer's render of the image with this key was aborted, failed, or rendered nothing: the next
    /// request claims it again. Does nothing if the image was rendered.
    void releaseClaim(U64 keyHash);

    /// true if the image with this key is claimed (being rendered or rendered) by this render: it may then be
    /// taken from the cache.
    bool isClaimed(U64 keyHash) const;

private:
    const std::set<const Node*> _affectedNodes; // only compared, never dereferenced
    mutable QMutex _claimsMutex; //< protects _claims; a leaf
    std::map<U64, bool> _claims; // true when rendered
};

struct FrameViewPair
{
    double time;
    ViewIdx view;
};

struct FrameViewRequestGlobalData
{
    ///The transforms associated to each input branch, set on first request
    InputMatrixMapPtr transforms;
    std::shared_ptr<std::map<int, EffectInstancePtr> > reroutesMap;

    ///The required frame/views in input, set on first request
    FramesNeededMap frameViewsNeeded;

    ///Set when the first request is made, set on first request
    RectD rod;
    bool isProjectFormat;

    ///The input whose edges the effect's own transform repeats, or -1 (EffectInstance::getOwnTransformRepeatedEdgesInput()),
    ///set on first request
    int ownTransformRepeatedEdgesInput = -1;

    //Identity data, set on first request
    bool isIdentity;
    int identityInputNb;
    ViewIdx identityView;
    double inputIdentityTime;
};

struct FrameViewRequestFinalData
{
    RectD finalRoi;
};

struct FrameViewPerRequestData
{
    RoIMap inputsRoi;
};

/// An image that a frame and view of a node reads (FrameViewRequest::inputs)
struct FrameViewInput
{
    NodePtr node;
    double time;
    ViewIdx view;
    bool isImage;       ///< false if it is only read as a mask
    bool severalInputs; ///< several inputs of the node read it, e.g. as an image and as a mask
};

/// The rule of GPUOnlyInChain.h for a render
struct GPUOnlyInChain
{
    bool applies = false; ///< (Node::isGPUOnlyInChain())
    GPUApiSet apis = 0;   ///< the APIs that it may render with if it applies: none, on the CPU
    std::optional<GPUApi> refused; ///< if it is on the CPU only because it isn't between GPU nodes: its first API (for the log)

    bool allows(GPUApi api) const { return !applies || ( (apis & gpuApiBit(api)) != 0 ); }
};

struct FrameViewRequest
{
    ///All different requests led by different branches in the tree
    //std::list<std::pair<RectD, FrameViewPerRequestData> > requests;

    ///Final datas that are computed once the whole tree has been cycled through
    FrameViewRequestFinalData finalData;

    ///Global datas for this frame/view set upon first request
    FrameViewRequestGlobalData globalData;

    ///The images that it reads, each once; for an identity, the one that it gives
    std::vector<FrameViewInput> inputs;

    ///Set by ParallelRenderArgsSetter::updateNodesRequest()
    GPUOnlyInChain gpuOnlyInChain;

    void addInput(const FrameViewInput& input);
};

// Orders by time, then by view: a strict weak ordering, as std::map needs.
struct FrameView_compare_less
{
    bool operator() (const FrameViewPair & lhs,
                     const FrameViewPair & rhs) const
    {
        if (lhs.time != rhs.time) {
            return lhs.time < rhs.time;
        }

        return lhs.view < rhs.view;
    }
};

typedef std::map<FrameViewPair, FrameViewRequest, FrameView_compare_less> NodeFrameViewRequestData;

class NodeFrameRequest
{
public:
    NodeFrameViewRequestData frames;

    ///Set on first request
    U64 nodeHash;
    RenderScale mappedScale;

    bool getFrameViewCanonicalRoI(double time, ViewIdx view, RectD* roi) const;

    const FrameViewRequest* getFrameViewRequest(double time, ViewIdx view) const;
};

typedef std::map<NodePtr, NodeFrameRequestPtr> FrameRequestMap;


class ParallelRenderArgsSetter
{
protected:

    /// the OpenGL slot of the frame (declared first: destroyed after the thread-local storage is reset)
    std::unique_ptr<OpenGLFrameLease> _openGLLease;

    /// the project's conversion of alpha-only images to color when the render started (ParallelRenderArgs::alphaToColor)
    AlphaToColorEnum getAlphaToColor() const { return _alphaToColor; }

    /// the preference for unlicensed plug-ins when the render of the frame started
    /// (ParallelRenderArgs::unlicensedRenderContinued)
    bool isUnlicensedRenderContinued() const { return _unlicensedRenderContinued; }

public:

    /// When the nodes of the tree other than its root get their render args
    enum class TreeSetupEnum
    {
        eTreeSetupNow, // in the constructor
        eTreeSetupWhenUsed // when this thread first needs them (see useTLSOf() and setUpPendingTree())
    };

private:

    NodesList nodes;
    // the effects whose render args this setter pushed, popped by the destructor: an effect lives on while the render
    // holds it, also once Node::destroyNode() has removed it from its node
    std::list<EffectInstancePtr> _effectsWithArgs;

    // The arguments of the constructor, to set up the tree later (eTreeSetupWhenUsed)
    double _time;
    ViewIdx _view;
    bool _isRenderUserInteraction;
    bool _isSequential;
    AbortableRenderInfoPtr _abortInfo;
    NodePtr _treeRoot;
    int _textureIndex;
    const TimeLine* _timeline;
    NodePtr _activeRotoPaintNode;
    bool _isAnalysis;
    bool _draftMode;
    RenderStatsPtr _stats;
    FrameOrderRenderPtr _frameOrderRender;
    bool _isFrameRender;
    bool _doNanHandling;
    AlphaToColorEnum _alphaToColor; //< the project's, when the render started (ParallelRenderArgs::alphaToColor)
    bool _unlicensedRenderContinued; //< the preference when the frame's render started (unlicensedRenderContinued)

    // eTreeSetupWhenUsed: the render args the root got in the constructor, before the tree was known (no OpenGL
    // context, nothing upstream needing OpenGL), completed by setUpTree(); null with eTreeSetupNow
    ParallelRenderArgsPtr _rootArgs;

    // eTreeSetupWhenUsed: the thread that created the setter, the only one that may set up its tree or destroy it
    std::thread::id _ownerThread;

    // eTreeSetupWhenUsed: the pending setter of this thread when this one was made, with the same root, time and view,
    // whose tree is still not set up (a parameter that the "instance changed" action of a parameter change sets,
    // #2185). This setter sets it up before its own tree, and makes it pending again when it is destroyed first.
    ParallelRenderArgsSetter* _outerPendingTree;

    // The setter of this thread whose tree is not set up yet, if any. Only the newest setter of a thread can be
    // pending: a new setter sets up the tree of the pending one first (or, with the same root, time and view, when it
    // sets up its own, see _outerPendingTree), so that the render args of every node are stacked in the order of the
    // setters.
    static thread_local ParallelRenderArgsSetter* tPendingTree;

public:

    /**
     * @brief Set the TLS for rendering a frame on the tree upstream of treeRoot (including it) and all nodes that
     * can be reached through expressions.
     * We do this because TLS is needed to know the correct frame, view at which the frame is evaluated (i.e rendered)
     * even in nodes that do not belong in the tree. The reason why is because the nodes in the tree may have parameters
     * relying on other nodes that do not belong in the tree through expressions.
     * isFrameRender: the render of a frame by a render thread (a render on disk, the viewer's), whose OpenGL actions may wait
     * for an OpenGL context (OpenGLFrameLease). The other render args (actions, previews, analysis) never wait for one:
     * they take a free context or render on the CPU.
     * With eTreeSetupWhenUsed, only treeRoot gets its render args at once (unless it has internal nodes or children
     * with render args of their own: a Roto or RotoPaint node, a multi-instance node, which set up the tree at once).
     * The other nodes get the same render args as with eTreeSetupNow, and the OpenGL slot of the frame is made, as
     * soon as this thread uses the thread-local storage of another effect, renders, asks about the OpenGL context or
     * the OFX threads, spawns threads or creates another setter. An action of treeRoot that does not look upstream
     * (most "input changed" actions) then costs O(1) instead of O(size of the tree) (#1845). Such a setter must be
     * destroyed on the thread that created it (a local variable).
     **/
    ParallelRenderArgsSetter(double time,
                             ViewIdx view,
                             bool isRenderUserInteraction,
                             bool isSequential,
                             const AbortableRenderInfoPtr& abortInfo,
                             const NodePtr& treeRoot,
                             int textureIndex,
                             const TimeLine* timeline,
                             const NodePtr& activeRotoPaintNode,
                             bool isAnalysis,
                             bool draftMode,
                             const RenderStatsPtr& stats,
                             const FrameOrderRenderPtr& frameOrderRender = FrameOrderRenderPtr(),
                             bool isFrameRender = false,
                             TreeSetupEnum treeSetup = TreeSetupEnum::eTreeSetupNow);

    ParallelRenderArgsSetter(const ParallelRenderArgsSetter&) = delete;
    ParallelRenderArgsSetter& operator=(const ParallelRenderArgsSetter&) = delete;

    void updateNodesRequest(const FrameRequestMap& request);

    virtual ~ParallelRenderArgsSetter();

    /**
     * @brief This thread is about to use the thread-local storage of effect: if the tree of a setter of this thread is
     * not set up yet and effect is not its root, set it up now. EffectInstance calls it before every access to its
     * thread-local storage. Setting up the tree reads the inputs, hashes and parameters of every node of the tree:
     * never get the thread-local storage of an effect while holding a lock of a node or of a group
     * (CP.22: https://isocpp.github.io/CppCoreGuidelines/CppCoreGuidelines#rconc-unknown).
     * It does not throw, since it runs inside OFX suite functions and destructors: a set-up that fails is logged and
     * not retried, and the nodes left without render args behave as outside any setter, or keep the render args of an
     * outer setter of this thread.
     **/
    static void useTLSOf(const EffectInstance* effect);

    /**
     * @brief This thread is about to render, to read the OpenGL state of its frame, or to spawn threads that copy its
     * thread-local storage: set up the tree of the pending setter of this thread, if any.
     **/
    static void setUpPendingTree();

    /**
     * @brief The number of nodes to which the setters of every thread have given render args since the program
     * started: their cost, for the tests (#1845). A diagnostic only, which no logic may depend on.
     **/
    static unsigned long long getNodesSetUpCount();

private:

    // Give node its render args; visitsCount is the number of connections through which the tree reaches it.
    // gpuNeededUpstream: whether a plug-in that can't render on the CPU is upstream of each node already visited,
    // nullptr for the root of a setter created with eTreeSetupWhenUsed (setUpTree() completes it)
    void setUpNode(const NodePtr& node, int visitsCount, std::map<const Node*, bool>* gpuNeededUpstream);

    // Make the OpenGL slot of the frame (OpenGLFrameLease: no context), and give the render args to the nodes of the tree
    // that do not have them yet
    void setUpTree();

    // setUpTree() of pending, which logs what it throws
    static void setUpTreeNoThrow(ParallelRenderArgsSetter* pending) noexcept;
};

/**
 * @brief Pushes on this thread, for its lifetime, a copy of the render args of an effect at another time and with
 * another node hash (EffectInstance::pushParallelRenderArgsTLS(), whose doc says which hash to give), and pops them
 * when it is destroyed, also on an exception. Pushes nothing if the effect has no render args on this thread
 * (pushed() is then false). Create and destroy it on the same thread, as a local variable.
 **/
class ParallelRenderArgsPusher
{
public:
    ParallelRenderArgsPusher(const EffectInstancePtr& effect, double time, U64 nodeHash);

    ~ParallelRenderArgsPusher();

    ParallelRenderArgsPusher(const ParallelRenderArgsPusher&) = delete;
    ParallelRenderArgsPusher& operator=(const ParallelRenderArgsPusher&) = delete;

    /// whether the render args were pushed
    bool pushed() const { return _pushed; }

private:
    EffectInstancePtr _effect;
    bool _pushed;
    std::thread::id _ownerThread; // the render args are thread-local: pop them on the thread that pushed them
};

NATRON_NAMESPACE_EXIT

#endif // PARALLELRENDERARGS_H
