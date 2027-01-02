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

#ifndef Engine_RotoDrawableItem_h
#define Engine_RotoDrawableItem_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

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
#include "Engine/CacheEntryHolder.h"
#include "Engine/RotoItem.h"
#include "Engine/Knob.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"

NATRON_NAMESPACE_ENTER

/**
 * @brief The profile of the feather of a shape (its Feather fall-off curve parameter, #2394): the alpha at the fraction
 * t of the feather distance (0 at the outer edge of the feather, 1 at the shape) is curve(t)^fall-off.
 **/
enum RotoFeatherFallOffCurveEnum
{
    eRotoFeatherFallOffCurveLinear = 0, // t
    eRotoFeatherFallOffCurveEaseIn, // t^2
    eRotoFeatherFallOffCurveEaseOut, // 1 - (1 - t)^2
    eRotoFeatherFallOffCurveSmooth, // 3 t^2 - 2 t^3
    eRotoFeatherFallOffCurveNatron25 // the feather of Natron 2.5 and earlier, for the projects it saved
};

/**
 * @brief The end of the ribbon of an open shape at its first or last point (its Start Type and End Type parameters, as
 * the reference host's open splines, #2330)
 **/
enum RotoOpenSplineEndTypeEnum
{
    eRotoOpenSplineEndTypeRounded = 0, // a half disc of the width around the end point
    eRotoOpenSplineEndTypeSquare // cut at the end point, perpendicular to the curve
};

/**
 * @brief When the shutter of a motion-blurred shape opens, relative to the current frame f (its Shutter Offset
 * parameter, #2400). The options, their order and their ids are those of the Shutter Offset of the OpenFX plug-ins'
 * motion blur (SupportExt's ofxsShutter.h), which the reference host's menu has too. The default is Centered, what
 * the reference host gives a shape made through its Python API or read from a script that doesn't set it (measured
 * black-box), although its panel shows Start while no shape is selected.
 **/
enum RotoMotionBlurShutterOffsetEnum
{
    eRotoMotionBlurShutterOffsetCentered = 0, // from f - shutter/2 to f + shutter/2
    eRotoMotionBlurShutterOffsetStart, // from f to f + shutter
    eRotoMotionBlurShutterOffsetEnd, // from f - shutter to f
    eRotoMotionBlurShutterOffsetCustom // from f + the custom offset, for the shutter
};

/**
 * @class A base class for all items made by the roto context
 **/

/**
 * @brief Base class for all drawable items
 **/
struct RotoDrawableItemPrivate;
class RotoDrawableItem
    : public RotoItem
      , public CacheEntryHolder
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

public:


    RotoDrawableItem(const RotoContextPtr& context,
                     const std::string & name,
                     const RotoLayerPtr& parent,
                     bool isStroke);

    virtual ~RotoDrawableItem();

    void createNodes(bool connectNodes = true);

    /**
     * @brief Restores the expressions of the parameters that load() loaded, once all the nodes of the project exist:
     * an expression may read another node. oldNewScriptNamesMapping: the nodes renamed by the load (a paste).
     **/
    void restoreSavedExpressions(const std::map<std::string, std::string>& oldNewScriptNamesMapping);

    // The parameters of the internal nodes that give the value of a parameter of the item (Color, the Transform of a
    // Clone or Reveal stroke, the strength of a Blur stroke) follow it if it has an expression, or get a copy of it
    // (followItemExpressions()): once the expressions are restored
    void refreshInternalNodesExpressions();

    void setNodesThreadSafetyForRotopainting();

    void incrementNodesAge();

    void refreshNodesConnections();

    virtual void clone(const RotoItem*  other) OVERRIDE;

    /**
     * @brief Must be implemented by the derived class to save the state into
     * the serialization object.
     * Derived implementations must call the parent class implementation.
     **/
    virtual void save(RotoItemSerialization* obj) const OVERRIDE;

    /**
     * @brief Must be implemented by the derived class to load the state from
     * the serialization object.
     * Derived implementations must call the parent class implementation.
     **/
    virtual void load(const RotoItemSerialization & obj) OVERRIDE;

    /**
     * @brief When deactivated the spline will not be taken into account when rendering, neither will it be visible on the viewer.
     * If isGloballyActivated() returns false, this function will return false as well.
     **/
    bool isActivated(double time) const;
    // isActivated() at the frame time, whatever the render args of the thread (getRenderFrame() not applied)
    bool isActivatedAtFrame(double time) const;

    /**
     * @brief The time at which the item is judged at time (its lifetime, and a paint stroke's mask): in the Global
     * motion-blur mode during a render, the time the node renders at, whatever sample time the tree is rendered at,
     * as in the reference host (measured black-box: a Single-frame shape is fully blurred, a paint stroke is drawn
     * sharp at the frame); otherwise time. RotoPaint::render() gives the nodes of its tree render args at the time it
     * renders at, which the item's merge node holds on this thread.
     **/
    double getRenderFrame(double time) const;
    void setActivated(bool a, double time);

    /**
     * @brief The opacity of the curve
     **/
    double getOpacity(double time) const;
    void setOpacity(double o, double time);

    /**
     * @brief The distance of the feather is the distance from the control point to the feather point plus
     * the feather distance returned by this function.
     **/
    double getFeatherDistance(double time) const;
    void setFeatherDistance(double d, double time);
    int getNumKeyframesFeatherDistance() const;

    /**
     * @brief The fall-off rate: 0.5 means half color is faded at half distance.
     **/
    double getFeatherFallOff(double time) const;
    void setFeatherFallOff(double f, double time);

    /**
     * @brief The fall-off curve of the feather
     **/
    RotoFeatherFallOffCurveEnum getFeatherFallOffCurve(double time) const;

    /**
     * @brief The color that the GUI should use to draw the overlay of the shape
     **/
    void getOverlayColor(double* color) const;
    void setOverlayColor(const double* color);
    // Whether the item is inverted at time: a closed shape whose Inverted parameter is checked (canBeInverted())
    bool getInverted(double time) const;
    // Whether Inverted applies to the item: a closed shape; it is ignored for the paint strokes and the open shapes
    bool canBeInverted() const;
    void getColor(double time, double* color) const;
    void setColor(double time, double r, double g, double b);

    int getCompositingOperator() const;

    void setCompositingOperator(int op);

    std::string getCompositingOperatorToolTip() const;
    KnobBoolPtr getActivatedKnob() const;
    KnobDoublePtr getFeatherKnob() const;
    KnobDoublePtr getFeatherFallOffKnob() const;
    KnobChoicePtr getFeatherFallOffCurveKnob() const;
    KnobDoublePtr getOpacityKnob() const;
    KnobBoolPtr getInvertedKnob() const;
    KnobChoicePtr getOperatorKnob() const;
    // Whether the compositing operator is animated: the internal nodes of the item get its keyframes, so that each
    // frame renders with its operator, whatever the current frame (#2406), also when the keyframes go from blending
    // modes (rotoBlendsColor()) to other operators, which need another tree (#2475, refreshNodesConnections()).
    bool isOperatorAnimatedPerFrame() const;
    KnobColorPtr getColorKnob() const;
    KnobDoublePtr getCenterKnob() const;
    KnobChoicePtr getLifeTimeKnob() const;
    KnobIntPtr getLifeTimeFrameKnob() const;
    KnobDoublePtr getBrushSizeKnob() const;
    KnobDoublePtr getBrushHardnessKnob() const;
    KnobDoublePtr getBrushSpacingKnob() const;
    KnobDoublePtr getOpenSplineWidthKnob() const;
    KnobChoicePtr getOpenSplineStartTypeKnob() const;
    KnobChoicePtr getOpenSplineEndTypeKnob() const;
    KnobDoublePtr getBrushEffectKnob() const;
    KnobDoublePtr getBrushVisiblePortionKnob() const;
    KnobBoolPtr getPressureOpacityKnob() const;
    KnobBoolPtr getPressureSizeKnob() const;
    KnobBoolPtr getPressureHardnessKnob() const;
    KnobBoolPtr getBuildupKnob() const;
    // Whether the item, a stroke, is painted as in Natron 2.5 (projects saved by Natron 2.5 and earlier)
    KnobBoolPtr getNatron25BrushKnob() const;
    KnobIntPtr getTimeOffsetKnob() const;
    KnobChoicePtr getTimeOffsetModeKnob() const;
    KnobChoicePtr getBrushSourceTypeKnob() const;
    KnobDoublePtr getBrushCloneTranslateKnob() const;
    // the motion-blur parameters (#2400): on, samples, shutter, shutter offset and custom offset
    KnobBoolPtr getMotionBlurOnKnob() const;
    KnobDoublePtr getMotionBlurSamplesKnob() const;
    KnobDoublePtr getMotionBlurShutterKnob() const;
    KnobChoicePtr getMotionBlurShutterOffsetKnob() const;
    KnobDoublePtr getMotionBlurCustomShutterOffsetKnob() const;

    void setKeyframeOnAllTransformParameters(double time);

    const std::list<KnobIPtr>& getKnobs() const;

    KnobIPtr getKnobByName(const std::string& name) const;

    virtual RectD getBoundingBox(double time) const = 0;

    void getTransformAtTime(double time, Transform::Matrix3x3* matrix) const;

    /**
     * @brief Set the transform at the given time
     **/
    void setTransform(double time, double tx, double ty, double sx, double sy, double centerX, double centerY, double rot, double skewX, double skewY);

    void setExtraMatrix(bool setKeyframe, double time, const Transform::Matrix3x3& mat);

    NodePtr getEffectNode() const;
    // the Constant of the colour of a shape or solid stroke, and the Merge that blends it with the tree upstream, for
    // a blending mode: null until the item has one (see refreshNodesConnections())
    NodePtr getColorNode() const;
    NodePtr getBlendNode() const;
    // those that exist of the nodes of a blending mode: the colour and blend nodes, and, for an operator animated from
    // blending modes to other operators, the Merge that masks the blend and the Switch that picks a tree per frame
    // and, in the Global motion-blur mode, the RenderTimeHold that keeps a paint stroke at the frame
    std::vector<NodePtr> getBlendNodes() const;
    // the node that the tree reads the item's effect node from: in the Global motion-blur mode, a paint stroke's
    // RenderTimeHold (refreshStrokeHold()), otherwise the effect node
    NodePtr getEffectOutputNode() const;
    NodePtr getMergeNode() const;
    NodePtr getTimeOffsetNode() const;
    NodePtr getFrameHoldNode() const;

    void resetNodesThreadSafety();
    void deactivateNodes();
    void activateNodes();
    void disconnectNodes();

    virtual std::string getCacheID() const OVERRIDE FINAL;

    void resetTransformCenter();

    /**
     * @brief The mask of the item (cached), over its bounding box, or the format of the node if it is inverted.
     * @param roi The pixels that the render needs, in canonical coordinates, or null for the whole box. An empty roi
     * needs no pixel: the result is null. The mask covers the whole box, as it always did, unless the box is infinite
     * or huge (a shape sent close to the line at infinity by a perspective transform), more than a few times as large
     * as roi and as the project format: the mask then covers only the part of the box in roi (in the project format
     * without roi), and is null if they don't meet (#1942).
     * The cached mask is returned if it covers the pixels needed. Otherwise the mask is rendered again over them and
     * over the cached mask's pixels, which it replaces in the cache: the cached mask of a huge box then grows only as
     * far as the renders went, and is replaced by the new pixels alone if the two are far apart.
     **/
    ImagePtr renderMaskFromStroke(const ImagePlaneDesc& components,
                                  const double time,
                                  const ViewIdx view,
                                  const ImageBitDepthEnum depth,
                                  const unsigned int mipmapLevel,
                                  const RectD* roi);

private:
    void copyCloneKnobsToTransform();

    ImagePtr renderMaskInternal(const RectI & roi,
                                const ImagePlaneDesc& components,
                                const std::vector<double>& sampleTimes, // Bezier::getMotionBlurSampleTimes()
                                const double time,
                                const bool inverted,
                                const ImageBitDepthEnum depth,
                                const unsigned int mipmapLevel,
                                const std::list<std::list<std::pair<Point, double> > >& strokes,
                                const std::vector<std::pair<double, double> >* visiblePortions,
                                const ImagePtr &image);

Q_SIGNALS:

    void invertedStateChanged();

    void overlayColorChanged();

    void shapeColorChanged();

    void compositingOperatorChanged(ViewSpec, int, int);

public Q_SLOTS:


    void onRotoKnobChanged(ViewSpec, int, int);

protected:

    void rotoKnobChanged(const KnobIPtr& knob, ValueChangedReasonEnum reason);

    virtual void onTransformSet(double /*time*/) {}

    void addKnob(const KnobIPtr& knob);

private:

    static void setKnobExpressionItem(KnobI& knob, RotoDrawableItem* item, const RotoContextPtr& context);

    RotoDrawableItem* findPreviousInHierarchy();
    // creates an internal node of the item, of that plug-in and major version, named after the item
    NodePtr createInternalNode(const char* pluginID, int majorVersion, const char* name);
    // makes or disconnects the RenderTimeHold of a paint stroke in the Global motion-blur mode, and returns the node
    // that the tree reads the effect node from (getEffectOutputNode())
    NodePtr refreshStrokeHold();
    // creates colorNode and blendNode, for a blending mode of a shape or solid stroke
    void createBlendNodes();
    // creates blendMaskNode and switchNode, for an operator animated from blending modes to other operators
    void createMixedOperatorNodes();
    // The tree of the operator of the item (refreshNodesConnections())
    enum OperatorTreeEnum
    {
        // the item merged with the tree upstream
        eOperatorTreeItem,
        // a blending mode (rotoBlendsColor()) of a shape or solid stroke: its colour blended with the tree upstream
        // inside the item
        eOperatorTreeBlend,
        // an operator of a shape or solid stroke animated from blending modes to other operators: both trees
        eOperatorTreeMixed,
    };
    OperatorTreeEnum getOperatorTree() const;
    // gives the operator to the internal nodes of the tree of getOperatorTree(), those that exist
    void copyOperatorToNodes();
    // the start of the names of the internal nodes of the item
    QString internalNodeNamePrefix() const;
    std::unique_ptr<RotoDrawableItemPrivate> _imp;
};

NATRON_NAMESPACE_EXIT

#endif // Engine_RotoDrawableItem_h
