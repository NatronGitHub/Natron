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

#ifndef Engine_Bezier_h
#define Engine_Bezier_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <set>
#include <string>
#include <utility>
#include <vector>

// clang-format off
CLANG_DIAG_OFF(deprecated-declarations)
#include <QObject>
CLANG_DIAG_ON(deprecated-declarations)
// clang-format on

#include "Global/GlobalDefines.h"

#include "Engine/RotoDrawableItem.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"


#define ROTO_BEZIER_EVAL_ITERATIVE

NATRON_NAMESPACE_ENTER


/**
 * @class A base class for all items made by the roto context
 **/


/**
 * @class This class represents a bezier curve.
 * Note that the bezier also supports feather points.
 * This class is MT-safe
 *
 * The curve supports animation, and by default once the first control point is added the curve
 * has at least a minimum of 1 keyframe.
 **/

struct ParametricPoint
{
    double x,y,t;
};

struct BezierPrivate;
class Bezier
    : public RotoDrawableItem
{
GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
GCC_DIAG_SUGGEST_OVERRIDE_ON

public:

    Bezier(const RotoContextPtr& context,
           const std::string & name,
           const RotoLayerPtr& parent,
           bool isOpenBezier);

    virtual ~Bezier();

    static
    double bezierEval(double p0,
                      double p1,
                      double p2,
                      double p3,
                      double t);
    static void bezierFullPoint(const Point & p0,
                                const Point & p1,
                                const Point & p2,
                                const Point & p3,
                                double t,
                                Point *p0p1,
                                Point *p1p2,
                                Point *p2p3,
                                Point *p0p1_p1p2,
                                Point *p1p2_p2p3,
                                Point *dest);
    static void bezierPoint(const Point & p0,
                            const Point & p1,
                            const Point & p2,
                            const Point & p3,
                            double t,
                            Point *dest);
    static void bezierPointBboxUpdate(const Point & p0,
                                      const Point & p1,
                                      const Point & p2,
                                      const Point & p3,
                                      RectD *bbox);

    /**
     * @brief The distance (in pixels) from a render window within which the control points of a segment must be for
     * the segment to be sampled as usual (a fixed number of points, or one per 4 pixels of its control polygon). It
     * keeps cairo's fixed-point coordinates (24.8 bits) and the point counts in range.
     **/
    static const double kSamplingSafeMargin;

    /**
     * @brief Whether the segment with control points shape (and the matching segment of its feather, if feather is
     * not null) is near window: all its control points are within kSamplingSafeMargin of it. A segment that is not
     * near the render window is sampled by sampleSegmentInWindow().
     * @param window The render window in pixels, expanded by what the rendering adds around the curve (the feather
     * distance, the brush radius) and an antialiasing margin.
     **/
    static bool segmentIsNearWindow(const Point (&shape)[4],
                                    const Point (*feather)[4],
                                    const RectD& window);

    /**
     * @brief The parameters at which to sample a segment that is not near window (segmentIsNearWindow()) and the
     * matching segment of its feather, if feather is not null (their samples pair up), increasing from 0 to 1:
     * adaptive subdivision (de Casteljau) with convex-hull culling. A piece of the segment whose control points, the
     * shape's and the feather's together, are all on one side of window is replaced by its chord: the piece, the area
     * between it and its chord, and the feather between the two pieces are outside window, so the fill and the
     * feather of every pixel inside it are unchanged. The other pieces are halved until their control points are
     * within the size of window around it, then sampled with pointsPerPixel points per pixel of the length of their
     * control polygon. The work is bounded: only the pieces that meet window are halved, at most 52 times.
     * The samples near window are as precise as the control points allow: with control points at a distance D, a
     * point of the curve is placed within about D times the precision of a double (1e-16), e.g. 0.1 pixel for control
     * points at 4e14 pixels (a z of 1e-12 under a perspective transform).
     **/
    static void sampleSegmentInWindow(const Point (&shape)[4],
                                      const Point (*feather)[4],
                                      double pointsPerPixel,
                                      const RectD& window,
                                      std::vector<double>* parameters);

    /**
     * @brief The Visible portion [start, end] of a curve sampled for a render window, as the fractions of its samples
     * points that cut it where its samples without a window, freePoints, cut it: by length along the curve, or by
     * count of samples if byCount (the Natron 2.5 brush keeps the samples from floor(n start) to ceil(n end) - 1). Each
     * sample has a key, the index of its segment plus its parameter there, which doesn't decrease along the curve.
     * The segments far from the window (sampleSegmentInWindow()) have fewer samples there, and shorter chords, than
     * without a window, and differently for each window: the cut would move from a render tile to the next. The
     * samples of the segments near the window are the same with or without it, and so is a cut among them. Returns
     * second <= first if nothing is kept.
     **/
    static std::pair<double, double> visiblePortionInWindow(const std::vector<Point>& freePoints,
                                                            const std::vector<double>& freeKeys,
                                                            const std::vector<Point>& points,
                                                            const std::vector<double>& keys,
                                                            double start,
                                                            double end,
                                                            bool byCount);

    bool isOpenBezier() const;

    /**
     * @brief Used to differentiate real shapes with feather of paint strokes which does not have a feather
     **/
    virtual bool useFeatherPoints() const { return true; }


    virtual void clone(const RotoItem* other) OVERRIDE;


    void clearAllPoints();

    /**
     * @brief Adds a new control point to the curve. A feather point will be added, at the same position.
     * If auto keying is enabled and this is the first point and there's no keyframe a new keyframe will be set at the current time.
     *
     * This function can only be called when the curved is not yet "finished". Once setCurveFinished has
     * been called you can no longer call this function either. The only way to make it finished again
     * is to call setCurveFinished. You can then add points normally with addControlPointAfterIndex
     * This function is used to build-up the curve as opposed to addControlPointAfterIndex which is there to
     * edit an already fully shaped spline.
     **/
    BezierCPPtr addControlPoint(double x, double y, double time);

    /**
     * @brief Adds a new control point to the curve after the control point at the given index.
     * A feather point will be added, at the same position.
     * If auto keying is enabled, and there's no keyframe a new keyframe will be set at the current time.
     *
     * If index is -1 then the point will be added as the first point of the curve.
     * If index is invalid an invalid argument exception will be thrown.
     **/
    BezierCPPtr addControlPointAfterIndex(int index, double t);

    /**
     * @brief Returns the number of control points of the bezier
     **/
    int getControlPointsCount() const;

    /**
     * @brief Given the (x,y) coordinates of a point, this function returns whether a point lies on
     * the cubic bezier curve of the feather points or of the control points or not.
     * @returns The index of the starting control point (P0) of the bezier segment on which the given
     * point lies. If the point doesn't belong to any bezier segment of this curve then it will return -1.
     **/
    int isPointOnCurve(double x, double y, double acceptance, double *t, bool* feather) const;

    /**
     * @brief Set whether the curve is finished or not. A finished curve will have an arc between the first
     * and the last control point.
     **/
    void setCurveFinished(bool finished);
    bool isCurveFinished() const;


    /**
     * @brief Removes the control point at the given index if any. The feather point will also be removed , at the same position.
     * If auto keying is enabled, and there's no keyframe a new keyframe will be set at the current time.
     **/
    void removeControlPointByIndex(int index);

    /**
     * @brief Move the control point at the given index by the given dx and dy.
     * If feather link is enabled, the feather point will also be moved by the same deltas.
     * If  there's no keyframe at the current time, a new keyframe will be added.
     * This function asserts that  auto-keying is  enabled.
     * If ripple edit is enabled, the point will be moved at the same location at all keyframes.
     **/
    void movePointByIndex(int index, double time, double dx, double dy);

    /**
     * @brief Set the control point at the given index to x,y.
     * If feather link is enabled, the feather point will also be moved by the same deltas.
     * If  there's no keyframe at the current time, a new keyframe will be added.
     * This function asserts that  auto-keying is  enabled.
     * If ripple edit is enabled, the point will be moved at the same location at all keyframes.
     **/
    void setPointByIndex(int index, double time, double x, double y);

    /**
     * @brief Moves the feather point at the given index if any by the given dx and dy.
     * If auto keying is enabled and there's no keyframe at the current time, a new keyframe will be added.
     * If ripple edit is enabled, the point will be moved at the same location at all keyframes.
     **/
    void moveFeatherByIndex(int index, double time, double dx, double dy);

private:

    void movePointByIndexInternal(bool useGuiCurve, int index, double time, double dx, double dy, bool onlyFeather);
    void setPointByIndexInternal(bool useGuiCurve, int index, double time, double dx, double dy);

public:


    /**
     * @brief Moves the left bezier point of the control point at the given index by the given deltas
     * and at the given time.
     * If auto keying is enabled and there's no keyframe at the current time, a new keyframe will be added.
     * If ripple edit is enabled, the point will be moved at the same location at all keyframes.
     **/
    void moveLeftBezierPoint(int index, double time, double dx, double dy);

    /**
     * @brief Moves the right bezier point of the control point at the given index by the given deltas
     * and at the given time.
     * If auto keying is enabled and there's no keyframe at the current time, a new keyframe will be added.
     * If ripple edit is enabled, the point will be moved at the same location at all keyframes.
     **/
    void moveRightBezierPoint(int index, double time, double dx, double dy);

private:

    void moveBezierPointInternal(BezierCP* cpParam,
                                 BezierCP* fpParam,
                                 int index,
                                 double time,
                                 double lx, double ly, double rx, double ry,
                                 double flx, double fly, double frx, double fry,
                                 bool isLeft,
                                 bool moveBoth,
                                 bool breakTangents,
                                 bool onlyFeather);

public:


    /**
     * @brief Transforms the given point at the given time by the given matrix, where the viewer shows it: after the
     * transform of the shape (see getTransformAtTime()), as the box of the selected points does (#178).
     **/
    void transformPoint(const BezierCPPtr & point, double time, Transform::Matrix3x3* matrix);

    /**
     * @brief Provided for convenience. It set the left bezier point of the control point at the given index to
     * the position given by (x,y) at the given time.
     * If auto keying is enabled and there's no keyframe at the current time, a new keyframe will be added.
     * If ripple edit is enabled, the point will be moved at the same location at all keyframes.
     * This function will also set the point of the feather point at the given x,y.
     **/
    void setLeftBezierPoint(int index, double time, double x, double y);

    /**
     * @brief Provided for convenience. It set the right bezier point of the control point at the given index to
     * the position given by (x,y) at the given time.
     * If auto keying is enabled and there's no keyframe at the current time, a new keyframe will be added.
     * If ripple edit is enabled, the point will be moved at the same location at all keyframes.
     * This function will also set the point of the feather point at the given x,y.
     **/
    void setRightBezierPoint(int index, double time, double x, double y);


    /**
     * @brief This function is a combinaison of setPosition + setLeftBezierPoint / setRightBeziePoint
     **/
    void setPointAtIndex(bool feather, int index, double time, double x, double y, double lx, double ly, double rx, double ry);

    /**
     * @brief Whether the tangents of the control point (or of the feather point) at index are broken: not realigned
     * with the point when they are read (BezierCP::getLeftBezierPointAtTime()). This state is not animated.
     * Throws std::invalid_argument if index is out of range.
     **/
    void setPointBroken(bool feather, int index, bool broken);
    bool isPointBroken(bool feather, int index) const;

    /**
     * @brief The ribbon of an open shape at the control point at index (#2330): its width, a multiplier of the
     * shape's Width (1 by default), and its feather, in pixels beyond the edge of the ribbon (0 by default). Both are
     * interpolated along the curve between the points. Not animated.
     * Throws std::invalid_argument if index is out of range, or if the value is negative or not finite. A point
     * inserted by addControlPointAfterIndex() gets the values interpolated at its place.
     **/
    void setPointOpenSplineWidth(int index, double multiplier);
    double getPointOpenSplineWidth(int index) const;
    void setPointOpenSplineFeather(int index, double feather);
    double getPointOpenSplineFeather(int index) const;
    // The width multipliers and feathers of all the control points, in order (for the render threads)
    void getOpenSplinePoints(std::vector<std::pair<double, double> >* widthAndFeather) const;

private:

    void setPointAtIndexInternal(bool setLeft, bool setRight, bool setPoint, bool feather, bool featherAndCp, int index, double time, double x, double y, double lx, double ly, double rx, double ry);

public:


    /**
     * @brief Set the left and right bezier point of the control point.
     **/
    void movePointLeftAndRightIndex(BezierCP & cp,
                                    BezierCP & fp,
                                    double time,
                                    double lx, double ly, double rx, double ry,
                                    double flx, double fly, double frx, double fry,
                                    bool breakTangents,
                                    bool onlyFeather);


    /**
     * @brief Removes the feather point at the given index by making it equal the "true" control point.
     **/
    void removeFeatherAtIndex(int index);

    /**
     * @brief Moves each feather point to the other side of its control point, tangents included, at each of its
     * keyframes, at the same distance from it: outward feather points become inward ones, and the reverse (#91). Does
     * nothing for a feather point that is on its control point.
     **/
    void reverseFeather();

    /**
     * @brief Whether a feather point, or one of its tangents, is off its control point at one of its keyframes: without
     * one, the feather of the shape comes from its Feather parameter only.
     **/
    bool hasFeatherPointsOffShape() const;

    /**
     * @brief Expand the feather point in the direction of the feather distance by the given distance.
     **/
    //void expandFeatherAtIndex(int index,double distance);

    /**
     * @brief Smooth the curvature of the bezier at the given index by expanding the tangents.
     * This is also applied to the feather points.
     * If auto keying is enabled and there's no keyframe at the current time, a new keyframe will be added.
     * If ripple edit is enabled, the point will be moved at the same location at all keyframes.
     **/
    void smoothPointAtIndex(int index, double time, const std::pair<double, double>& pixelScale);

    /**
     * @brief Cusps the curvature of the bezier at the given index by reducing the tangents.
     * This is also applied to the feather points.
     * If auto keying is enabled and there's no keyframe at the current time, a new keyframe will be added.
     * If ripple edit is enabled, the point will be moved at the same location at all keyframes.
     **/
    void cuspPointAtIndex(int index, double time, const std::pair<double, double>& pixelScale);

    /**
     * @brief The times at which the shape is rendered for the frame time: time alone, or, if the shape is motion
     * blurred (#2400), floor(20 x Samples) times evenly spaced over the shutter, the middle of each of as many equal
     * parts of it (time alone if that is 0); the renders at those times are averaged. Paint strokes and the open
     * shapes painted with the brush (the Natron 2.5 fall-off curve) are not motion blurred. Time alone in the node's
     * Global mode, which renders the whole tree at the times of its own shutter (RotoContext::getGlobalMotionBlurSampleTimes()).
     **/
    std::vector<double> getMotionBlurSampleTimes(double time) const;

private:

    // the union of the bounding boxes of the shape at times
    RectD getBoundingBoxAtTimes(const std::vector<double>& times) const;

    void smoothOrCuspPointAtIndex(bool isSmooth, int index, double time, const std::pair<double, double>& pixelScale);

    // setKeyframe() without the keyframeSet signal: returns whether it keyed a point
    bool setKeyframeWithoutSignal(double time);

public:


    /**
     * @brief Set a new keyframe at the given time: every control point and feather point that has no keyframe there
     * gets one, at its value at that time. If every point has one, this function does nothing.
     **/
    void setKeyframe(double time);

    /**
     * @brief Whether every control point and feather point has a keyframe at the given time.
     **/
    bool hasKeyframeOnEveryPoint(double time) const;

    /**
     * @brief Removes a keyframe at the given time if any.
     **/
    void removeKeyframe(double time);

    /**
     * @brief Removes all animation
     **/
    void removeAnimation();

    /**
     * @brief Moves keyframes, each from the first time of its pair to the second, in an order where none lands on a
     * keyframe of the list that has not moved yet. The moves must keep the order of the times, as a drag or a scale
     * does: then the keyframes that move later go first, from the last one, then those that move earlier, from the
     * first one. A keyframe that moves onto one that doesn't move replaces it.
     **/
    void moveKeyframes(const std::list<std::pair<double, double> >& moves);


    /**
     * @brief Returns the number of keyframes for this spline.
     **/
    int getKeyframesCount() const;

    static void deCastelJau(bool isOpenBezier,
                            bool useGuiCurves,
                            const std::list<BezierCPPtr>& cps, double time, unsigned int mipmapLevel,
                            bool finished,
                            int nBPointsPerSegment,
                            const Transform::Matrix3x3& transform,
                            std::list<std::list<ParametricPoint> >* points,
                            std::list<ParametricPoint >* pointsSingleList,
                            RectD* bbox,
                            const RectD* window = NULL);
    static void point_line_intersection(const Point &p1,
                                        const Point &p2,
                                        const Point &pos,
                                        int *winding);

    /**
     * @brief Evaluates the spline at the given time and returns the list of all the points on the curve.
     * @param nbPointsPerSegment controls how many points are used to draw one Bezier segment
     **/
    void evaluateAtTime_DeCasteljau(bool useGuiCurves,
                                    double time,
                                    unsigned int mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                    int nbPointsPerSegment,
#else
                                    double errorScale,
#endif
                                    std::list<std::list<ParametricPoint> >* points,
                                    RectD* bbox) const;

    void evaluateAtTime_DeCasteljau(bool useGuiCurves,
                                    double time,
                                    unsigned int mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                    int nbPointsPerSegment,
#else
                                    double errorScale,
#endif
                                    std::list<ParametricPoint >* points,
                                    RectD* bbox) const;

private:

    void evaluateAtTime_DeCasteljau_internal(bool useGuiCurves,
                                    double time,
                                    unsigned int mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                    int nbPointsPerSegment,
#else
                                    double errorScale,
#endif
                                    std::list<std::list<ParametricPoint> >* points,
                                    std::list<ParametricPoint >* pointsSingleList,
                                    RectD* bbox) const;

public:

    /**
     * @brief Same as evaluateAtTime_DeCasteljau but nbPointsPerSegment is approximated automatically: one point
     * per 4 pixels of the control polygon of each segment.
     * @param window If not null, the render window in pixels at mipmapLevel, expanded by what the rendering adds
     * around the curve and an antialiasing margin: the segments that are not near it (segmentIsNearWindow()) are
     * sampled by sampleSegmentInWindow(). Without it, a segment gets at most 100000 points.
     **/
    void evaluateAtTime_DeCasteljau_autoNbPoints(bool useGuiCurves,
                                                 double time,
                                                 unsigned int mipmapLevel,
                                                 std::list<std::list<ParametricPoint> >* points,
                                                 RectD* bbox,
                                                 const RectD* window = NULL) const;

    /**
     * @brief Whether every segment of the curve at time is near window (segmentIsNearWindow()), in pixels at
     * mipmapLevel: evaluateAtTime_DeCasteljau_autoNbPoints() then samples it as without a window. True if the curve
     * has no samples (it crosses the line at infinity).
     **/
    bool isNearWindow(double time,
                      unsigned int mipmapLevel,
                      const RectD& window) const;

    /**
     * @brief The closed shape and its feather at time, sampled at the same parameters on each segment, for a render
     * of window (in pixels at mipmapLevel, expanded by the feather distance and an antialiasing margin). If every
     * segment is near window (segmentIsNearWindow()), each gets nbPointsPerSegment points, the same as
     * evaluateAtTime_DeCasteljau() and evaluateFeatherPointsAtTime_DeCasteljau() give; otherwise every segment is
     * sampled by sampleSegmentInWindow(), with one point per pixel near window. Both lists are empty if the shape or
     * its feather crosses the line at infinity (hasFiniteImageAtTime()).
     * @param doubleArea Twice the signed area enclosed by the shape, from its control points: the polygon of the
     * samples may leave out large parts of the segments that are not near window, and its area is not that of the
     * shape.
     * @returns Whether every segment is near window.
     **/
    bool evaluateShapeAndFeatherInWindow(double time,
                                         unsigned int mipmapLevel,
                                         int nbPointsPerSegment,
                                         const RectD& window,
                                         std::list<ParametricPoint>* shape,
                                         std::list<ParametricPoint>* feather,
                                         double* doubleArea) const;

    /**
     * @brief Evaluates the bezier formed by the feather points. Segments which are equal to the control points of the bezier
     * will not be drawn.
     **/
    void evaluateFeatherPointsAtTime_DeCasteljau(bool useGuiCurves,
                                                 double time,
                                                 unsigned int mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                                 int nbPointsPerSegment,
#else
                                                 double errorScale,
#endif
                                                 bool evaluateIfEqual,
                                                 std::list<std::list<ParametricPoint>  >* points,
                                                 RectD* bbox) const;

    void evaluateFeatherPointsAtTime_DeCasteljau(bool useGuiCurves,
                                                 double time,
                                                 unsigned int mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                                 int nbPointsPerSegment,
#else
                                                 double errorScale,
#endif
                                                 bool evaluateIfEqual,
                                                 std::list<ParametricPoint >* points,
                                                 RectD* bbox) const;

private:

    void evaluateFeatherPointsAtTime_DeCasteljau_internal(bool useGuiCurves,
                                                          double time,
                                                          unsigned int mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                                          int nbPointsPerSegment,
#else
                                                          double errorScale,
#endif
                                                          bool evaluateIfEqual,
                                                          std::list<std::list<ParametricPoint>  >* points,
                                                          std::list<ParametricPoint >* pointsSingleList,
                                                          RectD* bbox) const;

public:

    /**
     * @brief Returns the bounding box of the bezier. The last value computed by evaluateAtTime_DeCasteljau will be returned,
     * otherwise if it has never been called, evaluateAtTime_DeCasteljau will be called to compute the bounding box.
     **/
    virtual RectD getBoundingBox(double time) const OVERRIDE;

    /**
     * @brief The bounding box of the shape at time alone, without the other times of its motion blur (#2400): where
     * the shape is at that frame, e.g. to centre its transform there.
     **/
    RectD getBoundingBoxAtFrame(double time) const;

    /**
     * @brief False if the transform of the shape at time (see getTransformAtTime()) doesn't send all its control
     * and feather points to finite points on the same side of the line at infinity, e.g. with a perspective
     * extra matrix. The shape then crosses the line at infinity and has no finite image: it is not rendered,
     * and adds nothing to getBoundingBox(). The evaluation functions check the control points and the feather
     * points separately, and give no points for the one that crosses the line at infinity.
     **/
    bool hasFiniteImageAtTime(bool useGuiCurves, double time) const;

    static void bezierSegmentListBboxUpdate(bool useGuiCurves,
                                            const std::list<BezierCPPtr> & points,
                                            bool finished,
                                            bool isOpenBezier,
                                            double time,
                                            ViewIdx view,
                                            unsigned int mipmapLevel,
                                            const Transform::Matrix3x3& transform,
                                            RectD* bbox);

    /**
     * @brief Returns a const ref to the control points of the bezier curve. This can only ever be called on the main thread.
     **/
    const std::list<BezierCPPtr> & getControlPoints() const;

protected:

    std::list<BezierCPPtr> & getControlPoints_internal();

public:


    std::list<BezierCPPtr> getControlPoints_mt_safe() const;

    /**
     * @brief Returns a const ref to the feather points of the bezier curve. This can only ever be called on the main thread.
     **/
    const std::list<BezierCPPtr> & getFeatherPoints() const;
    std::list<BezierCPPtr> getFeatherPoints_mt_safe() const;
    enum ControlPointSelectionPrefEnum
    {
        eControlPointSelectionPrefFeatherFirst = 0,
        eControlPointSelectionPrefControlPointFirst,
        eControlPointSelectionPrefWhateverFirst
    };

    /**
     * @brief Returns a pointer to a nearby control point if any. This function  also returns the feather point
     * The first member is the actual point nearby, and the second the counter part (i.e: either the feather point
     * if the first is a control point, or the other way around).
     **/
    std::pair<BezierCPPtr, BezierCPPtr>isNearbyControlPoint(double x, double y, double acceptance, ControlPointSelectionPrefEnum pref, int* index) const;

    /**
     * @brief Given the control point in parameter, return its index in the curve's control points list.
     * If no such control point could be found, -1 is returned.
     **/
    int getControlPointIndex(const BezierCPPtr & cp) const;
    int getControlPointIndex(const BezierCP* cp) const;

    /**
     * @brief Given the feather point in parameter, return its index in the curve's feather points list.
     * If no such feather point could be found, -1 is returned.
     **/
    int getFeatherPointIndex(const BezierCPPtr & fp) const;

    /**
     * @brief Returns the control point at the given index if any, NULL otherwise.
     **/
    BezierCPPtr getControlPointAtIndex(int index) const;

    /**
     * @brief Returns the feather point at the given index if any, NULL otherwise.
     **/
    BezierCPPtr getFeatherPointAtIndex(int index) const;
    BezierCPPtr getFeatherPointForControlPoint(const BezierCPPtr & cp) const;
    BezierCPPtr getControlPointForFeatherPoint(const BezierCPPtr & fp) const;

    /**
     * @brief Returns all the control points/feather points within the rectangle
     * given by (l,r,b,t). Each control point is paired with its counter part.
     * The first member is always "the selected point" and the second the counter part.
     * @param mode An integer representing what the function should do.
     * mode == 0: Add all the cp/fp within the rect and their counter parts in the return value
     * mode == 1: Add only the cp within the rect and their respective feather points counter parts
     * mode == 2: Add only the fp within the rect and their repsective control points counter parts
     **/
    std::list<std::pair<BezierCPPtr, BezierCPPtr> >controlPointsWithinRect(double l, double r, double b, double t, double acceptance, int mode) const;
    static void leftDerivativeAtPoint(bool useGuiCurves, double time, const BezierCP & p, const BezierCP & prev, const Transform::Matrix3x3& transform, double *dx, double *dy);
    static void rightDerivativeAtPoint(bool useGuiCurves, double time, const BezierCP & p, const BezierCP & next, const Transform::Matrix3x3& transform, double *dx, double *dy);

    /**
     * @brief Computes the location of the feather extent relative to the current feather point position and
     * the given feather distance.
     * In the case the control point and the feather point of the bezier are distinct, this function just makes use
     * of Thales theorem.
     * If the feather point and the control point are equal, within rounding, then this function computes the left and
     * right derivative of the bezier at that point to determine the direction in which the extent is.
     * @returns The delta from the given feather point to apply to find out the extent position.
     *
     * Note that the delta will be applied to fp.
     **/
    static Point expandToFeatherDistance(bool useGuiCurve,
                                         const Point & cp,         //< the point
                                         Point* fp,         //< the feather point
                                         double featherDistance,         //< feather distance
                                         //const std::list<Point> & featherPolygon, //< the polygon of the bezier
                                         double time,         //< time
                                         bool clockWise,         //< is the bezier  clockwise oriented or not
                                         const Transform::Matrix3x3& transform,
                                         std::list<BezierCPPtr>::const_iterator prevFp,         //< iterator pointing to the feather before curFp
                                         std::list<BezierCPPtr>::const_iterator curFp,         //< iterator pointing to fp
                                         std::list<BezierCPPtr>::const_iterator nextFp);         //< iterator pointing after curFp
    enum FillRuleEnum
    {
        eFillRuleOddEven,
        eFillRuleWinding
    };


    bool isFeatherPolygonClockwiseOriented(bool useGuiCurve, double time) const;

    /**
     * @brief Refresh the polygon orientation for a specific keyframe or for all keyframes, after the points moved; at the
     * other frames, it is computed again when it is asked for. Auto polygon orientation must be set to true
     * so make sure setAutoOrientationComputation(true) has been called before.
     * With useGuiCurve, the orientation of the GUI curves, which the internal curves get at the end of the render;
     * otherwise that of the internal curves and, for all keyframes, of both.
     **/
    void refreshPolygonOrientation(bool useGuiCurve, double time);
    void refreshPolygonOrientation(bool useGuiCurve);

    void setAutoOrientationComputation(bool autoCompute);

    bool dequeueGuiActions();

    /**
     * @brief Whether an edit of the points may change their internal curves, which the renders read: not while the node
     * renders, when an edit changes only their GUI curves. Then the internal curves get the GUI ones at the end of the
     * render (dequeueGuiActions()), which this queues.
     **/
    bool canSetInternalPointsOrQueueCopy();

private:

    virtual void onTransformSet(double time) OVERRIDE FINAL;

    bool isFeatherPolygonClockwiseOrientedInternal(bool useGuiCurve, double time) const;

    void computePolygonOrientation(bool useGuiCurves, double time, bool isStatic) const;

    /*
     * @brief If the node is currently involved in a render, returns false, otherwise returns true
     */
    bool canSetInternalPoints() const;

    void copyInternalPointsToGuiPoints();

    // moves one keyframe of moveKeyframes(), without the copies for the GUI, the age and the signals
    void moveKeyframeOfPoints(double oldTime, double newTime);

public:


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

    void getKeyframeTimes(std::set<double> *times) const;

    void getKeyframeTimesAndInterpolation(std::list<std::pair<double, KeyframeTypeEnum> > *keys) const;

    /**
     * @brief Get the nearest previous keyframe from the given time.
     * If nothing was found INT_MIN is returned.
     **/
    int getPreviousKeyframeTime(double time) const;

    /**
     * @brief Get the nearest next keyframe from the given time.
     * If nothing was found INT_MAX is returned.
     **/
    int getNextKeyframeTime(double time) const;

    int getKeyFrameIndex(double time) const;

    /**
     * @brief Set the interpolation of a keyframe, given by its index (getKeyFrameIndex()), of all the points.
     **/
    void setKeyFrameInterpolation(KeyframeTypeEnum interp, int index);


Q_SIGNALS:

    void aboutToClone();

    void cloned();

    void keyframeSet(double time);

    void keyframeRemoved(double time);

    void animationRemoved();

    void controlPointRemoved();

private:

    std::unique_ptr<BezierPrivate> _imp;
};

NATRON_NAMESPACE_EXIT


#endif // Engine_Bezier_h
