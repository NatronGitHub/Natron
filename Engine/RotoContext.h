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

#ifndef Engine_RotoContext_h
#define Engine_RotoContext_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <functional>
#include <list>
#include <map>
#include <set>
#include <string>
#include <vector>

// clang-format off
CLANG_DIAG_OFF(deprecated-declarations)
#include <QObject>
#include <QMutex>
#include <QMetaType>
CLANG_DIAG_ON(deprecated-declarations)
// clang-format on


#include "Global/GlobalDefines.h"

#include "Engine/FitCurve.h"
#include "Engine/RotoItem.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"


// Inverted shapes (#2804): a shape's Inverted parameter draws everything outside it, within the format of the node
#define NATRON_ROTO_INVERTIBLE

NATRON_NAMESPACE_ENTER

// The length of the tangents of a circle (or an ellipse) drawn with 4 cubic Bezier segments, the ellipse tools', as a
// fraction of its radius: 4/3 (sqrt(2) - 1), which puts the middle of each segment on the circle, as the reference
// host's ellipse has it
constexpr double kRotoEllipseTangentRatio = 0.55228474983079340;

//Small RAII class that properly destroys the cairo image upon destruction
class CairoImageWrapper
{
public:

    CairoImageWrapper()
        : cairoImg(0)
        , ctx(0)
    {
    }

    CairoImageWrapper(cairo_surface_t* img,
                      cairo_t* context)
        : cairoImg(img)
        , ctx(context)
    {
    }

    ~CairoImageWrapper();

    cairo_surface_t* cairoImg;
    cairo_t* ctx;
};

/**
 * @class This class is a member of all effects instantiated in the context "paint". It describes internally
 * all the splines data structures and their state.
 * This class is MT-safe.
 **/
class RotoContextSerialization;
struct RotoContextPrivate;

/// The Mode of the motion blur of a Roto or RotoPaint node (#2400), in the order of its options
enum RotoMotionBlurModeEnum
{
    eRotoMotionBlurModePerShape = 0, // each shape with its own parameters
    eRotoMotionBlurModeGlobal // the whole tree at each time of the node's shutter, the background held at the frame
};

class RotoContext
    : public QObject
    , public std::enable_shared_from_this<RotoContext>
{
    friend class RotoItemKnobStates;

    Q_OBJECT

    struct MakeSharedEnabler;

    // constructors should be privatized in any class that derives from std::enable_shared_from_this<>

    RotoContext(const NodePtr& node);

public:
    static RotoContextPtr create(const NodePtr& node);

    virtual ~RotoContext();

    /**
     * @brief We have chosen to disable rotopainting and roto shapes from the same RotoContext because the rendering techniques are
     * very much different. The rotopainting systems requires an entire compositing tree held inside whereas the rotoshapes
     * are rendered and optimized by Cairo internally.
     **/
    bool isRotoPaint() const;

    void createBaseLayer();

    RotoLayerPtr getOrCreateBaseLayer();

    /**
     * @brief Returns true when the context is empty (it has no shapes)
     **/
    bool isEmpty() const;

    /**
     * @brief Turn on/off auto-keying
     **/
    void setAutoKeyingEnabled(bool enabled);
    bool isAutoKeyingEnabled() const;

    /**
     * @brief Turn on/off feather link. When enabled the feather point will move by the same delta as the corresponding spline point
     * is moved by.
     **/
    void setFeatherLinkEnabled(bool enabled);
    bool isFeatherLinkEnabled() const;

    /**
     * @brief Turn on/off ripple edit. When enabled moving a point at a given keyframe will move it to the same position
     * at all keyframes.
     **/
    void setRippleEditEnabled(bool enabled);
    bool isRippleEditEnabled() const;

    int getTimelineCurrentTime() const;

    /**
     * @brief Create a new layer to the currently selected layer.
     **/
    RotoLayerPtr addLayer();

private:

    RotoLayerPtr addLayerInternal(bool declarePython);

public:


    /**
     * @brief Add an existing layer to the layers
     **/
    void addLayer(const RotoLayerPtr & layer);

    /**
     * @brief A copy of item (a shape, a stroke, or a layer and its items), named name, its parent layer parent (if not
     * null, else that of item), not inserted in it. The nodes of a shape or a stroke are made first, then it gets the
     * values of item, which its nodes get: made after, they had the defaults (#2490, #2493, #2494). The paste and the
     * duplicate of the panel, and RotoLayer::clone(), make their copies with it.
     **/
    static RotoItemPtr makeItemCopy(const RotoItemPtr& item, const std::string& name, const RotoLayerPtr& parent);

    // Whether item is in the context and no other item there is named name
    bool isOnlyItemNamed(const RotoItem* item, const std::string& name) const;

    // The name of a copy of item: "<name>_copy", or "<name>_copy_<i>" if that one is taken, in the context or in given
    // (the names given to the copies made together, not inserted yet), which gets it
    std::string getItemCopyName(const RotoItemPtr& item, std::set<std::string>* given = nullptr) const;

    // Gives copy (made by makeItemCopy() with the names of the originals, not inserted yet) and the items in it the
    // names of copies (getItemCopyName()), as the panel's paste and duplicate of a layer do
    void setItemCopyNames(const RotoItemPtr& copy, std::set<std::string>* given = nullptr) const;


    /**
     * @brief Make a new bezier curve and append it into the currently selected layer.
     * @param baseName A hint to name the item. It can be something like "Bezier", "Ellipse", "Rectangle" , etc...
     **/
    // selectItem: the new shape becomes the selection, as when it is drawn in the viewer. A selected item's parameters
    // follow the panel of the node (RotoContext::selectInternal()), so a script that sets them doesn't select it.
    BezierPtr makeBezier(double x, double y, const std::string & baseName, double time, bool isOpenBezier, bool selectItem = true);
    /**
     * @brief Make a circle of the given diameter: (x, y) is its centre if fromCenter, else the top-left corner of the
     * square that encloses it. Its 4 points have their tangents at kRotoEllipseTangentRatio of the radius.
     **/
    BezierPtr makeEllipse(double x, double y, double diameter, bool fromCenter, double time, bool selectItem = true);
    /// Sets the tangents of the 4 points (top, right, bottom, left) of an ellipse at time: those of a circle, at
    /// kRotoEllipseTangentRatio of the distance to the next points (on the GUI curves if useGuiCurves)
    static void setEllipseTangents(const BezierPtr& curve, double time, bool useGuiCurves);
    BezierPtr makeSquare(double x, double y, double initialSize, double time, bool selectItem = true);
    RotoStrokeItemPtr makeStroke(RotoStrokeType type,
                                                 const std::string& baseName,
                                                 bool selectItem);
    std::string generateUniqueName(const std::string& baseName);

    /**
     * @brief Removes the given item from the context. This also removes the item from the selection
     * if it was selected. If the item has children, this will also remove all the children.
     **/
    void removeItem(const RotoItemPtr& item, RotoItem::SelectionReasonEnum reason = RotoItem::eSelectionReasonOther);

    ///This is here for undo/redo purpose. Do not call this
    void addItem(const RotoLayerPtr& layer, int indexInLayer, const RotoItemPtr & item, RotoItem::SelectionReasonEnum reason);
    /**
     * @brief Returns a copy of the layers list. MT-safe
     **/
    std::list<RotoLayerPtr> getLayers() const;

    /**
     * @brief Returns a bezier curves nearby the point (x,y) and the parametric value
     * which would be used to find the exact Bezier point lying on the curve.
     * A selected curve comes first. *index, *t and *feather (whether the point is on the feather) are those of
     * the curve returned; with no curve nearby, it returns null, *index is -1, *t is 0 and *feather is false.
     **/
    BezierPtr isNearbyBezier(double x, double y, double acceptance, int* index, double* t, bool *feather) const;


    /// The region that an inverted shape covers, in canonical coordinates: the format of the node
    RectD getInvertedShapesRegion() const;

    /// The format of the node changed (RotoPaint::onMetadataRefreshed()): every item gets new node ages, since the
    /// format is in no hash of the nodes of the tree, so that their cached region of definition and mask are not used
    /// again: an inverted shape covers the format, and the other items are sampled in it near the line at infinity
    /// (RotoContext.cpp, samplingWindow())
    void onFormatRegionChanged();

    /**
     * @brief Returns the region of definition of the shape unioned to the region of definition of the node
     * or the project format.
     **/
    void getMaskRegionOfDefinition(double time,
                                   ViewIdx view,
                                   RectD* rod) const; //!< rod in canonical coordinates

    /**
     * @brief Returns true if  all items have the same compositing operator and there are only strokes or bezier (because they
     * are not masked)
     **/
    bool isRotoPaintTreeConcatenatable() const;

    static bool isRotoPaintTreeConcatenatableInternal(const std::list<RotoDrawableItemPtr>& items, int* blendingMode);

private:


    // the box of the activated items at time; their lifetime judged at frame, and the paint strokes drawn at frame
    // (frame is time, except in the Global motion-blur mode, where time is a sample time of the shutter of frame)
    void getItemsRegionOfDefinition(const std::list<RotoItemPtr>& items, double time, double frame, ViewIdx view, RectD* rod) const;

public:


    /**
     * @brief To be called when a change was made to trigger a new render.
     **/
    void evaluateChange();
    void evaluateChange_noIncrement();

    void incrementAge();

    void clearViewersLastRenderedStrokes();

    /**
     *@brief Returns the age of the roto context
     **/
    U64 getAge();

    ///Serialization
    void save(RotoContextSerialization* obj) const;

    ///Deserialization
    /// savedByNatron25: the serialization is that of a node of a file of Natron 2.5 or earlier (a project, a copy, the
    /// clipboard, or a preset), whose items render as in Natron 2.5 (isLoadingNatron25Items())
    void load(const RotoContextSerialization & obj, bool savedByNatron25 = false);

    /// load() is making the items of a file of Natron 2.5 or earlier
    bool isLoadingNatron25Items() const;


    /**
     * @brief This must be called by the GUI whenever an item is selected. This is recursive for layers.
     **/
    void select(const RotoItemPtr & b, RotoItem::SelectionReasonEnum reason);
    void selectFromLayer(const RotoItemPtr & b, RotoItem::SelectionReasonEnum reason);
    /// Selects item as select() does, but a layer alone, without its items: as a project saved it, and as addLayer()
    /// leaves a new layer (RotoContext::load(), Python's Roto.selectItem())
    void selectAlone(const RotoItemPtr & item, RotoItem::SelectionReasonEnum reason);

    ///for convenience
    void select(const std::list<RotoDrawableItemPtr> & beziers, RotoItem::SelectionReasonEnum reason);
    void select(const std::list<RotoItemPtr> & items, RotoItem::SelectionReasonEnum reason);

    /**
     * @brief This must be called by the GUI whenever an item is deselected. This is recursive for layers.
     **/
    void deselect(const RotoItemPtr & b, RotoItem::SelectionReasonEnum reason);

    ///for convenience
    void deselect(const std::list<BezierPtr> & beziers, RotoItem::SelectionReasonEnum reason);
    void deselect(const std::list<RotoItemPtr> & items, RotoItem::SelectionReasonEnum reason);

    void clearAndSelectPreviousItem(const RotoItemPtr& item, RotoItem::SelectionReasonEnum reason);

    void clearSelection(RotoItem::SelectionReasonEnum reason);

    ///only callable on main-thread
    void setKeyframeOnSelectedCurves();

    ///only callable on main-thread
    void removeKeyframeOnSelectedCurves();

    void removeAnimationOnSelectedCurves();

    ///only callable on main-thread
    void goToPreviousKeyframe();

    ///only callable on main-thread
    void goToNextKeyframe();

    /**
     * @brief Returns a list of the currently selected curves. Can only be called on the main-thread.
     **/
    std::list<RotoDrawableItemPtr> getSelectedCurves() const;


    /**
     * @brief Returns a copy of the list of the selected items. MT-safe
     **/
    std::list<RotoItemPtr> getSelectedItems() const;

    /**
     * @brief Returns a list of all the curves in the order in which they should be rendered.
     * Non-active curves will not be inserted into the list.
     * MT-safe
     **/
    std::list<RotoDrawableItemPtr> getCurvesByRenderOrder(bool onlyActivated = true) const;

    // A parameter of an item may read a parameter of another node: an expression, or a link that is not the one of the
    // selection to the node's parameters (KnobHelper::addListener(), slaveTo()). The node walks its items from then on,
    // in the render set-up (KnobHolder::onKnobMayReadOtherParameters()). MT-safe.
    void onItemKnobMayReadOtherParameters();
    // Whether the render set-up walks the parameters of the items (KnobHolder::getAllExpressionDependenciesRecursive()).
    // MT-safe.
    bool mayItemKnobsReadOtherParameters() const;

    // Every shape and stroke, also those of the deactivated layers (getCurvesByRenderOrder() leaves them out). MT-safe.
    std::list<RotoDrawableItemPtr> getAllDrawableItems() const;

    // Releases the Python functions of the expressions of every item, which hold their items: called when the node is
    // destroyed, so that its items are freed
    void uninstallAllExpressions();

    // The parameter of the first selected item that follows nodeKnob, a parameter of the node, with its expressions:
    // the one whose expression nodeKnob shows (KnobHelper::getExpressionShownFrom()); with anyExpression, whatever its
    // expressions. With no item selected, the parameter of the last item that a script made, which gets the
    // expressions set on nodeKnob (see onNodeKnobExpressionChanged()): with anyExpression, or while it has nodeKnob's
    // expression (nodeKnob then reads its value). Main thread only.
    KnobIPtr getItemKnobShownBy(const KnobI& nodeKnob, bool anyExpression = false) const;

    int getNCurves() const;

    NodePtr getNode() const;

    RotoLayerPtr getLayerByName(const std::string & n) const;
    RotoItemPtr getItemByName(const std::string & n) const;
    RotoItemPtr getLastInsertedItem() const;

#ifdef NATRON_ROTO_INVERTIBLE
    KnobBoolPtr getInvertedKnob() const;
#endif

    KnobColorPtr getColorKnob() const;

    void resetTransformCenter();

    void resetCloneTransformCenter();

    void resetTransformsCenter(bool doClone, bool doTransform);

    void resetTransform();

    void resetCloneTransform();

private:

    void resetTransformInternal(const KnobDoublePtr& translate,
                                const KnobDoublePtr& scale,
                                const KnobDoublePtr& center,
                                const KnobDoublePtr& rotate,
                                const KnobDoublePtr& skewX,
                                const KnobDoublePtr& skewY,
                                const KnobBoolPtr& scaleUniform,
                                const KnobChoicePtr& skewOrder,
                                const KnobDoublePtr& extraMatrix);

public:

    RotoItemPtr getLastItemLocked() const;

    void onItemLockedChanged(const RotoItemPtr& item, RotoItem::SelectionReasonEnum reason);

    void emitRefreshViewerOverlays();

    void getBeziersKeyframeTimes(std::list<double> *times) const;

    /**
     * @brief Returns the name of the node holding this item
     **/
    std::string getRotoNodeName() const;

    void onItemGloballyActivatedChanged(const RotoItemPtr& item);
    void onItemScriptNameChanged(const RotoItemPtr& item);
    void onItemLabelChanged(const RotoItemPtr& item);

    // Refreshes the overlays and the render after a change of a parameter of an item. Off the main thread, it is queued
    // to the main thread.
    void onItemKnobChanged();

    void declarePythonFields();

    // The expressions of the parameters of the items that load() loaded, once all the nodes exist
    // (RotoDrawableItem::restoreSavedExpressions()). savedBefore26: the node was saved by Natron 2.5 or earlier
    // (NodeSerialization::isSavedByNatron26OrLater()), whose items had no expressions: the selected items, which
    // followed the node's parameters, render with the expressions of those parameters, as in Natron 2.5.
    void restoreItemsExpressions(const std::map<std::string, std::string>& oldNewScriptNamesMapping,
                                 bool savedBefore26);

    // Called by Roto.create*() for the shape or stroke that it made, and by Roto.createLayer(): the rule of the scripts
    // written for Natron 2.5 (see natron25ScriptRule)
    void onShapeMadeByScript(const RotoDrawableItemPtr& item);
    void onLayerMadeByScript();

    // Whether, with no item selected, the node's parameters take the expressions that a script written for Natron 2.5
    // sets, for the next shape or stroke that it makes, as Natron 2.5 kept them on the node: after Roto.createLayer()
    // (see natron25ScriptRule). Main thread only.
    bool keepsNatron25ScriptExpressions() const;

    // Held while the node restores the expressions of its parameters (Node::storeKnobsLinks(): load, paste, duplicate):
    // those of the node's parameters that the selected items follow only show the expression of an item, and are not
    // given to the items, which restore their own (restoreItemsExpressions()).
    class RestoringExpressions
    {
    public:
        explicit RestoringExpressions(const RotoContextPtr& context);
        ~RestoringExpressions();
        RestoringExpressions(const RestoringExpressions&) = delete;
        RestoringExpressions& operator=(const RestoringExpressions&) = delete;

    private:
        const RotoContextPtr _context;
    };

    void changeItemScriptName(const std::string& oldFullyQualifiedName, const std::string& newFullyQUalifiedName);

    void declareItemAsPythonField(const RotoItemPtr& item);
    void removeItemAsPythonField(const RotoItemPtr& item);

    /**
     * @brief Rebuilds the connection between nodes used internally by the rotopaint tree
     * To be called whenever changes position in the hierarchy or when one gets removed/inserted
     **/
    void refreshRotoPaintTree();

    void onRotoPaintInputChanged(const NodePtr& node);

    void getRotoPaintTreeNodes(NodesList* nodes) const;

    /// The Mode of the motion blur (its parameter motionBlurMode)
    RotoMotionBlurModeEnum getMotionBlurMode() const;

    /**
     * @brief The times at which the Global mode renders the tree at time (rotoMotionBlurSampleTimes() with the node's
     * Global parameters): time alone in the Per-Shape mode, and where the Global mode renders the frame alone (Samples
     * below 0.05, a shutter of 0).
     **/
    std::vector<double> getGlobalMotionBlurSampleTimes(double time) const;

    /**
     * @brief The node that the tree reads the Bg input through: the RenderTimeHold node that holds it at the frame in
     * the Global mode (refreshRotoPaintTree()), the Bg input itself otherwise (null without one).
     **/
    NodePtr getTreeBackgroundNode() const;

    /// The RenderTimeHold node of the Global mode, null until the Global mode needs it
    NodePtr getBackgroundHoldNode() const;

    /// The Mode of the motion blur changed: enables its Global parameters, and rebuilds the tree
    void onMotionBlurModeChanged();

    /// Enables the Global motion-blur parameters in the Global mode only
    void refreshMotionBlurModeKnobs();

    NodePtr getRotoPaintBottomMergeNode() const;

    void setWhileCreatingPaintStrokeOnMergeNodes(bool b);

    /**
     * @brief First searches through the selected layer which one is the deepest in the hierarchy.
     * If nothing is found, it searches through the selected items and find the deepest selected item's layer
     **/
    RotoLayerPtr findDeepestSelectedLayer() const;

    void dequeueGuiActions();

    /**
     * @brief When finishing a stroke with the paint brush, we need to re-render it because the interpolation of the curve
     * will be much smoother with more points than what it was during painting.
     * We explicitly freeze the UI while waiting for the image to be drawn, otherwise the user might attempt to do a
     * multiple stroke on top of it which could make some artifacts: the render requests of the viewers are started at
     * once (they are posted otherwise), and the user input waits until the neat render ends. When no viewer renders
     * the node, there is no neat render, and it returns at once. Main thread only.
     **/
    void evaluateNeatStrokeRender();


    bool mustDoNeatRender() const;

    void setIsDoingNeatRender(bool doing);

    bool isDoingNeatRender() const;

    void s_breakMultiStroke() { Q_EMIT breakMultiStroke(); }

    bool knobChanged(KnobI* k,
                     ValueChangedReasonEnum reason,
                     ViewSpec view,
                     double time,
                     bool originatedFromMainThread);

    // Whether the link of knob to master is one that the selection makes: a parameter of a selected item follows the
    // parameter of its Roto node of the same name (selectInternal()). Those links are the selection's to make and to
    // remove: an undo group neither records nor restores them (#2533).
    static bool isSelectionLink(const KnobIPtr& knob, const KnobIPtr& master);

    // Draws the dot of the Natron 2.5 strokes, (brush size + 1) pixels wide, centred at half the brush size, into a new
    // A8 cairo image: the Smear strokes of a Natron 2.5 project keep it (#2469).
    static bool allocateAndRenderSingleDotStroke(int brushSizePixel, double brushHardness, double alpha, CairoImageWrapper& wrapper);

    // Draws one dab of the brush that the strokes use (#2398), of that radius and hardness, at center into alpha
    // (bounds.width() x bounds.height() values, by rows from the bottom one): the largest of opacity times the dab and
    // alpha is kept.
    static void renderBrushDab(double radius, double hardness, double opacity, const Point& center, const RectI& bounds, std::vector<float>* alpha);

    // The number of dabs of a paint stroke to skip at once on its segment from p to q, of length dist, whose next dab is
    // at distToNext from p and the others spacing apart: all those up to dist if they are more than 1024 and the
    // segment is farther than margin from bounds (so they draw nothing: e.g. the chord of a part of the stroke far from
    // the render window, Bezier::sampleSegmentInWindow()), otherwise 0, and they are drawn one by one.
    static double strokeDabsToSkip(const Point& p, const Point& q, double dist, double distToNext, double spacing, double margin, const RectI& bounds);

    // Walks the dabs of the paint strokes (in pixels at mipmapLevel) of stroke at time: one every brush spacing times
    // brush size pixels along each stroke, starting at distToNext from its first point (0: at it), up to its last
    // point included, and only those in the visible portion of each stroke (visiblePortions, one [start, end] fraction
    // of the length per stroke, else the stroke's visible portion), calling dab with the centre and the pressure of
    // each. The dabs of a long segment that is far outside bounds are skipped without a call. Returns the distance from
    // the last point to the next dab, the distToNext of the points that continue the strokes (the next tick of a
    // stroke being painted).
    static double walkStrokeDabs(const std::list<std::list<std::pair<Point, double> > >& strokes,
                                 double distToNext,
                                 const RotoDrawableItem* stroke,
                                 double time,
                                 unsigned int mipmapLevel,
                                 const RectI& bounds,
                                 const std::vector<std::pair<double, double> >* visiblePortions,
                                 const std::function<void(const Point& center, double pressure)>& dab);

Q_SIGNALS:

    /**
     * @brief Signalled when the gui should force a new stroke to be added
     **/
    void breakMultiStroke();

    /**
     * Emitted when the selection is changed. The integer corresponds to the
     * RotoItem::SelectionReasonEnum enum.
     **/
    void selectionChanged(int);

    void restorationComplete();

    void itemInserted(int, int);

    void itemRemoved(const RotoItemPtr&, int);

    void refreshViewerOverlays();

    void itemLockedChanged(int reason);

    void itemGloballyActivatedChanged(const RotoItemPtr&);
    void itemScriptNameChanged(const RotoItemPtr&);
    void itemLabelChanged(const RotoItemPtr&);

public Q_SLOTS:

    void onAutoKeyingChanged(bool enabled);

    void onFeatherLinkChanged(bool enabled);

    void onRippleEditChanged(bool enabled);

    void onSelectedKnobValueChanged(ViewSpec view, int dimension, int reason);
    void onSelectedKnobKeyFrameSet(double time, ViewSpec view, int dimension, int reason, bool added);
    void onSelectedKnobKeyFrameRemoved(double time, ViewSpec view, int dimension, int reason);
    void onSelectedKnobKeyFrameMoved(ViewSpec view, int dimension, double oldTime, double newTime);
    void onSelectedKnobAnimationRemoved(ViewSpec view, int dimension);
    void onSelectedKnobKeyFrameChanged(double time, ViewSpec view, int dimension);

    void onNodeKnobValueChanged(ViewSpec view, int dimension, int reason);
    void onNodeKnobEdited();
    void onNodeKnobExpressionChanged(int dimension);

    // Ends the rule of the scripts written for Natron 2.5 (see natron25ScriptRule): when the selection changes or the
    // properties panel edits a parameter of the node
    void endNatron25ScriptRule();
    // Ends it when the script returns, and logs the expressions kept for a next shape that the script didn't make
    void onNatron25ScriptReturned();

    void onLifeTimeKnobValueChanged(ViewSpec, int, int);

private:


    NodePtr getOrCreateGlobalMergeNode(int *availableInputIndex);

    // Connects the RenderTimeHold node of the Global mode to the Bg input (made the first time), or disconnects it in the
    // Per-Shape mode and without a Bg input (getTreeBackgroundNode())
    void refreshBackgroundHold();

    void selectInternal(const RotoItemPtr& b, bool slaveKnobs = true, bool withLayerItems = true);
    void deselectInternal(RotoItemPtr b);

    // The node's parameter of the name of itemKnob, a parameter of an item
    KnobIPtr getNodeKnobFollowedBy(const KnobIPtr& itemKnob) const;

    // The number of the selected items whose parameter of the name of nodeKnob follows it
    int countItemsFollowing(const KnobIPtr& nodeKnob) const;

    // Makes every dimension of itemKnob, a parameter of a selected item, follow nodeKnob
    void linkItemKnob(const KnobIPtr& itemKnob, const KnobIPtr& nodeKnob);

    // Values (keyFrames false) or keyframes (keyFrames true) set on dimension (-1: all) of itemKnob, a parameter of a
    // selected item: copies them to the node's parameter, or unlinks itemKnob from it
    void routeSelectedItemKnobChange(const KnobIPtr& itemKnob, int dimension, bool keyFrames);

    // routeSelectedItemKnobChange() for the parameter whose signal called the slot
    void routeSenderChange(int dimension, bool keyFrames);

    // Starts the rule of the scripts written for Natron 2.5 (see natron25ScriptRule), until the script returns
    void startNatron25ScriptRule();

    // Gives dimension (-1: all) of nodeKnob, its values, keyframes and expression, to the parameter of the same name of
    // the last shape or stroke that a script written for Natron 2.5 made (see natron25ScriptRule)
    void giveNodeKnobToNatron25ScriptShape(const KnobIPtr& nodeKnob, int dimension);

    // Links the parameter of the name of nodeKnob of every selected item to it
    void linkPanelItemsTo(const KnobIPtr& nodeKnob);

    // When one selected item follows the node's parameters, links all of its parameters to them
    void linkTheOnlyPanelItem();

    void removeItemRecursively(const RotoItemPtr& item, RotoItem::SelectionReasonEnum reason);

    // Compiles the expressions of the parameters of item again (renamed, inserted), and of the items in it
    static void recompileExpressions(const RotoDrawableItem& item);
    static void recompileExpressionsRecursive(const RotoItemPtr& item);
    // Releases the Python functions of the expressions of item (a shape or a stroke: removed, or its node destroyed)
    static void uninstallExpressions(const RotoDrawableItem& item);
    static void uninstallItemExpressions(const RotoItemPtr& item);


    std::unique_ptr<RotoContextPrivate> _imp;
};

/**
 * @brief The own values of the selected items of a Roto node that the undoable edits of its parameters replace (#2533).
 * An edit of a parameter of a Roto node gives its value to every selected item, also to those that kept their own
 * value, and links them to it (see RotoContext::selectInternal() and linkPanelItemsTo()). An undo command records each
 * parameter that it edits with record(), before its first edit, and calls restore() after it sets them back: the
 * selected items that kept their own value get it back. The links that the user or a script made stay as they are.
 **/
class RotoItemKnobStates
{
public:
    /// Records the parameters of the selected items that keep their own value of nodeKnob, a parameter of a Roto node,
    /// unless nodeKnob is already recorded. Nothing for another parameter.
    void record(const KnobIPtr& nodeKnob);

    /// Adds the records of other for the parameters that this one has not recorded (an undo command merged into this one)
    void append(const RotoItemKnobStates& other);

    /// Gives each recorded parameter its own value back, and removes its link to the node's parameter
    void restore() const;

private:
    struct Record
    {
        KnobIWPtr itemKnob;
        KnobIPtr copy; // the value and the animation of itemKnob before the edit
        // the expression of each dimension of itemKnob before the edit, which the copy, without a holder, can't have
        std::vector<std::pair<std::string, bool> > expressions;
    };

    std::list<std::pair<KnobIWPtr, std::list<Record> > > _records; // by parameter of the node
};

// The points and the keyframes of shapes, to put them back: the undo of a change of their keyframes (a removed
// keyframe takes the positions of the points at that time with it).
class BezierShapeStates
{
public:
    /// Records the control and feather points of curve and its keyframe times, unless curve is already recorded
    void record(const BezierPtr& curve);

    /// Gives each recorded shape its keyframes and its points back; the caller evaluates the change (evaluate())
    void restore() const;

    /// Tells the Roto contexts of the recorded shapes that they changed, once per context
    void evaluate() const;

    bool empty() const
    {
        return _records.empty();
    }

    /// Keeps in before and after only the shapes whose keyframe times, or those of one of their points, differ between
    /// them (Add Keyframe on a shape keyed only at some of its points keys the others, and leaves the shape's times)
    static void keepChangedKeyframes(BezierShapeStates* before, BezierShapeStates* after);

private:
    struct Record
    {
        BezierPtr curve;
        std::list<BezierCPPtr> points, featherPoints; // copies
        std::set<double> keyframes;
        std::vector<std::set<double> > pointKeyframes; // of each control point, then of each feather point
    };

    std::list<Record> _records;
};


NATRON_NAMESPACE_EXIT

#endif // Engine_RotoContext_h
