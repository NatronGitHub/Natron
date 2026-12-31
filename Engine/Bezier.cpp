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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Bezier.h"

#include <algorithm> // min, max
#include <array>
#include <sstream>
#include <locale>
#include <limits>
#include <cmath>
#include <cassert>
#include <functional> // greater
#include <list>
#include <stdexcept>
#include <utility>
#include <vector>

#include <QLineF>
#include <QDebug>

#include "Engine/RotoContextPrivate.h"

#include "Engine/AppInstance.h"
#include "Engine/BezierCP.h"
#include "Engine/FeatherPoint.h"
#include "Engine/Interpolation.h"
#include "Engine/TimeLine.h"
#include "Engine/Image.h"
#include "Engine/ImageParams.h"
#include "Engine/Hash64.h"
#include "Engine/Settings.h"
#include "Engine/Format.h"
#include "Engine/RotoLayer.h"
#include "Engine/BezierSerialization.h"
#include "Engine/RenderStats.h"
#include "Engine/Transform.h"
#include "Engine/CoonsRegularization.h"
#include "Engine/ViewIdx.h"
#include "Engine/ViewerInstance.h"

#define kMergeOFXParamOperation "operation"
#define kBlurCImgParamSize "size"
#define kTimeOffsetParamOffset "timeOffset"
#define kFrameHoldParamFirstFrame "firstFrame"

#define kTransformParamTranslate "translate"
#define kTransformParamRotate "rotate"
#define kTransformParamScale "scale"
#define kTransformParamUniform "uniform"
#define kTransformParamSkewX "skewX"
#define kTransformParamSkewY "skewY"
#define kTransformParamSkewOrder "skewOrder"
#define kTransformParamCenter "center"
#define kTransformParamFilter "filter"
#define kTransformParamResetCenter "resetCenter"
#define kTransformParamBlackOutside "black_outside"

//This will enable correct evaluation of beziers
//#define ROTO_USE_MESH_PATTERN_ONLY

// The number of pressure levels is 256 on an old Wacom Graphire 4, and 512 on an entry-level Wacom Bamboo
// 512 should be OK, see:
// http://www.davidrevoy.com/article182/calibrating-wacom-stylus-pressure-on-krita
#define ROTO_PRESSURE_LEVELS 512

#ifndef M_PI
#define M_PI        3.14159265358979323846264338327950288   /* pi             */
#endif


NATRON_NAMESPACE_ENTER


static inline double
lerp(double a,
     double b,
     double t)
{
    return a + (b - a) * t;
}

static inline void
lerpPoint(const Point & a,
          const Point & b,
          double t,
          Point *dest)
{
    dest->x = lerp(a.x, b.x, t);
    dest->y = lerp(a.y, b.y, t);
}

// compute value using the de Casteljau recursive formula
double
Bezier::bezierEval(double p0,
                   double p1,
                   double p2,
                   double p3,
                   double t)
{
    double p0p1, p1p2, p2p3, p0p1_p1p2, p1p2_p2p3;

    p0p1 = lerp(p0, p1, t);
    p1p2 = lerp(p1, p2, t);
    p2p3 = lerp(p2, p3, t);
    p0p1_p1p2 = lerp(p0p1, p1p2, t);
    p1p2_p2p3 = lerp(p1p2, p2p3, t);

    return lerp(p0p1_p1p2, p1p2_p2p3, t);
}

// compute point using the de Casteljau recursive formula
void
Bezier::bezierFullPoint(const Point & p0,
                        const Point & p1,
                        const Point & p2,
                        const Point & p3,
                        double t,
                        Point *p0p1,
                        Point *p1p2,
                        Point *p2p3,
                        Point *p0p1_p1p2,
                        Point *p1p2_p2p3,
                        Point *dest)
{
    lerpPoint(p0, p1, t, p0p1);
    lerpPoint(p1, p2, t, p1p2);
    lerpPoint(p2, p3, t, p2p3);
    lerpPoint(*p0p1, *p1p2, t, p0p1_p1p2);
    lerpPoint(*p1p2, *p2p3, t, p1p2_p2p3);
    lerpPoint(*p0p1_p1p2, *p1p2_p2p3, t, dest);
}

void
Bezier::bezierPoint(const Point & p0,
                    const Point & p1,
                    const Point & p2,
                    const Point & p3,
                    double t,
                    Point *dest)
{
    Point p0p1, p1p2, p2p3, p0p1_p1p2, p1p2_p2p3;

    bezierFullPoint(p0, p1, p2, p3, t, &p0p1, &p1p2, &p2p3, &p0p1_p1p2, &p1p2_p2p3, dest);
}

// compute polynomial coefficients so that
// P'(t) = A*t^2 + B*t + C
static inline void
bezierPolyDerivativeCoeffs(double p0,
                           double p1,
                           double p2,
                           double p3,
                           double *a,
                           double *b,
                           double *c)
{
    /*
     These coefficients are obtained from the Bezier formula above (bezierEval).
     Maple code:
     p0p1 := p0 + (p1-p0)*t:
     p1p2 := p1 + (p2-p1)*t:
     p2p3 := p2 + (p3-p2)*t:
     p0p1p1p2 := p0p1 +(p1p2-p0p1)*t:
     p1p2p2p3 := p1p2 +(p2p3-p1p2)*t:
     p := p0p1p1p2 + (p1p2p2p3-p0p1p1p2)*t:
     collect(p,t);
     diff(collect(p, t), t);
     */
    // c = 3*P1-3*P0
    *c = 3 * p1 - 3 * p0;
    // b = 2*(3*P2-6*P1+3*P0)
    *b = 2 * (3 * p2 - 6 * p1 + 3 * p0);
    // a = 3*(P3-3*P2+3*P1-P0)
    *a = 3 * (p3 - 3 * p2 + 3 * p1 - p0);
}

static inline void
updateRange(double x,
            double *xmin,
            double *xmax)
{
    if (x < *xmin) {
        *xmin = x;
    }
    if (x > *xmax) {
        *xmax = x;
    }
}

// compute the bounds of the Bezier for t \in [0,1]
// algorithm:
// - compute extrema of the cubic, i.e. values of t for
// which the derivative of the x coordinate of the
// Bezier is 0. If they are in [0,1] then they take part in
// range computation (there can be up to two extrema). the
// Bbox is the Bbox of these points and the
// extremal points (P0,P3)
static inline void
bezierBounds(double p0,
             double p1,
             double p2,
             double p3,
             double *xmin,
             double *xmax)
{
    // initialize with the range of the endpoints
    *xmin = std::min(p0, p3);
    *xmax = std::max(p0, p3);
    double a, b, c;
    bezierPolyDerivativeCoeffs(p0, p1, p2, p3, &a, &b, &c);
    if (a == 0) {
        //aX^2 + bX + c well then then this is a simple line
        //x= -c / b
        double t = b == 0. ? 0. : -c / b;
        if ( (0 < t) && (t < 1) ) {
            updateRange(Bezier::bezierEval(p0, p1, p2, p3, t), xmin, xmax);
        }

        return;
    }
    double disc = b * b - 4 * a * c;
    if (disc < 0) {
        // no real solution
    } else if (disc == 0) {
        double t = -b / (2 * a);
        if ( (0 < t) && (t < 1) ) {
            updateRange(Bezier::bezierEval(p0, p1, p2, p3, t), xmin, xmax);
        }
    } else {
        double t;
        t = ( -b - std::sqrt(disc) ) / (2 * a);
        if ( (0 < t) && (t < 1) ) {
            updateRange(Bezier::bezierEval(p0, p1, p2, p3, t), xmin, xmax);
        }
        t = ( -b + std::sqrt(disc) ) / (2 * a);
        if ( (0 < t) && (t < 1) ) {
            updateRange(Bezier::bezierEval(p0, p1, p2, p3, t), xmin, xmax);
        }
    }
}

// updates param bbox with the bbox of this segment
void
Bezier::bezierPointBboxUpdate(const Point & p0,
                              const Point & p1,
                              const Point & p2,
                              const Point & p3,
                              RectD *bbox) ///< input/output
{
    {
        double x1, x2;
        bezierBounds(p0.x, p1.x, p2.x, p3.x, &x1, &x2);
        if (x1 < bbox->x1) {
            bbox->x1 = x1;
        }
        if (x2 > bbox->x2) {
            bbox->x2 = x2;
        }
    }
    {
        double y1, y2;
        bezierBounds(p0.y, p1.y, p2.y, p3.y, &y1, &y2);
        if (y1 < bbox->y1) {
            bbox->y1 = y1;
        }
        if (y2 > bbox->y2) {
            bbox->y2 = y2;
        }
    }
}

// A perspective transform (e.g. the extra matrix of the shape) may send points to or beyond the line at
// infinity (z <= 0 once transformed): such a point has no finite image, or is on the other side of the
// horizon. The curves are evaluated as Bezier curves of the transformed control points, which are finite
// when all the control points have finite images. We also require the control points to be on the same side
// of the line at infinity (the same sign of z): otherwise the shape crosses it, and its true image is not a
// closed bounded curve. Like Transform::transformRegionFromPoints(), which gives an infinite region in that
// case, we don't try to give such a shape a finite image: the evaluation and bounding box functions below give
// no points for it, and Bezier::hasFiniteImageAtTime() (control and feather points together) is false.
// zSign: the sign of z of the points already checked (e.g. the control points before the feather points), or 0.
static bool
controlPointsHaveFiniteImage(bool useGuiCurves,
                             const BezierCPs& cps,
                             double time,
                             ViewIdx view,
                             const Transform::Matrix3x3& transform,
                             int* zSign)
{
    for (BezierCPs::const_iterator it = cps.begin(); it != cps.end(); ++it) {
        Transform::Point3D p[3];
        (*it)->getPositionAtTime(useGuiCurves, time, view, &p[0].x, &p[0].y);
        (*it)->getLeftBezierPointAtTime(useGuiCurves, time, view, &p[1].x, &p[1].y);
        (*it)->getRightBezierPointAtTime(useGuiCurves, time, view, &p[2].x, &p[2].y);
        for (int i = 0; i < 3; ++i) {
            p[i].z = 1.;
            p[i] = Transform::matApply(transform, p[i]);
            double x, y;
            if ( !Transform::toEuclidean(p[i], &x, &y) ) {
                return false;
            }
            const int sign = p[i].z > 0. ? 1 : -1;
            if (*zSign == 0) {
                *zSign = sign;
            } else if (sign != *zSign) {
                return false;
            }
        }
    }

    return true;
}

// The perspective divide of the four transformed control points of a segment, checked by
// controlPointsHaveFiniteImage(). Returns false (and the segment gives no points) if one has no finite image.
static bool
segmentToEuclidean(const Transform::Point3D (&pM)[4],
                   Point (&p)[4])
{
    for (int i = 0; i < 4; ++i) {
        if ( !Transform::toEuclidean(pM[i], &p[i].x, &p[i].y) ) {
            return false;
        }
    }

    return true;
}

// compute a bounding box for the bezier segment
// algorithm:
// - compute extrema of the cubic, i.e. values of t for
// which the derivative of the x or y coordinate of the
// Bezier is 0. If they are in [0,1] then they take part in
// bbox computation (there can be up to four extrema, 2 for
// x and 2 for y). the Bbox is the Bbox of these points and the
// extremal points (P0,P3)
static void
bezierSegmentBboxUpdate(bool useGuiCurves,
                        const BezierCP & first,
                        const BezierCP & last,
                        double time,
                        ViewIdx view,
                        unsigned int mipmapLevel,
                        const Transform::Matrix3x3& transform,
                        RectD* bbox) ///< input/output
{
    Transform::Point3D p0M, p1M, p2M, p3M;

    assert(bbox);

    try {
        first.getPositionAtTime(useGuiCurves, time, view, &p0M.x, &p0M.y);
        first.getRightBezierPointAtTime(useGuiCurves, time, view, &p1M.x, &p1M.y);
        last.getPositionAtTime(useGuiCurves, time, view, &p3M.x, &p3M.y);
        last.getLeftBezierPointAtTime(useGuiCurves, time, view, &p2M.x, &p2M.y);
    } catch (const std::exception & e) {
        assert(false);
    }

    p0M.z = p1M.z = p2M.z = p3M.z = 1;

    const Transform::Point3D pM[4] = {
        Transform::matApply(transform, p0M), Transform::matApply(transform, p1M),
        Transform::matApply(transform, p2M), Transform::matApply(transform, p3M)
    };
    Point pE[4];
    if ( !segmentToEuclidean(pM, pE) ) {
        // the caller checked controlPointsHaveFiniteImage()
        assert(false);

        return;
    }
    Point& p0 = pE[0];
    Point& p1 = pE[1];
    Point& p2 = pE[2];
    Point& p3 = pE[3];

    if (mipmapLevel > 0) {
        int pot = 1 << mipmapLevel;
        p0.x /= pot;
        p0.y /= pot;

        p1.x /= pot;
        p1.y /= pot;

        p2.x /= pot;
        p2.y /= pot;

        p3.x /= pot;
        p3.y /= pot;
    }
    Bezier::bezierPointBboxUpdate(p0, p1, p2, p3, bbox);
}

void
Bezier::bezierSegmentListBboxUpdate(bool useGuiCurves,
                                    const BezierCPs & points,
                                    bool finished,
                                    bool isOpenBezier,
                                    double time,
                                    ViewIdx view,
                                    unsigned int mipmapLevel,
                                    const Transform::Matrix3x3& transform,
                                    RectD* bbox) ///< input/output
{
    if ( points.empty() ) {
        return;
    }
    int zSign = 0;
    if ( !controlPointsHaveFiniteImage(useGuiCurves, points, time, view, transform, &zSign) ) {
        // the shape crosses the line at infinity: no bounding box
        return;
    }
    if (points.size() == 1) {
        // only one point
        Transform::Point3D p0;
        const BezierCPPtr& p = points.front();
        p->getPositionAtTime(useGuiCurves, time, view, &p0.x, &p0.y);
        p0.z = 1;
        p0 = Transform::matApply(transform, p0);
        Point q;
        if ( !Transform::toEuclidean(p0, &q.x, &q.y) ) {
            assert(false); // checked above

            return;
        }
        bbox->x1 = q.x;
        bbox->x2 = q.x;
        bbox->y1 = q.y;
        bbox->y2 = q.y;

        return;
    }
    BezierCPs::const_iterator next = points.begin();
    if ( next != points.end() ) {
        ++next;
    }
    for (BezierCPs::const_iterator it = points.begin(); it != points.end(); ++it) {
        if ( next == points.end() ) {
            if (!finished && !isOpenBezier) {
                break;
            }
            next = points.begin();
        }
        bezierSegmentBboxUpdate(useGuiCurves, *(*it), *(*next), time, view, mipmapLevel, transform, bbox);

        // increment for next iteration
        if ( next != points.end() ) {
            ++next;
        }
    } // for()
}

inline double euclDist(double x1, double y1, double x2, double y2)
{
    double dx = x2 - x1;
    double dy = y2 - y1;
    return dx * dx + dy * dy;
}


inline void addPointConditionnally(const Point& p, double t, std::list<ParametricPoint >* points)
{
    if (points->empty()) {
        ParametricPoint x;
        x.x = p.x;
        x.y = p.y;
        x.t = t;
        points->push_back(x);
    } else {
        const ParametricPoint& b = points->back();
        if (b.x != p.x || b.y != p.y) {
            ParametricPoint x;
            x.x = p.x;
            x.y = p.y;
            x.t = t;
            points->push_back(x);
        }
    }
}

#ifndef ROTO_BEZIER_EVAL_ITERATIVE
/**
 * @brief Recursively subdivide the bezier segment p0,p1,p2,p3 until the cubic curve is assumed to be flat. The errorScale is used to determine the stopping criterion.
 * The greater it is, the smoother the curve will be.
 **/
static void
recursiveBezierInternal(const Point& p0, const Point& p1, const Point& p2, const Point& p3,
                        double t_p0, double t_p1, double t_p2, double t_p3,
                        double errorScale, int recursionLevel, int maxRecursion, std::list<ParametricPoint >* points)
{

    if (recursionLevel > maxRecursion) {
        return;
    }
    
    double x12   = (p0.x + p1.x) / 2;
    double y12   = (p0.y + p1.y) / 2;
    double x23   = (p1.x + p2.x) / 2;
    double y23   = (p1.y + p2.y) / 2;
    double x34   = (p2.x + p3.x) / 2;
    double y34   = (p2.y + p3.y) / 2;
    double x123  = (x12 + x23) / 2;
    double y123  = (y12 + y23) / 2;
    double x234  = (x23 + x34) / 2;
    double y234  = (y23 + y34) / 2;
    double x1234 = (x123 + x234) / 2;
    double y1234 = (y123 + y234) / 2;

    double t_p12 = (t_p0 + t_p1) / 2.;
    double t_p23 = (t_p1 + t_p2) / 2.;
    double t_p34 = (t_p2 + t_p3) / 2;
    double t_p123 = (t_p12 + t_p23) / 2.;
    double t_p234 = (t_p23 + t_p34) / 2.;
    double t_p1234 = (t_p123 + t_p234) / 2.;

    static const double angleToleranceMax = 0.;
    static const double cuspTolerance = 0.;
    static const double collinearityEps = 1e-30;
    static const double angleToleranceEps = 0.01;

    double distanceToleranceSquare = 0.5 / errorScale;
    distanceToleranceSquare *= distanceToleranceSquare;


    // approximate the cubic curve by a straight line
    // See http://algorithmist.net/docs/subdivision.pdf for stopping criterion
    double dx = p3.x - p0.x;
    double dy = p3.y - p0.y;

    double d2 = std::fabs(((p1.x - p3.x) * dy - (p1.y - p3.y) * dx));
    double d3 = std::fabs(((p2.x - p3.x) * dy - (p2.y - p3.y) * dx));

    double da1, da2;

    double segmentDistanceSq = dx * dx + dy * dy;

    int possibleCases = ((int)(d2 > collinearityEps) << 1) + (int)(d3 > collinearityEps);
    switch (possibleCases) {
        case 0: {
            // collinear OR p0 is p4
            if (segmentDistanceSq == 0) {
                d2 = (p1.x - p0.x) * (p1.x - p0.x) + (p1.y - p0.y) * (p1.y - p0.y);
                d3 = (p3.x - p2.x) * (p3.x - p2.x) + (p3.y - p2.y) * (p3.y - p2.y);
            } else {
                segmentDistanceSq  = 1 / segmentDistanceSq;
                da1 = p1.x - p0.x;
                da2 = p1.y - p0.y;
                d2  = segmentDistanceSq * (da1 * dx + da2 * dy);
                da1 = p2.x - p0.x;
                da2 = p2.y - p0.y;
                d3  = segmentDistanceSq * (da1 * dx + da2 * dy);
                if (d2 > 0 && d2 < 1 && d3 > 0 && d3 < 1) {
                    // Simple collinear case, 1---2---3---4
                    return;
                }
                if (d2 <= 0) {
                    d2 = euclDist(p1.x, p1.y, p0.x, p0.y);
                } else if (d2 >= 1) {
                    d2 = euclDist(p1.x, p3.x, p1.y, p3.y);
                } else  {
                    d2 = euclDist(p1.x, p1.y, p0.x + d2 * dx, p0.y + d2 * dy);
                }

                if (d3 <= 0) {
                    d3 = euclDist(p2.x, p0.y, p2.x, p0.y);
                } else if (d3 >= 1) {
                    d3 = euclDist(p2.x, p2.y, p3.x, p3.y);
                } else {
                    d3 = euclDist(p2.x, p2.y, p0.x + d3 * dx, p0.y + d3 + dy);
                }
            }
            if (d2 > d3) {
                if (d2 < distanceToleranceSquare) {
                    addPointConditionnally(p1, t_p1, points);
                    return;
                }
            } else {
                if (d3 < distanceToleranceSquare) {
                    addPointConditionnally(p2, t_p2, points);
                    return;
                }
            }
        }   break;
        case 1: {
            // p1,p2,p4 are collinear, p3 is significant
            if (d3 * d3 <= distanceToleranceSquare * segmentDistanceSq) {
                if (angleToleranceMax < angleToleranceEps) {
                    Point p;
                    p.x = x23;
                    p.y = y23;
                    addPointConditionnally(p, t_p23, points);
                    return;
                }

                // Check Angle
                da1 = std::fabs(std::atan2(p3.y - p2.y, p3.x - p2.x) - std::atan2(p2.y - p1.y, p2.x - p1.x));
                if (da1 >= M_PI) {
                    da1 = 2. * M_PI - da1;
                }

                if (da1 < angleToleranceMax) {
                    addPointConditionnally(p1, t_p1, points);
                    addPointConditionnally(p2, t_p2, points);
                    return;
                }

                if (cuspTolerance != 0.0) {
                    if (da1 > cuspTolerance) {
                        addPointConditionnally(p2, t_p2, points);
                        return;
                    }
                }
            }
        }   break;
        case 2: {
            // p1,p3,p4 are collinear, p2 is significant
            if (d2 * d2 <= distanceToleranceSquare * segmentDistanceSq) {
                if (angleToleranceMax < angleToleranceEps) {
                    Point p;
                    p.x = x23;
                    p.y = y23;
                    addPointConditionnally(p, t_p23, points);
                    return;
                }
                // Check Angle
                da1 = std::fabs(std::atan2(p2.y - p1.y, p2.x - p1.x) - std::atan2(p1.y - p0.y, p1.x - p0.x));
                if (da1 >= M_PI) {
                    da1 = 2 * M_PI - da1;
                }

                if (da1 < angleToleranceMax) {
                    addPointConditionnally(p1, t_p1, points);
                    addPointConditionnally(p2, t_p2, points);
                    return;
                }

                if (cuspTolerance != 0.0) {
                    if (da1 > cuspTolerance) {
                        addPointConditionnally(p1, t_p1, points);
                        return;
                    }
                }

            }
        }   break;
        case 3: {
            if ((d2 + d3) * (d2 + d3) <= distanceToleranceSquare * segmentDistanceSq) {
                // Check curvature
                if (angleToleranceMax < angleToleranceEps) {
                    Point p;
                    p.x = x23;
                    p.y = y23;
                    addPointConditionnally(p, t_p23, points);
                    return;
                }

                // Handle  cusps
                double a23 = std::atan2(p2.y - p1.y, p2.x - p1.x);
                da1 = std::fabs(a23 - std::atan2(p1.y - p0.y, p1.x - p0.x));
                da2 = std::fabs(std::atan2(p3.y - p2.y, p3.x - p2.x) - a23);
                if (da1 >= M_PI) {
                    da1 = 2 * M_PI - da1;
                }
                if (da2 >= M_PI) {
                    da2 = 2 * M_PI - da2;
                }

                if (da1 + da2 < angleToleranceMax) {
                    Point p;
                    p.x = x23;
                    p.y = y23;
                    addPointConditionnally(p, t_p23, points);
                    return;
                }

                if (cuspTolerance != 0.0) {
                    if (da1 > cuspTolerance) {
                        addPointConditionnally(p1, t_p1, points);
                        return;
                    }

                    if (da2 > cuspTolerance) {
                        addPointConditionnally(p2, t_p2, points);
                        return;
                    }
                }
            }

        }   break;
        default:
            assert(false);
            break;
    } // possibleCases


    // Subdivide
    Point p12 = {x12, y12};
    Point p123 = {x123, y123};
    Point p1234 = {x1234, y1234};
    Point p234 = {x234, y234};
    Point p34 = {x34, y34};


    recursiveBezierInternal(p0, p12, p123, p1234, t_p0, t_p12, t_p123, t_p1234, errorScale, recursionLevel + 1, maxRecursion, points);
    recursiveBezierInternal(p1234, p234, p34, p3, t_p1234, t_p234, t_p34, t_p3, errorScale, recursionLevel + 1, maxRecursion, points);
}

static void
recursiveBezier(const Point& p0, const Point& p1, const Point& p2, const Point& p3, double errorScale, int maxRecursion, std::list<ParametricPoint >* points)
{
    ParametricPoint p0x,p3x;
    p0x.x = p0.x;
    p0x.y = p0.y;
    p0x.t = 0.;
    p3x.x = p3.x;
    p3x.y = p3.y;
    p3x.t = 1.;
    points->push_back(p0x);
    recursiveBezierInternal(p0, p1, p2, p3, 0., 1. / 3., 2. / 3., 1., errorScale, 0, maxRecursion, points);
    points->push_back(p3x);
}
#endif // #ifdef ROTO_BEZIER_EVAL_ITERATIVE

const double Bezier::kSamplingSafeMargin = 65536.;

// the box of the control points of a segment, and of the matching segment of its feather if feather is not null
static RectD
controlPointsBox(const Point (&shape)[4],
                 const Point (*feather)[4])
{
    RectD box(shape[0].x, shape[0].y, shape[0].x, shape[0].y);

    for (int i = 0; i < 8; ++i) {
        if ( (i >= 4) && !feather ) {
            break;
        }
        const Point& p = (i < 4) ? shape[i] : (*feather)[i - 4];
        box.x1 = std::min(box.x1, p.x);
        box.x2 = std::max(box.x2, p.x);
        box.y1 = std::min(box.y1, p.y);
        box.y2 = std::max(box.y2, p.y);
    }

    return box;
}

// whether box is inside window expanded by margin
static bool
boxIsWithin(const RectD& box,
            const RectD& window,
            double margin)
{
    return box.x1 >= window.x1 - margin && box.x2 <= window.x2 + margin &&
           box.y1 >= window.y1 - margin && box.y2 <= window.y2 + margin;
}

bool
Bezier::segmentIsNearWindow(const Point (&shape)[4],
                            const Point (*feather)[4],
                            const RectD& window)
{
    return boxIsWithin(controlPointsBox(shape, feather), window, kSamplingSafeMargin);
}

// the halves of the segment p (de Casteljau at t = 1/2)
static void
halveSegment(const Point (&p)[4],
             Point (&first)[4],
             Point (&second)[4])
{
    Point p01, p12, p23, p012, p123, mid;

    p01.x = (p[0].x + p[1].x) * 0.5;
    p01.y = (p[0].y + p[1].y) * 0.5;
    p12.x = (p[1].x + p[2].x) * 0.5;
    p12.y = (p[1].y + p[2].y) * 0.5;
    p23.x = (p[2].x + p[3].x) * 0.5;
    p23.y = (p[2].y + p[3].y) * 0.5;
    p012.x = (p01.x + p12.x) * 0.5;
    p012.y = (p01.y + p12.y) * 0.5;
    p123.x = (p12.x + p23.x) * 0.5;
    p123.y = (p12.y + p23.y) * 0.5;
    mid.x = (p012.x + p123.x) * 0.5;
    mid.y = (p012.y + p123.y) * 0.5;
    first[0] = p[0];
    first[1] = p01;
    first[2] = p012;
    first[3] = mid;
    second[0] = mid;
    second[1] = p123;
    second[2] = p23;
    second[3] = p[3];
}

static double
controlPolygonLength(const Point (&p)[4])
{
    double length = 0.;

    for (int i = 0; i < 3; ++i) {
        const double dx = p[i + 1].x - p[i].x;
        const double dy = p[i + 1].y - p[i].y;
        length += std::sqrt(dx * dx + dy * dy);
    }

    return length;
}

void
Bezier::sampleSegmentInWindow(const Point (&shape)[4],
                              const Point (*feather)[4],
                              double pointsPerPixel,
                              const RectD& window,
                              std::vector<double>* parameters)
{
    // A piece of the segment, from t0 to t0 + dt: its control points, and those of its feather piece. The pieces are
    // halved depth first, so that the parameters come out in increasing order.
    struct Piece
    {
        Point shape[4];
        Point feather[4];
        double t0, dt;
        int depth;
    };
    // At most 52 halvings: a piece is then 2^-52 long in t, the spacing of the doubles in [0.5, 1), and t0 + dt is still
    // a parameter after t0. Far before that depth, the control points are a few times the window's size around it
    // (about 40 halvings bring 4e14 pixels down to 500).
    const int kMaxDepth = 52;
    // a visible piece is sampled once its control points are within the size of the window around it: its control
    // polygon is then at most a few times as long as the window is large
    const double leafMargin = std::max( window.width(), window.height() );
    std::vector<Piece> stack(1);

    std::copy(shape, shape + 4, stack[0].shape);
    if (feather) {
        std::copy(*feather, *feather + 4, stack[0].feather);
    }
    stack[0].t0 = 0.;
    stack[0].dt = 1.;
    stack[0].depth = 0;
    parameters->clear();
    while ( !stack.empty() ) {
        const Piece piece = stack.back();
        stack.pop_back();
        const RectD box = controlPointsBox( piece.shape, feather ? &piece.feather : NULL );
        const bool culled = box.x2 < window.x1 || box.x1 > window.x2 || box.y2 < window.y1 || box.y1 > window.y2;
        if ( culled || (piece.depth >= kMaxDepth) ) {
            // the chord of the piece, outside window (or, after kMaxDepth halvings, a piece that the parameters can't
            // place any better)
            parameters->push_back(piece.t0);
        } else if ( boxIsWithin(box, window, leafMargin) ) {
            double length = controlPolygonLength(piece.shape);
            if (feather) {
                length = std::max( length, controlPolygonLength(piece.feather) );
            }
            const int n = (int)std::max(std::ceil(length * pointsPerPixel), 1.);
            for (int i = 0; i < n; ++i) {
                parameters->push_back(piece.t0 + piece.dt * i / n);
            }
        } else {
            Piece first, second;
            halveSegment(piece.shape, first.shape, second.shape);
            if (feather) {
                halveSegment(piece.feather, first.feather, second.feather);
            }
            first.dt = second.dt = piece.dt * 0.5;
            first.t0 = piece.t0;
            second.t0 = piece.t0 + first.dt;
            first.depth = second.depth = piece.depth + 1;
            // the second half is popped after the first one
            stack.push_back(second);
            stack.push_back(first);
        }
    }
    parameters->push_back(1.);
} // Bezier::sampleSegmentInWindow

std::pair<double, double>
Bezier::visiblePortionInWindow(const std::vector<Point>& freePoints,
                               const std::vector<double>& freeKeys,
                               const std::vector<Point>& points,
                               const std::vector<double>& keys,
                               double start,
                               double end,
                               bool byCount)
{
    assert( freePoints.size() == freeKeys.size() && points.size() == keys.size() );
    const std::pair<double, double> nothing(1., 0.);
    if ( (keys == freeKeys) || freePoints.empty() || points.empty() ) {
        return std::make_pair(start, end); // the same samples
    }
    const std::size_t n = points.size();
    if (byCount) {
        const std::size_t nf = freePoints.size();
        const double first = std::floor(nf * std::max(start, 0.));
        const double last = std::ceil(nf * std::min(end, 1.)) - 1.;
        if ( (last < first) || (first >= nf) ) {
            return nothing;
        }
        // the samples in the window from the first one at or after the first sample kept, to the last one at or
        // before the last sample kept; floor(n s) and ceil(n e) - 1 give them back
        const std::size_t i = std::lower_bound( keys.begin(), keys.end(), freeKeys[(std::size_t)first] ) - keys.begin();
        const std::size_t j = std::upper_bound( keys.begin(), keys.end(), freeKeys[(std::size_t)last] ) - keys.begin();
        if ( (i >= n) || (j <= i) ) {
            return nothing;
        }

        return std::make_pair( (i + 0.5) / n, (j - 0.5) / n );
    }
    const auto lengths = [](const std::vector<Point>& p) {
        std::vector<double> along(p.size(), 0.);
        for (std::size_t i = 1; i < p.size(); ++i) {
            along[i] = along[i - 1] + std::hypot(p[i].x - p[i - 1].x, p[i].y - p[i - 1].y);
        }

        return along;
    };
    const std::vector<double> freeAlong = lengths(freePoints);
    const std::vector<double> along = lengths(points);
    if ( !(along.back() > 0.) ) {
        return std::make_pair(start, end);
    }
    // y at x, from the samples xs and ys, linear between them, xs not decreasing
    const auto interpolate = [](const std::vector<double>& xs, const std::vector<double>& ys, double x) {
        const std::size_t i = std::lower_bound(xs.begin(), xs.end(), x) - xs.begin();
        if (i == 0) {
            return ys.front();
        }
        if ( i == xs.size() ) {
            return ys.back();
        }
        const double u = (xs[i] > xs[i - 1]) ? (x - xs[i - 1]) / (xs[i] - xs[i - 1]) : 0.;

        return ys[i - 1] + u * (ys[i] - ys[i - 1]);
    };
    // the length along the samples in the window at the key of the cut, at its length along the samples without it
    const auto cut = [&](double fraction) {
        return interpolate( keys, along, interpolate(freeAlong, freeKeys, fraction * freeAlong.back()) ) / along.back();
    };

    return std::make_pair( (start > 0.) ? cut(start) : start, (end < 1.) ? cut(end) : end );
} // Bezier::visiblePortionInWindow

// The Euclidean images of the control points of the segment from 'first' to 'last' at 'time', in pixels at
// mipmapLevel. Returns false if one has no finite image (the caller checked controlPointsHaveFiniteImage()).
static bool
segmentControlPoints(bool useGuiCurves,
                     const BezierCP & first,
                     const BezierCP & last,
                     double time,
                     ViewIdx view,
                     unsigned int mipmapLevel,
                     const Transform::Matrix3x3& transform,
                     Point (&pE)[4])
{
    Transform::Point3D p0M, p1M, p2M, p3M;

    try {
        first.getPositionAtTime(useGuiCurves, time, view, &p0M.x, &p0M.y);
        first.getRightBezierPointAtTime(useGuiCurves, time, view, &p1M.x, &p1M.y);
        last.getPositionAtTime(useGuiCurves, time, view, &p3M.x, &p3M.y);
        last.getLeftBezierPointAtTime(useGuiCurves, time, view, &p2M.x, &p2M.y);
    } catch (const std::exception & e) {
        assert(false);
    }

    p0M.z = p1M.z = p2M.z = p3M.z = 1;

    const Transform::Point3D pM[4] = {
        matApply(transform, p0M), matApply(transform, p1M),
        matApply(transform, p2M), matApply(transform, p3M)
    };
    if ( !segmentToEuclidean(pM, pE) ) {
        return false;
    }

    if (mipmapLevel > 0) {
        int pot = 1 << mipmapLevel;
        for (int i = 0; i < 4; ++i) {
            pE[i].x /= pot;
            pE[i].y /= pot;
        }
    }

    return true;
}

// the points of the segment p at parameters
static void
appendSegmentPoints(const Point (&p)[4],
                    const std::vector<double>& parameters,
                    std::list<ParametricPoint >* points)
{
    Point cur;

    for (double t : parameters) {
        ParametricPoint pt;
        pt.t = t;
        Bezier::bezierPoint(p[0], p[1], p[2], p[3], t, &cur);
        pt.x = cur.x;
        pt.y = cur.y;
        points->push_back(pt);
    }
}

// nbPointsPerSegment points of the segment p, at evenly spaced parameters
static void
appendEvenlySpacedSegmentPoints(const Point (&p)[4],
                                int nbPointsPerSegment,
                                std::list<ParametricPoint >* points)
{
    double incr = 1. / (double)(nbPointsPerSegment - 1);
    Point cur;

    for (int i = 0; i < nbPointsPerSegment; ++i) {
        ParametricPoint pt;
        pt.t = incr * i;
        Bezier::bezierPoint(p[0], p[1], p[2], p[3], pt.t, &cur);
        pt.x = cur.x;
        pt.y = cur.y;
        points->push_back(pt);
    }
}

// compute nbPointsperSegment points and update the bbox bounding box for the Bezier
// segment from 'first' to 'last' evaluated at 'time'
// If nbPointsPerSegment is -1 then it will be automatically computed, and window (if not null) is the render window
// (Bezier::evaluateAtTime_DeCasteljau_autoNbPoints())
static void
bezierSegmentEval(bool useGuiCurves,
                  const BezierCP & first,
                  const BezierCP & last,
                  double time,
                  ViewIdx view,
                  unsigned int mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                  int nbPointsPerSegment,
#else
                  double errorScale,
#endif
                  const Transform::Matrix3x3& transform,
                  std::list<ParametricPoint >* points, ///< output
                  RectD* bbox = NULL, ///< input/output (optional)
                  const RectD* window = NULL)
{
    Point pE[4];
    if ( !segmentControlPoints(useGuiCurves, first, last, time, view, mipmapLevel, transform, pE) ) {
        // the caller checked controlPointsHaveFiniteImage()
        assert(false);

        return;
    }
    Point& p0 = pE[0];
    Point& p1 = pE[1];
    Point& p2 = pE[2];
    Point& p3 = pE[3];

#ifdef ROTO_BEZIER_EVAL_ITERATIVE
    if (nbPointsPerSegment == -1) {
        if ( window && !Bezier::segmentIsNearWindow(pE, NULL, *window) ) {
            // far from the render window (e.g. near the line at infinity of a perspective extra matrix): the points
            // follow the part of the segment in the window, at the same density as below
            std::vector<double> parameters;
            Bezier::sampleSegmentInWindow(pE, NULL, 0.25, *window, &parameters);
            appendSegmentPoints(pE, parameters, points);
            if (bbox) {
                Bezier::bezierPointBboxUpdate(p0,  p1,  p2,  p3, bbox);
            }

            return;
        }
        /*
         * Approximate the necessary number of line segments, using http://antigrain.com/research/adaptive_bezier/
         */
        double dx1, dy1, dx2, dy2, dx3, dy3;
        dx1 = p1.x - p0.x;
        dy1 = p1.y - p0.y;
        dx2 = p2.x - p1.x;
        dy2 = p2.y - p1.y;
        dx3 = p3.x - p2.x;
        dy3 = p3.y - p2.y;
        double length = std::sqrt(dx1 * dx1 + dy1 * dy1) +
                        std::sqrt(dx2 * dx2 + dy2 * dy2) +
                        std::sqrt(dx3 * dx3 + dy3 * dy3);
        // Without a render window, at most kMaxPointsPerSegment points, so that the conversion to int can't
        // overflow for a segment that goes near the line at infinity of a perspective extra matrix: the usual density
        // (one point per 4 px of control-polygon length, an upper bound of the arc length) is kept up to
        // 4 * kMaxPointsPerSegment px (400 000 px, far beyond any image). A segment near the render window has fewer
        // points than that.
        const double kMaxPointsPerSegment = 100000.;
        nbPointsPerSegment = (int)std::min(std::max(length * 0.25, 2.), kMaxPointsPerSegment);
    }

    appendEvenlySpacedSegmentPoints(pE, nbPointsPerSegment, points);
#else
    static const int maxRecursion = 32;
    recursiveBezier(p0, p1, p2, p3, errorScale, maxRecursion, points);
#endif
    if (bbox) {
        Bezier::bezierPointBboxUpdate(p0,  p1,  p2,  p3, bbox);
    }
} // bezierSegmentEval

/**
 * @brief Determines if the point (x,y) lies on the bezier curve segment defined by first and last.
 * @returns True if the point is close (according to the acceptance) to the curve, false otherwise.
 * @param param[out] It is set to the parametric value at which the subdivision of the bezier segment
 * yields the closest point to (x,y) on the curve.
 **/
static bool
bezierSegmentMeetsPoint(bool useGuiCurves,
                        const BezierCP & first,
                        const BezierCP & last,
                        const Transform::Matrix3x3& transform,
                        double time,
                        ViewIdx view,
                        double x,
                        double y,
                        double distance,
                        double *param) ///< output
{
    Transform::Point3D p0, p1, p2, p3;

    p0.z = p1.z = p2.z = p3.z = 1;

    first.getPositionAtTime(useGuiCurves, time, view, &p0.x, &p0.y);
    first.getRightBezierPointAtTime(useGuiCurves, time, view, &p1.x, &p1.y);
    last.getPositionAtTime(useGuiCurves, time, view, &p3.x, &p3.y);
    last.getLeftBezierPointAtTime(useGuiCurves, time, view, &p2.x, &p2.y);

    // the segment is evaluated as bezierSegmentEval() does, from the Euclidean images of its control points (#1943)
    if ( !Transform::mapPoint(transform, &p0) || !Transform::mapPoint(transform, &p1) ||
         !Transform::mapPoint(transform, &p2) || !Transform::mapPoint(transform, &p3) ) {
        return false;
    }

    ///Use the control polygon to approximate segment length
    double length = ( std::sqrt( (p1.x - p0.x) * (p1.x - p0.x) + (p1.y - p0.y) * (p1.y - p0.y) ) +
                      std::sqrt( (p2.x - p1.x) * (p2.x - p1.x) + (p2.y - p1.y) * (p2.y - p1.y) ) +
                      std::sqrt( (p3.x - p2.x) * (p3.x - p2.x) + (p3.y - p2.y) * (p3.y - p2.y) ) );
    // increment is the distance divided by the  segment length
    double incr = length == 0. ? 1. : distance / length;
    Point p02d, p12d, p22d, p32d;
    {
        p02d.x = p0.x; p02d.y = p0.y;
        p12d.x = p1.x; p12d.y = p1.y;
        p22d.x = p2.x; p22d.y = p2.y;
        p32d.x = p3.x; p32d.y = p3.y;
    }
    ///the minimum square distance between a decasteljau point an the given (x,y) point
    ///we save a sqrt call
    double sqDistance = distance * distance;
    double minSqDistance = std::numeric_limits<double>::max();
    double tForMin = -1.;
    // 1/incr = 0.9 -> 2 points   +                + o
    // 1/incr = 1.0 -> 2 points   +                o
    // 1/incr = 1.1 -> 3 points   +              o +
    // 1/incr = 2.0 -> 3 points   +        o       o
    // 1/incr = 2.1 -> 4 points   +       o       o+
    int nbPoints = std::ceil(1. / incr) + 1;
    for (int i = 0; i < nbPoints; ++i) {
        double t = std::min(i * incr, 1.);
        // the last point should be t == 1;
        assert( t < 1 || (t == 1. && i == nbPoints - 1) );
        Point p;
        Bezier::bezierPoint(p02d, p12d, p22d, p32d, t, &p);
        double sqdist = (p.x - x) * (p.x - x) + (p.y - y) * (p.y - y);
        if ( (sqdist <= sqDistance) && (sqdist < minSqDistance) ) {
            minSqDistance = sqdist;
            tForMin = t;
        }
    }

    if (minSqDistance <= sqDistance) {
        *param = tForMin;

        return true;
    }

    return false;
} // bezierSegmentMeetsPoint

static bool
isPointCloseTo(bool useGuiCurves,
               double time,
               ViewIdx view,
               const BezierCP & p,
               double x,
               double y,
               const Transform::Matrix3x3& transform,
               double acceptance)
{
    Transform::Point3D pos;

    pos.z = 1;
    p.getPositionAtTime(useGuiCurves, time, view, &pos.x, &pos.y);
    if ( !Transform::mapPoint(transform, &pos) ) {
        return false;
    }
    if ( ( pos.x >= (x - acceptance) ) && ( pos.x <= (x + acceptance) ) && ( pos.y >= (y - acceptance) ) && ( pos.y <= (y + acceptance) ) ) {
        return true;
    }

    return false;
}

static bool
bezierSegmenEqual(bool useGuiCurves,
                  double time,
                  ViewIdx view,
                  const BezierCP & p0,
                  const BezierCP & p1,
                  const BezierCP & s0,
                  const BezierCP & s1)
{
    double prevX, prevY, prevXF, prevYF;
    double nextX, nextY, nextXF, nextYF;

    p0.getPositionAtTime(useGuiCurves, time, view, &prevX, &prevY);
    p1.getPositionAtTime(useGuiCurves, time, view, &nextX, &nextY);
    s0.getPositionAtTime(useGuiCurves, time, view, &prevXF, &prevYF);
    s1.getPositionAtTime(useGuiCurves, time, view, &nextXF, &nextYF);
    if ( (prevX != prevXF) || (prevY != prevYF) || (nextX != nextXF) || (nextY != nextYF) ) {
        return true;
    } else {
        ///check derivatives
        double prevRightX, prevRightY, nextLeftX, nextLeftY;
        double prevRightXF, prevRightYF, nextLeftXF, nextLeftYF;
        p0.getRightBezierPointAtTime(useGuiCurves, time, view, &prevRightX, &prevRightY);
        p1.getLeftBezierPointAtTime(useGuiCurves, time, view, &nextLeftX, &nextLeftY);
        s0.getRightBezierPointAtTime(useGuiCurves, time, view, &prevRightXF, &prevRightYF);
        s1.getLeftBezierPointAtTime(useGuiCurves, time, view, &nextLeftXF, &nextLeftYF);
        if ( (prevRightX != prevRightXF) || (prevRightY != prevRightYF) || (nextLeftX != nextLeftXF) || (nextLeftY != nextLeftYF) ) {
            return true;
        } else {
            return false;
        }
    }
}

////////////////////////////////////Bezier////////////////////////////////////

namespace  {
enum SplineChangedReason
{
    DERIVATIVES_CHANGED = 0,
    CONTROL_POINT_CHANGED = 1
};
}


Bezier::Bezier(const RotoContextPtr& ctx,
               const std::string & name,
               const RotoLayerPtr& parent,
               bool isOpenBezier)
    : RotoDrawableItem(ctx, name, parent, false)
    , _imp( new BezierPrivate(isOpenBezier) )
{
}

bool
Bezier::isOpenBezier() const
{
    return _imp->isOpenBezier;
}

bool
Bezier::dequeueGuiActions()
{
    bool mustCopy;
    {
        QMutexLocker k2(&_imp->guiCopyMutex);
        mustCopy = _imp->mustCopyGui;
        if (mustCopy) {
            _imp->mustCopyGui = false;
        }
    }
    if (mustCopy) {
        QMutexLocker k(&itemMutex);
        BezierPtr this_shared = std::dynamic_pointer_cast<Bezier>( shared_from_this() );
        assert(this_shared);
        BezierCPs::iterator fit = _imp->featherPoints.begin();
        for (BezierCPs::iterator it = _imp->points.begin(); it != _imp->points.end(); ++it, ++fit) {
            (*it)->cloneGuiCurvesToInternalCurves();
            (*fit)->cloneGuiCurvesToInternalCurves();
        }

        _imp->isClockwiseOriented = _imp->guiIsClockwiseOriented;
        _imp->isClockwiseOrientedStatic = _imp->guiIsClockwiseOrientedStatic;
    }
    if (mustCopy) {
        // without the lock: it computes the hash of the Roto node again, which goes through its items
        incrementNodesAge();
    }

    return mustCopy;
}

void
Bezier::copyInternalPointsToGuiPoints()
{
    assert( !itemMutex.tryLock() );
    BezierPtr this_shared = std::dynamic_pointer_cast<Bezier>( shared_from_this() );
    assert(this_shared);
    BezierCPs::iterator fit = _imp->featherPoints.begin();
    for (BezierCPs::iterator it = _imp->points.begin(); it != _imp->points.end(); ++it, ++fit) {
        (*it)->cloneInternalCurvesToGuiCurves();
        (*fit)->cloneInternalCurvesToGuiCurves();
    }
    _imp->guiIsClockwiseOriented = _imp->isClockwiseOriented;
    _imp->guiIsClockwiseOrientedStatic = _imp->isClockwiseOrientedStatic;
}

bool
Bezier::canSetInternalPoints() const
{
    return !getContext()->getNode()->isNodeRendering();
}

bool
Bezier::canSetInternalPointsOrQueueCopy()
{
    const RotoContextPtr context = getContext();
    const NodePtr node = context ? context->getNode() : NodePtr();

    if ( !node || !node->isNodeRendering() ) {
        return true;
    }
    _imp->setMustCopyGuiBezier(true);

    return false;
}

void
Bezier::clearAllPoints()
{
    removeAnimation();
    QMutexLocker k(&itemMutex);
    _imp->points.clear();
    _imp->featherPoints.clear();
    _imp->isClockwiseOriented.clear();
    _imp->guiIsClockwiseOriented.clear();
    _imp->finished = false;
}

void
Bezier::clone(const RotoItem* other)
{
    BezierPtr this_shared = std::dynamic_pointer_cast<Bezier>( shared_from_this() );

    assert(this_shared);

    const Bezier* otherBezier = dynamic_cast<const Bezier*>(other);
    if (!otherBezier) {
        return;
    }

    Q_EMIT aboutToClone();
    {
        bool useFeather = otherBezier->useFeatherPoints();
        QMutexLocker l(&itemMutex);
        assert(otherBezier->_imp->featherPoints.size() == otherBezier->_imp->points.size() || !useFeather);

        bool useGuiCurve = !canSetInternalPoints();
        if (useGuiCurve) {
            _imp->setMustCopyGuiBezier(true);
        }

        _imp->featherPoints.clear();
        _imp->points.clear();
        BezierCPs::const_iterator itF = otherBezier->_imp->featherPoints.begin();
        for (BezierCPs::const_iterator it = otherBezier->_imp->points.begin(); it != otherBezier->_imp->points.end(); ++it) {
            BezierCPPtr cp = std::make_shared<BezierCP>(this_shared);
            cp->clone(**it);
            _imp->points.push_back(cp);
            if (useFeather) {
                BezierCPPtr fp = std::make_shared<FeatherPoint>(this_shared);
                fp->clone(**itF);
                _imp->featherPoints.push_back(fp);
                ++itF;
            }
        }

        if (!useGuiCurve) {
            copyInternalPointsToGuiPoints();
        }

        _imp->isOpenBezier = otherBezier->_imp->isOpenBezier;
        _imp->finished = otherBezier->_imp->finished && !_imp->isOpenBezier;
    }
    incrementNodesAge();
    refreshPolygonOrientation(false);
    RotoDrawableItem::clone(other);
    Q_EMIT cloned();
}

Bezier::~Bezier()
{
}

BezierCPPtr
Bezier::addControlPoint(double x,
                        double y,
                        double time)
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    if ( isCurveFinished() ) {
        return BezierCPPtr();
    }


    bool useGuiCurve = !canSetInternalPoints();
    if (useGuiCurve) {
        _imp->setMustCopyGuiBezier(true);
    }

    double keyframeTime;
    ///if the curve is empty make a new keyframe at the current timeline's time
    ///otherwise re-use the time at which the keyframe was set on the first control point
    BezierCPPtr p;
    BezierPtr this_shared = std::dynamic_pointer_cast<Bezier>( shared_from_this() );
    assert(this_shared);
    bool autoKeying = getContext()->isAutoKeyingEnabled();
    {
        QMutexLocker l(&itemMutex);
        assert(!_imp->finished);
        if ( _imp->points.empty() ) {
            keyframeTime = time;
        } else {
            keyframeTime = _imp->points.front()->getKeyframeTime(useGuiCurve, 0);
            if (keyframeTime == std::numeric_limits<int>::max()) {
                keyframeTime = getContext()->getTimelineCurrentTime();
            }
        }

        p = std::make_shared<BezierCP>(this_shared);
        if (autoKeying) {
            p->setPositionAtTime(useGuiCurve, keyframeTime, x, y);
            p->setLeftBezierPointAtTime(useGuiCurve, keyframeTime, x, y);
            p->setRightBezierPointAtTime(useGuiCurve, keyframeTime, x, y);
        } else {
            p->setStaticPosition(useGuiCurve, x, y);
            p->setLeftBezierStaticPosition(useGuiCurve, x, y);
            p->setRightBezierStaticPosition(useGuiCurve, x, y);
        }
        _imp->points.insert(_imp->points.end(), p);

        if ( useFeatherPoints() ) {
            BezierCPPtr fp = std::make_shared<FeatherPoint>(this_shared);
            if (autoKeying) {
                fp->setPositionAtTime(useGuiCurve, keyframeTime, x, y);
                fp->setLeftBezierPointAtTime(useGuiCurve, keyframeTime, x, y);
                fp->setRightBezierPointAtTime(useGuiCurve, keyframeTime, x, y);
            } else {
                fp->setStaticPosition(useGuiCurve, x, y);
                fp->setLeftBezierStaticPosition(useGuiCurve, x, y);
                fp->setRightBezierStaticPosition(useGuiCurve, x, y);
            }
            _imp->featherPoints.insert(_imp->featherPoints.end(), fp);
        }

        if (!useGuiCurve) {
            copyInternalPointsToGuiPoints();
        }
    }

    incrementNodesAge();

    return p;
} // Bezier::addControlPoint

BezierCPPtr
Bezier::addControlPointAfterIndex(int index,
                                  double t)
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    BezierPtr this_shared = std::dynamic_pointer_cast<Bezier>( shared_from_this() );
    assert(this_shared);

    BezierCPPtr p = std::make_shared<BezierCP>(this_shared);
    BezierCPPtr fp;
    bool useGuiCurve = !canSetInternalPoints();
    if (useGuiCurve) {
        _imp->setMustCopyGuiBezier(true);
    }

    if ( useFeatherPoints() ) {
        fp = std::make_shared<FeatherPoint>(this_shared);
    }
    {
        QMutexLocker l(&itemMutex);

        if ( ( index >= (int)_imp->points.size() ) || (index < -1) ) {
            throw std::invalid_argument("Spline control point index out of range.");
        }


        ///we set the new control point position to be in the exact position the curve would have at each keyframe
        std::set<double> existingKeyframes;
        _imp->getKeyframeTimes(useGuiCurve, &existingKeyframes);

        BezierCPs::const_iterator prev, next, prevF, nextF;
        if (index == -1) {
            prev = _imp->points.end();
            if ( prev != _imp->points.begin() ) {
                --prev;
            }
            next = _imp->points.begin();

            if ( useFeatherPoints() ) {
                prevF = _imp->featherPoints.end();
                if ( prevF != _imp->featherPoints.begin() ) {
                    --prevF;
                }
                nextF = _imp->featherPoints.begin();
            }
        } else {
            prev = _imp->atIndex(index);
            next = prev;
            if ( next != _imp->points.end() ) {
                ++next;
            }
            if ( _imp->finished && ( next == _imp->points.end() ) ) {
                next = _imp->points.begin();
            }
            assert( next != _imp->points.end() );

            if ( useFeatherPoints() ) {
                prevF = _imp->featherPoints.begin();
                std::advance(prevF, index);
                nextF = prevF;
                if ( nextF != _imp->featherPoints.end() ) {
                    ++nextF;
                }
                if ( _imp->finished && ( nextF == _imp->featherPoints.end() ) ) {
                    nextF = _imp->featherPoints.begin();
                }
            }
        }


        for (std::set<double>::iterator it = existingKeyframes.begin(); it != existingKeyframes.end(); ++it) {
            Point p0, p1, p2, p3;
            (*prev)->getPositionAtTime(useGuiCurve, *it, ViewIdx(0), &p0.x, &p0.y);
            (*prev)->getRightBezierPointAtTime(useGuiCurve, *it, ViewIdx(0), &p1.x, &p1.y);
            (*next)->getPositionAtTime(useGuiCurve, *it, ViewIdx(0), &p3.x, &p3.y);
            (*next)->getLeftBezierPointAtTime(useGuiCurve, *it, ViewIdx(0), &p2.x, &p2.y);

            Point p0f;
            Point p1f;
            if (useFeatherPoints() && prevF != _imp->featherPoints.end() && *prevF) {
                (*prevF)->getPositionAtTime(useGuiCurve, *it, ViewIdx(0), &p0f.x, &p0f.y);
                (*prevF)->getRightBezierPointAtTime(useGuiCurve, *it, ViewIdx(0), &p1f.x, &p1f.y);
            } else {
                p0f = p0;
                p1f = p1;
            }
            Point p2f;
            Point p3f;
            if (useFeatherPoints() && nextF != _imp->featherPoints.end() && *nextF) {
                (*nextF)->getPositionAtTime(useGuiCurve, *it, ViewIdx(0), &p3f.x, &p3f.y);
                (*nextF)->getLeftBezierPointAtTime(useGuiCurve, *it, ViewIdx(0), &p2f.x, &p2f.y);
            } else {
                p2f = p2;
                p3f = p3;
            }

            Point dest;
            Point p0p1, p1p2, p2p3, p0p1_p1p2, p1p2_p2p3;
            bezierFullPoint(p0, p1, p2, p3, t, &p0p1, &p1p2, &p2p3, &p0p1_p1p2, &p1p2_p2p3, &dest);

            Point destf;
            Point p0p1f, p1p2f, p2p3f, p0p1_p1p2f, p1p2_p2p3f;
            bezierFullPoint(p0f, p1f, p2f, p3f, t, &p0p1f, &p1p2f, &p2p3f, &p0p1_p1p2f, &p1p2_p2p3f, &destf);

            //update prev and next inner control points
            (*prev)->setRightBezierPointAtTime(useGuiCurve, *it, p0p1.x, p0p1.y);
            (*next)->setLeftBezierPointAtTime(useGuiCurve, *it, p2p3.x, p2p3.y);

            if ( useFeatherPoints() ) {
                if (prevF != _imp->featherPoints.end() && *prevF) {
                    (*prevF)->setRightBezierPointAtTime(useGuiCurve, *it, p0p1f.x, p0p1f.y);
                }
                if (nextF != _imp->featherPoints.end() && *nextF) {
                    (*nextF)->setLeftBezierPointAtTime(useGuiCurve, *it, p2p3f.x, p2p3f.y);
                }
            }


            p->setPositionAtTime(useGuiCurve, *it, dest.x, dest.y);
            ///The left control point of p is p0p1_p1p2 and the right control point is p1p2_p2p3
            p->setLeftBezierPointAtTime(useGuiCurve, *it, p0p1_p1p2.x, p0p1_p1p2.y);
            p->setRightBezierPointAtTime(useGuiCurve, *it, p1p2_p2p3.x, p1p2_p2p3.y);

            if ( useFeatherPoints() ) {
                fp->setPositionAtTime(useGuiCurve, *it, destf.x, destf.y);
                fp->setLeftBezierPointAtTime(useGuiCurve, *it, p0p1_p1p2f.x, p0p1_p1p2f.y);
                fp->setRightBezierPointAtTime(useGuiCurve, *it, p1p2_p2p3f.x, p1p2_p2p3f.y);
            }
        }

        ///if there's no keyframes
        if ( existingKeyframes.empty() ) {
            Point p0, p1, p2, p3;

            (*prev)->getPositionAtTime(useGuiCurve, 0, ViewIdx(0), &p0.x, &p0.y);
            (*prev)->getRightBezierPointAtTime(useGuiCurve, 0, ViewIdx(0), &p1.x, &p1.y);
            (*next)->getPositionAtTime(useGuiCurve, 0, ViewIdx(0), &p3.x, &p3.y);
            (*next)->getLeftBezierPointAtTime(useGuiCurve, 0, ViewIdx(0), &p2.x, &p2.y);


            Point dest;
            Point p0p1, p1p2, p2p3, p0p1_p1p2, p1p2_p2p3;
            bezierFullPoint(p0, p1, p2, p3, t, &p0p1, &p1p2, &p2p3, &p0p1_p1p2, &p1p2_p2p3, &dest);

            //update prev and next inner control points
            (*prev)->setRightBezierStaticPosition(useGuiCurve, p0p1.x, p0p1.y);
            (*next)->setLeftBezierStaticPosition(useGuiCurve, p2p3.x, p2p3.y);

            if ( useFeatherPoints() ) {
                (*prevF)->setRightBezierStaticPosition(useGuiCurve, p0p1.x, p0p1.y);
                (*nextF)->setLeftBezierStaticPosition(useGuiCurve, p2p3.x, p2p3.y);
            }

            p->setStaticPosition(useGuiCurve, dest.x, dest.y);
            ///The left control point of p is p0p1_p1p2 and the right control point is p1p2_p2p3
            p->setLeftBezierStaticPosition(useGuiCurve, p0p1_p1p2.x, p0p1_p1p2.y);
            p->setRightBezierStaticPosition(useGuiCurve, p1p2_p2p3.x, p1p2_p2p3.y);

            if ( useFeatherPoints() ) {
                fp->setStaticPosition(useGuiCurve, dest.x, dest.y);
                fp->setLeftBezierStaticPosition(useGuiCurve, p0p1_p1p2.x, p0p1_p1p2.y);
                fp->setRightBezierStaticPosition(useGuiCurve, p1p2_p2p3.x, p1p2_p2p3.y);
            }
        }


        // the width and feather of an open shape at t, which sampleOpenSpline() interpolates by t: the shape keeps its
        // look
        p->setOpenSplineWidth( (1. - t) * (*prev)->getOpenSplineWidth() + t * (*next)->getOpenSplineWidth() );
        p->setOpenSplineFeather( (1. - t) * (*prev)->getOpenSplineFeather() + t * (*next)->getOpenSplineFeather() );

        ////Insert the point into the container
        if (index != -1) {
            BezierCPs::iterator it = _imp->points.begin();
            ///it will point at the element right after index
            std::advance(it, index + 1);
            _imp->points.insert(it, p);

            if ( useFeatherPoints() ) {
                ///insert the feather point
                BezierCPs::iterator itF = _imp->featherPoints.begin();
                std::advance(itF, index + 1);
                _imp->featherPoints.insert(itF, fp);
            }
        } else {
            _imp->points.push_front(p);
            if ( useFeatherPoints() ) {
                _imp->featherPoints.push_front(fp);
            }
        }


        ///If auto-keying is enabled, set a new keyframe
        int currentTime = getContext()->getTimelineCurrentTime();
        if ( !_imp->hasKeyframeAtTime(useGuiCurve, currentTime) && getContext()->isAutoKeyingEnabled() ) {
            l.unlock();
            setKeyframe(currentTime);
            l.relock();
        }
        if (!useGuiCurve) {
            copyInternalPointsToGuiPoints();
        }
    }

    incrementNodesAge();

    return p;
} // addControlPointAfterIndex

int
Bezier::getControlPointsCount() const
{
    QMutexLocker l(&itemMutex);

    return (int)_imp->points.size();
}

int
Bezier::isPointOnCurve(double x,
                       double y,
                       double distance,
                       double *t,
                       bool* feather) const
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    double time = getContext()->getTimelineCurrentTime();
    // a shape that crosses the line at infinity of its perspective transform draws nothing, and has nothing to hit
    // (#1943)
    if ( !hasFiniteImageAtTime(true, time) ) {
        return -1;
    }
    Transform::Matrix3x3 transform;
    getTransformAtTime(time, &transform);

    QMutexLocker l(&itemMutex);

    ///special case: if the curve has only 1 control point, just check if the point
    ///is nearby that sole control point
    if (_imp->points.size() == 1) {
        const BezierCPPtr & cp = _imp->points.front();
        if ( isPointCloseTo(true, time, ViewIdx(0), *cp, x, y, transform, distance) ) {
            *feather = false;

            return 0;
        } else {
            if ( useFeatherPoints() ) {
                ///do the same with the feather points
                const BezierCPPtr & fp = _imp->featherPoints.front();
                if ( isPointCloseTo(true, time, ViewIdx(0), *fp, x, y, transform, distance) ) {
                    *feather = true;

                    return 0;
                }
            }
        }

        return -1;
    }

    ///For each segment find out if the point lies on the bezier
    int index = 0;
    bool useFeather = useFeatherPoints();

    assert( _imp->featherPoints.size() == _imp->points.size() || !useFeather);

    BezierCPs::const_iterator fp = _imp->featherPoints.begin();
    for (BezierCPs::const_iterator it = _imp->points.begin(); it != _imp->points.end(); ++it, ++index) {
        BezierCPs::const_iterator next = it;
        BezierCPs::const_iterator nextFp = fp;

        if ( useFeather && ( nextFp != _imp->featherPoints.end() ) ) {
            ++nextFp;
        }
        if ( next != _imp->points.end() ) {
            ++next;
        }
        if ( next == _imp->points.end() ) {
            if (!_imp->finished) {
                return -1;
            } else {
                next = _imp->points.begin();
                if (useFeather) {
                    nextFp = _imp->featherPoints.begin();
                }
            }
        }
        if ( bezierSegmentMeetsPoint(true, *(*it), *(*next), transform, time, ViewIdx(0), x, y, distance, t) ) {
            *feather = false;

            return index;
        }

        if ( useFeather && bezierSegmentMeetsPoint(true, **fp, **nextFp, transform, time, ViewIdx(0), x, y, distance, t) ) {
            *feather = true;

            return index;
        }
        if (useFeather) {
            ++fp;
        }
    }


    return -1;
} // isPointOnCurve

void
Bezier::setCurveFinished(bool finished)
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    if (!_imp->isOpenBezier) {
        QMutexLocker l(&itemMutex);
        _imp->finished = finished;
    }

    resetTransformCenter();

    incrementNodesAge();
    refreshPolygonOrientation(false);
}

bool
Bezier::isCurveFinished() const
{
    QMutexLocker l(&itemMutex);

    return _imp->finished;
}

void
Bezier::removeControlPointByIndex(int index)
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );


    {
        QMutexLocker l(&itemMutex);
        BezierCPs::iterator it;
        try {
            it = _imp->atIndex(index);
        } catch (...) {
            ///attempt to remove an unexsiting point
            return;
        }

        _imp->points.erase(it);

        if ( useFeatherPoints() ) {
            BezierCPs::iterator itF = _imp->featherPoints.begin();
            std::advance(itF, index);
            _imp->featherPoints.erase(itF);
        }
    }

    incrementNodesAge();
    refreshPolygonOrientation(false);

    Q_EMIT controlPointRemoved();
}

// Moves a point and its tangents by (dx, dy) where the shape's transform trans (of inverse invTrans) sends them, with
// the perspective divides (Transform::movePointThrough(), #1943). Returns false, and nothing moves, if one of them has
// no Euclidean image.
static bool
movePointAndTangentsThrough(const Transform::Matrix3x3& trans,
                            const Transform::Matrix3x3& invTrans,
                            double dx,
                            double dy,
                            Transform::Point3D* p,
                            Transform::Point3D* left,
                            Transform::Point3D* right)
{
    Transform::Point3D q[3] = { *p, *left, *right };

    for (Transform::Point3D& r : q) {
        if ( !Transform::movePointThrough(trans, invTrans, dx, dy, &r) ) {
            return false;
        }
    }
    *p = q[0];
    *left = q[1];
    *right = q[2];

    return true;
}

void
Bezier::movePointByIndexInternal(bool useGuiCurve,
                                 int index,
                                 double time,
                                 double dx,
                                 double dy,
                                 bool onlyFeather)
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    bool rippleEdit = getContext()->isRippleEditEnabled();
    bool autoKeying = getContext()->isAutoKeyingEnabled();
    bool fLinkEnabled = ( onlyFeather ? true : getContext()->isFeatherLinkEnabled() );
    bool keySet = false;
    Transform::Matrix3x3 trans, invTrans;
    getTransformAtTime(time, &trans);
    // a shape that crosses the line at infinity of its perspective transform, or that its transform flattens (no
    // inverse), can't be edited where it is drawn (#1943)
    const double det = Transform::matDeterminant(trans);
    if ( (det == 0.) || !hasFiniteImageAtTime(useGuiCurve, time) ) {
        return;
    }
    invTrans = Transform::matInverse(trans, det);

    {
        QMutexLocker l(&itemMutex);
        Transform::Point3D p, left, right;
        p.z = left.z = right.z = 1;

        BezierCPPtr cp;
        bool isOnKeyframe = false;
        bool moved = false; // whether the point and its tangents have an image, moved by (dx, dy)
        if (!onlyFeather) {
            BezierCPs::iterator it = _imp->points.begin();
            if ( (index < 0) || ( index >= (int)_imp->points.size() ) ) {
                throw std::runtime_error("invalid index");
            }
            std::advance(it, index);
            assert( it != _imp->points.end() );
            cp = *it;
            cp->getPositionAtTime(useGuiCurve, time, ViewIdx(0), &p.x, &p.y);
            isOnKeyframe |= cp->getLeftBezierPointAtTime(useGuiCurve, time, ViewIdx(0), &left.x, &left.y);
            cp->getRightBezierPointAtTime(useGuiCurve, time, ViewIdx(0), &right.x, &right.y);

            moved = movePointAndTangentsThrough(trans, invTrans, dx, dy, &p, &left, &right);
        }

        bool useFeather = useFeatherPoints();
        Transform::Point3D pF, leftF, rightF;
        pF.z = leftF.z = rightF.z = 1;
        BezierCPPtr fp;
        bool movedF = false;
        if (useFeather) {
            BezierCPs::iterator itF = _imp->featherPoints.begin();
            std::advance(itF, index);
            assert( itF != _imp->featherPoints.end() );
            fp = *itF;
            fp->getPositionAtTime(useGuiCurve, time, ViewIdx(0), &pF.x, &pF.y);
            isOnKeyframe |= fp->getLeftBezierPointAtTime(useGuiCurve, time, ViewIdx(0), &leftF.x, &leftF.y);
            fp->getRightBezierPointAtTime(useGuiCurve, time, ViewIdx(0), &rightF.x, &rightF.y);

            movedF = movePointAndTangentsThrough(trans, invTrans, dx, dy, &pF, &leftF, &rightF);
        }

        bool moveFeather = ( fLinkEnabled || ( useFeather && fp && cp->equalsAtTime(useGuiCurve, time, ViewIdx(0), *fp) ) );


        if ( !onlyFeather && moved && (autoKeying || isOnKeyframe) ) {
            assert(cp);
            cp->setPositionAtTime(useGuiCurve, time, p.x, p.y );
            cp->setLeftBezierPointAtTime(useGuiCurve, time, left.x, left.y);
            cp->setRightBezierPointAtTime(useGuiCurve, time, right.x, right.y);
            if (!isOnKeyframe) {
                keySet = true;
            }
        }

        if (moveFeather && useFeather && movedF) {
            if (autoKeying || isOnKeyframe) {
                assert(fp);

                fp->setPositionAtTime(useGuiCurve, time, pF.x, pF.y);
                fp->setLeftBezierPointAtTime(useGuiCurve, time, leftF.x, leftF.y);
                fp->setRightBezierPointAtTime(useGuiCurve, time, rightF.x, rightF.y);
            }
        }

        if (rippleEdit) {
            std::set<double> keyframes;
            _imp->getKeyframeTimes(useGuiCurve, &keyframes);
            for (std::set<double>::iterator it2 = keyframes.begin(); it2 != keyframes.end(); ++it2) {
                if (*it2 == time) {
                    continue;
                }
                if (!onlyFeather) {
                    assert(cp);
                    cp->getPositionAtTime(useGuiCurve, *it2, ViewIdx(0), &p.x, &p.y);
                    cp->getLeftBezierPointAtTime(useGuiCurve, *it2, ViewIdx(0), &left.x, &left.y);
                    cp->getRightBezierPointAtTime(useGuiCurve, *it2, ViewIdx(0), &right.x, &right.y);

                    if ( movePointAndTangentsThrough(trans, invTrans, dx, dy, &p, &left, &right) ) {
                        cp->setPositionAtTime(useGuiCurve, *it2, p.x, p.y );
                        cp->setLeftBezierPointAtTime(useGuiCurve, *it2, left.x, left.y);
                        cp->setRightBezierPointAtTime(useGuiCurve, *it2, right.x, right.y);
                    }
                }
                if (moveFeather && useFeather) {
                    assert(fp);
                    fp->getPositionAtTime(useGuiCurve, *it2, ViewIdx(0), &pF.x, &pF.y);
                    fp->getLeftBezierPointAtTime(useGuiCurve, *it2, ViewIdx(0), &leftF.x, &leftF.y);
                    fp->getRightBezierPointAtTime(useGuiCurve, *it2, ViewIdx(0), &rightF.x, &rightF.y);

                    if ( movePointAndTangentsThrough(trans, invTrans, dx, dy, &pF, &leftF, &rightF) ) {
                        fp->setPositionAtTime(useGuiCurve, *it2, pF.x, pF.y);
                        fp->setLeftBezierPointAtTime(useGuiCurve, *it2, leftF.x, leftF.y);
                        fp->setRightBezierPointAtTime(useGuiCurve, *it2, rightF.x, rightF.y);
                    }
                }
            }
        }
    }

    incrementNodesAge();
    refreshPolygonOrientation(useGuiCurve, time);
    if ( autoKeying && setKeyframeWithoutSignal(time) ) {
        keySet = true;
    }
    if (!useGuiCurve) {
        QMutexLocker k(&itemMutex);
        copyInternalPointsToGuiPoints();
    }
    if (keySet) {
        Q_EMIT keyframeSet(time);
    }
} // movePointByIndexInternal

void
Bezier::setPointByIndexInternal(bool useGuiCurve,
                                int index,
                                double time,
                                double x,
                                double y)
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    Transform::Matrix3x3 trans;
    getTransformAtTime(time, &trans);


    double dx, dy;

    {
        QMutexLocker l(&itemMutex);
        Transform::Point3D p(0., 0., 1.);
        BezierCPPtr cp;
        BezierCPs::const_iterator it = _imp->atIndex(index);
        assert( it != _imp->points.end() );
        cp = *it;
        cp->getPositionAtTime(useGuiCurve, time, ViewIdx(0), &p.x, &p.y);
        if ( !Transform::mapPoint(trans, &p) ) {
            return; // the point has no image: it can't be moved to (x, y)
        }

        dx = x - p.x;
        dy = y - p.y;
    }

    movePointByIndexInternal(useGuiCurve, index, time, dx, dy, false);
} // setPointByIndexInternal

void
Bezier::movePointByIndex(int index,
                         double time,
                         double dx,
                         double dy)
{
    bool useGuiCurve = !canSetInternalPoints();

    if (useGuiCurve) {
        _imp->setMustCopyGuiBezier(true);
    }
    movePointByIndexInternal(useGuiCurve, index, time, dx, dy, false);
} // movePointByIndex

void
Bezier::setPointByIndex(int index,
                        double time,
                        double x,
                        double y)
{
    bool useGuiCurve = !canSetInternalPoints();

    if (useGuiCurve) {
        _imp->setMustCopyGuiBezier(true);
    }
    setPointByIndexInternal(useGuiCurve, index, time, x, y);
} // setPointByIndex

void
Bezier::moveFeatherByIndex(int index,
                           double time,
                           double dx,
                           double dy)
{
    bool useGuiCurve = !canSetInternalPoints();

    if (useGuiCurve) {
        _imp->setMustCopyGuiBezier(true);
    }
    movePointByIndexInternal(useGuiCurve, index, time, dx, dy, true);
} // moveFeatherByIndex

void
Bezier::moveBezierPointInternal(BezierCP* cpParam,
                                BezierCP* fpParam,
                                int index,
                                double time,
                                double lx,
                                double ly,
                                double rx,
                                double ry,
                                double flx,
                                double fly,
                                double frx,
                                double fry,
                                bool isLeft,
                                bool moveBoth,
                                bool breakTangents,
                                bool onlyFeather)
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    bool autoKeying = getContext()->isAutoKeyingEnabled();
    bool featherLink = getContext()->isFeatherLinkEnabled();
    bool rippleEdit = getContext()->isRippleEditEnabled();
    Transform::Matrix3x3 trans, invTrans;
    getTransformAtTime(time, &trans);
    bool useGuiCurve = !canSetInternalPoints();
    // a shape that crosses the line at infinity of its perspective transform, or that its transform flattens (no
    // inverse), can't be edited where it is drawn (#1943)
    const double det = Transform::matDeterminant(trans);
    if ( (det == 0.) || !hasFiniteImageAtTime(useGuiCurve, time) ) {
        return;
    }
    invTrans = Transform::matInverse(trans, det);

    if (useGuiCurve) {
        _imp->setMustCopyGuiBezier(true);
    }


    bool keySet = false;
    {
        QMutexLocker l(&itemMutex);
        BezierCP* cp = 0;
        BezierCP* fp = 0;
        bool moveControlPoint = !onlyFeather;
        if (cpParam) {
            cp = cpParam;
        } else {
            BezierCPs::iterator cpIt = _imp->points.begin();
            std::advance(cpIt, index);
            assert( cpIt != _imp->points.end() );
            cp = cpIt->get();
            assert(cp);
        }

        if (fpParam) {
            fp = fpParam;
        } else {
            BezierCPs::iterator fpIt = _imp->featherPoints.begin();
            std::advance(fpIt, index);
            assert( fpIt != _imp->featherPoints.end() );
            fp = fpIt->get();
            assert(fp);
        }


        bool isOnKeyframe = false;
        Transform::Point3D left, right;
        left.z = right.z = 1;
        if (isLeft || moveBoth) {
            isOnKeyframe = (cp)->getLeftBezierPointAtTime(useGuiCurve, time, ViewIdx(0), &left.x, &left.y);
        }
        if (!isLeft || moveBoth) {
            isOnKeyframe = (cp)->getRightBezierPointAtTime(useGuiCurve, time, ViewIdx(0), &right.x, &right.y);
        }

        // Move the feather point if feather link is enabled
        bool moveFeather = (onlyFeather || featherLink) && fp;
        Transform::Point3D leftF, rightF;
        leftF.z = rightF.z = 1;
        if (useFeatherPoints() && fp) {
            if (isLeft || moveBoth) {
                (fp)->getLeftBezierPointAtTime(useGuiCurve, time, ViewIdx(0), &leftF.x, &leftF.y);

                // Move the feather point if it is identical to the control point
                if ( (left.x == leftF.x) && (left.y == leftF.y) ) {
                    moveFeather = true;
                }
            }
            if (!isLeft || moveBoth) {
                (fp)->getRightBezierPointAtTime(useGuiCurve, time, ViewIdx(0), &rightF.x, &rightF.y);

                // Move the feather point if it is identical to the control point
                if ( (right.x == rightF.x) && (right.y == rightF.y) ) {
                    moveFeather = true;
                }
            }
        }

        // the tangents moved where the transform sends them, with the perspective divides (#1943); a tangent without
        // an image stays where it is
        if (autoKeying || isOnKeyframe) {
            if (moveControlPoint) {
                if ( (isLeft || moveBoth) && Transform::movePointThrough(trans, invTrans, lx, ly, &left) ) {
                    (cp)->setLeftBezierPointAtTime(useGuiCurve, time, left.x, left.y);
                }
                if ( (!isLeft || moveBoth) && Transform::movePointThrough(trans, invTrans, rx, ry, &right) ) {
                    (cp)->setRightBezierPointAtTime(useGuiCurve, time, right.x, right.y);
                }
                (cp)->setBroken(breakTangents);
            }
            if ( moveFeather && useFeatherPoints() ) {
                if ( (isLeft || moveBoth) && Transform::movePointThrough(trans, invTrans, flx, fly, &leftF) ) {
                    (fp)->setLeftBezierPointAtTime(useGuiCurve, time, leftF.x, leftF.y);
                }
                if ( (!isLeft || moveBoth) && Transform::movePointThrough(trans, invTrans, frx, fry, &rightF) ) {
                    (fp)->setRightBezierPointAtTime(useGuiCurve, time, rightF.x, rightF.y);
                }
                (fp)->setBroken(breakTangents);
            }
            if (!isOnKeyframe) {
                keySet = true;
            }
        } else {
            ///this function is called when building a new bezier we must
            ///move the static position if there is no keyframe, otherwise the
            ///curve would never be built
            if (moveControlPoint) {
                if ( (isLeft || moveBoth) && Transform::movePointThrough(trans, invTrans, lx, ly, &left) ) {
                    (cp)->setLeftBezierStaticPosition(useGuiCurve, left.x, left.y);
                }
                if ( (!isLeft || moveBoth) && Transform::movePointThrough(trans, invTrans, rx, ry, &right) ) {
                    (cp)->setRightBezierStaticPosition(useGuiCurve, right.x, right.y);
                }
                (cp)->setBroken(breakTangents);
            }
            if ( moveFeather && useFeatherPoints() ) {
                if ( (isLeft || moveBoth) && Transform::movePointThrough(trans, invTrans, flx, fly, &leftF) ) {
                    (fp)->setLeftBezierStaticPosition(useGuiCurve, leftF.x, leftF.y);
                }
                if ( (!isLeft || moveBoth) && Transform::movePointThrough(trans, invTrans, frx, fry, &rightF) ) {
                    (fp)->setRightBezierStaticPosition(useGuiCurve, rightF.x, rightF.y);
                }
                (fp)->setBroken(breakTangents);
            }
        }

        if (rippleEdit) {
            std::set<double> keyframes;
            _imp->getKeyframeTimes(useGuiCurve, &keyframes);
            for (std::set<double>::iterator it2 = keyframes.begin(); it2 != keyframes.end(); ++it2) {
                if (*it2 == time) {
                    continue;
                }

                if (isLeft || moveBoth) {
                    if (moveControlPoint) {
                        (cp)->getLeftBezierPointAtTime(useGuiCurve, *it2, ViewIdx(0), &left.x, &left.y);
                        if ( Transform::movePointThrough(trans, invTrans, lx, ly, &left) ) {
                            (cp)->setLeftBezierPointAtTime(useGuiCurve, *it2, left.x, left.y);
                        }
                        (cp)->setBroken(breakTangents);
                    }
                    if ( moveFeather && useFeatherPoints() ) {
                        (fp)->getLeftBezierPointAtTime(useGuiCurve, *it2, ViewIdx(0), &leftF.x, &leftF.y);
                        if ( Transform::movePointThrough(trans, invTrans, flx, fly, &leftF) ) {
                            (fp)->setLeftBezierPointAtTime(useGuiCurve, *it2, leftF.x, leftF.y);
                        }
                        (fp)->setBroken(breakTangents);
                    }
                } else {
                    if (moveControlPoint) {
                        (cp)->getRightBezierPointAtTime(useGuiCurve, *it2, ViewIdx(0), &right.x, &right.y);
                        if ( Transform::movePointThrough(trans, invTrans, rx, ry, &right) ) {
                            (cp)->setRightBezierPointAtTime(useGuiCurve, *it2, right.x, right.y);
                        }
                        (cp)->setBroken(breakTangents);
                    }
                    if ( moveFeather && useFeatherPoints() ) {
                        (fp)->getRightBezierPointAtTime(useGuiCurve, *it2, ViewIdx(0), &rightF.x, &rightF.y);
                        if ( Transform::movePointThrough(trans, invTrans, frx, fry, &rightF) ) {
                            (fp)->setRightBezierPointAtTime(useGuiCurve, *it2, rightF.x, rightF.y);
                        }
                        (fp)->setBroken(breakTangents);
                    }
                }
            }
        }
    }

    incrementNodesAge();
    refreshPolygonOrientation(useGuiCurve, time);
    if (!useGuiCurve) {
        QMutexLocker k(&itemMutex);
        copyInternalPointsToGuiPoints();
    }
    if ( autoKeying && setKeyframeWithoutSignal(time) ) {
        keySet = true;
    }
    if (keySet) {
        Q_EMIT keyframeSet(time);
    }
} // moveBezierPointInternal

void
Bezier::moveLeftBezierPoint(int index,
                            double time,
                            double dx,
                            double dy)
{
    moveBezierPointInternal(NULL, NULL, index, time, dx, dy, 0, 0, dx, dy, 0, 0, true, false, false, false);
} // moveLeftBezierPoint

void
Bezier::moveRightBezierPoint(int index,
                             double time,
                             double dx,
                             double dy)
{
    moveBezierPointInternal(NULL, NULL, index, time, 0, 0, dx, dy, 0, 0, dx, dy, false, false, false, false);
} // moveRightBezierPoint

void
Bezier::movePointLeftAndRightIndex(BezierCP & cp,
                                   BezierCP & fp,
                                   double time,
                                   double lx,
                                   double ly,
                                   double rx,
                                   double ry,
                                   double flx,
                                   double fly,
                                   double frx,
                                   double fry,
                                   bool breakTangents,
                                   bool onlyFeather)
{
    moveBezierPointInternal(&cp, &fp, -1, time, lx, ly, rx, ry, flx, fly, frx, fry, false, true, breakTangents, onlyFeather);
}

void
Bezier::setPointAtIndexInternal(bool setLeft,
                                bool setRight,
                                bool setPoint,
                                bool feather,
                                bool featherAndCp,
                                int index,
                                double time,
                                double x,
                                double y,
                                double lx,
                                double ly,
                                double rx,
                                double ry)
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    bool autoKeying = getContext()->isAutoKeyingEnabled();
    bool rippleEdit = getContext()->isRippleEditEnabled();
    bool keySet = false;
    bool useGuiCurve = !canSetInternalPoints();
    if (useGuiCurve) {
        _imp->setMustCopyGuiBezier(true);
    }

    {
        QMutexLocker l(&itemMutex);
        bool isOnKeyframe = _imp->hasKeyframeAtTime(useGuiCurve, time);

        if ( index >= (int)_imp->points.size() ) {
            throw std::invalid_argument("Bezier::setPointAtIndex: Index out of range.");
        }

        BezierCPs::iterator fp = _imp->featherPoints.begin();
        BezierCPs::iterator cp = _imp->points.begin();
        if (!feather && !featherAndCp) {
            fp = cp;
        }
        std::advance(fp, index);
        if (featherAndCp) {
            std::advance(cp, index);
        }

        if (autoKeying || isOnKeyframe) {
            if (setPoint) {
                (*fp)->setPositionAtTime(useGuiCurve, time, x, y);
                if (featherAndCp) {
                    (*cp)->setPositionAtTime(useGuiCurve, time, x, y);
                }
            }
            if (setLeft) {
                (*fp)->setLeftBezierPointAtTime(useGuiCurve, time, lx, ly);
                if (featherAndCp) {
                    (*cp)->setLeftBezierPointAtTime(useGuiCurve, time, lx, ly);
                }
            }
            if (setRight) {
                (*fp)->setRightBezierPointAtTime(useGuiCurve, time, rx, ry);
                if (featherAndCp) {
                    (*cp)->setRightBezierPointAtTime(useGuiCurve, time, rx, ry);
                }
            }
            if (!isOnKeyframe) {
                keySet = true;
            }
        }

        if (rippleEdit) {
            std::set<double> keyframes;
            _imp->getKeyframeTimes(useGuiCurve, &keyframes);
            for (std::set<double>::iterator it2 = keyframes.begin(); it2 != keyframes.end(); ++it2) {
                if (setPoint) {
                    (*fp)->setPositionAtTime(useGuiCurve, *it2, x, y);
                    if (featherAndCp) {
                        (*cp)->setPositionAtTime(useGuiCurve, *it2, x, y);
                    }
                }
                if (setLeft) {
                    (*fp)->setLeftBezierPointAtTime(useGuiCurve, *it2, lx, ly);
                    if (featherAndCp) {
                        (*cp)->setLeftBezierPointAtTime(useGuiCurve, *it2, lx, ly);
                    }
                }
                if (setRight) {
                    (*fp)->setRightBezierPointAtTime(useGuiCurve, *it2, rx, ry);
                    if (featherAndCp) {
                        (*cp)->setRightBezierPointAtTime(useGuiCurve, *it2, rx, ry);
                    }
                }
            }
        }
    }

    incrementNodesAge();
    refreshPolygonOrientation(useGuiCurve, time);
    if (!useGuiCurve) {
        QMutexLocker k(&itemMutex);
        copyInternalPointsToGuiPoints();
    }
    if ( autoKeying && setKeyframeWithoutSignal(time) ) {
        keySet = true;
    }
    if (keySet) {
        Q_EMIT keyframeSet(time);
    }
} // setPointAtIndexInternal

void
Bezier::setLeftBezierPoint(int index,
                           double time,
                           double x,
                           double y)
{
    setPointAtIndexInternal(true, false, false, false, true, index, time, 0, 0, x, y, 0, 0);
}

void
Bezier::setRightBezierPoint(int index,
                            double time,
                            double x,
                            double y)
{
    setPointAtIndexInternal(false, true, false, false, true, index, time, 0, 0, 0, 0, x, y);
}

void
Bezier::setPointAtIndex(bool feather,
                        int index,
                        double time,
                        double x,
                        double y,
                        double lx,
                        double ly,
                        double rx,
                        double ry)
{
    setPointAtIndexInternal(true, true, true, feather, false, index, time, x, y, lx, ly, rx, ry);
}

void
Bezier::setPointBroken(bool feather,
                       int index,
                       bool broken)
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    {
        // the render threads read the state with itemMutex held (evaluateAtTime_DeCasteljau_internal()), which is
        // not recursive: walk the points here instead of calling get*PointAtIndex()
        QMutexLocker l(&itemMutex);
        const BezierCPs& points = feather ? _imp->featherPoints : _imp->points;
        if ( (index < 0) || ( index >= (int)points.size() ) ) {
            throw std::invalid_argument("Bezier::setPointBroken: Index out of range.");
        }
        BezierCPs::const_iterator it = points.begin();
        std::advance(it, index);
        if ( (*it)->getBroken() == broken ) {
            return;
        }
        (*it)->setBroken(broken);
    }
    // the shape changes: its renders are not valid any more
    incrementNodesAge();
}

void
Bezier::setPointOpenSplineWidth(int index,
                                double multiplier)
{
    {
        QMutexLocker l(&itemMutex);
        if ( (index < 0) || ( index >= (int)_imp->points.size() ) ) {
            throw std::invalid_argument("Bezier::setPointOpenSplineWidth: Index out of range.");
        }
        if ( !(multiplier >= 0.) || std::isinf(multiplier) ) {
            throw std::invalid_argument("Bezier::setPointOpenSplineWidth: the value must be finite and 0 or more.");
        }
        BezierCPs::const_iterator it = _imp->points.begin();
        std::advance(it, index);
        if ( (*it)->getOpenSplineWidth() == multiplier ) {
            return;
        }
        (*it)->setOpenSplineWidth(multiplier);
    }
    incrementNodesAge();
}

double
Bezier::getPointOpenSplineWidth(int index) const
{
    QMutexLocker l(&itemMutex);
    if ( (index < 0) || ( index >= (int)_imp->points.size() ) ) {
        throw std::invalid_argument("Bezier::getPointOpenSplineWidth: Index out of range.");
    }
    BezierCPs::const_iterator it = _imp->points.begin();
    std::advance(it, index);

    return (*it)->getOpenSplineWidth();
}

void
Bezier::setPointOpenSplineFeather(int index,
                                  double feather)
{
    {
        QMutexLocker l(&itemMutex);
        if ( (index < 0) || ( index >= (int)_imp->points.size() ) ) {
            throw std::invalid_argument("Bezier::setPointOpenSplineFeather: Index out of range.");
        }
        if ( !(feather >= 0.) || std::isinf(feather) ) {
            throw std::invalid_argument("Bezier::setPointOpenSplineFeather: the value must be finite and 0 or more.");
        }
        BezierCPs::const_iterator it = _imp->points.begin();
        std::advance(it, index);
        if ( (*it)->getOpenSplineFeather() == feather ) {
            return;
        }
        (*it)->setOpenSplineFeather(feather);
    }
    incrementNodesAge();
}

double
Bezier::getPointOpenSplineFeather(int index) const
{
    QMutexLocker l(&itemMutex);
    if ( (index < 0) || ( index >= (int)_imp->points.size() ) ) {
        throw std::invalid_argument("Bezier::getPointOpenSplineFeather: Index out of range.");
    }
    BezierCPs::const_iterator it = _imp->points.begin();
    std::advance(it, index);

    return (*it)->getOpenSplineFeather();
}

void
Bezier::getOpenSplinePoints(std::vector<std::pair<double, double> >* widthAndFeather) const
{
    QMutexLocker l(&itemMutex);
    widthAndFeather->clear();
    for (BezierCPs::const_iterator it = _imp->points.begin(); it != _imp->points.end(); ++it) {
        widthAndFeather->push_back( std::make_pair( (*it)->getOpenSplineWidth(), (*it)->getOpenSplineFeather() ) );
    }
}

bool
Bezier::isPointBroken(bool feather,
                      int index) const
{
    const BezierCPPtr point = feather ? getFeatherPointAtIndex(index) : getControlPointAtIndex(index);

    if (!point) {
        throw std::invalid_argument("Bezier::isPointBroken: Index out of range.");
    }

    return point->getBroken();
}

void
Bezier::onTransformSet(double time)
{
    refreshPolygonOrientation(true, time);
}

void
Bezier::transformPoint(const BezierCPPtr & point,
                       double time,
                       Transform::Matrix3x3* matrix)
{
    bool autoKeying = getContext()->isAutoKeyingEnabled();
    bool keySet = false;
    bool useGuiCurve = !canSetInternalPoints();

    if (useGuiCurve) {
        _imp->setMustCopyGuiBezier(true);
    }

    // the matrix applies where the point is shown: the shape's transform, the matrix, then back to the shape's
    // coordinates; a shape that its transform flattens is transformed in its own coordinates, as before
    Transform::Matrix3x3 shapeMatrix = *matrix;
    {
        Transform::Matrix3x3 transform;
        getTransformAtTime(time, &transform);
        const double det = Transform::matDeterminant(transform);
        if (det != 0.) {
            shapeMatrix = Transform::matMul( Transform::matInverse(transform, det), Transform::matMul(*matrix, transform) );
        }
    }

    {
        QMutexLocker l(&itemMutex);
        Transform::Point3D cp, leftCp, rightCp;
        point->getPositionAtTime(useGuiCurve, time, ViewIdx(0), &cp.x, &cp.y);
        point->getLeftBezierPointAtTime(useGuiCurve, time, ViewIdx(0), &leftCp.x, &leftCp.y);
        bool isonKeyframe = point->getRightBezierPointAtTime(useGuiCurve, time, ViewIdx(0), &rightCp.x, &rightCp.y);


        cp.z = 1.;
        leftCp.z = 1.;
        rightCp.z = 1.;

        cp = matApply(shapeMatrix, cp);
        leftCp = matApply(shapeMatrix, leftCp);
        rightCp = matApply(shapeMatrix, rightCp);

        // A point that the matrix sends to the line at infinity has no image: don't move it.
        Point newCp, newLeftCp, newRightCp;
        const bool hasImage = Transform::toEuclidean(cp, &newCp.x, &newCp.y) &&
                              Transform::toEuclidean(leftCp, &newLeftCp.x, &newLeftCp.y) &&
                              Transform::toEuclidean(rightCp, &newRightCp.x, &newRightCp.y);

        if ( hasImage && (autoKeying || isonKeyframe) ) {
            point->setPositionAtTime(useGuiCurve, time, newCp.x, newCp.y);
            point->setLeftBezierPointAtTime(useGuiCurve, time, newLeftCp.x, newLeftCp.y);
            point->setRightBezierPointAtTime(useGuiCurve, time, newRightCp.x, newRightCp.y);
            if (!isonKeyframe) {
                keySet = true;
            }
        }
    }

    incrementNodesAge();
    refreshPolygonOrientation(useGuiCurve, time);
    if (!useGuiCurve) {
        QMutexLocker k(&itemMutex);
        copyInternalPointsToGuiPoints();
    }
    if (keySet) {
        Q_EMIT keyframeSet(time);
    }
} // Bezier::transformPoint

void
Bezier::removeFeatherAtIndex(int index)
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    assert( useFeatherPoints() );

    {
        QMutexLocker l(&itemMutex);

        if ( index >= (int)_imp->points.size() ) {
            throw std::invalid_argument("Bezier::removeFeatherAtIndex: Index out of range.");
        }

        BezierCPs::iterator cp = _imp->points.begin();
        std::advance(cp, index);
        BezierCPs::iterator fp = _imp->featherPoints.begin();
        std::advance(fp, index);

        assert( cp != _imp->points.end() && fp != _imp->featherPoints.end() );

        (*fp)->clone(**cp);
    }
    incrementNodesAge(); // without the lock, as in dequeueGuiActions()
}

bool
Bezier::hasFeatherPointsOffShape() const
{
    if ( !useFeatherPoints() ) {
        return false;
    }
    QMutexLocker l(&itemMutex);
    BezierCPs::const_iterator cp = _imp->points.begin();
    for (BezierCPs::const_iterator fp = _imp->featherPoints.begin();
         fp != _imp->featherPoints.end() && cp != _imp->points.end(); ++fp, ++cp) {
        // the GUI curves have the latest edit, during a render too
        if ( (*fp)->isOffPoint(true, **cp) ) {
            return true;
        }
    }

    return false;
}

void
Bezier::reverseFeather()
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    if ( !useFeatherPoints() ) {
        return;
    }
    const bool useGuiCurve = !canSetInternalPoints();
    if (useGuiCurve) {
        _imp->setMustCopyGuiBezier(true);
    }

    {
        QMutexLocker l(&itemMutex);
        assert( _imp->points.size() == _imp->featherPoints.size() );
        BezierCPs::const_iterator cp = _imp->points.begin();
        for (BezierCPs::iterator fp = _imp->featherPoints.begin();
             fp != _imp->featherPoints.end() && cp != _imp->points.end(); ++fp, ++cp) {
            (*fp)->mirrorAround(useGuiCurve, **cp);
        }
    }

    incrementNodesAge();
    // the orientation is the one of the feather polygon
    refreshPolygonOrientation(useGuiCurve);
    if (!useGuiCurve) {
        QMutexLocker l(&itemMutex);
        copyInternalPointsToGuiPoints();
    }
}

void
Bezier::smoothOrCuspPointAtIndex(bool isSmooth,
                                 int index,
                                 double time,
                                 const std::pair<double, double>& pixelScale)
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    bool keySet = false;
    bool autoKeying = getContext()->isAutoKeyingEnabled();
    bool rippleEdit = getContext()->isRippleEditEnabled();
    bool useGuiCurve = !canSetInternalPoints();
    // a shape that crosses the line at infinity of its perspective transform can't be edited where it is drawn (#1943)
    if ( !hasFiniteImageAtTime(useGuiCurve, time) ) {
        return;
    }
    if (useGuiCurve) {
        _imp->setMustCopyGuiBezier(true);
    }

    {
        QMutexLocker l(&itemMutex);
        if ( index >= (int)_imp->points.size() ) {
            throw std::invalid_argument("Bezier::smoothOrCuspPointAtIndex: Index out of range.");
        }

        BezierCPs::iterator cp = _imp->points.begin();
        std::advance(cp, index);
        BezierCPs::iterator fp;
        bool useFeather = useFeatherPoints();

        if (useFeather) {
            fp = _imp->featherPoints.begin();
            std::advance(fp, index);
        }
        assert( cp != _imp->points.end() && fp != _imp->featherPoints.end() );
        if (isSmooth) {
            keySet = (*cp)->smoothPoint(useGuiCurve, time, ViewIdx(0), autoKeying, rippleEdit, pixelScale);
            if (useFeather) {
                (*fp)->smoothPoint(useGuiCurve, time, ViewIdx(0), autoKeying, rippleEdit, pixelScale);
            }
        } else {
            keySet = (*cp)->cuspPoint(useGuiCurve, time, ViewIdx(0), autoKeying, rippleEdit, pixelScale);
            if (useFeather) {
                (*fp)->cuspPoint(useGuiCurve, time, ViewIdx(0), autoKeying, rippleEdit, pixelScale);
            }
        }
    }

    incrementNodesAge();
    refreshPolygonOrientation(useGuiCurve, time);
    if ( autoKeying && setKeyframeWithoutSignal(time) ) {
        keySet = true;
    }
    if (!useGuiCurve) {
        QMutexLocker k(&itemMutex);
        copyInternalPointsToGuiPoints();
    }
    if (keySet) {
        Q_EMIT keyframeSet(time);
    }
} // Bezier::smoothOrCuspPointAtIndex

void
Bezier::smoothPointAtIndex(int index,
                           double time,
                           const std::pair<double, double>& pixelScale)
{
    smoothOrCuspPointAtIndex(true, index, time, pixelScale);
}

void
Bezier::cuspPointAtIndex(int index,
                         double time,
                         const std::pair<double, double>& pixelScale)
{
    smoothOrCuspPointAtIndex(false, index, time, pixelScale);
}

// Keys the whole shape at time: every control point and every feather point that has no keyframe there gets one, at
// its value at that time. An edit (setPointAtIndex(), moveBezierPoint(), ...) keys the points it sets before it calls
// this: checking only the first point would leave the other points unkeyed when the edit set the first one.
bool
Bezier::setKeyframeWithoutSignal(double time)
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    bool keySet = false;
    QMutexLocker l(&itemMutex);
    bool useFeather = useFeatherPoints();
    assert(_imp->points.size() == _imp->featherPoints.size() || !useFeather);

    for (const BezierCPs * points : { &_imp->points, &_imp->featherPoints }) {
        if ( (points == &_imp->featherPoints) && !useFeather ) {
            break;
        }
        for (BezierCPs::const_iterator it = points->begin(); it != points->end(); ++it) {
            if ( (*it)->hasKeyFrameAtTime(false, time) ) {
                continue;
            }
            double x, y;
            double leftDerivX, rightDerivX, leftDerivY, rightDerivY;

            (*it)->getPositionAtTime(false, time, ViewIdx(0), &x, &y);
            (*it)->getLeftBezierPointAtTime(false, time, ViewIdx(0), &leftDerivX, &leftDerivY);
            (*it)->getRightBezierPointAtTime(false, time, ViewIdx(0), &rightDerivX, &rightDerivY);
            (*it)->setPositionAtTime(false, time, x, y);
            (*it)->setLeftBezierPointAtTime(false, time, leftDerivX, leftDerivY);
            (*it)->setRightBezierPointAtTime(false, time, rightDerivX, rightDerivY);
            keySet = true;
        }
    }

    return keySet;
}

void
Bezier::setKeyframe(double time)
{
    // A new shape (RotoContext::makeBezier()) is keyed before it has a point, which its first point then gets its
    // keyframe at: the signal is what tells the Roto panel (and the timeline) that the shape has a keyframe there.
    if ( setKeyframeWithoutSignal(time) || (getControlPointsCount() == 0) ) {
        // _imp->setMustCopyGuiBezier(true);
        Q_EMIT keyframeSet(time);
    }
}

bool
Bezier::hasKeyframeOnEveryPoint(double time) const
{
    QMutexLocker l(&itemMutex);
    bool useFeather = useFeatherPoints();

    for (const BezierCPs * points : { &_imp->points, &_imp->featherPoints }) {
        if ( (points == &_imp->featherPoints) && !useFeather ) {
            break;
        }
        for (BezierCPs::const_iterator it = points->begin(); it != points->end(); ++it) {
            if ( !(*it)->hasKeyFrameAtTime(false, time) ) {
                return false;
            }
        }
    }

    return true;
}

void
Bezier::removeKeyframe(double time)
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    {
        QMutexLocker l(&itemMutex);

        if ( !_imp->hasKeyframeAtTime(false, time) ) {
            return;
        }
        assert( _imp->featherPoints.size() == _imp->points.size() || !useFeatherPoints() );

        bool useFeather = useFeatherPoints();
        BezierCPs::iterator fp = _imp->featherPoints.begin();
        for (BezierCPs::iterator it = _imp->points.begin(); it != _imp->points.end(); ++it) {
            (*it)->removeKeyframe(false, time);
            if (useFeather) {
                (*fp)->removeKeyframe(false, time);
                ++fp;
            }
        }

        copyInternalPointsToGuiPoints();
    }

    incrementNodesAge();
    refreshPolygonOrientation(false);
    getContext()->evaluateChange();
    Q_EMIT keyframeRemoved(time);
}

void
Bezier::removeAnimation()
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    double time = getContext()->getTimelineCurrentTime();
    {
        QMutexLocker l(&itemMutex);

        assert( _imp->featherPoints.size() == _imp->points.size() || !useFeatherPoints() );

        bool useFeather = useFeatherPoints();
        BezierCPs::iterator fp = _imp->featherPoints.begin();
        for (BezierCPs::iterator it = _imp->points.begin(); it != _imp->points.end(); ++it) {
            (*it)->removeAnimation(false, time);
            if (useFeather) {
                (*fp)->removeAnimation(false, time);
                ++fp;
            }
        }

        copyInternalPointsToGuiPoints();
    }

    incrementNodesAge();
    refreshPolygonOrientation(false);
    Q_EMIT animationRemoved();
}

void
Bezier::moveKeyframeOfPoints(double oldTime,
                             double newTime)
{
    bool useFeather = useFeatherPoints();
    BezierCPs::iterator fp = _imp->featherPoints.begin();
    for (BezierCPs::iterator it = _imp->points.begin(); it != _imp->points.end(); ++it) {
        double x, y, lx, ly, rx, ry;
        (*it)->getPositionAtTime(false, oldTime, ViewIdx(0), &x, &y);
        (*it)->getLeftBezierPointAtTime(false, oldTime, ViewIdx(0), &lx, &ly);
        (*it)->getRightBezierPointAtTime(false, oldTime, ViewIdx(0), &rx, &ry);

        (*it)->removeKeyframe(false, oldTime);

        (*it)->setPositionAtTime(false, newTime, x, y);
        (*it)->setLeftBezierPointAtTime(false, newTime, lx, ly);
        (*it)->setRightBezierPointAtTime(false, newTime, rx, ry);

        if (useFeather) {
            (*fp)->getPositionAtTime(false, oldTime, ViewIdx(0), &x, &y);
            (*fp)->getLeftBezierPointAtTime(false, oldTime, ViewIdx(0), &lx, &ly);
            (*fp)->getRightBezierPointAtTime(false, oldTime, ViewIdx(0), &rx, &ry);

            (*fp)->removeKeyframe(false, oldTime);

            (*fp)->setPositionAtTime(false, newTime, x, y);
            (*fp)->setLeftBezierPointAtTime(false, newTime, lx, ly);
            (*fp)->setRightBezierPointAtTime(false, newTime, rx, ry);
            ++fp;
        }
    }
} // Bezier::moveKeyframeOfPoints

void
Bezier::moveKeyframes(const std::list<std::pair<double, double> >& moves)
{
    assert( QThread::currentThread() == qApp->thread() );
    // In a fixed order, the undo of a drag of the keyframes at 10 and 20 by 10 put the one at 30 onto the one at 20
    // (#2720). With the order of the times kept, a keyframe that moves later can't land on one that moves earlier,
    // nor the reverse, so only the keyframes that move the same way could collide: the one that is ahead goes first.
    std::vector<std::pair<double, double> > later, earlier;
    for (std::list<std::pair<double, double> >::const_iterator it = moves.begin(); it != moves.end(); ++it) {
        if (it->second > it->first) {
            later.push_back(*it);
        } else if (it->second < it->first) {
            earlier.push_back(*it);
        }
    }
    if ( later.empty() && earlier.empty() ) {
        return;
    }
#ifndef NDEBUG
    {
        // the precondition: the moves keep the order of the times (a mirror, a scale by a negative ratio, would not)
        std::vector<std::pair<double, double> > byOldTime( moves.begin(), moves.end() );
        std::sort( byOldTime.begin(), byOldTime.end() );
        for (std::size_t i = 1; i < byOldTime.size(); ++i) {
            assert(byOldTime[i - 1].second <= byOldTime[i].second);
        }
    }
#endif
    std::sort( later.begin(), later.end(), std::greater<std::pair<double, double> >() );
    std::sort( earlier.begin(), earlier.end() );
    std::vector<std::pair<double, double> > order(later);
    order.insert( order.end(), earlier.begin(), earlier.end() );
    // the points first, then their copies for the GUI and the signals once: copying the curves of all the points at
    // each move made a move of n keyframes O(n^2)
    for (std::size_t i = 0; i < order.size(); ++i) {
        moveKeyframeOfPoints(order[i].first, order[i].second);
    }
    {
        QMutexLocker k(&itemMutex);
        copyInternalPointsToGuiPoints();
    }
    incrementNodesAge();
    refreshPolygonOrientation(false);
    for (std::size_t i = 0; i < order.size(); ++i) {
        Q_EMIT keyframeRemoved(order[i].first);
        Q_EMIT keyframeSet(order[i].second);
    }
}

int
Bezier::getKeyframesCount() const
{
    QMutexLocker l(&itemMutex);

    if ( _imp->points.empty() ) {
        return 0;
    } else {
        return _imp->points.front()->getKeyframesCount(true);
    }
}

void
Bezier::deCastelJau(bool isOpenBezier,
                    bool useGuiCurves,
                    const std::list<BezierCPPtr>& cps,
                    double time,
                    unsigned int mipmapLevel,
                    bool finished,
                    int nBPointsPerSegment,
                    const Transform::Matrix3x3& transform,
                    std::list<std::list<ParametricPoint> >* points,
                    std::list<ParametricPoint >* pointsSingleList,
                    RectD* bbox,
                    const RectD* window)
{
    assert((points && !pointsSingleList) || (!points && pointsSingleList));
    int zSign = 0;
    if ( !controlPointsHaveFiniteImage(useGuiCurves, cps, time, ViewIdx(0), transform, &zSign) ) {
        // the shape crosses the line at infinity: no points
        return;
    }
    BezierCPs::const_iterator next = cps.begin();

    if ( next != cps.end() ) {
        ++next;
    }
    BezierCPs::const_iterator nextnext = next;
    if ( nextnext != cps.end() ) {
        ++nextnext;
    }

    const bool isClosed = finished && !isOpenBezier;

    for (BezierCPs::const_iterator it = cps.begin(); it != cps.end(); ++it) {
        if ( next == cps.end() ) {
            if (!finished) {
                break;
            }
            next = cps.begin();
        }

        const bool isLastSegment = nextnext == cps.end();

        if (points) {
            std::list<ParametricPoint> segmentPoints;
            bezierSegmentEval(useGuiCurves, *(*it), *(*next), time, ViewIdx(0), mipmapLevel, nBPointsPerSegment, transform, &segmentPoints, bbox, window);

            // If we are a closed bezier or we are not on the last segment, remove the last point so we don't add duplicates
            if (isClosed || !isLastSegment) {
                if (!segmentPoints.empty()) {
                    segmentPoints.pop_back();
                }
            }
            points->push_back(segmentPoints);
        } else {
            assert(pointsSingleList);
            bezierSegmentEval(useGuiCurves, *(*it), *(*next), time, ViewIdx(0), mipmapLevel, nBPointsPerSegment, transform, pointsSingleList, bbox, window);
            // If we are a closed bezier or we are not on the last segment, remove the last point so we don't add duplicates
            if (isClosed || !isLastSegment) {
                if (!pointsSingleList->empty()) {
                    pointsSingleList->pop_back();
                }
            }
        }

        // increment for next iteration
        if ( next != cps.end() ) {
            ++next;
        }
        if ( nextnext != cps.end() ) {
            ++nextnext;
        }
    } // for()
}

void
Bezier::evaluateAtTime_DeCasteljau(bool useGuiPoints,
                                   double time,
                                   unsigned int mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                   int nbPointsPerSegment,
#else
                                   double errorScale,
#endif
                                   std::list<std::list<ParametricPoint> >* points,
                                   RectD* bbox) const
{
    evaluateAtTime_DeCasteljau_internal(useGuiPoints, time, mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                        nbPointsPerSegment,
#else
                                        errorScale,
#endif
                                        points, 0, bbox);
}

void
Bezier::evaluateAtTime_DeCasteljau(bool useGuiPoints,
                                   double time,
                                   unsigned int mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                   int nbPointsPerSegment,
#else
                                   double errorScale,
#endif
                                   std::list<ParametricPoint >* pointsSingleList,
                                   RectD* bbox) const
{
    evaluateAtTime_DeCasteljau_internal(useGuiPoints, time, mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                        nbPointsPerSegment,
#else
                                        errorScale,
#endif
                                         0, pointsSingleList, bbox);
}

void
Bezier::evaluateAtTime_DeCasteljau_internal(bool useGuiCurves,
                                            double time,
                                            unsigned int mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                            int nbPointsPerSegment,
#else
                                            double errorScale,
#endif
                                            std::list<std::list<ParametricPoint> >* points,
                                            std::list<ParametricPoint >* pointsSingleList,
                                            RectD* bbox) const
{
    assert((points && !pointsSingleList) || (!points && pointsSingleList));
    Transform::Matrix3x3 transform;

    getTransformAtTime(time, &transform);
    QMutexLocker l(&itemMutex);
    deCastelJau(isOpenBezier(), useGuiCurves, _imp->points, time, mipmapLevel, _imp->finished,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                nbPointsPerSegment,
#else
                errorScale,
#endif
                transform, points, pointsSingleList, bbox);
}

void
Bezier::evaluateAtTime_DeCasteljau_autoNbPoints(bool useGuiPoints,
                                                double time,
                                                unsigned int mipmapLevel,
                                                std::list<std::list<ParametricPoint> >* points,
                                                RectD* bbox,
                                                const RectD* window) const
{
    Transform::Matrix3x3 transform;

    getTransformAtTime(time, &transform);
    QMutexLocker l(&itemMutex);
    deCastelJau(isOpenBezier(), useGuiPoints, _imp->points, time, mipmapLevel, _imp->finished,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                -1,
#else
                1,
#endif
                transform, points, NULL, bbox, window);
}

bool
Bezier::isNearWindow(double time,
                     unsigned int mipmapLevel,
                     const RectD& window) const
{
    Transform::Matrix3x3 transform;

    getTransformAtTime(time, &transform);
    QMutexLocker l(&itemMutex);
    int zSign = 0;
    if ( !controlPointsHaveFiniteImage(false, _imp->points, time, ViewIdx(0), transform, &zSign) ) {
        return true; // no samples (deCastelJau())
    }
    // the segments of deCastelJau(): from each point to the next, and from the last one to the first if the curve is
    // finished
    for (BezierCPs::const_iterator it = _imp->points.begin(); it != _imp->points.end(); ++it) {
        BezierCPs::const_iterator next = it;
        ++next;
        if ( next == _imp->points.end() ) {
            if (!_imp->finished) {
                break;
            }
            next = _imp->points.begin();
        }
        Point s[4];
        if ( segmentControlPoints(false, **it, **next, time, ViewIdx(0), mipmapLevel, transform, s) &&
             !segmentIsNearWindow(s, NULL, window) ) {
            return false;
        }
    }

    return true;
} // Bezier::isNearWindow

// Twice the signed area enclosed by the closed curve made of the cubic Bezier segments with these control points:
// the integral of x dy - y dx along each segment, a quadratic form of its control points.
static double
signedDoubleArea(const std::vector<std::array<Point, 4> >& segments)
{
    static const double weights[4][4] = {
        { 0., 12., 6., 2. }, { 0., 0., 6., 6. }, { 0., 0., 0., 12. }, { 0., 0., 0., 0. }
    };
    double area = 0.;

    for (const std::array<Point, 4>& p : segments) {
        for (int i = 0; i < 4; ++i) {
            for (int j = i + 1; j < 4; ++j) {
                area += weights[i][j] * (p[i].x * p[j].y - p[j].x * p[i].y);
            }
        }
    }

    return area / 20.;
}

bool
Bezier::evaluateShapeAndFeatherInWindow(double time,
                                        unsigned int mipmapLevel,
                                        int nbPointsPerSegment,
                                        const RectD& window,
                                        std::list<ParametricPoint>* shape,
                                        std::list<ParametricPoint>* feather,
                                        double* doubleArea) const
{
    Transform::Matrix3x3 transform;

    getTransformAtTime(time, &transform);
    QMutexLocker l(&itemMutex);
    shape->clear();
    feather->clear();
    *doubleArea = 0.;
    int zSign = 0;
    if ( !_imp->finished || isOpenBezier() || ( _imp->points.size() != _imp->featherPoints.size() ) || _imp->points.empty() ||
         !controlPointsHaveFiniteImage(false, _imp->points, time, ViewIdx(0), transform, &zSign) ||
         !controlPointsHaveFiniteImage(false, _imp->featherPoints, time, ViewIdx(0), transform, &zSign) ) {
        return true;
    }
    // the control points of the segments of the shape and of its feather
    std::vector<std::array<Point, 4> > segments, featherSegments;
    segments.reserve( _imp->points.size() );
    featherSegments.reserve( _imp->points.size() );
    bool allNear = true;
    BezierCPs::const_iterator itCp = _imp->points.begin();
    BezierCPs::const_iterator itF = _imp->featherPoints.begin();
    for (; itCp != _imp->points.end(); ++itCp, ++itF) {
        BezierCPs::const_iterator nextCp = itCp;
        BezierCPs::const_iterator nextF = itF;
        ++nextCp;
        ++nextF;
        if ( nextCp == _imp->points.end() ) {
            nextCp = _imp->points.begin();
            nextF = _imp->featherPoints.begin();
        }
        Point s[4], f[4];
        if ( !segmentControlPoints(false, **itCp, **nextCp, time, ViewIdx(0), mipmapLevel, transform, s) ||
             !segmentControlPoints(false, **itF, **nextF, time, ViewIdx(0), mipmapLevel, transform, f) ) {
            assert(false); // checked above

            return true;
        }
        segments.push_back( std::array<Point, 4> { { s[0], s[1], s[2], s[3] } } );
        featherSegments.push_back( std::array<Point, 4> { { f[0], f[1], f[2], f[3] } } );
        allNear = allNear && segmentIsNearWindow(s, &f, window);
    }
    // All near the window: nbPointsPerSegment points per segment, as everywhere else. Otherwise the polygon of the
    // samples is the fill (RotoContextPrivate::renderBezierCoverage()), instead of the curves: every segment follows
    // its curve near the window, one point per pixel, and leaves out what is far from it (sampleSegmentInWindow()).
    // The last point of each segment is the first one of the next: it is left out.
    std::vector<double> parameters;
    for (std::size_t i = 0; i < segments.size(); ++i) {
        Point s[4], f[4];
        std::copy( segments[i].begin(), segments[i].end(), s );
        std::copy( featherSegments[i].begin(), featherSegments[i].end(), f );
        if (allNear) {
            appendEvenlySpacedSegmentPoints(s, nbPointsPerSegment, shape);
            appendEvenlySpacedSegmentPoints(f, nbPointsPerSegment, feather);
        } else {
            sampleSegmentInWindow(s, &f, 1., window, &parameters);
            appendSegmentPoints(s, parameters, shape);
            appendSegmentPoints(f, parameters, feather);
        }
        shape->pop_back();
        feather->pop_back();
    }
    *doubleArea = signedDoubleArea(segments);

    return allNear;
} // Bezier::evaluateShapeAndFeatherInWindow

void
Bezier::evaluateFeatherPointsAtTime_DeCasteljau(bool useGuiCurves,
                                             double time,
                                             unsigned int mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                                int nbPointsPerSegment,
#else
                                                double errorScale,
#endif
                                             bool evaluateIfEqual,
                                             std::list<ParametricPoint >* points,
                                             RectD* bbox) const
{
    evaluateFeatherPointsAtTime_DeCasteljau_internal(useGuiCurves, time, mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                                     nbPointsPerSegment,
#else
                                                     errorScale,
#endif
                                                      evaluateIfEqual, 0, points, bbox);
}

void
Bezier::evaluateFeatherPointsAtTime_DeCasteljau_internal(bool useGuiPoints,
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
                                                         RectD* bbox) const
{
    assert((points && !pointsSingleList) || (!points && pointsSingleList));
    assert( useFeatherPoints() );
    // the transform, which an expression may give, is read before the shape is locked (CP.22: Python takes the GIL,
    // and a script that holds it may call the shape)
    Transform::Matrix3x3 transform;
    getTransformAtTime(time, &transform);
    QMutexLocker l(&itemMutex);


    if ( _imp->points.empty() ) {
        return;
    }
    BezierCPs::const_iterator itCp = _imp->points.begin();
    BezierCPs::const_iterator next = _imp->featherPoints.begin();
    if ( next != _imp->featherPoints.end() ) {
        ++next;
    }
    BezierCPs::const_iterator nextCp = itCp;
    if ( nextCp != _imp->points.end() ) {
        ++nextCp;
    }

    int zSign = 0;
    if ( !controlPointsHaveFiniteImage(useGuiPoints, _imp->featherPoints, time, ViewIdx(0), transform, &zSign) ) {
        // the feather crosses the line at infinity: no points
        return;
    }

    for (BezierCPs::const_iterator it = _imp->featherPoints.begin(); it != _imp->featherPoints.end();
         ++it) {
        if ( next == _imp->featherPoints.end() ) {
            next = _imp->featherPoints.begin();
        }
        if ( nextCp == _imp->points.end() ) {
            if (!_imp->finished) {
                break;
            }
            nextCp = _imp->points.begin();
        }
        if ( !evaluateIfEqual && bezierSegmenEqual(useGuiPoints, time, ViewIdx(0), **itCp, **nextCp, **it, **next) ) {
            continue;
        }
        if (points) {
            std::list<ParametricPoint> segmentPoints;
            bezierSegmentEval(useGuiPoints, *(*it), *(*next), time, ViewIdx(0),  mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                              nbPointsPerSegment,
#else
                              errorScale,
#endif
                              transform, &segmentPoints, bbox);

            // If we are a closed bezier or we are not on the last segment, remove the last point so we don't add duplicates
            if (!isOpenBezier() || next != _imp->featherPoints.end()) {
                if (!segmentPoints.empty()) {
                    segmentPoints.pop_back();
                }
            }
            points->push_back(segmentPoints);
        } else {
            assert(pointsSingleList);
            bezierSegmentEval(useGuiPoints, *(*it), *(*next), time, ViewIdx(0),  mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                              nbPointsPerSegment,
#else
                              errorScale,
#endif
                              transform, pointsSingleList, bbox);
            // If we are a closed bezier or we are not on the last segment, remove the last point so we don't add duplicates
            if (!isOpenBezier() || next != _imp->featherPoints.end()) {
                if (!pointsSingleList->empty()) {
                    pointsSingleList->pop_back();
                }
            }
        }

        // increment for next iteration
        if ( itCp != _imp->featherPoints.end() ) {
            ++itCp;
        }
        if ( next != _imp->featherPoints.end() ) {
            ++next;
        }
        if ( nextCp != _imp->featherPoints.end() ) {
            ++nextCp;
        }
    } // for(it)

}

void
Bezier::evaluateFeatherPointsAtTime_DeCasteljau(bool useGuiPoints,
                                                double time,
                                                unsigned int mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                                int nbPointsPerSegment,
#else
                                                double errorScale,
#endif
                                                bool evaluateIfEqual, ///< evaluate only if feather points are different from control points
                                                std::list<std::list<ParametricPoint> >* points, ///< output
                                                RectD* bbox) const ///< output
{
    evaluateFeatherPointsAtTime_DeCasteljau_internal(useGuiPoints, time, mipmapLevel,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                                     nbPointsPerSegment,
#else
                                                     errorScale,
#endif
                                                     evaluateIfEqual, points, 0, bbox);
} // Bezier::evaluateFeatherPointsAtTime_DeCasteljau

std::vector<double>
Bezier::getMotionBlurSampleTimes(double time) const
{
    // The times of the reference host's renders (rotoMotionBlurSampleTimes(), #2400). The Global mode of the node
    // ignores the shape's parameters: the shape is rendered at the time asked, which is a time of the node's shutter
    // (RotoPaint::render()).
    const RotoContextPtr context = getContext();
    if ( ( context && (context->getMotionBlurMode() == eRotoMotionBlurModeGlobal) ) ||
         !getMotionBlurOnKnob()->getValueAtTime(time) ||
         ( isOpenBezier() && (getFeatherFallOffCurve(time) == eRotoFeatherFallOffCurveNatron25) ) ) {
        return std::vector<double>(1, time);
    }

    return rotoMotionBlurSampleTimes( time,
                                      getMotionBlurSamplesKnob()->getValueAtTime(time),
                                      getMotionBlurShutterKnob()->getValueAtTime(time),
                                      static_cast<RotoMotionBlurShutterOffsetEnum>( getMotionBlurShutterOffsetKnob()->getValueAtTime(time) ),
                                      getMotionBlurCustomShutterOffsetKnob()->getValueAtTime(time) );
}

bool
Bezier::hasFiniteImageAtTime(bool useGuiCurves,
                             double time) const
{
    Transform::Matrix3x3 transform;

    getTransformAtTime(time, &transform);
    QMutexLocker l(&itemMutex);
    int zSign = 0;

    return controlPointsHaveFiniteImage(useGuiCurves, _imp->points, time, ViewIdx(0), transform, &zSign) &&
           ( !useFeatherPoints() || controlPointsHaveFiniteImage(useGuiCurves, _imp->featherPoints, time, ViewIdx(0), transform, &zSign) );
}

RectD
Bezier::getBoundingBox(double time) const
{
    // the boxes of the shape at the times it is rendered at: over the shutter if it is motion blurred (#2400)
    return getBoundingBoxAtTimes( getMotionBlurSampleTimes(time) );
}

RectD
Bezier::getBoundingBoxAtFrame(double time) const
{
    return getBoundingBoxAtTimes( std::vector<double>(1, time) );
}

RectD
Bezier::getBoundingBoxAtTimes(const std::vector<double>& times) const
{
    RectD bbox;
    bool bboxSet = false;
    for (double t : times) {
        RectD subBbox; // a very empty bbox
        subBbox.setupInfinity();

        // the parameters, which an expression may give, are read before the shape is locked (CP.22: Python takes the
        // GIL, and a script that holds it may call the shape)
        Transform::Matrix3x3 transform;
        getTransformAtTime(t, &transform);
        // only those that this shape uses: the feather of a closed shape (a negative distance is an inward feather,
        // #2397), the width of the ribbon of an open one, or its brush size if it is painted with the brush, as in
        // Natron 2.5
        const bool isOpen = isOpenBezier();
        const bool isRibbon = isOpen && (getFeatherFallOffCurve(t) != eRotoFeatherFallOffCurveNatron25);
        const bool useFeather = useFeatherPoints() && !isOpen;
        const double featherDistance = useFeather ? std::abs( getFeatherDistance(t) ) : 0.;
        const double ribbonWidth = isRibbon ? getOpenSplineWidthKnob()->getValueAtTime(t) : 0.;
        const double halfBrushSize = (isOpen && !isRibbon) ? getBrushSizeKnob()->getValueAtTime(t) / 2. + 1 : 0.;

        QMutexLocker l(&itemMutex);
        int zSign = 0;
        if ( !controlPointsHaveFiniteImage(false, _imp->points, t, ViewIdx(0), transform, &zSign) ||
             ( useFeather && !controlPointsHaveFiniteImage(false, _imp->featherPoints, t, ViewIdx(0), transform, &zSign) ) ) {
            // the shape crosses the line at infinity at this time: it is not rendered, and adds nothing to the
            // bounding box (which stays empty if it is never rendered)
            continue;
        }
        bezierSegmentListBboxUpdate(false, _imp->points, _imp->finished, _imp->isOpenBezier, t, ViewIdx(0), 0, transform, &subBbox);


        if (useFeather) {
            bezierSegmentListBboxUpdate(false, _imp->featherPoints, _imp->finished, _imp->isOpenBezier, t, ViewIdx(0), 0, transform, &subBbox);
            // EDIT: Partial fix, just pad the BBOX by the feather distance. This might not be accurate but gives at least something
            // enclosing the real bbox and close enough
            subBbox.x1 -= featherDistance;
            subBbox.x2 += featherDistance;
            subBbox.y1 -= featherDistance;
            subBbox.y2 += featherDistance;
        } else if (isRibbon) {
            // the ribbon (RotoContextPrivate::renderOpenSplineCoverage()): its widest point, its widest feather, and a
            // pixel of antialiasing. A curve whose points are all at the same place draws nothing (no piece of
            // ribbon): no bounding box.
            if ( (subBbox.x1 >= subBbox.x2) && (subBbox.y1 >= subBbox.y2) ) {
                continue;
            }
            double widthMultiplier = 0., feather = 0.;
            for (BezierCPs::const_iterator it = _imp->points.begin(); it != _imp->points.end(); ++it) {
                widthMultiplier = std::max( widthMultiplier, (*it)->getOpenSplineWidth() );
                feather = std::max( feather, (*it)->getOpenSplineFeather() );
            }
            const double pad = ribbonWidth * widthMultiplier + feather + 1.5;
            subBbox.x1 -= pad;
            subBbox.x2 += pad;
            subBbox.y1 -= pad;
            subBbox.y2 += pad;
        } else if (isOpen) {
            // painted with the brush, as in Natron 2.5
            subBbox.x1 -= halfBrushSize;
            subBbox.x2 += halfBrushSize;
            subBbox.y1 -= halfBrushSize;
            subBbox.y2 += halfBrushSize;
        }
        if (!bboxSet) {
            bboxSet = true;
            bbox = subBbox;
        } else {
            bbox.merge(subBbox);
        }
    }

    return bbox;
} // Bezier::getBoundingBoxAtTimes

const std::list<BezierCPPtr> &
Bezier::getControlPoints() const
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    return _imp->points;
}

//protected only
std::list<BezierCPPtr> &
Bezier::getControlPoints_internal()
{
    return _imp->points;
}

std::list<BezierCPPtr>
Bezier::getControlPoints_mt_safe() const
{
    QMutexLocker l(&itemMutex);

    return _imp->points;
}

const std::list<BezierCPPtr> &
Bezier::getFeatherPoints() const
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    return _imp->featherPoints;
}

std::list<BezierCPPtr>
Bezier::getFeatherPoints_mt_safe() const
{
    QMutexLocker l(&itemMutex);

    return _imp->featherPoints;
}

std::pair<BezierCPPtr, BezierCPPtr>
Bezier::isNearbyControlPoint(double x,
                             double y,
                             double acceptance,
                             ControlPointSelectionPrefEnum pref,
                             int* index) const
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    double time = getContext()->getTimelineCurrentTime();
    BezierCPPtr cp, fp;
    // a shape that crosses the line at infinity of its perspective transform draws nothing, and has nothing to hit
    // (#1943)
    if ( !hasFiniteImageAtTime(true, time) ) {
        return std::make_pair(cp, fp);
    }
    Transform::Matrix3x3 transform;
    getTransformAtTime(time, &transform);
    QMutexLocker l(&itemMutex);

    switch (pref) {
    case eControlPointSelectionPrefFeatherFirst: {
        BezierCPs::const_iterator itF = _imp->findFeatherPointNearby(x, y, acceptance, time, ViewIdx(0), transform, index);
        if ( itF != _imp->featherPoints.end() ) {
            fp = *itF;
            BezierCPs::const_iterator it = _imp->points.begin();
            std::advance(it, *index);
            cp = *it;

            return std::make_pair(fp, cp);
        } else {
            BezierCPs::const_iterator it = _imp->findControlPointNearby(x, y, acceptance, time, ViewIdx(0), transform, index);
            if ( it != _imp->points.end() ) {
                cp = *it;
                itF = _imp->featherPoints.begin();
                std::advance(itF, *index);
                fp = *itF;

                return std::make_pair(cp, fp);
            }
        }
        break;
    }
    case eControlPointSelectionPrefControlPointFirst:
    case eControlPointSelectionPrefWhateverFirst:
    default: {
        BezierCPs::const_iterator it = _imp->findControlPointNearby(x, y, acceptance, time, ViewIdx(0), transform, index);
        if ( it != _imp->points.end() ) {
            cp = *it;
            BezierCPs::const_iterator itF = _imp->featherPoints.begin();
            std::advance(itF, *index);
            fp = *itF;

            return std::make_pair(cp, fp);
        } else {
            BezierCPs::const_iterator itF = _imp->findFeatherPointNearby(x, y, acceptance, time, ViewIdx(0), transform, index);
            if ( itF != _imp->featherPoints.end() ) {
                fp = *itF;
                it = _imp->points.begin();
                std::advance(it, *index);
                cp = *it;

                return std::make_pair(fp, cp);
            }
        }
        break;
    }
    }

    ///empty pair
    *index = -1;

    return std::make_pair(cp, fp);
} // isNearbyControlPoint

int
Bezier::getControlPointIndex(const BezierCPPtr & cp) const
{
    return getControlPointIndex( cp.get() );
}

int
Bezier::getControlPointIndex(const BezierCP* cp) const
{
    ///only called on the main-thread
    assert(cp);
    QMutexLocker l(&itemMutex);
    int i = 0;
    for (BezierCPs::const_iterator it = _imp->points.begin(); it != _imp->points.end(); ++it, ++i) {
        if (it->get() == cp) {
            return i;
        }
    }

    return -1;
}

int
Bezier::getFeatherPointIndex(const BezierCPPtr & fp) const
{
    ///only called on the main-thread
    QMutexLocker l(&itemMutex);
    int i = 0;

    for (BezierCPs::const_iterator it = _imp->featherPoints.begin(); it != _imp->featherPoints.end(); ++it, ++i) {
        if (*it == fp) {
            return i;
        }
    }

    return -1;
}

BezierCPPtr
Bezier::getControlPointAtIndex(int index) const
{
    QMutexLocker l(&itemMutex);

    if ( (index < 0) || ( index >= (int)_imp->points.size() ) ) {
        return BezierCPPtr();
    }

    BezierCPs::const_iterator it = _imp->points.begin();
    std::advance(it, index);

    return *it;
}

BezierCPPtr
Bezier::getFeatherPointAtIndex(int index) const
{
    QMutexLocker l(&itemMutex);

    if ( (index < 0) || ( index >= (int)_imp->featherPoints.size() ) ) {
        return BezierCPPtr();
    }

    BezierCPs::const_iterator it = _imp->featherPoints.begin();
    std::advance(it, index);

    return *it;
}

std::list<std::pair<BezierCPPtr, BezierCPPtr> >
Bezier::controlPointsWithinRect(double l,
                                double r,
                                double b,
                                double t,
                                double acceptance,
                                int mode) const
{
    std::list<std::pair<BezierCPPtr, BezierCPPtr> > ret;

    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    QMutexLocker locker(&itemMutex);
    double time = getContext()->getTimelineCurrentTime();
    int i = 0;
    if ( (mode == 0) || (mode == 1) ) {
        for (BezierCPs::const_iterator it = _imp->points.begin(); it != _imp->points.end(); ++it, ++i) {
            double x, y;
            (*it)->getPositionAtTime(true, time, ViewIdx(0), &x, &y);
            if ( ( x >= (l - acceptance) ) && ( x <= (r + acceptance) ) && ( y >= (b - acceptance) ) && ( y <= (t - acceptance) ) ) {
                std::pair<BezierCPPtr, BezierCPPtr> p;
                p.first = *it;
                BezierCPs::const_iterator itF = _imp->featherPoints.begin();
                std::advance(itF, i);
                p.second = *itF;
                ret.push_back(p);
            }
        }
    }
    i = 0;
    if ( (mode == 0) || (mode == 2) ) {
        for (BezierCPs::const_iterator it = _imp->featherPoints.begin(); it != _imp->featherPoints.end(); ++it, ++i) {
            double x, y;
            (*it)->getPositionAtTime(true, time, ViewIdx(0), &x, &y);
            if ( ( x >= (l - acceptance) ) && ( x <= (r + acceptance) ) && ( y >= (b - acceptance) ) && ( y <= (t - acceptance) ) ) {
                std::pair<BezierCPPtr, BezierCPPtr> p;
                p.first = *it;
                BezierCPs::const_iterator itF = _imp->points.begin();
                std::advance(itF, i);
                p.second = *itF;

                ///avoid duplicates
                bool found = false;
                for (std::list<std::pair<BezierCPPtr, BezierCPPtr> >::iterator it2 = ret.begin();
                     it2 != ret.end(); ++it2) {
                    if (it2->first == *itF) {
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    ret.push_back(p);
                }
            }
        }
    }

    return ret;
} // controlPointsWithinRect

BezierCPPtr
Bezier::getFeatherPointForControlPoint(const BezierCPPtr & cp) const
{
    assert( !cp->isFeatherPoint() );
    int index = getControlPointIndex(cp);
    assert(index != -1);

    return getFeatherPointAtIndex(index);
}

BezierCPPtr
Bezier::getControlPointForFeatherPoint(const BezierCPPtr & fp) const
{
    assert( fp->isFeatherPoint() );
    int index = getFeatherPointIndex(fp);
    assert(index != -1);
    if (index == -1) {
        return BezierCPPtr();
    }

    return getControlPointAtIndex(index);
}

void
Bezier::leftDerivativeAtPoint(bool useGuiCurves,
                              double time,
                              const BezierCP & p,
                              const BezierCP & prev,
                              const Transform::Matrix3x3& transform,
                              double *dx,
                              double *dy)
{
    ///First-off, determine if the segment is a linear/quadratic/cubic bezier segment.
    assert( !p.equalsAtTime(useGuiCurves, time, ViewIdx(0), prev) );
    bool p0equalsP1, p1equalsP2, p2equalsP3;
    Transform::Point3D p0, p1, p2, p3;
    p0.z = p1.z = p2.z = p3.z = 1;
    prev.getPositionAtTime(useGuiCurves, time, ViewIdx(0), &p0.x, &p0.y);
    prev.getRightBezierPointAtTime(useGuiCurves, time, ViewIdx(0), &p1.x, &p1.y);
    p.getLeftBezierPointAtTime(useGuiCurves, time, ViewIdx(0), &p2.x, &p2.y);
    p.getPositionAtTime(useGuiCurves, time, ViewIdx(0), &p3.x, &p3.y);
    p0equalsP1 = p0.x == p1.x && p0.y == p1.y;
    p1equalsP2 = p1.x == p2.x && p1.y == p2.y;
    p2equalsP3 = p2.x == p3.x && p2.y == p3.y;

    // the derivative of the segment as bezierSegmentEval() evaluates it, from the Euclidean images of its control
    // points (#1943); none if one has no image
    if ( !Transform::mapPoint(transform, &p0) || !Transform::mapPoint(transform, &p1) ||
         !Transform::mapPoint(transform, &p2) || !Transform::mapPoint(transform, &p3) ) {
        *dx = 0.;
        *dy = 0.;

        return;
    }

    int degree = 3;
    if (p0equalsP1) {
        --degree;
    }
    if (p1equalsP2) {
        --degree;
    }
    if (p2equalsP3) {
        --degree;
    }
    assert(degree >= 1 && degree <= 3);

    ///derivatives for t == 1.
    if (degree == 1) {
        *dx = p0.x - p3.x;
        *dy = p0.y - p3.y;
    } else if (degree == 2) {
        if (p0equalsP1) {
            p1 = p2;
        }
        *dx = 2. * (p1.x - p3.x);
        *dy = 2. * (p1.y - p3.y);
    } else {
        *dx = 3. * (p2.x - p3.x);
        *dy = 3. * (p2.y - p3.y);
    }
}

void
Bezier::rightDerivativeAtPoint(bool useGuiCurves,
                               double time,
                               const BezierCP & p,
                               const BezierCP & next,
                               const Transform::Matrix3x3& transform,
                               double *dx,
                               double *dy)
{
    ///First-off, determine if the segment is a linear/quadratic/cubic bezier segment.
    assert( !p.equalsAtTime(useGuiCurves, time, ViewIdx(0), next) );
    bool p0equalsP1, p1equalsP2, p2equalsP3;
    Transform::Point3D p0, p1, p2, p3;
    p0.z = p1.z = p2.z = p3.z = 1;
    p.getPositionAtTime(useGuiCurves, time, ViewIdx(0), &p0.x, &p0.y);
    p.getRightBezierPointAtTime(useGuiCurves, time, ViewIdx(0), &p1.x, &p1.y);
    next.getLeftBezierPointAtTime(useGuiCurves, time, ViewIdx(0), &p2.x, &p2.y);
    next.getPositionAtTime(useGuiCurves, time, ViewIdx(0), &p3.x, &p3.y);
    p0equalsP1 = p0.x == p1.x && p0.y == p1.y;
    p1equalsP2 = p1.x == p2.x && p1.y == p2.y;
    p2equalsP3 = p2.x == p3.x && p2.y == p3.y;

    // the derivative of the segment as bezierSegmentEval() evaluates it, from the Euclidean images of its control
    // points (#1943); none if one has no image
    if ( !Transform::mapPoint(transform, &p0) || !Transform::mapPoint(transform, &p1) ||
         !Transform::mapPoint(transform, &p2) || !Transform::mapPoint(transform, &p3) ) {
        *dx = 0.;
        *dy = 0.;

        return;
    }

    int degree = 3;
    if (p0equalsP1) {
        --degree;
    }
    if (p1equalsP2) {
        --degree;
    }
    if (p2equalsP3) {
        --degree;
    }
    assert(degree >= 1 && degree <= 3);

    ///derivatives for t == 0.
    if (degree == 1) {
        *dx = p3.x - p0.x;
        *dy = p3.y - p0.y;
    } else if (degree == 2) {
        if (p0equalsP1) {
            p1 = p2;
        }
        *dx = 2. * (p1.x - p0.x);
        *dy = 2. * (p1.y - p0.y);
    } else {
        *dx = 3. * (p1.x - p0.x);
        *dy = 3. * (p1.y - p0.y);
    }
}

void
Bezier::save(RotoItemSerialization* obj) const
{
    BezierSerialization* s = dynamic_cast<BezierSerialization*>(obj);

    if (s) {
        QMutexLocker l(&itemMutex);

        s->_closed = _imp->finished;
        s->_isOpenBezier = _imp->isOpenBezier;
        assert( _imp->featherPoints.size() == _imp->points.size() || !useFeatherPoints() );


        bool useFeather = useFeatherPoints();
        BezierCPs::const_iterator fp = _imp->featherPoints.begin();
        for (BezierCPs::const_iterator it = _imp->points.begin(); it != _imp->points.end(); ++it) {
            BezierCP c;
            c.clone(**it);
            s->_controlPoints.push_back(c);
            if (useFeather) {
                BezierCP f;
                f.clone(**fp);
                s->_featherPoints.push_back(f);
                ++fp;
            }
        }
    }

    RotoDrawableItem::save(obj);
}

void
Bezier::load(const RotoItemSerialization & obj)
{
    BezierPtr this_shared = std::dynamic_pointer_cast<Bezier>( shared_from_this() );

    assert(this_shared);

    const BezierSerialization & s = dynamic_cast<const BezierSerialization &>(obj);
    {
        QMutexLocker l(&itemMutex);
        _imp->isOpenBezier = s._isOpenBezier;
        _imp->finished = s._closed && !_imp->isOpenBezier;

        bool useFeather = useFeatherPoints();
        std::list<BezierCP>::const_iterator itF = s._featherPoints.begin();
        for (std::list<BezierCP>::const_iterator it = s._controlPoints.begin(); it != s._controlPoints.end(); ++it) {
            BezierCPPtr cp = std::make_shared<BezierCP>(this_shared);
            cp->clone(*it);
            _imp->points.push_back(cp);

            if (useFeather) {
                BezierCPPtr fp = std::make_shared<FeatherPoint>(this_shared);
                fp->clone(*itF);
                _imp->featherPoints.push_back(fp);
                ++itF;
            }
        }
        copyInternalPointsToGuiPoints();
    }
    refreshPolygonOrientation(false);
    RotoDrawableItem::load(obj);
}

void
Bezier::getKeyframeTimes(std::set<double> *times) const
{
    QMutexLocker l(&itemMutex);

    _imp->getKeyframeTimes(true, times);
}

void
Bezier::getKeyframeTimesAndInterpolation(std::list<std::pair<double, KeyframeTypeEnum> > *keys) const
{
    QMutexLocker l(&itemMutex);

    if ( _imp->points.empty() ) {
        return;
    }
    _imp->points.front()->getKeyFrames(true, keys);
}

int
Bezier::getPreviousKeyframeTime(double time) const
{
    std::set<double> times;
    QMutexLocker l(&itemMutex);

    _imp->getKeyframeTimes(true, &times);
    for (std::set<double>::reverse_iterator it = times.rbegin(); it != times.rend(); ++it) {
        if (*it < time) {
            return *it;
        }
    }

    return std::numeric_limits<int>::min();
}

int
Bezier::getNextKeyframeTime(double time) const
{
    std::set<double> times;
    QMutexLocker l(&itemMutex);

    _imp->getKeyframeTimes(true, &times);
    for (std::set<double>::iterator it = times.begin(); it != times.end(); ++it) {
        if (*it > time) {
            return *it;
        }
    }

    return std::numeric_limits<int>::max();
}

int
Bezier::getKeyFrameIndex(double time) const
{
    QMutexLocker l(&itemMutex);

    if ( _imp->points.empty() ) {
        return -1;
    }

    return _imp->points.front()->getKeyFrameIndex(true, time);
}

void
Bezier::setKeyFrameInterpolation(KeyframeTypeEnum interp,
                                 int index)
{
    // while the node renders, only the GUI curves, which the internal ones get at the end of the render
    const bool setInternal = canSetInternalPointsOrQueueCopy();
    {
        QMutexLocker l(&itemMutex);
        if ( _imp->points.empty() ) {
            return;
        }
        // the keyframe has another index in the curves that miss a keyframe
        const double time = _imp->points.front()->getKeyframeTime(true, index);
        for (const BezierCPs* points : { &_imp->points, &_imp->featherPoints }) {
            for (BezierCPs::const_iterator it = points->begin(); it != points->end(); ++it) {
                for (const bool gui : { false, true }) {
                    const int pointIndex = (gui || setInternal) ? (*it)->getKeyFrameIndex(gui, time) : -1;
                    if (pointIndex >= 0) {
                        (*it)->setKeyFrameInterpolation(gui, interp, pointIndex);
                    }
                }
            }
        }
    }
    incrementNodesAge();
}

void
Bezier::point_line_intersection(const Point &p1,
                                const Point &p2,
                                const Point &pos,
                                int *winding)
{
    double x1 = p1.x;
    double y1 = p1.y;
    double x2 = p2.x;
    double y2 = p2.y;
    double y = pos.y;
    int dir = 1;

    if ( qFuzzyCompare(y1, y2) ) {
        // ignore horizontal lines according to scan conversion rule
        return;
    } else if (y2 < y1) {
        double x_tmp = x2; x2 = x1; x1 = x_tmp;
        double y_tmp = y2; y2 = y1; y1 = y_tmp;
        dir = -1;
    }

    if ( (y >= y1) && (y < y2) ) {
        double x = x1 + ( (x2 - x1) / (y2 - y1) ) * (y - y1);

        // count up the winding number if we're
        if (x <= pos.x) {
            (*winding) += dir;
        }
    }
}

bool
Bezier::isFeatherPolygonClockwiseOrientedInternal(bool useGuiCurve,
                                                  double time) const
{
    const std::map<double, bool>& orientations = useGuiCurve ? _imp->guiIsClockwiseOriented : _imp->isClockwiseOriented;
    std::map<double, bool>::const_iterator it = orientations.find(time);

    if ( it != orientations.end() ) {
        return it->second;
    }
    const int kfCount = _imp->points.empty() ? 0 : _imp->points.front()->getKeyframesCount(useGuiCurve);
    if ( (kfCount > 0) && _imp->finished ) {
        computePolygonOrientation(useGuiCurve, time, false);
        it = orientations.find(time);

        return ( it != orientations.end() ) && it->second;
    }

    return useGuiCurve ? _imp->guiIsClockwiseOrientedStatic : _imp->isClockwiseOrientedStatic;
}

bool
Bezier::isFeatherPolygonClockwiseOriented(bool useGuiCurve,
                                          double time) const
{
    QMutexLocker k(&itemMutex);

    return isFeatherPolygonClockwiseOrientedInternal(useGuiCurve, time);
}

void
Bezier::setAutoOrientationComputation(bool autoCompute)
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->autoRecomputeOrientation = autoCompute;
}

void
Bezier::refreshPolygonOrientation(bool useGuiCurve,
                                  double time)
{
    {
        QMutexLocker k(&itemMutex);
        if (!_imp->autoRecomputeOrientation) {
            return;
        }
        const bool animated = !_imp->points.empty() && (_imp->points.front()->getKeyframesCount(useGuiCurve) > 0);
        if (_imp->finished || !animated) {
            // an edit at a keyframe also moves the points at the frames around it: their orientation is computed again
            // when needed (only for a finished shape: isFeatherPolygonClockwiseOrientedInternal())
            (useGuiCurve ? _imp->guiIsClockwiseOriented : _imp->isClockwiseOriented).clear();
        }
        computePolygonOrientation(useGuiCurve, time, !animated);
    }
    if (useGuiCurve) {
        // once it is computed: a render that ends before this copied the previous one
        _imp->setMustCopyGuiBezier(true);
    }
}

void
Bezier::refreshPolygonOrientation(bool useGuiCurve)
{
    {
        QMutexLocker k(&itemMutex);
        if (!_imp->autoRecomputeOrientation) {
            return;
        }
        for (const bool gui : { false, true }) {
            if (useGuiCurve && !gui) {
                continue;
            }
            // at the other frames, it is computed again when needed
            (gui ? _imp->guiIsClockwiseOriented : _imp->isClockwiseOriented).clear();
            std::set<double> kfs;
            _imp->getKeyframeTimes(gui, &kfs);
            if ( kfs.empty() ) {
                computePolygonOrientation(gui, 0, true);
            }
            for (std::set<double>::const_iterator it = kfs.begin(); it != kfs.end(); ++it) {
                computePolygonOrientation(gui, *it, false);
            }
        }
    }
    if (useGuiCurve) {
        _imp->setMustCopyGuiBezier(true);
    }
}

/*
   The algorithm to know which side is the outside of a polygon consists in computing the global polygon orientation.
   To compute the orientation, compute its surface. If positive the polygon is clockwise, if negative it's counterclockwise.
   to compute the surface, take the starting point of the polygon, and imagine a fan made of all the triangles
   pointing at this point. The surface of a tringle is half the cross-product of two of its sides issued from
   the same point (the starting point of the polygon, in this case.
   The orientation of a polygon has to be computed only once for each modification of the polygon (whenever it's edited), and
   should be stored with the polygon.
   Of course an 8-shaped polygon doesn't have an outside, but it still has an orientation. The feather direction
   should follow this orientation.
 */
void
Bezier::computePolygonOrientation(bool useGuiCurves,
                                  double time,
                                  bool isStatic) const
{
    //Private - should already be locked
    assert( !itemMutex.tryLock() );

    if (_imp->points.size() <= 1) {
        return;
    }

    bool useFeather = useFeatherPoints();
    const BezierCPs& cps = useFeather ? _imp->featherPoints : _imp->points;
    double polygonSurface = 0.;
    if (_imp->points.size() == 2) {
        //It does not matter since there are only 2 points
        polygonSurface = -1;
    } else {
        Point originalPoint;
        BezierCPs::const_iterator it = cps.begin();
        (*it)->getPositionAtTime(useGuiCurves, time, ViewIdx(0), &originalPoint.x, &originalPoint.y);
        ++it;
        BezierCPs::const_iterator next = it;
        if ( next != cps.end() ) {
            ++next;
        }
        for (; next != cps.end(); ++it, ++next) {
            assert( it != cps.end() );
            double x, y;
            (*it)->getPositionAtTime(useGuiCurves, time, ViewIdx(0), &x, &y);
            double xN, yN;
            (*next)->getPositionAtTime(useGuiCurves, time, ViewIdx(0), &xN, &yN);
            Point u;
            u.x = x - originalPoint.x;
            u.y = y - originalPoint.y;

            Point v;
            v.x = xN - originalPoint.x;
            v.y = yN - originalPoint.y;

            //This is the area of the parallelogram defined by the U and V sides
            //Since a triangle is half a parallelogram, just half the cross-product
            double crossProduct = v.y * u.x - v.x * u.y;
            polygonSurface += (crossProduct / 2.);
        }
    } // for()
    if (isStatic) {
        if (!useGuiCurves) {
            _imp->isClockwiseOrientedStatic = polygonSurface < 0;
        } else {
            _imp->guiIsClockwiseOrientedStatic = polygonSurface < 0;
        }
    } else {
        if (!useGuiCurves) {
            _imp->isClockwiseOriented[time] = polygonSurface < 0;
        } else {
            _imp->guiIsClockwiseOriented[time] = polygonSurface < 0;
        }
    }
} // Bezier::computePolygonOrientation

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
Point
Bezier::expandToFeatherDistance(bool useGuiCurve,
                                const Point & cp, //< the point
                                Point* fp, //< the feather point
                                double featherDistance, //< feather distance
                                double time, //< time
                                bool clockWise, //< is the bezier  clockwise oriented or not
                                const Transform::Matrix3x3& transform,
                                BezierCPs::const_iterator prevFp, //< iterator pointing to the feather before curFp
                                BezierCPs::const_iterator curFp, //< iterator pointing to fp
                                BezierCPs::const_iterator nextFp) //< iterator pointing after curFp
{
    Point ret;

    if (featherDistance != 0) {
        ///shortcut when the feather point is different than the control point (in x or in y: a feather point
        ///moved along an axis has its bar along its offset too). A feather point dragged back to its control point
        ///keeps the rounding of the drags (about 1e-13): it has no direction either.
        const double dx = (fp->x - cp.x);
        const double dy = (fp->y - cp.y);
        const double dist = sqrt(dx * dx + dy * dy);
        if ( dist > 1e-9 * std::max( 1., std::max( std::abs(cp.x), std::abs(cp.y) ) ) ) {
            ret.x = ( dx * (dist + featherDistance) ) / dist;
            ret.y = ( dy * (dist + featherDistance) ) / dist;
            fp->x =  ret.x + cp.x;
            fp->y =  ret.y + cp.y;
        } else {
            //compute derivatives to determine the feather extent
            double leftX, leftY, rightX, rightY, norm;
            Bezier::leftDerivativeAtPoint(useGuiCurve, time, **curFp, **prevFp, transform, &leftX, &leftY);
            Bezier::rightDerivativeAtPoint(useGuiCurve, time, **curFp, **nextFp, transform, &rightX, &rightY);
            norm = sqrt( (rightX - leftX) * (rightX - leftX) + (rightY - leftY) * (rightY - leftY) );

            ///normalize derivatives by their norm
            if (norm != 0) {
                ret.x = -( (rightY - leftY) / norm );
                ret.y = ( (rightX - leftX) / norm );
            } else {
                ///both derivatives are the same, use the direction of the left one
                norm = sqrt( (leftX - cp.x) * (leftX - cp.x) + (leftY - cp.y) * (leftY - cp.y) );
                if (norm != 0) {
                    ret.x = -( (leftY - cp.y) / norm );
                    ret.y = ( (leftX - cp.x) / norm );
                } else {
                    ///both derivatives and control point are equal, just use 0
                    ret.x = ret.y = 0;
                }
            }

            if (clockWise) {
                fp->x = cp.x + ret.x * featherDistance;
                fp->y = cp.y + ret.y * featherDistance;
            } else {
                fp->x = cp.x - ret.x * featherDistance;
                fp->y = cp.y - ret.y * featherDistance;
            }
        }
    } else {
        ret.x = ret.y = 0;
    }

    return ret;
} // expandToFeatherDistance

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_Bezier.cpp"
