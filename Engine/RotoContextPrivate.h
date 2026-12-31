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

#ifndef ROTOCONTEXTPRIVATE_H
#define ROTOCONTEXTPRIVATE_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm> // min
#include <atomic>
#include <cmath> // floor
#include <list>
#include <map>
#include <string>
#include <vector>
#include <limits>
#include <sstream> // stringstream
#include <stdexcept>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QMutex>
#include <QReadWriteLock>
#include <QCoreApplication>
#include <QThread>
#include <QWaitCondition>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include <cairo/cairo.h>

#include "Global/GlobalDefines.h"

#include "Engine/AppManager.h"
#include "Engine/BezierCP.h"
#include "Engine/Curve.h"
#include "Engine/EffectInstance.h"
#include "Engine/Image.h"
#include "Engine/KnobTypes.h"
#include "Engine/MergingEnum.h"
#include "Engine/Node.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoDrawableItem.h"
#include "Engine/RotoPaint.h"
#include "Engine/Transform.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"

// The major versions of the plug-ins of the internal nodes of RotoPaint (RotoDrawableItem::createNodes(),
// RotoDrawableItem::createBlendNodes(), RotoContext::getOrCreateGlobalMergeNode()), whose parameters Natron reads and
// sets. A new major breaks the compatibility of a plug-in: the internal nodes would get it, in the items of existing
// projects too, and Natron would silently ignore the parameters that changed, as FrameHold 2's First Frame, a double
// where FrameHold 1's is an integer (#2930). A later major is a change of these numbers, with the code that reads its
// parameters. Without that major, a node gets the closest one above, else the highest
// (AppManager::findBestPluginVersion()). The nodes are created also when their major is obsolete (openfx-misc marks
// the older majors obsolete, which deactivates them) or disabled in the Preferences
// (kCreateNodeArgsPropAllowNonUserCreatablePlugins).
#define kRotoPaintBlurCImgMajorVersion 5
#define kRotoPaintSharpenCImgMajorVersion 5 // FIR Gaussian, Minimum and Maximum
#define kRotoPaintConstantMajorVersion 1
#define kRotoPaintFrameHoldMajorVersion 1
#define kRotoPaintMergeMajorVersion 3
#define kRotoPaintRotoMajorVersion 1
#define kRotoPaintSwitchMajorVersion 1
#define kRotoPaintTimeOffsetMajorVersion 2
#define kRotoPaintTransformMajorVersion 2

#define ROTO_DEFAULT_OPACITY 1.
#define ROTO_DEFAULT_FEATHER 1.5
#define ROTO_DEFAULT_FEATHERFALLOFF 1.
#define ROTO_DEFAULT_COLOR_R 1.
#define ROTO_DEFAULT_COLOR_G 1.
#define ROTO_DEFAULT_COLOR_B 1.


#define kRotoScriptNameHint "Script-name of the item for Python scripts. It cannot be edited."

#define kRotoLabelHint "Label of the layer or curve"

#define kRotoNameHint "Name of the layer or curve."


#define kRotoOpacityParam "opacity"
#define kRotoOpacityParamLabel "Opacity"
#define kRotoOpacityHint \
    "Controls the opacity of the selected shape(s)."

#define kRotoFeatherParam "feather"
#define kRotoFeatherParamLabel "Feather"
#define kRotoFeatherHint \
    "Controls the distance of feather (in pixels) to add around the selected shape(s). A negative distance puts " \
    "the feather inside the shape: it is transparent at the shape, and opaque at that distance inside."

#define kRotoFeatherFallOffParam "featherFallOff"
#define kRotoFeatherFallOffParamLabel "Feather fall-off"
#define kRotoFeatherFallOffHint \
    "Controls the rate at which the feather is applied on the selected shape(s): the exponent of the fall-off " \
    "curve. Above 1, the feather fades out faster from the shape; below 1, slower."

#define kRotoFeatherFallOffCurveParam "featherFallOffCurve"
#define kRotoFeatherFallOffCurveParamLabel "Fall-off curve"
#define kRotoFeatherFallOffCurveHint \
    "The profile of the feather of the selected shape(s). At the fraction t of the feather (0 at its outer edge, 1 " \
    "at the shape), the alpha is curve(t) to the power of the feather fall-off.\n" \
    "Projects saved by Natron 2.5 and earlier open with Natron 2.5, the feather they were made with; new shapes " \
    "(also those made by Python scripts) use Linear."
#define kRotoFeatherFallOffCurveLinear "linear", "Linear", "t."
#define kRotoFeatherFallOffCurveEaseIn "easeIn", "Ease in", "t squared: slow near the outer edge."
#define kRotoFeatherFallOffCurveEaseOut "easeOut", "Ease out", "1 - (1 - t) squared: slow near the shape."
#define kRotoFeatherFallOffCurveSmooth "smooth", "Smooth", "3 t^2 - 2 t^3: slow at both ends."
#define kRotoFeatherFallOffCurveNatron25 "natron25", "Natron 2.5", \
    "The feather of Natron 2.5 and earlier: about t^2, computed in 8 bits, with rounded corners."

#define kRotoActivatedParam "activated"
#define kRotoActivatedParamLabel "Activated"
#define kRotoActivatedHint \
    "Controls whether the selected shape(s) should be rendered or not." \
    "Note that you can animate this parameter so you can activate/deactivate the shape " \
    "throughout the time."

#define kRotoLockedHint \
    "Control whether the layer/curve is editable or locked."

#define kRotoInvertedParam "inverted"
#define kRotoInvertedParamLabel "Inverted"

#define kRotoInvertedHint \
    "Controls whether the selected shape(s) should be inverted. When inverted everything " \
    "outside the shape will be set to 1 and everything inside the shape will be set to 0, within the format of the " \
    "node (that of the Bg input, or the Output Format without a Bg input). Closed shapes only."

#define kRotoOverlayHint "Color of the display overlay for this curve. Doesn't affect output."

#define kRotoColorParam "color"
#define kRotoColorParamLabel "Color"
#define kRotoColorHint \
    "The color of the shape. This parameter is used when the output components are set to RGBA."

#define kRotoCompOperatorParam "operator"
#define kRotoCompOperatorParamLabel "Operator"
#define kRotoCompOperatorHint \
    "The operator that merges this shape (A) with what is under it (B): the Bg input and the shapes drawn before it.\n" \
    "A blending mode (e.g. multiply, plus, min, overlay) blends B with the color of the shape inside the shape only, " \
    "mixed by the alpha of the shape (with its opacity and feather): (1 - a) B + a op(B, color), with B as the A " \
    "input of the operator (minus subtracts the color from B, overlay overlays the color on B). Outside the shape, B " \
    "is unchanged. The other operators (e.g. over, screen, in, mask) merge the shape, premultiplied by its alpha, with " \
    "B as the Merge node does."

#define kRotoBrushSourceColor "sourceType"
#define kRotoBrushSourceColorLabel "Source"
#define kRotoBrushSourceColorHint "Source color used for painting the stroke when the Reveal/Clone tools are used."
#define kRotoBrushSourceColorOptionForegroundHint "The painted result at this point in the hierarchy."
#define kRotoBrushSourceColorOptionBackgroundHint "The original image unpainted connected to bg."
#define kRotoBrushSourceColorOptionBackgroundNHint "The original image unpainted connected to bg%1."

#define kRotoBrushSizeParam "brushSize"
#define kRotoBrushSizeParamLabel "Brush Size"
#define kRotoBrushSizeParamHint "This is the diameter of the brush in pixels. Shift + drag on the viewer to modify this value"

#define kRotoBrushSpacingParam "brushSpacing"
#define kRotoBrushSpacingParamLabel "Brush Spacing"
#define kRotoBrushSpacingParamHint "Spacing between stamps of the paint brush, as a fraction of the brush size: 1 for " \
    "stamps that touch, more for stamps apart."
// the reference host's default spacing: a dab every 1/20 of the brush size
#define kRotoBrushSpacingParamDefault 0.05

#define kRotoBrushHardnessParam "brushHardness"
#define kRotoBrushHardnessParamLabel "Brush Hardness"
#define kRotoBrushHardnessParamHint "Fall off of the brush effect from the center to the edge"

// The ribbon of an open shape, as the reference host's open splines (#2330)
#define kRotoOpenSplineWidthParam "openSplineWidth"
#define kRotoOpenSplineWidthParamLabel "Width"
#define kRotoOpenSplineWidthParamHint "Open shapes: the width of the ribbon drawn along the curve, from the curve to " \
    "its edge, in pixels (the ribbon is twice as wide)."
#define kRotoOpenSplineStartTypeParam "openSplineStartType"
#define kRotoOpenSplineStartTypeParamLabel "Start Type"
#define kRotoOpenSplineStartTypeParamHint "Open shapes: the end of the ribbon at the first point of the curve."
#define kRotoOpenSplineEndTypeParam "openSplineEndType"
#define kRotoOpenSplineEndTypeParamLabel "End Type"
#define kRotoOpenSplineEndTypeParamHint "Open shapes: the end of the ribbon at the last point of the curve."
#define kRotoOpenSplineEndRounded "rounded"
#define kRotoOpenSplineEndRoundedLabel "Rounded"
#define kRotoOpenSplineEndRoundedHint "A half disc around the end point, of the width of the ribbon."
#define kRotoOpenSplineEndSquare "square"
#define kRotoOpenSplineEndSquareLabel "Square"
#define kRotoOpenSplineEndSquareHint "Cut square at the end point."

#define kRotoBrushEffectParam "brushEffect"
#define kRotoBrushEffectParamLabel "Brush effect"
#define kRotoBrushEffectParamHint "The strength of the effect"

#define kRotoBrushVisiblePortionParam "strokeVisiblePortion"
#define kRotoBrushVisiblePortionParamLabel "Visible portion"
#define kRotoBrushVisiblePortionParamHint "Defines the range of the stroke that should be visible: 0 is the start of the stroke and 1 the end."

#define kRotoBrushPressureLabelParam "pressureAlters"
#define kRotoBrushPressureLabelParamLabel "Pressure alters"
#define kRotoBrushPressureLabelParamHint ""

#define kRotoBrushPressureOpacityParam "pressureOpacity"
#define kRotoBrushPressureOpacityParamLabel "Opacity"
#define kRotoBrushPressureOpacityParamHint "Alters the opacity of the paint brush proportionate to changes in pen pressure"

#define kRotoBrushPressureSizeParam "pressureSize"
#define kRotoBrushPressureSizeParamLabel "Size"
#define kRotoBrushPressureSizeParamHint "Alters the size of the paint brush proportionate to changes in pen pressure"

#define kRotoBrushPressureHardnessParam "pressureHardness"
#define kRotoBrushPressureHardnessParamLabel "Hardness"
#define kRotoBrushPressureHardnessParamHint "Alters the hardness of the paint brush proportionate to changes in pen pressure"

#define kRotoBrushBuildupParam "buildUp"
#define kRotoBrushBuildupParamLabel "Build-up"
#define kRotoBrushBuildupParamHint "When checked, the paint stroke builds up when painted over itself"

#define kRotoBrushNatron25Param "natron25Brush"
#define kRotoBrushNatron25ParamLabel "Natron 2.5 brush"
#define kRotoBrushNatron25ParamHint \
    "Paints the stroke as Natron 2.5 and earlier did: wider soft dabs computed in 8 bits, hard dabs without " \
    "antialiasing whose opacity the pressure does not alter, dabs closer together where the pressure makes them " \
    "smaller, the visible portion counted in the points evaluated along the stroke, a Blur stroke that fades to " \
    "black near the edges of the image, and a Clone or Reveal stroke that doesn't extend the edges of its source.\n" \
    "Projects saved by Natron 2.5 and earlier open with it checked, so that their strokes render as they did; new " \
    "strokes (also those made by Python scripts) have it unchecked."

// the Extend Edges parameter of the Transform node of a Clone or Reveal stroke (versions that have it)
#define kTransformParamExtendEdges "extendEdges"

#define kRotoBrushTimeOffsetParam "timeOffset"
#define kRotoBrushTimeOffsetParamLabel "Clone time offset"
#define kRotoBrushTimeOffsetParamHint "When the Clone tool is used, this determines depending on the time offset mode the source frame to " \
    "clone. When in absolute mode, this is the frame number of the source, when in relative mode, this is an offset relative to the current frame."

#define kRotoBrushTimeOffsetModeParam "timeOffsetMode"
#define kRotoBrushTimeOffsetModeParamLabel "Mode"
#define kRotoBrushTimeOffsetModeParamHint "Time offset mode: when in absolute mode, this is the frame number of the source, when in relative mode, this is an offset relative to the current frame."

#define kRotoBrushTranslateParam "cloneTranslate"
#define kRotoBrushTranslateParamLabel "Translate"
#define kRotoBrushTranslateParamHint ""

#define kRotoBrushRotateParam "cloneRotate"
#define kRotoBrushRotateParamLabel "Rotate"
#define kRotoBrushRotateParamHint ""

#define kRotoBrushScaleParam "cloneScale"
#define kRotoBrushScaleParamLabel "Scale"
#define kRotoBrushScaleParamHint ""

#define kRotoBrushScaleUniformParam "cloneUniform"
#define kRotoBrushScaleUniformParamLabel "Uniform"
#define kRotoBrushScaleUniformParamHint ""

#define kRotoBrushSkewXParam "cloneSkewx"
#define kRotoBrushSkewXParamLabel "Skew X"
#define kRotoBrushSkewXParamHint ""

#define kRotoBrushSkewYParam "cloneSkewy"
#define kRotoBrushSkewYParamLabel "Skew Y"
#define kRotoBrushSkewYParamHint ""

#define kRotoBrushSkewOrderParam "cloneSkewOrder"
#define kRotoBrushSkewOrderParamLabel "Skew Order"
#define kRotoBrushSkewOrderParamHint ""

#define kRotoBrushCenterParam "cloneCenter"
#define kRotoBrushCenterParamLabel "Center"
#define kRotoBrushCenterParamHint "The centre of the rotation, scale and skew of the clone transform. A new stroke has it at the centre of the format of the RotoPaint node: the format of its input, or the project format without an input."

#define kRotoBrushFilterParam "cloneFilter"
#define kRotoBrushFilterParamLabel "Filter"
#define kRotoBrushFilterParamHint "Filtering algorithm - some filters may produce values outside of the initial range (*) or modify the values even if there is no movement (+)."

#define kRotoBrushBlackOutsideParam "blackOutside"
#define kRotoBrushBlackOutsideParamLabel "Black Outside"
#define kRotoBrushBlackOutsideParamHint "Fill the area outside the source image with black, transparent (alpha 0) when " \
    "the output has alpha. An RGB output has no alpha, so the black area is then opaque, with no transparency to " \
    "composite over.\n" \
    "New Clone and Reveal strokes have it unchecked, and extend the edges of their source instead, when the Transform " \
    "plug-in has Extend Edges; Reset to Default checks it."

#define kRotoBrushDownscaleFilteringParam "cloneDownscaleFiltering"
#define kRotoBrushDownscaleFilteringParamLabel "Downscale Filtering"
// The hint and the options (IDs, labels, hints) of Downscale Filtering are those of the Transform plug-in
// (kParamFilterDownscale in SupportExt's ofxsFilter.h): RotoDrawableItemPrivate::describeCloneDownscaleFiltering()

#define kFilterImpulse "Impulse"
#define kFilterImpulseHint "(nearest neighbor / box) Use original values."
#define kFilterBox "Box"
#define kFilterBoxHint "Integrate the source image over the bounding box of the back-transformed pixel."
#define kFilterBilinear "Bilinear"
#define kFilterBilinearHint "(tent / triangle) Bilinear interpolation between original values."
#define kFilterCubic "Cubic"
#define kFilterCubicHint "(cubic spline) Some smoothing."
#define kFilterKeys "Keys"
#define kFilterKeysHint "(Catmull-Rom / Hermite spline) Some smoothing, plus minor sharpening (*)."
#define kFilterSimon "Simon"
#define kFilterSimonHint "Some smoothing, plus medium sharpening (*)."
#define kFilterRifman "Rifman"
#define kFilterRifmanHint "Some smoothing, plus significant sharpening (*)."
#define kFilterMitchell "Mitchell"
#define kFilterMitchellHint "Some smoothing, plus blurring to hide pixelation (*)(+)."
#define kFilterParzen "Parzen"
#define kFilterParzenHint "(cubic B-spline) Greatest smoothing of all filters (+)."
#define kFilterNotch "Notch"
#define kFilterNotchHint "Flat smoothing (which tends to hide moire' patterns) (+)."


#define kRotoDrawableItemTranslateParam "translate"
#define kRotoDrawableItemTranslateParamLabel "Translate"
#define kRotoDrawableItemTranslateParamHint ""

#define kRotoDrawableItemRotateParam "rotate"
#define kRotoDrawableItemRotateParamLabel "Rotate"
#define kRotoDrawableItemRotateParamHint ""

#define kRotoDrawableItemScaleParam "scale"
#define kRotoDrawableItemScaleParamLabel "Scale"
#define kRotoDrawableItemScaleParamHint ""

#define kRotoDrawableItemScaleUniformParam "uniform"
#define kRotoDrawableItemScaleUniformParamLabel "Uniform"
#define kRotoDrawableItemScaleUniformParamHint ""

#define kRotoDrawableItemSkewXParam "skewx"
#define kRotoDrawableItemSkewXParamLabel "Skew X"
#define kRotoDrawableItemSkewXParamHint ""

#define kRotoDrawableItemSkewYParam "skewy"
#define kRotoDrawableItemSkewYParamLabel "Skew Y"
#define kRotoDrawableItemSkewYParamHint ""

#define kRotoDrawableItemSkewOrderParam "skewOrder"
#define kRotoDrawableItemSkewOrderParamLabel "Skew Order"
#define kRotoDrawableItemSkewOrderParamHint ""

#define kRotoDrawableItemCenterParam "center"
#define kRotoDrawableItemCenterParamLabel "Center"
#define kRotoDrawableItemCenterParamHint ""

#define kRotoDrawableItemExtraMatrixParam "extraMatrix"
#define kRotoDrawableItemExtraMatrixParamLabel "Extra Matrix"
#define kRotoDrawableItemExtraMatrixParamHint "This matrix gets concatenated to the transform resulting from the parameter above."

#define kRotoDrawableItemLifeTimeParam "lifeTime"
#define kRotoDrawableItemLifeTimeParamLabel "Life Time"
#define kRotoDrawableItemLifeTimeParamHint "Controls the life-time of the shape/stroke"

#define kRotoDrawableItemLifeTimeAll "All"
#define kRotoDrawableItemLifeTimeAllHelp "All frames"

#define kRotoDrawableItemLifeTimeSingle "Single"
#define kRotoDrawableItemLifeTimeSingleHelp "Only for the specified frame"

#define kRotoDrawableItemLifeTimeFromStart "From start"
#define kRotoDrawableItemLifeTimeFromStartHelp "From the start of the sequence up to the specified frame"

#define kRotoDrawableItemLifeTimeToEnd "To end"
#define kRotoDrawableItemLifeTimeToEndHelp "From the specified frame to the end of the sequence"

#define kRotoDrawableItemLifeTimeCustom "Custom"
#define kRotoDrawableItemLifeTimeCustomHelp "Use the Activated parameter animation to control the life-time of the shape/stroke using keyframes"

enum RotoPaintItemLifeTimeTypeEnum
{
    eRotoPaintItemLifeTimeTypeAll = 0,
    eRotoPaintItemLifeTimeTypeSingle,
    eRotoPaintItemLifeTimeTypeFromStart,
    eRotoPaintItemLifeTimeTypeToEnd,
    eRotoPaintItemLifeTimeTypeCustom
};

#define kRotoDrawableItemLifeTimeFrameParam "lifeTimeFrame"
#define kRotoDrawableItemLifeTimeFrameParamLabel "Frame"
#define kRotoDrawableItemLifeTimeFrameParamHint "Use this to specify the frame when in mode Single/From start/To end"

#define kRotoResetCloneTransformParam "resetCloneTransform"
#define kRotoResetCloneTransformParamLabel "Reset Transform"
#define kRotoResetCloneTransformParamHint "Reset the clone transform to an identity"

#define kRotoResetTransformParam "resetTransform"
#define kRotoResetTransformParamLabel "Reset Transform"
#define kRotoResetTransformParamHint "Reset the transform to an identity"

#define kRotoResetCloneCenterParam "resetCloneCenter"
#define kRotoResetCloneCenterParamLabel "Reset Center"
#define kRotoResetCloneCenterParamHint "Reset the clone transform center"

#define kRotoResetCenterParam "resetTransformCenter"
#define kRotoResetCenterParamLabel "Reset Center"
#define kRotoResetCenterParamHint "Reset the transform center"

#define kRotoTransformInteractive "RotoTransformInteractive"
#define kRotoTransformInteractiveLabel "Interactive"
#define kRotoTransformInteractiveHint "When check, modifying the transform will directly render the shape in the viewer. When unchecked, modifications are applied when releasing the mouse button."

// Motion blur (#2400), in one of the two modes of the reference host (the node's Mode parameter). Per-Shape: each
// shape is rendered at several times over its own shutter, and the renders are averaged; the node's copies of these
// parameters edit the selected shapes like the others (RotoContext::selectInternal()). Global: the node's own Samples,
// Shutter, Shutter Offset and Custom Offset (kRotoGlobalMotionBlurParam...) apply to every item, and the shapes' are
// ignored: RotoPaint::render() renders the whole tree at each sample time, its background held at the frame by a
// RenderTimeHold node, and averages the renders, so that the shapes that overlap blur together.
#define kRotoMotionBlurOnParam "motionBlurOn"
#define kRotoMotionBlurOnParamLabel "Motion Blur"
#define kRotoMotionBlurOnParamHint "Whether the shape is motion blurred: rendered at several times over the shutter, " \
    "following its animation, and the renders averaged. Paint strokes, and open shapes painted with the brush (the " \
    "Natron 2.5 fall-off curve), are not motion blurred."

#define kRotoMotionBlurParam "motionBlur"
#define kRotoMotionBlurParamLabel "Samples"
#define kRotoMotionBlurParamHint "The amount of motion-blur sampling: the shape is rendered floor(20 x Samples) " \
    "times, at evenly spaced times over the shutter (20 times for 1, the default), and the renders are averaged; " \
    "below 0.05 (0 included), once at the current frame, without motion blur. Increase for a smoother blur, at the " \
    "cost of a slower render."

#define kRotoMotionBlurShutterParam "motionBlurShutter"
#define kRotoMotionBlurShutterParamLabel "Shutter"
#define kRotoMotionBlurShutterParamHint "How long the shutter stays open, in frames. 0 renders no motion blur."

#define kRotoMotionBlurShutterOffsetParam "motionBlurShutterOffset"
#define kRotoMotionBlurShutterOffsetParamLabel "Shutter Offset"
#define kRotoMotionBlurShutterOffsetParamHint "When the shutter opens, relative to the current frame f."

#define kRotoMotionBlurShutterOffsetCentered "centered"
#define kRotoMotionBlurShutterOffsetCenteredLabel "Centered"
#define kRotoMotionBlurShutterOffsetCenteredHint "The shutter is centered on the current frame, from f - shutter/2 to " \
    "f + shutter/2."
#define kRotoMotionBlurShutterOffsetStart "start"
#define kRotoMotionBlurShutterOffsetStartLabel "Start"
#define kRotoMotionBlurShutterOffsetStartHint "The shutter opens at the current frame, from f to f + shutter."
#define kRotoMotionBlurShutterOffsetEnd "end"
#define kRotoMotionBlurShutterOffsetEndLabel "End"
#define kRotoMotionBlurShutterOffsetEndHint "The shutter closes at the current frame, from f - shutter to f."
#define kRotoMotionBlurShutterOffsetCustom "custom"
#define kRotoMotionBlurShutterOffsetCustomLabel "Custom"
#define kRotoMotionBlurShutterOffsetCustomHint "The shutter opens at f + Custom Offset, until f + Custom Offset + shutter."

#define kRotoMotionBlurCustomShutterOffsetParam "motionBlurCustomShutterOffset"
#define kRotoMotionBlurCustomShutterOffsetParamLabel "Custom Offset"
#define kRotoMotionBlurCustomShutterOffsetParamHint "With the Custom shutter offset, when the shutter opens, in frames " \
    "from the current frame: -1 opens it one frame before the current frame."

#define kRotoMotionBlurModeParam "motionBlurMode"
#define kRotoMotionBlurModeParamLabel "Mode"
#define kRotoMotionBlurModeParamHint "How the shapes are motion blurred."
#define kRotoMotionBlurModePerShape "shape"
#define kRotoMotionBlurModePerShapeLabel "Per-Shape"
#define kRotoMotionBlurModePerShapeHint "Each shape is blurred with its own motion-blur parameters (Motion Blur, " \
    "Samples, Shutter, Shutter Offset), then merged: shapes that blur over the same pixels may show artifacts."
#define kRotoMotionBlurModeGlobal "global"
#define kRotoMotionBlurModeGlobalLabel "Global"
#define kRotoMotionBlurModeGlobalHint "Every shape is blurred with the Global parameters at the bottom of this tab, " \
    "and the shapes' own motion-blur parameters are ignored: the shapes are rendered over the background at each " \
    "time of the shutter, and the renders are averaged, so that shapes that overlap blur together. The background " \
    "(the Bg input) and the paint strokes are not blurred: they stay at the current frame, a clone stroke's source " \
    "at the current frame plus its time offset; a stroke that reads the shapes below it (blur, sharpen, smear, " \
    "dodge, burn, or a clone or reveal from the foreground) sees them blurred. Slower than Per-Shape, since every " \
    "shape is rendered at every time."

#define kRotoGlobalMotionBlurParam "globalMotionBlur"
#define kRotoGlobalMotionBlurParamHint "With the Global mode, the amount of motion-blur sampling: the shapes are " \
    "rendered floor(20 x Samples) times, at evenly spaced times over the shutter (20 times for 1, the " \
    "default), and the renders are averaged; below 0.05 (0 included), once at the current frame, without motion blur."
#define kRotoGlobalMotionBlurShutterParam "globalMotionBlurShutter"
#define kRotoGlobalMotionBlurShutterParamHint "With the Global mode, how long the shutter stays open, in frames. 0 " \
    "renders no motion blur."
#define kRotoGlobalMotionBlurShutterOffsetParam "globalMotionBlurShutterOffset"
#define kRotoGlobalMotionBlurShutterOffsetParamHint "With the Global mode, when the shutter opens, relative to the " \
    "current frame f."
#define kRotoGlobalMotionBlurCustomShutterOffsetParam "globalMotionBlurCustomShutterOffset"
#define kRotoGlobalMotionBlurCustomShutterOffsetParamHint "With the Global mode and the Custom shutter offset, when " \
    "the shutter opens, in frames from the current frame: -1 opens it one frame before the current frame."


NATRON_NAMESPACE_ENTER

// Whether a shape or solid stroke with the operator op blends its colour with the tree upstream through its own nodes
// (RotoDrawableItem::refreshNodesConnections()): the blending modes (Merge::isMaskable()), but plus and exclusion,
// linear in A, for which merging the premultiplied item gives the same result, also when the items share one Merge
inline bool
rotoBlendsColor(MergingFunctionEnum op)
{
    return Merge::isMaskable(op) && (op != eMergePlus) && (op != eMergeExclusion);
}

// The options of the Start Type and End Type parameters of an open shape, in the order of RotoOpenSplineEndTypeEnum
inline void
populateOpenSplineEndTypeChoices(KnobChoice* knob)
{
    std::vector<ChoiceOption> choices;
    assert(choices.size() == eRotoOpenSplineEndTypeRounded);
    choices.push_back( ChoiceOption( kRotoOpenSplineEndRounded, kRotoOpenSplineEndRoundedLabel, QCoreApplication::translate("RotoContext", kRotoOpenSplineEndRoundedHint).toStdString() ) );
    assert(choices.size() == eRotoOpenSplineEndTypeSquare);
    choices.push_back( ChoiceOption( kRotoOpenSplineEndSquare, kRotoOpenSplineEndSquareLabel, QCoreApplication::translate("RotoContext", kRotoOpenSplineEndSquareHint).toStdString() ) );
    knob->populateChoices(choices);
    knob->setDefaultValue( (int)eRotoOpenSplineEndTypeRounded );
}

// The options of the Fall-off curve parameter, in the order of RotoFeatherFallOffCurveEnum
inline void
populateFeatherFallOffCurveChoices(KnobChoice* knob)
{
    std::vector<ChoiceOption> choices;
    assert(choices.size() == eRotoFeatherFallOffCurveLinear);
    choices.push_back( ChoiceOption(kRotoFeatherFallOffCurveLinear) );
    assert(choices.size() == eRotoFeatherFallOffCurveEaseIn);
    choices.push_back( ChoiceOption(kRotoFeatherFallOffCurveEaseIn) );
    assert(choices.size() == eRotoFeatherFallOffCurveEaseOut);
    choices.push_back( ChoiceOption(kRotoFeatherFallOffCurveEaseOut) );
    assert(choices.size() == eRotoFeatherFallOffCurveSmooth);
    choices.push_back( ChoiceOption(kRotoFeatherFallOffCurveSmooth) );
    assert(choices.size() == eRotoFeatherFallOffCurveNatron25);
    choices.push_back( ChoiceOption(kRotoFeatherFallOffCurveNatron25) );
    knob->populateChoices(choices);
    knob->setDefaultValue( (int)eRotoFeatherFallOffCurveLinear );
}

// The motion-blur parameters of a shape (#2400), or their copies on the node's panel that edit the selected shapes:
// the same names, ranges and defaults (motion blur off, Samples 1, Shutter 0.5, Shutter Offset Centered, Custom Offset 0)
inline void
describeMotionBlurOn(KnobBool* knob)
{
    knob->setName(kRotoMotionBlurOnParam);
    knob->setHintToolTip( QCoreApplication::translate("RotoContext", kRotoMotionBlurOnParamHint).toStdString() );
    knob->setDefaultValue(false);
}

inline void
describeMotionBlurSamples(KnobDouble* knob)
{
    knob->setName(kRotoMotionBlurParam);
    knob->setHintToolTip( QCoreApplication::translate("RotoContext", kRotoMotionBlurParamHint).toStdString() );
    // the range of the Motion Blur of the OpenFX transforms (SupportExt's ofxsTransform3x3): at most 2000 renders
    knob->setMinimum(0.);
    knob->setMaximum(100.);
    knob->setDisplayMinimum(0.);
    knob->setDisplayMaximum(4.);
    knob->setDefaultValue(1.);
    knob->setAddNewLine(false);
}

inline void
describeMotionBlurShutter(KnobDouble* knob)
{
    knob->setName(kRotoMotionBlurShutterParam);
    knob->setHintToolTip( QCoreApplication::translate("RotoContext", kRotoMotionBlurShutterParamHint).toStdString() );
    knob->setMinimum(0.);
    knob->setDisplayMinimum(0.);
    knob->setDisplayMaximum(2.);
    knob->setDefaultValue(0.5);
}

// the options in the order of RotoMotionBlurShutterOffsetEnum
inline void
describeMotionBlurShutterOffset(KnobChoice* knob)
{
    knob->setName(kRotoMotionBlurShutterOffsetParam);
    knob->setHintToolTip( QCoreApplication::translate("RotoContext", kRotoMotionBlurShutterOffsetParamHint).toStdString() );
    std::vector<ChoiceOption> choices;
    assert(choices.size() == eRotoMotionBlurShutterOffsetCentered);
    choices.push_back( ChoiceOption( kRotoMotionBlurShutterOffsetCentered, kRotoMotionBlurShutterOffsetCenteredLabel,
                                     QCoreApplication::translate("RotoContext", kRotoMotionBlurShutterOffsetCenteredHint).toStdString() ) );
    assert(choices.size() == eRotoMotionBlurShutterOffsetStart);
    choices.push_back( ChoiceOption( kRotoMotionBlurShutterOffsetStart, kRotoMotionBlurShutterOffsetStartLabel,
                                     QCoreApplication::translate("RotoContext", kRotoMotionBlurShutterOffsetStartHint).toStdString() ) );
    assert(choices.size() == eRotoMotionBlurShutterOffsetEnd);
    choices.push_back( ChoiceOption( kRotoMotionBlurShutterOffsetEnd, kRotoMotionBlurShutterOffsetEndLabel,
                                     QCoreApplication::translate("RotoContext", kRotoMotionBlurShutterOffsetEndHint).toStdString() ) );
    assert(choices.size() == eRotoMotionBlurShutterOffsetCustom);
    choices.push_back( ChoiceOption( kRotoMotionBlurShutterOffsetCustom, kRotoMotionBlurShutterOffsetCustomLabel,
                                     QCoreApplication::translate("RotoContext", kRotoMotionBlurShutterOffsetCustomHint).toStdString() ) );
    knob->populateChoices(choices);
    knob->setDefaultValue( (int)eRotoMotionBlurShutterOffsetCentered );
    knob->setAddNewLine(false);
}

inline void
describeMotionBlurCustomShutterOffset(KnobDouble* knob)
{
    knob->setName(kRotoMotionBlurCustomShutterOffsetParam);
    knob->setHintToolTip( QCoreApplication::translate("RotoContext", kRotoMotionBlurCustomShutterOffsetParamHint).toStdString() );
    knob->setDisplayMinimum(-1.);
    knob->setDisplayMaximum(1.);
    knob->setDefaultValue(0.);
}

// The times at which a motion-blurred item is rendered at time (Bezier::getMotionBlurSampleTimes(), for a shape, and
// RotoContext::getGlobalMotionBlurSampleTimes(), for the Global mode), as the reference host renders them (measured
// black-box, #2400): the average of N renders, N = floor(20 x samples) whatever the speed and the shutter, at the
// middles of N equal parts of the shutter; with N = 0 (samples below 0.05, 0 included) or no shutter, the frame alone,
// as without motion blur (a single render at the middle of the shutter needs samples 0.05 or more)
inline std::vector<double>
rotoMotionBlurSampleTimes(double time,
                          double samples,
                          double shutter,
                          RotoMotionBlurShutterOffsetEnum offset,
                          double customOffset)
{
    if ( !(shutter > 0.) ) {
        return std::vector<double>(1, time);
    }
    double open = time;
    switch (offset) {
    case eRotoMotionBlurShutterOffsetStart:
        break;
    case eRotoMotionBlurShutterOffsetCentered:
        open = time - shutter / 2.;
        break;
    case eRotoMotionBlurShutterOffsetEnd:
        open = time - shutter;
        break;
    case eRotoMotionBlurShutterOffsetCustom:
        open = time + customOffset;
        break;
    }
    // (the small margin keeps a Samples whose product by 20 is just below an integer in floating point at that integer;
    // the bound keeps the count an int)
    const double count = std::floor(20. * samples + 1e-9);
    if ( !(count >= 1.) ) { // also NaN
        return std::vector<double>(1, time);
    }
    const int n = (int)std::min(count, 100000.);
    std::vector<double> times(n);
    for (int i = 0; i < n; ++i) {
        times[i] = open + (i + 0.5) * shutter / n;
    }

    return times;
}

struct RotoFeatherVertex
{
    double x,y;
    bool isInner;
};

struct RotoTriangleStrips
{
    std::list<Point> vertices;
};

struct RotoTriangleFans
{
    std::list<Point> vertices;
};

struct RotoTriangles
{
    std::list<Point> vertices;
};

struct BezierPrivate
{
    BezierCPs points; //< the control points of the curve
    BezierCPs featherPoints; //< the feather points, the number of feather points must equal the number of cp.

    //updated whenever the Bezier is edited, this is used to determine if a point lies inside the bezier or not
    //it has a value for each keyframe
    mutable std::map<double, bool> isClockwiseOriented;
    mutable bool isClockwiseOrientedStatic; //< used when the bezier has no keyframes
    mutable std::map<double, bool> guiIsClockwiseOriented;
    mutable bool guiIsClockwiseOrientedStatic; //< used when the bezier has no keyframes
    bool autoRecomputeOrientation; // when true, orientation will be computed automatically on editing
    bool finished; //< when finished is true, the last point of the list is connected to the first point of the list.
    bool isOpenBezier;
    mutable QMutex guiCopyMutex; //< protects mustCopyGui; a leaf
    bool mustCopyGui;

    BezierPrivate(bool isOpenBezier)
        : points()
        , featherPoints()
        , isClockwiseOriented()
        , isClockwiseOrientedStatic(false)
        , guiIsClockwiseOriented()
        , guiIsClockwiseOrientedStatic(false)
        , autoRecomputeOrientation(true)
        , finished(false)
        , isOpenBezier(isOpenBezier)
        , guiCopyMutex()
        , mustCopyGui(false)
    {
    }

    void setMustCopyGuiBezier(bool copy)
    {
        QMutexLocker k(&guiCopyMutex);

        mustCopyGui = copy;
    }

    bool hasKeyframeAtTime(bool useGuiCurves,
                           double time) const
    {
        // PRIVATE - should not lock

        if ( points.empty() ) {
            return false;
        } else {
            KeyFrame k;

            return points.front()->hasKeyFrameAtTime(useGuiCurves, time);
        }
    }

    void getKeyframeTimes(bool useGuiCurves,
                          std::set<double>* times) const
    {
        // PRIVATE - should not lock

        if ( points.empty() ) {
            return;
        }
        points.front()->getKeyframeTimes(useGuiCurves, times);
    }

    BezierCPs::const_iterator atIndex(int index) const
    {
        // PRIVATE - should not lock

        if ( ( index >= (int)points.size() ) || (index < 0) ) {
            throw std::out_of_range("RotoSpline::atIndex: non-existent control point");
        }

        BezierCPs::const_iterator it = points.begin();
        std::advance(it, index);

        return it;
    }

    BezierCPs::iterator atIndex(int index)
    {
        // PRIVATE - should not lock

        if ( ( index >= (int)points.size() ) || (index < 0) ) {
            throw std::out_of_range("RotoSpline::atIndex: non-existent control point");
        }

        BezierCPs::iterator it = points.begin();
        std::advance(it, index);

        return it;
    }

    BezierCPs::const_iterator findControlPointNearby(double x,
                                                     double y,
                                                     double acceptance,
                                                     double time,
                                                     ViewIdx view,
                                                     const Transform::Matrix3x3& transform,
                                                     int* index) const
    {
        // PRIVATE - should not lock
        int i = 0;

        for (BezierCPs::const_iterator it = points.begin(); it != points.end(); ++it, ++i) {
            Transform::Point3D p;
            p.z = 1;
            (*it)->getPositionAtTime(true, time, view, &p.x, &p.y);
            if ( !Transform::mapPoint(transform, &p) ) {
                continue; // no image, nothing to hit (#1943)
            }
            if ( ( p.x >= (x - acceptance) ) && ( p.x <= (x + acceptance) ) && ( p.y >= (y - acceptance) ) && ( p.y <= (y + acceptance) ) ) {
                *index = i;

                return it;
            }
        }

        return points.end();
    }

    BezierCPs::const_iterator findFeatherPointNearby(double x,
                                                     double y,
                                                     double acceptance,
                                                     double time,
                                                     ViewIdx view,
                                                     const Transform::Matrix3x3& transform,
                                                     int* index) const
    {
        // PRIVATE - should not lock
        int i = 0;

        for (BezierCPs::const_iterator it = featherPoints.begin(); it != featherPoints.end(); ++it, ++i) {
            Transform::Point3D p;
            p.z = 1;
            (*it)->getPositionAtTime(true, time, view, &p.x, &p.y);
            if ( !Transform::mapPoint(transform, &p) ) {
                continue; // no image, nothing to hit (#1943)
            }
            if ( ( p.x >= (x - acceptance) ) && ( p.x <= (x + acceptance) ) && ( p.y >= (y - acceptance) ) && ( p.y <= (y + acceptance) ) ) {
                *index = i;

                return it;
            }
        }

        return featherPoints.end();
    }
};

class RotoLayer;
struct RotoItemPrivate
{
    RotoContextWPtr context;
    std::string scriptName, label;
    RotoLayerWPtr parentLayer;

    ////This controls whether the item (and all its children if it is a layer)
    ////should be visible/rendered or not at any time.
    ////This is different from the "activated" knob for RotoDrawableItem's which in that
    ////case allows one to define a life-time
    bool globallyActivated;

    ////A locked item should not be modifiable by the GUI
    bool locked;

    RotoItemPrivate(const RotoContextPtr context,
                    const std::string & n,
                    const RotoLayerPtr& parent)
        : context(context)
        , scriptName(n)
        , label(n)
        , parentLayer(parent)
        , globallyActivated(true)
        , locked(false)
    {
    }
};

typedef std::list<RotoItemPtr> RotoItems;

struct RotoLayerPrivate
{
    RotoItems items;

    RotoLayerPrivate()
        : items()
    {
    }
};


///Keep this in synch with the cairo_operator_t enum !
///We are not going to create a similar enum just to represent the same thing
inline void
getCairoCompositingOperators(std::vector<std::string>* operators,
                             std::vector<std::string>* toolTips)
{
    assert(operators->size() == CAIRO_OPERATOR_CLEAR);
    operators->push_back("clear");
    toolTips->push_back("clear destination layer");

    assert(operators->size() == CAIRO_OPERATOR_SOURCE);
    operators->push_back("source");
    toolTips->push_back("replace destination layer");

    assert(operators->size() == CAIRO_OPERATOR_OVER);
    operators->push_back("over");
    toolTips->push_back("draw source layer on top of destination layer ");

    assert(operators->size() == CAIRO_OPERATOR_IN);
    operators->push_back("in");
    toolTips->push_back("draw source where there was destination content");

    assert(operators->size() == CAIRO_OPERATOR_OUT);
    operators->push_back("out");
    toolTips->push_back("draw source where there was no destination content");

    assert(operators->size() == CAIRO_OPERATOR_ATOP);
    operators->push_back("atop");
    toolTips->push_back("draw source on top of destination content and only there");

    assert(operators->size() == CAIRO_OPERATOR_DEST);
    operators->push_back("dest");
    toolTips->push_back("ignore the source");

    assert(operators->size() == CAIRO_OPERATOR_DEST_OVER);
    operators->push_back("dest-over");
    toolTips->push_back("draw destination on top of source");

    assert(operators->size() == CAIRO_OPERATOR_DEST_IN);
    operators->push_back("dest-in");
    toolTips->push_back("leave destination only where there was source content");

    assert(operators->size() == CAIRO_OPERATOR_DEST_OUT);
    operators->push_back("dest-out");
    toolTips->push_back("leave destination only where there was no source content");

    assert(operators->size() == CAIRO_OPERATOR_DEST_ATOP);
    operators->push_back("dest-atop");
    toolTips->push_back("leave destination on top of source content and only there ");

    assert(operators->size() == CAIRO_OPERATOR_XOR);
    operators->push_back("xor");
    toolTips->push_back("source and destination are shown where there is only one of them");

    assert(operators->size() == CAIRO_OPERATOR_ADD);
    operators->push_back("add");
    toolTips->push_back("source and destination layers are accumulated");

    assert(operators->size() == CAIRO_OPERATOR_SATURATE);
    operators->push_back("saturate");
    toolTips->push_back("like over, but assuming source and dest are disjoint geometries ");

    assert(operators->size() == CAIRO_OPERATOR_MULTIPLY);
    operators->push_back("multiply");
    toolTips->push_back("source and destination layers are multiplied. This causes the result to be at least as dark as the darker inputs.");

    assert(operators->size() == CAIRO_OPERATOR_SCREEN);
    operators->push_back("screen");
    toolTips->push_back("source and destination are complemented and multiplied. This causes the result to be at least as "
                        "light as the lighter inputs.");

    assert(operators->size() == CAIRO_OPERATOR_OVERLAY);
    operators->push_back("overlay");
    toolTips->push_back("multiplies or screens, depending on the lightness of the destination color. ");

    assert(operators->size() == CAIRO_OPERATOR_DARKEN);
    operators->push_back("darken");
    toolTips->push_back("replaces the destination with the source if it is darker, otherwise keeps the source");

    assert(operators->size() == CAIRO_OPERATOR_LIGHTEN);
    operators->push_back("lighten");
    toolTips->push_back("replaces the destination with the source if it is lighter, otherwise keeps the source.");

    assert(operators->size() == CAIRO_OPERATOR_COLOR_DODGE);
    operators->push_back("color-dodge");
    toolTips->push_back("brightens the destination color to reflect the source color. ");

    assert(operators->size() == CAIRO_OPERATOR_COLOR_BURN);
    operators->push_back("color-burn");
    toolTips->push_back("darkens the destination color to reflect the source color.");

    assert(operators->size() == CAIRO_OPERATOR_HARD_LIGHT);
    operators->push_back("hard-light");
    toolTips->push_back("Multiplies or screens, dependent on source color.");

    assert(operators->size() == CAIRO_OPERATOR_SOFT_LIGHT);
    operators->push_back("soft-light");
    toolTips->push_back("Darkens or lightens, dependent on source color.");

    assert(operators->size() == CAIRO_OPERATOR_DIFFERENCE);
    operators->push_back("difference");
    toolTips->push_back("Takes the difference of the source and destination color. ");

    assert(operators->size() == CAIRO_OPERATOR_EXCLUSION);
    operators->push_back("exclusion");
    toolTips->push_back("Produces an effect similar to difference, but with lower contrast. ");

    assert(operators->size() == CAIRO_OPERATOR_HSL_HUE);
    operators->push_back("HSL-hue");
    toolTips->push_back("Creates a color with the hue of the source and the saturation and luminosity of the target.");

    assert(operators->size() == CAIRO_OPERATOR_HSL_SATURATION);
    operators->push_back("HSL-saturation");
    toolTips->push_back("Creates a color with the saturation of the source and the hue and luminosity of the target."
                        " Painting with this mode onto a gray area produces no change.");

    assert(operators->size() == CAIRO_OPERATOR_HSL_COLOR);
    operators->push_back("HSL-color");
    toolTips->push_back("Creates a color with the hue and saturation of the source and the luminosity of the target."
                        " This preserves the gray levels of the target and is useful for coloring monochrome"
                        " images or tinting color images");

    assert(operators->size() == CAIRO_OPERATOR_HSL_LUMINOSITY);
    operators->push_back("HSL-luminosity");
    toolTips->push_back("Creates a color with the luminosity of the source and the hue and saturation of the target."
                        " This produces an inverse effect to HSL-color.");
} // getCompositingOperators

struct RotoDrawableItemPrivate
{
    Q_DECLARE_TR_FUNCTIONS(RotoDrawableItem)

public:
    // The option of the Clone Filter that a new stroke gets
    static constexpr const char* kCloneFilterDefault = "cubic";

    // The options of the Clone Filter of a stroke, which its Transform node gets by index: those of the Transform
    // plug-in's Filter (SupportExt's ofxsFilter.h). The RotoPaint node's Filter, which is linked to the selected
    // strokes' Filter by index, has the same ones (#2158, #2232).
    static std::vector<ChoiceOption> cloneFilterOptions()
    {
        std::vector<ChoiceOption> choices;

        choices.push_back(ChoiceOption("impulse", kFilterImpulse, tr(kFilterImpulseHint).toStdString()));
        choices.push_back(ChoiceOption("box", kFilterBox, tr(kFilterBoxHint).toStdString()));
        choices.push_back(ChoiceOption("bilinear", kFilterBilinear, tr(kFilterBilinearHint).toStdString()));
        choices.push_back(ChoiceOption("cubic", kFilterCubic, tr(kFilterCubicHint).toStdString()));
        choices.push_back(ChoiceOption("keys", kFilterKeys, tr(kFilterKeysHint).toStdString()));
        choices.push_back(ChoiceOption("simon", kFilterSimon, tr(kFilterSimonHint).toStdString()));
        choices.push_back(ChoiceOption("rifman", kFilterRifman, tr(kFilterRifmanHint).toStdString()));
        choices.push_back(ChoiceOption("mitchell", kFilterMitchell, tr(kFilterMitchellHint).toStdString()));
        choices.push_back(ChoiceOption("parzen", kFilterParzen, tr(kFilterParzenHint).toStdString()));
        choices.push_back(ChoiceOption("notch", kFilterNotch, tr(kFilterNotchHint).toStdString()));

        return choices;
    }

    // Gives knob, the Clone Downscale Filtering of a stroke or of the RotoPaint node, the hint, the options (IDs,
    // labels, hints), their display order and the default of the Downscale Filtering of the Transform plug-in of the
    // strokes (kRotoPaintTransformMajorVersion), as its descriptor has them; no options without the plug-in or the
    // parameter. The strokes and the RotoPaint node have the same options: the node's is linked to the selected
    // strokes'. A stroke passes the option to its Transform node by ID (copyCloneDownscaleFiltering()).
    static void describeCloneDownscaleFiltering(KnobChoice& knob);

public:
    /*
     * The effect node corresponds to the following given the selected tool:
     * Stroke= RotoOFX
     * Blur = BlurCImg
     * Clone = TransformOFX
     * Sharpen = SharpenCImg (an unsharp mask: the image plus half its difference with its blur, setSharpenParams())
     * Smear = hand made tool
     * Reveal = Merge(over) with A being color type and B the tree upstream
     * Dodge/Burn = Merge(color-dodge/color-burn) with A being the tree upstream and B the color type
     *
     * Each effect is followed by a merge (except for the ones that use a merge) with the user given operator
     * onto the previous tree upstream of the effectNode.
     *
     * When the operator of a shape or solid stroke is a blending mode (rotoBlendsColor()), blendNode, a Merge with
     * that operator, blends the tree upstream (A) with colorNode, a Constant of the colour of the item (B, opaque),
     * and the merge copies the result where the item is (it is masked by the item): see
     * RotoDrawableItem::refreshNodesConnections(). They are created when the item first gets a blending mode.
     *
     * When the operator is animated from blending modes to other operators (#2475), both trees are made, and the
     * merge picks one at each frame: blendMaskNode, a Merge (copy, masked by the item), copies the blend of blendNode
     * over the tree upstream where the item is, and switchNode, a Switch keyed with the operator, gives the merge
     * blendMaskNode at the frames of a blending mode, where the merge copies it, and the effect node at the others,
     * where it merges it with the operator of the frame.
     */
    NodePtr effectNode;
    NodePtr colorNode, blendNode;
    NodePtr blendMaskNode, switchNode;
    NodePtr mergeNode;
    NodePtr timeOffsetNode, frameHoldNode;
    // In the Global motion-blur mode, a paint stroke is not blurred, as in the reference host (measured black-box: a
    // moving stroke stays sharp, a clone with a time offset reads its source at the frame plus the offset, a reveal
    // reads its Bg2..Bg10 at the frame): the effect node of a stroke, but for those whose source is the items below
    // it, is read through strokeHoldNode, a RenderTimeHold that gets the render args of the frame while the tree
    // renders at the sample times (RotoPaint::render()), so the effect and its source are rendered at the frame. The
    // strokes whose source is the items below them (Blur, Sharpen, Smear, a Clone or Reveal from the foreground) read
    // those at the sample times, blurred, as in the reference host; so do Dodge and Burn, which have no effect node.
    // Made the first time the Global mode needs it (RotoDrawableItem::refreshStrokeHold()).
    NodePtr strokeHoldNode;
    double overlayColor[4]; //< the color the shape overlay should be drawn with, defaults to smooth red
    KnobDoublePtr opacity; //< opacity of the rendered shape between 0 and 1
    KnobDoublePtr feather; //< number of pixels to add to the feather distance (from the feather point), between -100 and 100
    KnobDoublePtr featherFallOff; //< the rate of fall-off for the feather, between 0 and 1,  0.5 meaning the
                                                  //alpha value is half the original value when at half distance from the feather distance
    KnobChoicePtr featherFallOffCurve; //< the profile of the feather (RotoFeatherFallOffCurveEnum)
    KnobChoicePtr lifeTime;
    KnobBoolPtr activated; //< should the curve be visible/rendered ? (animable)
    KnobIntPtr lifeTimeFrame;
#ifdef NATRON_ROTO_INVERTIBLE
    KnobBoolPtr inverted; //< invert the rendering
#endif
    KnobColorPtr color;
    KnobChoicePtr compOperator;
    KnobDoublePtr translate;
    KnobDoublePtr rotate;
    KnobDoublePtr scale;
    KnobBoolPtr scaleUniform;
    KnobDoublePtr skewX;
    KnobDoublePtr skewY;
    KnobChoicePtr skewOrder;
    KnobDoublePtr center;
    KnobDoublePtr extraMatrix;
    KnobDoublePtr brushSize;
    KnobDoublePtr brushSpacing;
    KnobDoublePtr brushHardness;
    KnobDoublePtr openSplineWidth; // the ribbon of an open shape (#2330)
    KnobChoicePtr openSplineStartType, openSplineEndType; // RotoOpenSplineEndTypeEnum
    KnobDoublePtr effectStrength;
    KnobBoolPtr pressureOpacity, pressureSize, pressureHardness, buildUp;
    KnobBoolPtr natron25Brush; //< paint the stroke as Natron 2.5 did (projects saved by Natron 2.5 and earlier)
    KnobDoublePtr visiblePortion; // [0,1] by default
    KnobDoublePtr cloneTranslate;
    KnobDoublePtr cloneRotate;
    KnobDoublePtr cloneScale;
    KnobBoolPtr cloneScaleUniform;
    KnobDoublePtr cloneSkewX;
    KnobDoublePtr cloneSkewY;
    KnobChoicePtr cloneSkewOrder;
    KnobDoublePtr cloneCenter;
    KnobChoicePtr cloneFilter;
    KnobBoolPtr cloneBlackOutside;
    KnobChoicePtr cloneDownscaleFiltering;
    KnobChoicePtr sourceColor;
    KnobIntPtr timeOffset;
    KnobChoicePtr timeOffsetMode;

    KnobBoolPtr motionBlurOn;
    KnobDoublePtr motionBlur;
    KnobDoublePtr shutter;
    KnobChoicePtr shutterOffset;
    KnobDoublePtr customOffset;
    std::list<KnobIPtr> knobs; //< list for easy access to all knobs
    // the saved expressions of the knobs, which a load restores once all the nodes exist (restoreSavedExpressions())
    std::list<std::pair<KnobIWPtr, KnobSerializationPtr> > savedExpressions;

    // Used to prevent 2 threads from writing the same image in the rotocontext: protects the masks cached by
    // RotoDrawableItem::renderMaskFromStroke() (read to look one up, written while one is rendered and stored)
    mutable QReadWriteLock cacheAccessMutex;

    RotoDrawableItemPrivate(bool isPaintingNode)
        : effectNode()
        , colorNode()
        , blendNode()
        , blendMaskNode()
        , switchNode()
        , mergeNode()
        , timeOffsetNode()
        , frameHoldNode()
        , opacity()
        , feather()
        , featherFallOff()
        , featherFallOffCurve()
        , lifeTime()
        , activated()
        , lifeTimeFrame()
#ifdef NATRON_ROTO_INVERTIBLE
        , inverted()
#endif
        , color()
        , compOperator()
        , translate()
        , rotate()
        , scale()
        , scaleUniform()
        , skewX()
        , skewY()
        , skewOrder()
        , center()
        , brushSize()
        , brushSpacing()
        , brushHardness()
        , openSplineWidth()
        , openSplineStartType()
        , openSplineEndType()
        , effectStrength()
        , pressureOpacity()
        , pressureSize()
        , pressureHardness()
        , buildUp()
        , natron25Brush()
        , visiblePortion()
        , cloneTranslate()
        , cloneRotate()
        , cloneScale()
        , cloneScaleUniform()
        , cloneSkewX()
        , cloneSkewY()
        , cloneSkewOrder()
        , cloneCenter()
        , cloneFilter()
        , cloneBlackOutside()
        , cloneDownscaleFiltering()
        , sourceColor()
        , timeOffset()
        , timeOffsetMode()
        , motionBlurOn()
        , motionBlur()
        , shutter()
        , shutterOffset()
        , customOffset()
        , knobs()
        , savedExpressions()
        , cacheAccessMutex()
    {
        opacity = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoOpacityParamLabel), 1, true);
        opacity->setHintToolTip( tr(kRotoOpacityHint) );
        opacity->setName(kRotoOpacityParam);
        opacity->populate();
        opacity->setMinimum(0.);
        opacity->setMaximum(1.);
        opacity->setDisplayMinimum(0.);
        opacity->setDisplayMaximum(1.);
        opacity->setDefaultValue(ROTO_DEFAULT_OPACITY);
        knobs.push_back(opacity);

        feather = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoFeatherParamLabel), 1, true);
        feather->setHintToolTip( tr(kRotoFeatherHint) );
        feather->setName(kRotoFeatherParam);
        feather->populate();
        feather->setDisplayMinimum(-100);
        feather->setDisplayMaximum(500);
        feather->setDefaultValue(ROTO_DEFAULT_FEATHER);
        knobs.push_back(feather);

        featherFallOff = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoFeatherFallOffParamLabel), 1, true);
        featherFallOff->setHintToolTip( tr(kRotoFeatherFallOffHint) );
        featherFallOff->setName(kRotoFeatherFallOffParam);
        featherFallOff->populate();
        featherFallOff->setMinimum(0.001);
        featherFallOff->setMaximum(5.);
        featherFallOff->setDisplayMinimum(0.2);
        featherFallOff->setDisplayMaximum(5.);
        featherFallOff->setDefaultValue(ROTO_DEFAULT_FEATHERFALLOFF);
        knobs.push_back(featherFallOff);

        featherFallOffCurve = std::make_shared<KnobChoice>((KnobHolder*)NULL, tr(kRotoFeatherFallOffCurveParamLabel), 1, true);
        featherFallOffCurve->setHintToolTip( tr(kRotoFeatherFallOffCurveHint) );
        featherFallOffCurve->setName(kRotoFeatherFallOffCurveParam);
        featherFallOffCurve->populate();
        populateFeatherFallOffCurveChoices( featherFallOffCurve.get() );
        knobs.push_back(featherFallOffCurve);


        lifeTime = std::make_shared<KnobChoice>((KnobHolder*)NULL, tr(kRotoDrawableItemLifeTimeParamLabel), 1, true);
        lifeTime->setHintToolTip( tr(kRotoDrawableItemLifeTimeParamHint) );
        lifeTime->populate();
        lifeTime->setName(kRotoDrawableItemLifeTimeParam);
        {
            std::vector<ChoiceOption> choices;
            assert(choices.size() == eRotoPaintItemLifeTimeTypeAll);
            choices.push_back(ChoiceOption(kRotoDrawableItemLifeTimeAll));
            assert(choices.size() == eRotoPaintItemLifeTimeTypeSingle);
            choices.push_back(ChoiceOption(kRotoDrawableItemLifeTimeSingle));
            assert(choices.size() == eRotoPaintItemLifeTimeTypeFromStart);
            choices.push_back(ChoiceOption(kRotoDrawableItemLifeTimeFromStart));
            assert(choices.size() == eRotoPaintItemLifeTimeTypeToEnd);
            choices.push_back(ChoiceOption(kRotoDrawableItemLifeTimeToEnd));
            assert(choices.size() == eRotoPaintItemLifeTimeTypeCustom);
            choices.push_back(ChoiceOption(kRotoDrawableItemLifeTimeCustom));
            lifeTime->populateChoices(choices);
        }
        RotoPaintItemLifeTimeTypeEnum defaultLifeTime = isPaintingNode ? eRotoPaintItemLifeTimeTypeSingle : eRotoPaintItemLifeTimeTypeAll;
        lifeTime->setDefaultValue((int)defaultLifeTime);
        knobs.push_back(lifeTime);

        lifeTimeFrame = std::make_shared<KnobInt>((KnobHolder*)NULL, tr(kRotoDrawableItemLifeTimeFrameParamLabel), 1, true);
        lifeTimeFrame->setHintToolTip( tr(kRotoDrawableItemLifeTimeFrameParamHint) );
        lifeTimeFrame->setName(kRotoDrawableItemLifeTimeFrameParam);
        lifeTimeFrame->populate();
        knobs.push_back(lifeTimeFrame);

        activated = std::make_shared<KnobBool>((KnobHolder*)NULL, tr(kRotoActivatedParamLabel), 1, true);
        activated->setHintToolTip( tr(kRotoActivatedHint) );
        activated->setName(kRotoActivatedParam);
        activated->populate();
        activated->setDefaultValue(true);
        knobs.push_back(activated);

#ifdef NATRON_ROTO_INVERTIBLE
        inverted = std::make_shared<KnobBool>( (KnobHolder*)NULL, tr(kRotoInvertedParamLabel), 1, true );
        inverted->setHintToolTip( tr(kRotoInvertedHint) );
        inverted->setName(kRotoInvertedParam);
        inverted->populate();
        inverted->setDefaultValue(false);
        knobs.push_back(inverted);
#endif

        color = std::make_shared<KnobColor>((KnobHolder*)NULL, tr(kRotoColorParamLabel), 3, true);
        color->setHintToolTip( tr(kRotoColorHint) );
        color->setName(kRotoColorParam);
        color->populate();
        color->setDefaultValue(ROTO_DEFAULT_COLOR_R, 0);
        color->setDefaultValue(ROTO_DEFAULT_COLOR_G, 1);
        color->setDefaultValue(ROTO_DEFAULT_COLOR_B, 2);
        knobs.push_back(color);

        compOperator = std::make_shared<KnobChoice>((KnobHolder*)NULL, tr(kRotoCompOperatorParamLabel), 1, true);
        compOperator->setHintToolTip( tr(kRotoCompOperatorHint) );
        compOperator->setName(kRotoCompOperatorParam);
        compOperator->populate();
        knobs.push_back(compOperator);


        translate = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoDrawableItemTranslateParamLabel), 2, true);
        translate->setName(kRotoDrawableItemTranslateParam);
        translate->setHintToolTip( tr(kRotoDrawableItemTranslateParamHint) );
        translate->populate();
        knobs.push_back(translate);

        rotate = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoDrawableItemRotateParamLabel), 1, true);
        rotate->setName(kRotoDrawableItemRotateParam);
        rotate->setHintToolTip( tr(kRotoDrawableItemRotateParamHint) );
        rotate->populate();
        knobs.push_back(rotate);

        scale = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoDrawableItemScaleParamLabel), 2, true);
        scale->setName(kRotoDrawableItemScaleParam);
        scale->setHintToolTip( tr(kRotoDrawableItemScaleParamHint) );
        scale->populate();
        scale->setDefaultValue(1, 0);
        scale->setDefaultValue(1, 1);
        knobs.push_back(scale);

        scaleUniform = std::make_shared<KnobBool>((KnobHolder*)NULL, tr(kRotoDrawableItemScaleUniformParamLabel), 1, true);
        scaleUniform->setName(kRotoDrawableItemScaleUniformParam);
        scaleUniform->setHintToolTip( tr(kRotoDrawableItemScaleUniformParamHint) );
        scaleUniform->populate();
        scaleUniform->setDefaultValue(true);
        knobs.push_back(scaleUniform);

        skewX = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoDrawableItemSkewXParamLabel), 1, true);
        skewX->setName(kRotoDrawableItemSkewXParam);
        skewX->setHintToolTip( tr(kRotoDrawableItemSkewXParamHint) );
        skewX->populate();
        knobs.push_back(skewX);

        skewY = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoDrawableItemSkewYParamLabel), 1, true);
        skewY->setName(kRotoDrawableItemSkewYParam);
        skewY->setHintToolTip( tr(kRotoDrawableItemSkewYParamHint) );
        skewY->populate();
        knobs.push_back(skewY);

        skewOrder = std::make_shared<KnobChoice>((KnobHolder*)NULL, tr(kRotoDrawableItemSkewOrderParamLabel), 1, true);
        skewOrder->setName(kRotoDrawableItemSkewOrderParam);
        skewOrder->setHintToolTip( tr(kRotoDrawableItemSkewOrderParamHint) );
        skewOrder->populate();
        knobs.push_back(skewOrder);
        {
            std::vector<ChoiceOption> choices;
            choices.push_back(ChoiceOption("XY"));
            choices.push_back(ChoiceOption("YX"));
            skewOrder->populateChoices(choices);
        }

        center = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoDrawableItemCenterParamLabel), 2, true);
        center->setName(kRotoDrawableItemCenterParam);
        center->setHintToolTip( tr(kRotoDrawableItemCenterParamHint) );
        center->populate();
        knobs.push_back(center);

        extraMatrix = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoDrawableItemExtraMatrixParamLabel), 9, true);
        extraMatrix->setName(kRotoDrawableItemExtraMatrixParam);
        extraMatrix->setHintToolTip( tr(kRotoDrawableItemExtraMatrixParamHint) );
        extraMatrix->populate();
        extraMatrix->setDefaultValue(1, 0);
        extraMatrix->setDefaultValue(1, 4);
        extraMatrix->setDefaultValue(1, 8);
        knobs.push_back(extraMatrix);

        brushSize = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoBrushSizeParamLabel), 1, true);
        brushSize->setName(kRotoBrushSizeParam);
        brushSize->setHintToolTip( tr(kRotoBrushSizeParamHint) );
        brushSize->populate();
        brushSize->setDefaultValue(25);
        brushSize->setMinimum(1);
        brushSize->setMaximum(1000);
        knobs.push_back(brushSize);

        brushSpacing = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoBrushSpacingParamLabel), 1, true);
        brushSpacing->setName(kRotoBrushSpacingParam);
        brushSpacing->setHintToolTip( tr(kRotoBrushSpacingParamHint) );
        brushSpacing->populate();
        brushSpacing->setDefaultValue(kRotoBrushSpacingParamDefault);
        brushSpacing->setMinimum(0);
        // above 1, the dabs are apart (a dotted stroke), as in the reference host: only the slider stops at 1
        brushSpacing->setDisplayMaximum(1);
        knobs.push_back(brushSpacing);

        brushHardness = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoBrushHardnessParamLabel), 1, true);
        brushHardness->setName(kRotoBrushHardnessParam);
        brushHardness->setHintToolTip( tr(kRotoBrushHardnessParamHint) );
        brushHardness->populate();
        brushHardness->setDefaultValue(0.2);
        brushHardness->setMinimum(0);
        brushHardness->setMaximum(1);
        knobs.push_back(brushHardness);

        // the defaults of the reference host for a new open spline
        openSplineWidth = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoOpenSplineWidthParamLabel), 1, true);
        openSplineWidth->setName(kRotoOpenSplineWidthParam);
        openSplineWidth->setHintToolTip( tr(kRotoOpenSplineWidthParamHint) );
        openSplineWidth->populate();
        openSplineWidth->setDefaultValue(10.);
        openSplineWidth->setMinimum(0.);
        openSplineWidth->setDisplayMaximum(100.);
        knobs.push_back(openSplineWidth);

        openSplineStartType = std::make_shared<KnobChoice>((KnobHolder*)NULL, tr(kRotoOpenSplineStartTypeParamLabel), 1, true);
        openSplineStartType->setName(kRotoOpenSplineStartTypeParam);
        openSplineStartType->setHintToolTip( tr(kRotoOpenSplineStartTypeParamHint) );
        openSplineStartType->populate();
        populateOpenSplineEndTypeChoices( openSplineStartType.get() );
        knobs.push_back(openSplineStartType);

        openSplineEndType = std::make_shared<KnobChoice>((KnobHolder*)NULL, tr(kRotoOpenSplineEndTypeParamLabel), 1, true);
        openSplineEndType->setName(kRotoOpenSplineEndTypeParam);
        openSplineEndType->setHintToolTip( tr(kRotoOpenSplineEndTypeParamHint) );
        openSplineEndType->populate();
        populateOpenSplineEndTypeChoices( openSplineEndType.get() );
        knobs.push_back(openSplineEndType);

        effectStrength = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoBrushEffectParamLabel), 1, true);
        effectStrength->setName(kRotoBrushEffectParam);
        effectStrength->setHintToolTip( tr(kRotoBrushEffectParamHint) );
        effectStrength->populate();
        effectStrength->setDefaultValue(15);
        effectStrength->setMinimum(0);
        effectStrength->setMaximum(100);
        knobs.push_back(effectStrength);

        pressureOpacity = std::make_shared<KnobBool>((KnobHolder*)NULL, tr(kRotoBrushPressureOpacityParamLabel), 1, true);
        pressureOpacity->setName(kRotoBrushPressureOpacityParam);
        pressureOpacity->setHintToolTip( tr(kRotoBrushPressureOpacityParamHint) );
        pressureOpacity->populate();
        pressureOpacity->setAnimationEnabled(false);
        pressureOpacity->setDefaultValue(true);
        knobs.push_back(pressureOpacity);

        pressureSize = std::make_shared<KnobBool>((KnobHolder*)NULL, tr(kRotoBrushPressureSizeParamLabel), 1, true);
        pressureSize->setName(kRotoBrushPressureSizeParam);
        pressureSize->populate();
        pressureSize->setHintToolTip( tr(kRotoBrushPressureSizeParamHint) );
        pressureSize->setAnimationEnabled(false);
        pressureSize->setDefaultValue(false);
        knobs.push_back(pressureSize);


        pressureHardness = std::make_shared<KnobBool>((KnobHolder*)NULL, tr(kRotoBrushPressureHardnessParamLabel), 1, true);
        pressureHardness->setName(kRotoBrushPressureHardnessParam);
        pressureHardness->populate();
        pressureHardness->setHintToolTip( tr(kRotoBrushPressureHardnessParamHint) );
        pressureHardness->setAnimationEnabled(false);
        pressureHardness->setDefaultValue(false);
        knobs.push_back(pressureHardness);

        buildUp = std::make_shared<KnobBool>((KnobHolder*)NULL, tr(kRotoBrushBuildupParamLabel), 1, true);
        buildUp->setName(kRotoBrushBuildupParam);
        buildUp->populate();
        buildUp->setHintToolTip( tr(kRotoBrushBuildupParamHint) );
        buildUp->setDefaultValue(false);
        buildUp->setAnimationEnabled(false);
        buildUp->setDefaultValue(true);
        knobs.push_back(buildUp);

        natron25Brush = std::make_shared<KnobBool>((KnobHolder*)NULL, tr(kRotoBrushNatron25ParamLabel), 1, true);
        natron25Brush->setName(kRotoBrushNatron25Param);
        natron25Brush->populate();
        natron25Brush->setHintToolTip( tr(kRotoBrushNatron25ParamHint) );
        natron25Brush->setAnimationEnabled(false);
        natron25Brush->setDefaultValue(false);
        // hidden: set when a project of Natron 2.5 or earlier loads (RotoDrawableItem::load()), saved, and settable
        // from Python; the RotoPaint node has no copy of it (#2510)
        natron25Brush->setSecretByDefault(true);
        knobs.push_back(natron25Brush);


        visiblePortion = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoBrushVisiblePortionParamLabel), 2, true);
        visiblePortion->setName(kRotoBrushVisiblePortionParam);
        visiblePortion->setHintToolTip( tr(kRotoBrushVisiblePortionParamHint) );
        visiblePortion->populate();
        visiblePortion->setDefaultValue(0, 0);
        visiblePortion->setDefaultValue(1, 1);
        std::vector<double> mins, maxs;
        mins.push_back(0);
        mins.push_back(0);
        maxs.push_back(1);
        maxs.push_back(1);
        visiblePortion->setMinimumsAndMaximums(mins, maxs);
        knobs.push_back(visiblePortion);

        cloneTranslate = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoBrushTranslateParamLabel), 2, true);
        cloneTranslate->setName(kRotoBrushTranslateParam);
        cloneTranslate->setHintToolTip( tr(kRotoBrushTranslateParamHint) );
        cloneTranslate->populate();
        knobs.push_back(cloneTranslate);

        cloneRotate = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoBrushRotateParamLabel), 1, true);
        cloneRotate->setName(kRotoBrushRotateParam);
        cloneRotate->setHintToolTip( tr(kRotoBrushRotateParamHint) );
        cloneRotate->populate();
        knobs.push_back(cloneRotate);

        cloneScale = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoBrushScaleParamLabel), 2, true);
        cloneScale->setName(kRotoBrushScaleParam);
        cloneScale->setHintToolTip( tr(kRotoBrushScaleParamHint) );
        cloneScale->populate();
        cloneScale->setDefaultValue(1, 0);
        cloneScale->setDefaultValue(1, 1);
        knobs.push_back(cloneScale);

        cloneScaleUniform = std::make_shared<KnobBool>((KnobHolder*)NULL, tr(kRotoBrushScaleUniformParamLabel), 1, true);
        cloneScaleUniform->setName(kRotoBrushScaleUniformParam);
        cloneScaleUniform->setHintToolTip( tr(kRotoBrushScaleUniformParamHint) );
        cloneScaleUniform->populate();
        cloneScaleUniform->setDefaultValue(true);
        knobs.push_back(cloneScaleUniform);

        cloneSkewX = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoBrushSkewXParamLabel), 1, true);
        cloneSkewX->setName(kRotoBrushSkewXParam);
        cloneSkewX->setHintToolTip( tr(kRotoBrushSkewXParamHint) );
        cloneSkewX->populate();
        knobs.push_back(cloneSkewX);

        cloneSkewY = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoBrushSkewYParamLabel), 1, true);
        cloneSkewY->setName(kRotoBrushSkewYParam);
        cloneSkewY->setHintToolTip( tr(kRotoBrushSkewYParamHint) );
        cloneSkewY->populate();
        knobs.push_back(cloneSkewY);

        cloneSkewOrder = std::make_shared<KnobChoice>((KnobHolder*)NULL, tr(kRotoBrushSkewOrderParamLabel), 1, true);
        cloneSkewOrder->setName(kRotoBrushSkewOrderParam);
        cloneSkewOrder->setHintToolTip( tr(kRotoBrushSkewOrderParamHint) );
        cloneSkewOrder->populate();
        knobs.push_back(cloneSkewOrder);
        {
            std::vector<ChoiceOption> choices;
            choices.push_back(ChoiceOption("XY"));
            choices.push_back(ChoiceOption("YX"));
            cloneSkewOrder->populateChoices(choices);
        }

        cloneCenter = std::make_shared<KnobDouble>((KnobHolder*)NULL, tr(kRotoBrushCenterParamLabel), 2, true);
        cloneCenter->setName(kRotoBrushCenterParam);
        cloneCenter->setHintToolTip( tr(kRotoBrushCenterParamHint) );
        cloneCenter->populate();
        knobs.push_back(cloneCenter);

        cloneFilter = std::make_shared<KnobChoice>((KnobHolder*)NULL, tr(kRotoBrushFilterParamLabel), 1, true);
        cloneFilter->setName(kRotoBrushFilterParam);
        cloneFilter->setHintToolTip( tr(kRotoBrushFilterParamHint) );
        cloneFilter->populate();
        cloneFilter->populateChoices( cloneFilterOptions() );
        cloneFilter->setDefaultValueFromID(kCloneFilterDefault);
        knobs.push_back(cloneFilter);


        cloneBlackOutside = std::make_shared<KnobBool>((KnobHolder*)NULL, tr(kRotoBrushBlackOutsideParamLabel), 1, true);
        cloneBlackOutside->setName(kRotoBrushBlackOutsideParam);
        cloneBlackOutside->setHintToolTip( tr(kRotoBrushBlackOutsideParamHint) );
        cloneBlackOutside->populate();
        cloneBlackOutside->setDefaultValue(true);
        knobs.push_back(cloneBlackOutside);

        // the options and the default of the Transform plug-in (#2211, #2315, #3030)
        cloneDownscaleFiltering = std::make_shared<KnobChoice>((KnobHolder*)NULL, tr(kRotoBrushDownscaleFilteringParamLabel), 1, true);
        cloneDownscaleFiltering->setName(kRotoBrushDownscaleFilteringParam);
        cloneDownscaleFiltering->populate();
        describeCloneDownscaleFiltering(*cloneDownscaleFiltering);
        knobs.push_back(cloneDownscaleFiltering);

        sourceColor = std::make_shared<KnobChoice>((KnobHolder*)NULL, tr(kRotoBrushSourceColorLabel), 1, true);
        sourceColor->setName(kRotoBrushSourceColor);
        sourceColor->setHintToolTip( tr(kRotoBrushSizeParamHint) );
        sourceColor->populate();
        sourceColor->setDefaultValue(1);
        {
            std::vector<ChoiceOption> choices;
            choices.push_back(ChoiceOption("foreground"));
            choices.push_back(ChoiceOption("background"));
            for (int i = 1; i < 10; ++i) {
                std::stringstream ss;
                ss << "background " << i + 1;
                choices.push_back( ChoiceOption(ss.str()) );
            }
            sourceColor->populateChoices(choices);
        }
        knobs.push_back(sourceColor);

        timeOffset = std::make_shared<KnobInt>((KnobHolder*)NULL, tr(kRotoBrushTimeOffsetParamLabel), 1, true);
        timeOffset->setName(kRotoBrushTimeOffsetParam);
        timeOffset->setHintToolTip( tr(kRotoBrushTimeOffsetParamHint) );
        timeOffset->populate();
        timeOffset->setDisplayMinimum(-100);
        timeOffset->setDisplayMaximum(100);
        knobs.push_back(timeOffset);

        timeOffsetMode = std::make_shared<KnobChoice>((KnobHolder*)NULL, tr(kRotoBrushTimeOffsetModeParamLabel), 1, true);
        timeOffsetMode->setName(kRotoBrushTimeOffsetModeParam);
        timeOffsetMode->setHintToolTip( tr(kRotoBrushTimeOffsetModeParamHint) );
        timeOffsetMode->populate();
        {
            std::vector<ChoiceOption> modes;
            modes.push_back(ChoiceOption("Relative"));
            modes.push_back(ChoiceOption("Absolute"));
            timeOffsetMode->populateChoices(modes);
        }
        knobs.push_back(timeOffsetMode);

        motionBlurOn = std::make_shared<KnobBool>( (KnobHolder*)NULL, tr(kRotoMotionBlurOnParamLabel), 1, true );
        motionBlurOn->populate();
        describeMotionBlurOn( motionBlurOn.get() );
        knobs.push_back(motionBlurOn);

        motionBlur = std::make_shared<KnobDouble>( (KnobHolder*)NULL, tr(kRotoMotionBlurParamLabel), 1, true );
        motionBlur->populate();
        describeMotionBlurSamples( motionBlur.get() );
        knobs.push_back(motionBlur);

        shutter = std::make_shared<KnobDouble>( (KnobHolder*)NULL, tr(kRotoMotionBlurShutterParamLabel), 1, true );
        shutter->populate();
        describeMotionBlurShutter( shutter.get() );
        knobs.push_back(shutter);

        shutterOffset = std::make_shared<KnobChoice>( (KnobHolder*)NULL, tr(kRotoMotionBlurShutterOffsetParamLabel), 1, true );
        shutterOffset->populate();
        describeMotionBlurShutterOffset( shutterOffset.get() );
        knobs.push_back(shutterOffset);

        customOffset = std::make_shared<KnobDouble>( (KnobHolder*)NULL, tr(kRotoMotionBlurCustomShutterOffsetParamLabel), 1, true );
        customOffset->populate();
        describeMotionBlurCustomShutterOffset( customOffset.get() );
        knobs.push_back(customOffset);

        overlayColor[0] = 0.85164;
        overlayColor[1] = 0.196936;
        overlayColor[2] = 0.196936;
        overlayColor[3] = 1.;
    }

    ~RotoDrawableItemPrivate()
    {
    }
};

struct RotoStrokeItemPrivate
{
    RotoStrokeType type;
    bool finished;
    struct StrokeCurves
    {
        CurvePtr xCurve, yCurve, pressureCurve;
    };

    /**
     * @brief A list of all storkes contained in this item. Basically each time penUp() is called it makes a new stroke
     **/
    std::vector<StrokeCurves> strokes;
    double curveT0; // timestamp of the first point in curve
    double lastTimestamp;
    RectD bbox;
    RectD wholeStrokeBboxWhilePainting;
    // protects strokeDotPatterns (held while RotoStrokeItem::renderSingleStroke() draws with cairo)
    mutable QMutex strokeDotPatternsMutex;
    std::vector<cairo_pattern_t*> strokeDotPatterns;

    RotoStrokeItemPrivate(RotoStrokeType type)
        : type(type)
        , finished(false)
        , strokes()
        , curveT0(0)
        , lastTimestamp(0)
        , bbox()
        , wholeStrokeBboxWhilePainting()
        , strokeDotPatternsMutex()
        , strokeDotPatterns()
    {
        bbox.setupInfinity();
    }
};

struct RotoContextPrivate
{
    Q_DECLARE_TR_FUNCTIONS(RotoContext)

public:
    // protects layers, selectedItems, autoKeying, rippleEdit, featherLink, age, globalMergeNodes, backgroundHoldNode,
    // lastInsertedItem and lastLockedItem (the items have their own itemMutex)
    mutable QMutex rotoContextMutex;

    /*
     * We have chosen to disable rotopainting and roto shapes from the same RotoContext because the rendering techniques are
     * very much different. The rotopainting systems requires an entire compositing tree held inside whereas the rotoshapes
     * are rendered and optimized by Cairo internally.
     */
    bool isPaintNode;
    // Whether a parameter of an item may read a parameter of another node, by an expression or a link (not the
    // selection, which links them to the node's own): the render set-up walks the items only then
    // (KnobHolder::getAllExpressionDependenciesRecursive()). Set once, never cleared, as the node's flag. MT-safe.
    std::atomic<bool> itemKnobsMayReadOtherParameters{false};
    std::list<RotoLayerPtr> layers;
    bool autoKeying;
    bool rippleEdit;
    bool featherLink;
    bool isCurrentlyLoading;
    bool loadingNatron25Items; // load() of a serialization of Natron 2.5 or earlier
    NodeWPtr node;
    U64 age;

    ///These are knobs that take the value of the selected splines info.
    ///Their value changes when selection changes.
    KnobDoubleWPtr opacity;
    KnobDoubleWPtr feather;
    KnobDoubleWPtr featherFallOff;
    KnobChoiceWPtr featherFallOffCurve;
    KnobChoiceWPtr lifeTime;
    KnobBoolWPtr activated; //<allows one to disable a shape on a specific frame range
    KnobIntWPtr lifeTimeFrame;

#ifdef NATRON_ROTO_INVERTIBLE
    KnobBoolWPtr inverted;
#endif
    KnobColorWPtr colorKnob;
    KnobDoubleWPtr brushSizeKnob;
    KnobDoubleWPtr brushSpacingKnob;
    KnobDoubleWPtr brushHardnessKnob;
    KnobDoubleWPtr brushEffectKnob;
    KnobSeparatorWPtr pressureLabelKnob;
    KnobBoolWPtr pressureOpacityKnob;
    KnobBoolWPtr pressureSizeKnob;
    KnobBoolWPtr pressureHardnessKnob;
    KnobBoolWPtr buildUpKnob;
    KnobDoubleWPtr brushVisiblePortionKnob;
    KnobDoubleWPtr cloneTranslateKnob;
    KnobDoubleWPtr cloneRotateKnob;
    KnobDoubleWPtr cloneScaleKnob;
    KnobBoolWPtr cloneUniformKnob;
    KnobDoubleWPtr cloneSkewXKnob;
    KnobDoubleWPtr cloneSkewYKnob;
    KnobChoiceWPtr cloneSkewOrderKnob;
    KnobDoubleWPtr cloneCenterKnob;
    KnobButtonWPtr resetCloneCenterKnob;
    KnobChoiceWPtr cloneFilterKnob;
    KnobBoolWPtr cloneBlackOutsideKnob;
    KnobButtonWPtr resetCloneTransformKnob;
    KnobDoubleWPtr translateKnob;
    KnobDoubleWPtr rotateKnob;
    KnobDoubleWPtr scaleKnob;
    KnobBoolWPtr scaleUniformKnob;
    KnobBoolWPtr transformInteractiveKnob;
    KnobDoubleWPtr skewXKnob;
    KnobDoubleWPtr skewYKnob;
    KnobChoiceWPtr skewOrderKnob;
    KnobDoubleWPtr centerKnob;
    KnobButtonWPtr resetCenterKnob;
    KnobDoubleWPtr extraMatrixKnob;
    KnobButtonWPtr resetTransformKnob;
    KnobChoiceWPtr sourceTypeKnob;
    KnobIntWPtr timeOffsetKnob;
    KnobChoiceWPtr timeOffsetModeKnob;

    std::list<KnobIWPtr> knobs; //< list for easy access to all knobs
    std::list<KnobIWPtr> cloneKnobs;
    std::list<KnobIWPtr> strokeKnobs;
    std::list<KnobIWPtr> shapeKnobs;
    std::list<KnobIWPtr> openSplineKnobs; // enabled when only open shapes are selected
    // the motion-blur parameters, for the closed shapes and the open shapes drawn as a ribbon: disabled when a paint
    // stroke or an open shape painted with the brush is selected
    std::list<KnobIWPtr> motionBlurKnobs;

    ///This keeps track  of the items linked to the context knobs
    std::list<RotoItemPtr> selectedItems;
    // The selected items that the properties panel edits (RotoContext::selectInternal()), not the items of a selected
    // layer. Each parameter of one follows the node's parameter of the same name, or keeps its own value, from the
    // selection or from a script (RotoContext::countItemsFollowing()). Main thread only, like the selection code.
    std::list<RotoDrawableItemWPtr> panelItems;
    // Set while the selection code itself changes the node's parameters or the links of the items' parameters to them:
    // these are not edits (see RotoContext::routeSelectedItemKnobChange() and onNodeKnobEdited()). Main thread only.
    int changingLinks = 0;
    // Set while the node restores the expressions of its parameters and of its items (RotoContext::RestoringExpressions):
    // the node's are not given to the selected items. Main thread only.
    int restoringExpressions = 0;
    // The rule of the scripts written for Natron 2.5, which selected each shape or stroke that Roto.create*() made, alone:
    // its parameters followed the node's, which took its values and keyframes and kept their expressions, which the
    // shape then rendered with. Set when a script makes a shape (RotoContext::onShapeMadeByScript()), but the script of
    // a file of Natron 2.6 or later (a Python project, a PyPlug that it exported, with its createInstanceExt()), which
    // sets the items' own parameters. natron25ScriptShape is that shape: the node's parameters take its values and
    // keyframes, and it gets their expressions; then, with no item selected, the values, keyframes and expressions set on
    // them (onNodeKnobExpressionChanged(), giveNodeKnobToNatron25ScriptShape()), copied, not linked. A layer that a
    // script makes ends the shape's turn (Natron 2.5 selected the layer, whose items didn't follow the node): the node's
    // parameters keep the expressions then set, for the next shape. The rule ends when the outermost script returns,
    // also after a nested event loop (RotoContext::onNatron25ScriptReturned(); the -t prompt: when the event loop runs),
    // when the selection changes and when the properties panel edits a parameter of the node
    // (RotoContext::endNatron25ScriptRule()), so that it reaches no edit made after the script. Main thread only.
    bool natron25ScriptRule = false;
    RotoDrawableItemWPtr natron25ScriptShape;
    // The node's parameters (and dimensions, -1: all) whose expressions a script set while no shape followed them, after
    // Roto.createLayer(), for the next shape: the end of the rule logs those that no shape got. Main thread only.
    std::list<std::pair<KnobIWPtr, int> > natron25KeptExpressions;
    // The node's parameter whose expression changed last, and a copy of its values and keyframes then: the value change
    // that follows the change of an expression (SetExpressionCommand evaluates it) is not an edit of the values, which
    // would link the selected items to it (RotoContext::onNodeKnobEdited(), onNodeKnobExpressionChanged()). Set by
    // every change of an expression of the node's parameters: SetExpressionCommand's redo and undo, Python's
    // Param.setExpression(); reset by the next edit of any of them. Main thread only.
    KnobIWPtr expressionEditKnob;
    KnobIPtr expressionEditState;
    RotoItemPtr lastInsertedItem;
    RotoItemPtr lastLockedItem;
    // protects doingNeatRender and mustDoNeatRender (doingNeatRenderCond: the neat render ended)
    mutable QMutex doingNeatRenderMutex;
    QWaitCondition doingNeatRenderCond;
    bool doingNeatRender;
    bool mustDoNeatRender;

    /*
     * A merge node (or more if there are more than 64 items) used when all items share the same compositing operator to make the rotopaint tree shallow
     */
    NodesList globalMergeNodes;

    // The RenderTimeHold node between the Bg input and the tree in the Global motion-blur mode (RotoContext::
    // refreshRotoPaintTree()): the tree is rendered at each sample time, its background at the frame. Made the first
    // time the Global mode needs it, then kept (disconnected in the Per-Shape mode). Under rotoContextMutex.
    NodePtr backgroundHoldNode;

    // The node's Mode of the motion blur and its Global parameters (persistent, not linked to the items)
    KnobChoiceWPtr motionBlurModeKnob;
    KnobDoubleWPtr globalMotionBlurKnob;
    KnobDoubleWPtr globalShutterKnob;
    KnobChoiceWPtr globalShutterOffsetKnob;
    KnobDoubleWPtr globalCustomOffsetKnob;

    RotoContextPrivate(const NodePtr& n )
        : rotoContextMutex()
        , isPaintNode(false)
        , layers()
        , autoKeying(true)
        , rippleEdit(false)
        , featherLink(true)
        , isCurrentlyLoading(false)
        , loadingNatron25Items(false)
        , node(n)
        , age(0)
        , doingNeatRender(false)
        , mustDoNeatRender(false)
        , globalMergeNodes()
        , backgroundHoldNode()
    {
        EffectInstancePtr effect = n->getEffectInstance();
        RotoPaint* isRotoNode = dynamic_cast<RotoPaint*>( effect.get() );

        if (isRotoNode) {
            isPaintNode = isRotoNode->isDefaultBehaviourPaintContext();
        } else {
            isPaintNode = false;
        }

        assert( n && n->getEffectInstance() );

        KnobPagePtr shapePage, strokePage, generalPage, clonePage, transformPage;

        generalPage = AppManager::createKnob<KnobPage>(effect.get(), tr("General"), 1, true);
        shapePage = AppManager::createKnob<KnobPage>(effect.get(), tr("Shape"), 1, true);
        strokePage = AppManager::createKnob<KnobPage>(effect.get(), tr("Stroke"), 1, true);
        clonePage = AppManager::createKnob<KnobPage>(effect.get(), tr("Clone"), 1, true);
        transformPage = AppManager::createKnob<KnobPage>(effect.get(), tr("Transform"), 1, true);

        KnobDoublePtr opacityKnob = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoOpacityParamLabel), 1, true);
        opacityKnob->setHintToolTip( tr(kRotoOpacityHint) );
        opacityKnob->setName(kRotoOpacityParam);
        opacityKnob->setMinimum(0.);
        opacityKnob->setMaximum(1.);
        opacityKnob->setDisplayMinimum(0.);
        opacityKnob->setDisplayMaximum(1.);
        opacityKnob->setDefaultValue(ROTO_DEFAULT_OPACITY);
        opacityKnob->setDefaultAllDimensionsEnabled(false);
        opacityKnob->setIsPersistent(false);
        generalPage->addKnob(opacityKnob);
        knobs.push_back(opacityKnob);
        opacity = opacityKnob;

        KnobColorPtr ck = AppManager::createKnob<KnobColor>(effect.get(), tr(kRotoColorParamLabel), 3, true);
        ck->setHintToolTip( tr(kRotoColorHint) );
        ck->setName(kRotoColorParam);
        ck->setDefaultValue(ROTO_DEFAULT_COLOR_R, 0);
        ck->setDefaultValue(ROTO_DEFAULT_COLOR_G, 1);
        ck->setDefaultValue(ROTO_DEFAULT_COLOR_B, 2);
        ck->setDefaultAllDimensionsEnabled(false);
        generalPage->addKnob(ck);
        ck->setIsPersistent(false);
        knobs.push_back(ck);
        colorKnob = ck;

        KnobChoicePtr lifeTimeKnob = AppManager::createKnob<KnobChoice>(effect.get(), tr(kRotoDrawableItemLifeTimeParamLabel), 1, true);
        lifeTimeKnob->setHintToolTip( tr(kRotoDrawableItemLifeTimeParamHint) );
        lifeTimeKnob->setName(kRotoDrawableItemLifeTimeParam);
        lifeTimeKnob->setAddNewLine(false);
        lifeTimeKnob->setIsPersistent(false);
        lifeTimeKnob->setDefaultAllDimensionsEnabled(false);
        lifeTimeKnob->setAnimationEnabled(false);
        {
            std::vector<ChoiceOption> choices;
            assert(choices.size() == eRotoPaintItemLifeTimeTypeAll);
            choices.push_back(ChoiceOption(kRotoDrawableItemLifeTimeAll, "",tr(kRotoDrawableItemLifeTimeAllHelp).toStdString() ));
            assert(choices.size() == eRotoPaintItemLifeTimeTypeSingle);
            choices.push_back(ChoiceOption(kRotoDrawableItemLifeTimeSingle, "", tr(kRotoDrawableItemLifeTimeSingleHelp).toStdString()));
            assert(choices.size() == eRotoPaintItemLifeTimeTypeFromStart);
            choices.push_back(ChoiceOption(kRotoDrawableItemLifeTimeFromStart, "", tr(kRotoDrawableItemLifeTimeFromStartHelp).toStdString()));
            assert(choices.size() == eRotoPaintItemLifeTimeTypeToEnd);
            choices.push_back(ChoiceOption(kRotoDrawableItemLifeTimeToEnd, "" ,tr(kRotoDrawableItemLifeTimeToEndHelp).toStdString()));
            assert(choices.size() == eRotoPaintItemLifeTimeTypeCustom);
            choices.push_back(ChoiceOption(kRotoDrawableItemLifeTimeCustom, "", tr(kRotoDrawableItemLifeTimeCustomHelp).toStdString()));
            lifeTimeKnob->populateChoices(choices);
        }
        RotoPaintItemLifeTimeTypeEnum defaultLifeTime = isPaintNode ? eRotoPaintItemLifeTimeTypeSingle : eRotoPaintItemLifeTimeTypeAll;
        lifeTimeKnob->setDefaultValue((int)defaultLifeTime);
        generalPage->addKnob(lifeTimeKnob);
        knobs.push_back(lifeTimeKnob);
        lifeTime = lifeTimeKnob;

        KnobIntPtr lifeTimeFrameKnob = AppManager::createKnob<KnobInt>(effect.get(), tr(kRotoDrawableItemLifeTimeFrameParamLabel), 1, true);
        lifeTimeFrameKnob->setHintToolTip( tr(kRotoDrawableItemLifeTimeFrameParamHint) );
        lifeTimeFrameKnob->setName(kRotoDrawableItemLifeTimeFrameParam);
        lifeTimeFrameKnob->setSecretByDefault(!isPaintNode);
        lifeTimeFrameKnob->setDefaultAllDimensionsEnabled(false);
        lifeTimeFrameKnob->setAddNewLine(false);
        lifeTimeFrameKnob->setAnimationEnabled(false);
        generalPage->addKnob(lifeTimeFrameKnob);
        knobs.push_back(lifeTimeFrameKnob);
        lifeTimeFrame = lifeTimeFrameKnob;

        KnobBoolPtr activatedKnob = AppManager::createKnob<KnobBool>(effect.get(), tr(kRotoActivatedParamLabel), 1, true);
        activatedKnob->setHintToolTip( tr(kRotoActivatedHint) );
        activatedKnob->setName(kRotoActivatedParam);
        activatedKnob->setAddNewLine(true);
        activatedKnob->setSecretByDefault(isPaintNode);
        activatedKnob->setDefaultValue(true);
        activatedKnob->setDefaultAllDimensionsEnabled(false);
        generalPage->addKnob(activatedKnob);
        activatedKnob->setIsPersistent(false);
        knobs.push_back(activatedKnob);
        activated = activatedKnob;

#ifdef NATRON_ROTO_INVERTIBLE
        KnobBoolPtr invertedKnob = AppManager::createKnob<KnobBool>(effect.get(), tr(kRotoInvertedParamLabel), 1, true);
        invertedKnob->setHintToolTip( tr(kRotoInvertedHint) );
        invertedKnob->setName(kRotoInvertedParam);
        invertedKnob->setDefaultValue(false);
        invertedKnob->setDefaultAllDimensionsEnabled(false);
        invertedKnob->setIsPersistent(false);
        generalPage->addKnob(invertedKnob);
        knobs.push_back(invertedKnob);
        shapeKnobs.push_back(invertedKnob); // closed shapes only (RotoDrawableItem::getInverted())
        inverted = invertedKnob;
#endif

        KnobDoublePtr featherKnob = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoFeatherParamLabel), 1, true);
        featherKnob->setHintToolTip( tr(kRotoFeatherHint) );
        featherKnob->setName(kRotoFeatherParam);
        featherKnob->setDisplayMinimum(-100);
        featherKnob->setDisplayMaximum(500);
        featherKnob->setDefaultValue(ROTO_DEFAULT_FEATHER);
        featherKnob->setDefaultAllDimensionsEnabled(false);
        featherKnob->setIsPersistent(false);
        shapePage->addKnob(featherKnob);
        knobs.push_back(featherKnob);
        shapeKnobs.push_back(featherKnob);
        feather = featherKnob;

        KnobDoublePtr featherFallOffKnob = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoFeatherFallOffParamLabel), 1, true);
        featherFallOffKnob->setHintToolTip( tr(kRotoFeatherFallOffHint) );
        featherFallOffKnob->setName(kRotoFeatherFallOffParam);
        featherFallOffKnob->setMinimum(0.001);
        featherFallOffKnob->setMaximum(5.);
        featherFallOffKnob->setDisplayMinimum(0.2);
        featherFallOffKnob->setDisplayMaximum(5.);
        featherFallOffKnob->setDefaultValue(ROTO_DEFAULT_FEATHERFALLOFF);
        featherFallOffKnob->setDefaultAllDimensionsEnabled(false);
        featherFallOffKnob->setIsPersistent(false);
        shapePage->addKnob(featherFallOffKnob);
        knobs.push_back(featherFallOffKnob);
        shapeKnobs.push_back(featherFallOffKnob);
        featherFallOff = featherFallOffKnob;

        KnobChoicePtr featherFallOffCurveKnob = AppManager::createKnob<KnobChoice>(effect.get(), tr(kRotoFeatherFallOffCurveParamLabel), 1, true);
        featherFallOffCurveKnob->setHintToolTip( tr(kRotoFeatherFallOffCurveHint) );
        featherFallOffCurveKnob->setName(kRotoFeatherFallOffCurveParam);
        populateFeatherFallOffCurveChoices( featherFallOffCurveKnob.get() );
        featherFallOffCurveKnob->setDefaultAllDimensionsEnabled(false);
        featherFallOffCurveKnob->setIsPersistent(false);
        shapePage->addKnob(featherFallOffCurveKnob);
        knobs.push_back(featherFallOffCurveKnob);
        shapeKnobs.push_back(featherFallOffCurveKnob);
        featherFallOffCurve = featherFallOffCurveKnob;

        {
            KnobChoicePtr sourceType = AppManager::createKnob<KnobChoice>(effect.get(), tr(kRotoBrushSourceColorLabel), 1, true);
            sourceType->setName(kRotoBrushSourceColor);
            sourceType->setHintToolTip( tr(kRotoBrushSourceColorHint) );
            sourceType->setDefaultValue(1);
            {
                std::vector<ChoiceOption> choices;
                choices.push_back( ChoiceOption( "foreground", "", tr(kRotoBrushSourceColorOptionForegroundHint).toStdString() ) );
                choices.push_back( ChoiceOption( "background", "", tr(kRotoBrushSourceColorOptionBackgroundHint).toStdString() ) );
                for (int i = 1; i < 10; ++i) {
                    std::stringstream ss;
                    ss << "background " << i + 1;
                    choices.push_back( ChoiceOption( ss.str(), "", tr(kRotoBrushSourceColorOptionBackgroundNHint).arg(i).toStdString() ) );
                }
                sourceType->populateChoices(choices);
            }
            sourceType->setDefaultAllDimensionsEnabled(false);
            clonePage->addKnob(sourceType);
            knobs.push_back(sourceType);
            cloneKnobs.push_back(sourceType);
            sourceTypeKnob = sourceType;

            KnobDoublePtr translate = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoBrushTranslateParamLabel), 2, true);
            translate->setName(kRotoBrushTranslateParam);
            translate->setHintToolTip( tr(kRotoBrushTranslateParamHint) );
            translate->setDefaultAllDimensionsEnabled(false);
            translate->setIncrement(10);
            clonePage->addKnob(translate);
            knobs.push_back(translate);
            cloneKnobs.push_back(translate);
            cloneTranslateKnob = translate;

            KnobDoublePtr rotate = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoBrushRotateParamLabel), 1, true);
            rotate->setName(kRotoBrushRotateParam);
            rotate->setHintToolTip( tr(kRotoBrushRotateParamHint) );
            rotate->setDefaultAllDimensionsEnabled(false);
            rotate->setDisplayMinimum(-180);
            rotate->setDisplayMaximum(180);
            clonePage->addKnob(rotate);
            knobs.push_back(rotate);
            cloneKnobs.push_back(rotate);
            cloneRotateKnob = rotate;

            KnobDoublePtr scale = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoBrushScaleParamLabel), 2, true);
            scale->setName(kRotoBrushScaleParam);
            scale->setHintToolTip( tr(kRotoBrushScaleParamHint) );
            scale->setDefaultValue(1, 0);
            scale->setDefaultValue(1, 1);
            scale->setDisplayMinimum(0.1, 0);
            scale->setDisplayMinimum(0.1, 1);
            scale->setDisplayMaximum(10, 0);
            scale->setDisplayMaximum(10, 1);
            scale->setAddNewLine(false);
            scale->setDefaultAllDimensionsEnabled(false);
            clonePage->addKnob(scale);
            cloneKnobs.push_back(scale);
            knobs.push_back(scale);
            cloneScaleKnob = scale;

            KnobBoolPtr scaleUniform = AppManager::createKnob<KnobBool>(effect.get(), tr(kRotoBrushScaleUniformParamLabel), 1, true);
            scaleUniform->setName(kRotoBrushScaleUniformParam);
            scaleUniform->setHintToolTip( tr(kRotoBrushScaleUniformParamHint) );
            scaleUniform->setDefaultValue(true);
            scaleUniform->setDefaultAllDimensionsEnabled(false);
            scaleUniform->setAnimationEnabled(false);
            clonePage->addKnob(scaleUniform);
            cloneKnobs.push_back(scaleUniform);
            knobs.push_back(scaleUniform);
            cloneUniformKnob = scaleUniform;

            KnobDoublePtr skewX = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoBrushSkewXParamLabel), 1, true);
            skewX->setName(kRotoBrushSkewXParam);
            skewX->setHintToolTip( tr(kRotoBrushSkewXParamHint) );
            skewX->setDefaultAllDimensionsEnabled(false);
            skewX->setDisplayMinimum(-1, 0);
            skewX->setDisplayMaximum(1, 0);
            cloneKnobs.push_back(skewX);
            clonePage->addKnob(skewX);
            knobs.push_back(skewX);
            cloneSkewXKnob = skewX;

            KnobDoublePtr skewY = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoBrushSkewYParamLabel), 1, true);
            skewY->setName(kRotoBrushSkewYParam);
            skewY->setHintToolTip( tr(kRotoBrushSkewYParamHint) );
            skewY->setDefaultAllDimensionsEnabled(false);
            skewY->setDisplayMinimum(-1, 0);
            skewY->setDisplayMaximum(1, 0);
            clonePage->addKnob(skewY);
            cloneKnobs.push_back(skewY);
            knobs.push_back(skewY);
            cloneSkewYKnob = skewY;

            KnobChoicePtr skewOrder = AppManager::createKnob<KnobChoice>(effect.get(), tr(kRotoBrushSkewOrderParamLabel), 1, true);
            skewOrder->setName(kRotoBrushSkewOrderParam);
            skewOrder->setHintToolTip( tr(kRotoBrushSkewOrderParamHint) );
            skewOrder->setDefaultValue(0);
            {
                std::vector<ChoiceOption> choices;
                choices.push_back(ChoiceOption("XY"));
                choices.push_back(ChoiceOption("YX"));
                skewOrder->populateChoices(choices);
            }
            skewOrder->setDefaultAllDimensionsEnabled(false);
            skewOrder->setAnimationEnabled(false);
            clonePage->addKnob(skewOrder);
            cloneKnobs.push_back(skewOrder);
            knobs.push_back(skewOrder);
            cloneSkewOrderKnob = skewOrder;

            KnobDoublePtr center = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoBrushCenterParamLabel), 2, true);
            center->setName(kRotoBrushCenterParam);
            center->setHintToolTip( tr(kRotoBrushCenterParamHint) );
            center->setDefaultAllDimensionsEnabled(false);
            center->setDefaultValuesAreNormalized(true);
            center->setAddNewLine(false);
            center->setDefaultValue(0.5, 0);
            center->setDefaultValue(0.5, 1);
            clonePage->addKnob(center);
            cloneKnobs.push_back(center);
            knobs.push_back(center);
            cloneCenterKnob = center;

            KnobButtonPtr resetCloneCenter = AppManager::createKnob<KnobButton>(effect.get(), tr(kRotoResetCloneCenterParamLabel), 1, true);
            resetCloneCenter->setName(kRotoResetCloneCenterParam);
            resetCloneCenter->setHintToolTip( tr(kRotoResetCloneCenterParamHint) );
            // disabled without a selected shape (deselectInternal()), also by default, as for the other parameters of the
            // shapes and as RotoContext::load() does: a new node (e.g. created by a Python project) is saved as a
            // loaded one, without their state (#2006)
            resetCloneCenter->setDefaultAllDimensionsEnabled(false);
            clonePage->addKnob(resetCloneCenter);
            cloneKnobs.push_back(resetCloneCenter);
            knobs.push_back(resetCloneCenter);
            resetCloneCenterKnob = resetCloneCenter;


            KnobButtonPtr resetCloneTransform = AppManager::createKnob<KnobButton>(effect.get(), tr(kRotoResetCloneTransformParamLabel), 1, true);
            resetCloneTransform->setName(kRotoResetCloneTransformParam);
            resetCloneTransform->setHintToolTip( tr(kRotoResetCloneTransformParamHint) );
            resetCloneTransform->setDefaultAllDimensionsEnabled(false);
            clonePage->addKnob(resetCloneTransform);
            cloneKnobs.push_back(resetCloneTransform);
            knobs.push_back(resetCloneTransform);
            resetCloneTransformKnob = resetCloneTransform;

            node.lock()->addTransformInteract(translate, scale, scaleUniform, rotate, skewX, skewY, skewOrder, center,
                                              KnobBoolPtr() /*invert*/,
                                              KnobBoolPtr() /*interactive*/);

            KnobChoicePtr filter = AppManager::createKnob<KnobChoice>(effect.get(), tr(kRotoBrushFilterParamLabel), 1, true);
            filter->setName(kRotoBrushFilterParam);
            filter->setHintToolTip( tr(kRotoBrushFilterParamHint) );
            // the same options as the strokes' Filter: they are linked by index (#2158, #2232)
            filter->populateChoices( RotoDrawableItemPrivate::cloneFilterOptions() );
            filter->setDefaultValueFromID(RotoDrawableItemPrivate::kCloneFilterDefault);
            filter->setDefaultAllDimensionsEnabled(false);
            filter->setAddNewLine(false);
            clonePage->addKnob(filter);
            cloneKnobs.push_back(filter);
            knobs.push_back(filter);
            cloneFilterKnob = filter;

            KnobBoolPtr blackOutside = AppManager::createKnob<KnobBool>(effect.get(), tr(kRotoBrushBlackOutsideParamLabel), 1, true);
            blackOutside->setName(kRotoBrushBlackOutsideParam);
            blackOutside->setHintToolTip( tr(kRotoBrushBlackOutsideParamHint) );
            blackOutside->setDefaultValue(true);
            blackOutside->setDefaultAllDimensionsEnabled(false);
            clonePage->addKnob(blackOutside);
            knobs.push_back(blackOutside);
            cloneKnobs.push_back(blackOutside);
            cloneBlackOutsideKnob = blackOutside;

            KnobChoicePtr downscaleFiltering = AppManager::createKnob<KnobChoice>(effect.get(), tr(kRotoBrushDownscaleFilteringParamLabel), 1, true);
            downscaleFiltering->setName(kRotoBrushDownscaleFilteringParam);
            // the same options as the strokes' Downscale Filtering, which are linked to it
            RotoDrawableItemPrivate::describeCloneDownscaleFiltering(*downscaleFiltering);
            downscaleFiltering->setDefaultAllDimensionsEnabled(false);
            clonePage->addKnob(downscaleFiltering);
            knobs.push_back(downscaleFiltering);
            cloneKnobs.push_back(downscaleFiltering);

            KnobIntPtr timeOffset = AppManager::createKnob<KnobInt>(effect.get(), tr(kRotoBrushTimeOffsetParamLabel), 1, true);
            timeOffset->setName(kRotoBrushTimeOffsetParam);
            timeOffset->setHintToolTip( tr(kRotoBrushTimeOffsetParamHint) );
            timeOffset->setDisplayMinimum(-100);
            timeOffset->setDisplayMaximum(100);
            timeOffset->setDefaultAllDimensionsEnabled(false);
            timeOffset->setIsPersistent(false);
            timeOffset->setAddNewLine(false);
            clonePage->addKnob(timeOffset);
            cloneKnobs.push_back(timeOffset);
            knobs.push_back(timeOffset);
            timeOffsetKnob = timeOffset;

            KnobChoicePtr timeOffsetMode = AppManager::createKnob<KnobChoice>(effect.get(), tr(kRotoBrushTimeOffsetModeParamLabel), 1, true);
            timeOffsetMode->setName(kRotoBrushTimeOffsetModeParam);
            timeOffsetMode->setHintToolTip( tr(kRotoBrushTimeOffsetModeParamHint) );
            {
                std::vector<ChoiceOption> modes;
                modes.push_back(ChoiceOption("Relative"));
                modes.push_back(ChoiceOption("Absolute"));
                timeOffsetMode->populateChoices(modes);
            }
            timeOffsetMode->setDefaultAllDimensionsEnabled(false);
            timeOffsetMode->setIsPersistent(false);
            clonePage->addKnob(timeOffsetMode);
            knobs.push_back(timeOffsetMode);
            cloneKnobs.push_back(timeOffsetMode);
            timeOffsetModeKnob = timeOffsetMode;

            KnobDoublePtr brushSize = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoBrushSizeParamLabel), 1, true);
            brushSize->setName(kRotoBrushSizeParam);
            brushSize->setHintToolTip( tr(kRotoBrushSizeParamHint) );
            brushSize->setDefaultValue(25);
            brushSize->setMinimum(1.);
            brushSize->setMaximum(1000);
            brushSize->setDefaultAllDimensionsEnabled(false);
            brushSize->setIsPersistent(false);
            strokePage->addKnob(brushSize);
            knobs.push_back(brushSize);
            strokeKnobs.push_back(brushSize);
            brushSizeKnob = brushSize;

            KnobDoublePtr brushSpacing = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoBrushSpacingParamLabel), 1, true);
            brushSpacing->setName(kRotoBrushSpacingParam);
            brushSpacing->setHintToolTip( tr(kRotoBrushSpacingParamHint) );
            brushSpacing->setDefaultValue(kRotoBrushSpacingParamDefault);
            brushSpacing->setMinimum(0.);
            // the knob of the selected strokes: no maximum either, as the strokes' own (above)
            brushSpacing->setDisplayMaximum(1.);
            brushSpacing->setDefaultAllDimensionsEnabled(false);
            brushSpacing->setIsPersistent(false);
            strokePage->addKnob(brushSpacing);
            knobs.push_back(brushSpacing);
            strokeKnobs.push_back(brushSpacing);
            brushSpacingKnob = brushSpacing;

            KnobDoublePtr brushHardness = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoBrushHardnessParamLabel), 1, true);
            brushHardness->setName(kRotoBrushHardnessParam);
            brushHardness->setHintToolTip( tr(kRotoBrushHardnessParamHint) );
            brushHardness->setDefaultValue(0.2);
            brushHardness->setMinimum(0.);
            brushHardness->setMaximum(1.);
            brushHardness->setDefaultAllDimensionsEnabled(false);
            brushHardness->setIsPersistent(false);
            strokePage->addKnob(brushHardness);
            knobs.push_back(brushHardness);
            strokeKnobs.push_back(brushHardness);
            brushHardnessKnob = brushHardness;

            // the ribbon of the selected open shapes (#2330)
            KnobDoublePtr openSplineWidth = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoOpenSplineWidthParamLabel), 1, true);
            openSplineWidth->setName(kRotoOpenSplineWidthParam);
            openSplineWidth->setHintToolTip( tr(kRotoOpenSplineWidthParamHint) );
            openSplineWidth->setDefaultValue(10.);
            openSplineWidth->setMinimum(0.);
            openSplineWidth->setDisplayMaximum(100.);
            openSplineWidth->setDefaultAllDimensionsEnabled(false);
            openSplineWidth->setIsPersistent(false);
            strokePage->addKnob(openSplineWidth);
            knobs.push_back(openSplineWidth);
            openSplineKnobs.push_back(openSplineWidth);

            for (int i = 0; i < 2; ++i) {
                KnobChoicePtr type = AppManager::createKnob<KnobChoice>(effect.get(), (i == 0) ? tr(kRotoOpenSplineStartTypeParamLabel) : tr(kRotoOpenSplineEndTypeParamLabel), 1, true);
                type->setName( (i == 0) ? kRotoOpenSplineStartTypeParam : kRotoOpenSplineEndTypeParam );
                type->setHintToolTip( (i == 0) ? tr(kRotoOpenSplineStartTypeParamHint) : tr(kRotoOpenSplineEndTypeParamHint) );
                populateOpenSplineEndTypeChoices( type.get() );
                type->setDefaultAllDimensionsEnabled(false);
                type->setIsPersistent(false);
                strokePage->addKnob(type);
                knobs.push_back(type);
                openSplineKnobs.push_back(type);
            }

            KnobDoublePtr effectStrength = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoBrushEffectParamLabel), 1, true);
            effectStrength->setName(kRotoBrushEffectParam);
            effectStrength->setHintToolTip( tr(kRotoBrushEffectParamHint) );
            effectStrength->setDefaultValue(15);
            effectStrength->setMinimum(0.);
            effectStrength->setMaximum(100.);
            effectStrength->setDefaultAllDimensionsEnabled(false);
            effectStrength->setIsPersistent(false);
            strokePage->addKnob(effectStrength);
            knobs.push_back(effectStrength);
            strokeKnobs.push_back(effectStrength);
            brushEffectKnob = effectStrength;

            KnobSeparatorPtr pressureLabel = AppManager::createKnob<KnobSeparator>( effect.get(), tr(kRotoBrushPressureLabelParamLabel) );
            pressureLabel->setName(kRotoBrushPressureLabelParam);
            pressureLabel->setHintToolTip( tr(kRotoBrushPressureLabelParamHint) );
            strokePage->addKnob(pressureLabel);
            knobs.push_back(pressureLabel);
            strokeKnobs.push_back(pressureLabel);
            pressureLabelKnob = pressureLabel;

            KnobBoolPtr pressureOpacity = AppManager::createKnob<KnobBool>( effect.get(), tr(kRotoBrushPressureOpacityParamLabel) );
            pressureOpacity->setName(kRotoBrushPressureOpacityParam);
            pressureOpacity->setHintToolTip( tr(kRotoBrushPressureOpacityParamHint) );
            pressureOpacity->setAnimationEnabled(false);
            pressureOpacity->setDefaultValue(true);
            pressureOpacity->setAddNewLine(false);
            pressureOpacity->setDefaultAllDimensionsEnabled(false);
            pressureOpacity->setIsPersistent(false);
            strokePage->addKnob(pressureOpacity);
            knobs.push_back(pressureOpacity);
            strokeKnobs.push_back(pressureOpacity);
            pressureOpacityKnob = pressureOpacity;

            KnobBoolPtr pressureSize = AppManager::createKnob<KnobBool>( effect.get(), tr(kRotoBrushPressureSizeParamLabel) );
            pressureSize->setName(kRotoBrushPressureSizeParam);
            pressureSize->setHintToolTip( tr(kRotoBrushPressureSizeParamHint) );
            pressureSize->setAnimationEnabled(false);
            pressureSize->setDefaultValue(false);
            pressureSize->setAddNewLine(false);
            pressureSize->setDefaultAllDimensionsEnabled(false);
            pressureSize->setIsPersistent(false);
            knobs.push_back(pressureSize);
            strokeKnobs.push_back(pressureSize);
            strokePage->addKnob(pressureSize);
            pressureSizeKnob = pressureSize;

            KnobBoolPtr pressureHardness = AppManager::createKnob<KnobBool>( effect.get(), tr(kRotoBrushPressureHardnessParamLabel) );
            pressureHardness->setName(kRotoBrushPressureHardnessParam);
            pressureHardness->setHintToolTip( tr(kRotoBrushPressureHardnessParamHint) );
            pressureHardness->setAnimationEnabled(false);
            pressureHardness->setDefaultValue(false);
            pressureHardness->setAddNewLine(true);
            pressureHardness->setDefaultAllDimensionsEnabled(false);
            pressureHardness->setIsPersistent(false);
            knobs.push_back(pressureHardness);
            strokeKnobs.push_back(pressureHardness);
            strokePage->addKnob(pressureHardness);
            pressureHardnessKnob = pressureHardness;

            KnobBoolPtr buildUp = AppManager::createKnob<KnobBool>( effect.get(), tr(kRotoBrushBuildupParamLabel) );
            buildUp->setName(kRotoBrushBuildupParam);
            buildUp->setHintToolTip( tr(kRotoBrushBuildupParamHint) );
            buildUp->setAnimationEnabled(false);
            buildUp->setDefaultValue(false);
            buildUp->setAddNewLine(true);
            buildUp->setDefaultAllDimensionsEnabled(false);
            buildUp->setIsPersistent(false);
            knobs.push_back(buildUp);
            strokeKnobs.push_back(buildUp);
            strokePage->addKnob(buildUp);
            buildUpKnob = buildUp;

            KnobDoublePtr visiblePortion = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoBrushVisiblePortionParamLabel), 2, true);
            visiblePortion->setName(kRotoBrushVisiblePortionParam);
            visiblePortion->setHintToolTip( tr(kRotoBrushVisiblePortionParamHint) );
            visiblePortion->setDefaultValue(0, 0);
            visiblePortion->setDefaultValue(1, 1);
            std::vector<double> mins, maxs;
            mins.push_back(0);
            mins.push_back(0);
            maxs.push_back(1);
            maxs.push_back(1);
            visiblePortion->setMinimumsAndMaximums(mins, maxs);
            visiblePortion->setDefaultAllDimensionsEnabled(false);
            visiblePortion->setIsPersistent(false);
            strokePage->addKnob(visiblePortion);
            visiblePortion->setDimensionName(0, "start");
            visiblePortion->setDimensionName(1, "end");
            knobs.push_back(visiblePortion);
            strokeKnobs.push_back(visiblePortion);
            brushVisiblePortionKnob = visiblePortion;
        }

        KnobDoublePtr translate = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoDrawableItemTranslateParamLabel), 2, true);
        translate->setName(kRotoDrawableItemTranslateParam);
        translate->setHintToolTip( tr(kRotoDrawableItemTranslateParamHint) );
        translate->setDefaultAllDimensionsEnabled(false);
        translate->setIncrement(10);
        transformPage->addKnob(translate);
        knobs.push_back(translate);
        translateKnob = translate;

        KnobDoublePtr rotate = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoDrawableItemRotateParamLabel), 1, true);
        rotate->setName(kRotoDrawableItemRotateParam);
        rotate->setHintToolTip( tr(kRotoDrawableItemRotateParamHint) );
        rotate->setDefaultAllDimensionsEnabled(false);
        rotate->setDisplayMinimum(-180);
        rotate->setDisplayMaximum(180);
        transformPage->addKnob(rotate);
        knobs.push_back(rotate);
        rotateKnob = rotate;

        KnobDoublePtr scale = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoDrawableItemScaleParamLabel), 2, true);
        scale->setName(kRotoDrawableItemScaleParam);
        scale->setHintToolTip( tr(kRotoDrawableItemScaleParamHint) );
        scale->setDefaultValue(1, 0);
        scale->setDefaultValue(1, 1);
        scale->setDisplayMinimum(0.1, 0);
        scale->setDisplayMinimum(0.1, 1);
        scale->setDisplayMaximum(10, 0);
        scale->setDisplayMaximum(10, 1);
        scale->setAddNewLine(false);
        scale->setDefaultAllDimensionsEnabled(false);
        transformPage->addKnob(scale);
        knobs.push_back(scale);
        scaleKnob = scale;

        KnobBoolPtr scaleUniform = AppManager::createKnob<KnobBool>(effect.get(), tr(kRotoDrawableItemScaleUniformParamLabel), 1, true);
        scaleUniform->setName(kRotoDrawableItemScaleUniformParam);
        scaleUniform->setHintToolTip( tr(kRotoDrawableItemScaleUniformParamHint) );
        scaleUniform->setDefaultValue(true);
        scaleUniform->setDefaultAllDimensionsEnabled(false);
        scaleUniform->setAnimationEnabled(false);
        transformPage->addKnob(scaleUniform);
        knobs.push_back(scaleUniform);
        scaleUniformKnob = scaleUniform;

        KnobDoublePtr skewX = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoDrawableItemSkewXParamLabel), 1, true);
        skewX->setName(kRotoDrawableItemSkewXParam);
        skewX->setHintToolTip( tr(kRotoDrawableItemSkewXParamHint) );
        skewX->setDefaultAllDimensionsEnabled(false);
        skewX->setDisplayMinimum(-1, 0);
        skewX->setDisplayMaximum(1, 0);
        transformPage->addKnob(skewX);
        knobs.push_back(skewX);
        skewXKnob = skewX;

        KnobDoublePtr skewY = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoDrawableItemSkewYParamLabel), 1, true);
        skewY->setName(kRotoDrawableItemSkewYParam);
        skewY->setHintToolTip( tr(kRotoDrawableItemSkewYParamHint) );
        skewY->setDefaultAllDimensionsEnabled(false);
        skewY->setDisplayMinimum(-1, 0);
        skewY->setDisplayMaximum(1, 0);
        transformPage->addKnob(skewY);
        knobs.push_back(skewY);
        skewYKnob = skewY;

        KnobChoicePtr skewOrder = AppManager::createKnob<KnobChoice>(effect.get(), tr(kRotoDrawableItemSkewOrderParamLabel), 1, true);
        skewOrder->setName(kRotoDrawableItemSkewOrderParam);
        skewOrder->setHintToolTip( tr(kRotoDrawableItemSkewOrderParamHint) );
        skewOrder->setDefaultValue(0);
        {
            std::vector<ChoiceOption> choices;
            choices.push_back(ChoiceOption("XY"));
            choices.push_back(ChoiceOption("YX"));
            skewOrder->populateChoices(choices);
        }
        skewOrder->setDefaultAllDimensionsEnabled(false);
        skewOrder->setAnimationEnabled(false);
        transformPage->addKnob(skewOrder);
        knobs.push_back(skewOrder);
        skewOrderKnob = skewOrder;

        KnobDoublePtr center = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoDrawableItemCenterParamLabel), 2, true);
        center->setName(kRotoDrawableItemCenterParam);
        center->setHintToolTip( tr(kRotoDrawableItemCenterParamHint) );
        center->setDefaultAllDimensionsEnabled(false);
        center->setDefaultValuesAreNormalized(true);
        center->setAddNewLine(false);
        center->setDefaultValue(0.5, 0);
        center->setDefaultValue(0.5, 1);
        transformPage->addKnob(center);
        knobs.push_back(center);
        centerKnob = center;

        KnobButtonPtr resetCenter = AppManager::createKnob<KnobButton>(effect.get(), tr(kRotoResetCenterParamLabel), 1, true);
        resetCenter->setName(kRotoResetCenterParam);
        resetCenter->setHintToolTip( tr(kRotoResetCenterParamHint) );
        resetCenter->setDefaultAllDimensionsEnabled(false);
        transformPage->addKnob(resetCenter);
        knobs.push_back(resetCenter);
        resetCenterKnob = resetCenter;

        KnobBoolPtr transformInteractive = AppManager::createKnob<KnobBool>(effect.get(), tr(kRotoTransformInteractiveLabel), 1, true);
        transformInteractive->setName(kRotoTransformInteractive);
        transformInteractive->setHintToolTip(tr(kRotoTransformInteractiveHint));
        transformInteractive->setDefaultValue(true);
        transformInteractive->setDefaultAllDimensionsEnabled(false);
        transformPage->addKnob(transformInteractive);
        knobs.push_back(transformInteractive);
        transformInteractiveKnob = transformInteractive;



        KnobDoublePtr extraMatrix = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoDrawableItemExtraMatrixParamLabel), 9, true);
        extraMatrix->setName(kRotoDrawableItemExtraMatrixParam);
        extraMatrix->setHintToolTip( tr(kRotoDrawableItemExtraMatrixParamHint) );
        extraMatrix->setDefaultAllDimensionsEnabled(false);
        // Set to identity
        extraMatrix->setDefaultValue(1, 0);
        extraMatrix->setDefaultValue(1, 4);
        extraMatrix->setDefaultValue(1, 8);
        transformPage->addKnob(extraMatrix);
        knobs.push_back(extraMatrix);
        extraMatrixKnob = extraMatrix;

        KnobButtonPtr resetTransform = AppManager::createKnob<KnobButton>(effect.get(), tr(kRotoResetTransformParamLabel), 1, true);
        resetTransform->setName(kRotoResetTransformParam);
        resetTransform->setHintToolTip( tr(kRotoResetTransformParamHint) );
        resetTransform->setDefaultAllDimensionsEnabled(false);
        transformPage->addKnob(resetTransform);
        knobs.push_back(resetTransform);
        resetTransformKnob = resetTransform;

        node.lock()->addTransformInteract(translate, scale, scaleUniform, rotate, skewX, skewY, skewOrder, center,
                                          KnobBoolPtr() /*invert*/,
                                          transformInteractive /*interactive*/);


        // the motion blur (#2400, see kRotoMotionBlurOnParam): the Mode, the copies of the parameters of the selected
        // shapes (Per-Shape), then the node's Global parameters
        KnobPagePtr mbPage = AppManager::createKnob<KnobPage>(effect.get(), tr("Motion Blur"), 1, true);

        KnobChoicePtr motionBlurMode = AppManager::createKnob<KnobChoice>(effect.get(), tr(kRotoMotionBlurModeParamLabel), 1, true);
        motionBlurMode->setName(kRotoMotionBlurModeParam);
        motionBlurMode->setHintToolTip( tr(kRotoMotionBlurModeParamHint) );
        {
            std::vector<ChoiceOption> choices;
            assert(choices.size() == eRotoMotionBlurModePerShape);
            choices.push_back( ChoiceOption( kRotoMotionBlurModePerShape, kRotoMotionBlurModePerShapeLabel,
                                             tr(kRotoMotionBlurModePerShapeHint).toStdString() ) );
            assert(choices.size() == eRotoMotionBlurModeGlobal);
            choices.push_back( ChoiceOption( kRotoMotionBlurModeGlobal, kRotoMotionBlurModeGlobalLabel,
                                             tr(kRotoMotionBlurModeGlobalHint).toStdString() ) );
            motionBlurMode->populateChoices(choices);
        }
        motionBlurMode->setDefaultValue( static_cast<int>(eRotoMotionBlurModePerShape) );
        // (an expression on it changes the sample times, but doesn't rebuild the tree, which knobChanged() does: the Bg
        // is then read without its hold until the next change of the tree)
        motionBlurMode->setAnimationEnabled(false);
        mbPage->addKnob(motionBlurMode);
        motionBlurModeKnob = motionBlurMode;

        KnobBoolPtr motionBlurOn = AppManager::createKnob<KnobBool>(effect.get(), tr(kRotoMotionBlurOnParamLabel), 1, true);
        describeMotionBlurOn( motionBlurOn.get() );
        motionBlurOn->setDefaultAllDimensionsEnabled(false);
        motionBlurOn->setIsPersistent(false);
        mbPage->addKnob(motionBlurOn);
        knobs.push_back(motionBlurOn);
        motionBlurKnobs.push_back(motionBlurOn);

        KnobDoublePtr motionBlur = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoMotionBlurParamLabel), 1, true);
        describeMotionBlurSamples( motionBlur.get() );
        motionBlur->setDefaultAllDimensionsEnabled(false);
        motionBlur->setIsPersistent(false);
        mbPage->addKnob(motionBlur);
        knobs.push_back(motionBlur);
        motionBlurKnobs.push_back(motionBlur);

        KnobDoublePtr shutter = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoMotionBlurShutterParamLabel), 1, true);
        describeMotionBlurShutter( shutter.get() );
        shutter->setDefaultAllDimensionsEnabled(false);
        shutter->setIsPersistent(false);
        mbPage->addKnob(shutter);
        knobs.push_back(shutter);
        motionBlurKnobs.push_back(shutter);

        KnobChoicePtr shutterOffset = AppManager::createKnob<KnobChoice>(effect.get(), tr(kRotoMotionBlurShutterOffsetParamLabel), 1, true);
        describeMotionBlurShutterOffset( shutterOffset.get() );
        shutterOffset->setDefaultAllDimensionsEnabled(false);
        shutterOffset->setIsPersistent(false);
        mbPage->addKnob(shutterOffset);
        knobs.push_back(shutterOffset);
        motionBlurKnobs.push_back(shutterOffset);

        KnobDoublePtr customOffset = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoMotionBlurCustomShutterOffsetParamLabel), 1, true);
        describeMotionBlurCustomShutterOffset( customOffset.get() );
        customOffset->setDefaultAllDimensionsEnabled(false);
        customOffset->setIsPersistent(false);
        mbPage->addKnob(customOffset);
        knobs.push_back(customOffset);
        motionBlurKnobs.push_back(customOffset);

        // the Global mode's, with the defaults of the shapes'; enabled in the Global mode only
        // (RotoContext::refreshMotionBlurModeKnobs())
        KnobDoublePtr globalMotionBlur = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoMotionBlurParamLabel), 1, true);
        describeMotionBlurSamples( globalMotionBlur.get() );
        globalMotionBlur->setName(kRotoGlobalMotionBlurParam);
        globalMotionBlur->setHintToolTip( tr(kRotoGlobalMotionBlurParamHint) );
        globalMotionBlur->setDefaultAllDimensionsEnabled(false);
        mbPage->addKnob(globalMotionBlur);
        globalMotionBlurKnob = globalMotionBlur;

        KnobDoublePtr globalShutter = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoMotionBlurShutterParamLabel), 1, true);
        describeMotionBlurShutter( globalShutter.get() );
        globalShutter->setName(kRotoGlobalMotionBlurShutterParam);
        globalShutter->setHintToolTip( tr(kRotoGlobalMotionBlurShutterParamHint) );
        globalShutter->setDefaultAllDimensionsEnabled(false);
        mbPage->addKnob(globalShutter);
        globalShutterKnob = globalShutter;

        KnobChoicePtr globalShutterOffset = AppManager::createKnob<KnobChoice>(effect.get(), tr(kRotoMotionBlurShutterOffsetParamLabel), 1, true);
        describeMotionBlurShutterOffset( globalShutterOffset.get() );
        globalShutterOffset->setName(kRotoGlobalMotionBlurShutterOffsetParam);
        globalShutterOffset->setHintToolTip( tr(kRotoGlobalMotionBlurShutterOffsetParamHint) );
        globalShutterOffset->setDefaultAllDimensionsEnabled(false);
        mbPage->addKnob(globalShutterOffset);
        globalShutterOffsetKnob = globalShutterOffset;

        KnobDoublePtr globalCustomOffset = AppManager::createKnob<KnobDouble>(effect.get(), tr(kRotoMotionBlurCustomShutterOffsetParamLabel), 1, true);
        describeMotionBlurCustomShutterOffset( globalCustomOffset.get() );
        globalCustomOffset->setName(kRotoGlobalMotionBlurCustomShutterOffsetParam);
        globalCustomOffset->setHintToolTip( tr(kRotoGlobalMotionBlurCustomShutterOffsetParamHint) );
        globalCustomOffset->setDefaultAllDimensionsEnabled(false);
        mbPage->addKnob(globalCustomOffset);
        globalCustomOffsetKnob = globalCustomOffset;
    }

    /**
     * @brief Call this after any change to notify the mask has changed for the cache.
     **/
    void incrementRotoAge()
    {
        ///MT-safe: only called on the main-thread
        assert( QThread::currentThread() == qApp->thread() );

        QMutexLocker l(&rotoContextMutex);
        ++age;
    }

    RotoLayerPtr
    findDeepestSelectedLayer() const
    {
        assert( !rotoContextMutex.tryLock() );

        int minLevel = -1;
        RotoLayerPtr minLayer;
        for (std::list<RotoItemPtr>::const_iterator it = selectedItems.begin();
             it != selectedItems.end(); ++it) {
            int lvl = (*it)->getHierarchyLevel();
            if (lvl > minLevel) {
                RotoLayerPtr isLayer = std::dynamic_pointer_cast<RotoLayer>(*it);
                if (isLayer) {
                    minLayer = isLayer;
                } else {
                    minLayer = (*it)->getParentLayer();
                }
                minLevel = lvl;
            }
        }

        return minLayer;
    }

    static void renderDot(cairo_t* cr,
                          std::vector<cairo_pattern_t*>* dotPatterns,
                          const Point &center,
                          double internalDotRadius,
                          double externalDotRadius,
                          double pressure,
                          bool doBuildUp,
                          const std::vector<std::pair<double, double> >& opacityStops,
                          double opacity);
    // Paints the strokes of the item (a paint stroke with the Natron 2.5 brush, an open shape with the Natron 2.5
    // fall-off curve) in cairo, as Natron 2.5 did: when the pressure alters the opacity, it scales the soft dabs only,
    // and a hard dab has the opacity of the stroke (#2510). distToNext is the distance to the next dab at the start;
    // returns it at the end. visiblePortions, if not null, replaces the Visible portion of the item for each stroke
    // (RotoStrokeItem::evaluateStroke()).
    static double renderStroke(cairo_t* cr,
                               std::vector<cairo_pattern_t*>& dotPatterns,
                               const std::list<std::list<std::pair<Point, double> > >& strokes,
                               double distToNext,
                               const RotoDrawableItem* stroke,
                               bool doBuildup,
                               double opacity,
                               double time,
                               unsigned int mipmapLevel,
                               const std::vector<std::pair<double, double> >* visiblePortions = NULL);
    // Paints the strokes of the stroke item with the reference host's brush, in floating point (#2398), into coverage
    // (bounds.width() x bounds.height() values, from the bottom row). distToNext is the distance to the next dab at the
    // start; returns it at the end. The strokes with the Natron 2.5 brush are painted by renderStroke().
    // visiblePortions, if not null, replaces the Visible portion of the item for each stroke
    // (RotoStrokeItem::evaluateStroke()).
    static double renderStrokeCoverage(const std::list<std::list<std::pair<Point, double> > >& strokes,
                                       double distToNext,
                                       const RotoDrawableItem* stroke,
                                       bool doBuildup,
                                       double opacity,
                                       double time,
                                       unsigned int mipmapLevel,
                                       const RectI& bounds,
                                       std::vector<float>* coverage,
                                       const std::vector<std::pair<double, double> >* visiblePortions = NULL);
    // Renders the closed shape bezier with the feather of Natron 2.5 into cr, as it is at sampleTime (time is the frame
    // rendered, which says whether the shape is activated)
    static void renderBezier(cairo_t* cr, const Bezier* bezier, double opacity, double time, double sampleTime, unsigned int mipmapLevel);
    // Renders the closed shape bezier with a feather computed in floating point (the fall-off curves other than Natron
    // 2.5, #2394) into coverage: its alpha before the opacity, roi.width() x roi.height() values from the bottom row,
    // averaged over sampleTimes (Bezier::getMotionBlurSampleTimes(time), #2400). cr is a context on a
    // CAIRO_FORMAT_A8 image of roi, in which the shape is filled.
    static void renderBezierCoverage(cairo_t* cr, const Bezier* bezier, double time, const std::vector<double>& sampleTimes, unsigned int mipmapLevel, const RectI& roi, std::vector<float>* coverage);
    // Renders the open shape bezier as the reference host draws an open spline (#2330), into coverage: its alpha before
    // the opacity, roi.width() x roi.height() values from the bottom row, averaged over sampleTimes (#2400). The open
    // shapes of Natron 2.5 (with its fall-off curve) are painted with the brush instead.
    static void renderOpenSplineCoverage(const Bezier* bezier, double time, const std::vector<double>& sampleTimes, unsigned int mipmapLevel, const RectI& roi, std::vector<float>* coverage);
    static void renderFeather_cairo(const std::list<RotoFeatherVertex>& vertices, double shapeColor[3],  double fallOff, cairo_pattern_t * mesh);
    static void renderInternalShape_cairo(const std::list<RotoTriangles>& triangles,
                                          const std::list<RotoTriangleFans>& fans,
                                          const std::list<RotoTriangleStrips>& strips,
                                          double shapeColor[3],  cairo_pattern_t * mesh);
    static void computeTriangles(const Bezier * bezier, double time, unsigned int mipmapLevel,  double featherDist, std::list<RotoFeatherVertex>* featherMesh, std::list<RotoTriangleFans>* internalFans, std::list<RotoTriangles>* internalTriangles,std::list<RotoTriangleStrips>* internalStrips);
    static void renderInternalShape(double time, unsigned int mipmapLevel, double shapeColor[3], double opacity, const Transform::Matrix3x3 & transform, cairo_t * cr, cairo_pattern_t * mesh, const BezierCPs &cps);
    static void bezulate(double time, const BezierCPs& cps, std::list<BezierCPs>* patches);
    static void applyAndDestroyMask(cairo_t* cr, cairo_pattern_t* mesh);
};

NATRON_NAMESPACE_EXIT

#endif // ROTOCONTEXTPRIVATE_H
