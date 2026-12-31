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

#include "BezierCPPrivate.h"
#include "BezierCP.h"

#include <algorithm> // min, max
#include <limits>
#include <set>
#include <list>
#include <map>
#include <vector>
#include <utility>
#include <cassert>
#include <cmath>
#include <stdexcept>

#include <QThread>
#include <QCoreApplication>
#include <QDebug>

#include "Engine/Bezier.h"
#include "Engine/KnobTypes.h"
#include "Engine/Transform.h" // Point3D
#include "Engine/ViewIdx.h"

NATRON_NAMESPACE_ENTER

// Was eKeyframeTypeLinear until Natron 2.3.15.
#define BEZIER_KEYFRAME_INTERPOLATION_TYPE eKeyframeTypeSmooth

////////////////////////////////////ControlPoint////////////////////////////////////

BezierCP::BezierCP()
    : _imp( new BezierCPPrivate( BezierPtr() ) )
{
}

BezierCP::BezierCP(const BezierCP & other)
    : _imp( new BezierCPPrivate( other._imp->holder.lock() ) )
{
    clone(other);
}

BezierCP::BezierCP(const BezierPtr& curve)
    : _imp( new BezierCPPrivate(curve) )
{
}

BezierCP::~BezierCP()
{
}

bool
BezierCP::getPositionAtTime(bool useGuiCurves,
                            double time,
                            ViewIdx /*view*/,
                            double* x,
                            double* y) const
{
    bool ret = false;
    KeyFrame k;
    Curve* xCurve = useGuiCurves ? _imp->guiCurveX.get() : _imp->curveX.get();
    Curve* yCurve = useGuiCurves ? _imp->guiCurveY.get() : _imp->curveY.get();

    if ( xCurve->getKeyFrameWithTime(time, &k) ) {
        bool ok;
        *x = k.getValue();
        ok = yCurve->getKeyFrameWithTime(time, &k);
        assert(ok);
        if (ok) {
            *y = k.getValue();
            ret = true;
        }
    } else {
        if (xCurve->isAnimated()) {
            *x = xCurve->getValueAt(time);
            *y = yCurve->getValueAt(time);
        } else {
            QMutexLocker l(&_imp->staticPositionMutex);
            *x = useGuiCurves ? _imp->guiX : _imp->x;
            *y = useGuiCurves ? _imp->guiY : _imp->y;
        }

        ret = false;
    }

    return ret;
}

void
BezierCP::setPositionAtTime(bool useGuiCurves,
                            double time,
                            double x,
                            double y)
{
    {
        KeyFrame k(time, x);
        k.setInterpolation(BEZIER_KEYFRAME_INTERPOLATION_TYPE);
        if (!useGuiCurves) {
            _imp->curveX->addKeyFrame(k);
        }
        _imp->guiCurveX->addKeyFrame(k);
    }
    {
        KeyFrame k(time, y);
        k.setInterpolation(BEZIER_KEYFRAME_INTERPOLATION_TYPE);
        if (!useGuiCurves) {
            _imp->curveY->addKeyFrame(k);
        }
        _imp->guiCurveY->addKeyFrame(k);
    }
}

void
BezierCP::setStaticPosition(bool useGuiCurves,
                            double x,
                            double y)
{
    QMutexLocker l(&_imp->staticPositionMutex);

    if (!useGuiCurves) {
        _imp->x = x;
        _imp->y = y;
    }
    _imp->guiX = x;
    _imp->guiY = y;
}

void
BezierCP::setLeftBezierStaticPosition(bool useGuiCurves,
                                      double x,
                                      double y)
{
    QMutexLocker l(&_imp->staticPositionMutex);

    if (!useGuiCurves) {
        _imp->leftX = x;
        _imp->leftY = y;
    }
    _imp->guiLeftX = x;
    _imp->guiLeftY = y;
}

void
BezierCP::setRightBezierStaticPosition(bool useGuiCurves,
                                       double x,
                                       double y)
{
    QMutexLocker l(&_imp->staticPositionMutex);

    if (!useGuiCurves) {
        _imp->rightX = x;
        _imp->rightY = y;
    }
    _imp->guiRightX = x;
    _imp->guiRightY = y;
}

bool
BezierCP::getLeftBezierPointAtTime(bool useGuiCurves,
                                   double time,
                                   ViewIdx view,
                                   double* x,
                                   double* y,
                                   bool reAlign) const
{
    KeyFrame k;
    bool ret = false;
    Curve* xCurve = useGuiCurves ? _imp->guiCurveLeftBezierX.get() : _imp->curveLeftBezierX.get();
    Curve* yCurve = useGuiCurves ? _imp->guiCurveLeftBezierY.get() : _imp->curveLeftBezierY.get();

    if ( xCurve && xCurve->getKeyFrameWithTime(time, &k) ) {
        bool ok;
        *x = k.getValue();
        ok = yCurve && yCurve->getKeyFrameWithTime(time, &k);
        assert(ok);
        if (ok) {
            *y = k.getValue();
            ret = true;
        }
    } else {
        if (xCurve && xCurve->isAnimated()) {
            *x = xCurve->getValueAt(time);
            *y = yCurve->getValueAt(time);
        } else {
            QMutexLocker l(&_imp->staticPositionMutex);
            if (!useGuiCurves) {
                *x = _imp->leftX;
                *y = _imp->leftY;
            } else {
                *x = _imp->guiLeftX;
                *y = _imp->guiLeftY;
            }
        }

        ret = false;
    }

    // If the CP does not have broken tangents, realign the Bezier points.
    // Fixes https://github.com/NatronGitHub/Natron/issues/202
    if (reAlign && !_imp->broken) {
        double px, py, qx, qy;
        getPositionAtTime(useGuiCurves, time, view, &px, &py);
        getRightBezierPointAtTime(useGuiCurves, time, view, &qx, &qy, false);
        // The vector between the two bezier points
        double vx = qx - *x;
        double vy = qy - *y;
        double v = std::sqrt(vx * vx + vy *vy);
        if (v > 0.) {
            // The normal vector
            double nx = vy / v;
            double ny = -vx / v;
            // The (signed) distance from the position to the segment
            double d = nx * (px - *x) + ny * (py - *y);
            // displace the key point in the normal direction.
            *x += d * nx;
            *y += d * ny;
            // Verify that d is now zero
            // d = nx * (px - *x) + ny * (py - *y);
            // qDebug() << 'd' << d;
        }
    }

    return ret;
} // BezierCP::getLeftBezierPointAtTime

bool
BezierCP::getRightBezierPointAtTime(bool useGuiCurves,
                                    double time,
                                    ViewIdx view,
                                    double *x,
                                    double *y,
                                    bool reAlign) const
{
    KeyFrame k;
    bool ret = false;
    Curve* xCurve = useGuiCurves ? _imp->guiCurveRightBezierX.get() : _imp->curveRightBezierX.get();
    Curve* yCurve = useGuiCurves ? _imp->guiCurveRightBezierY.get() : _imp->curveRightBezierY.get();

    if ( xCurve->getKeyFrameWithTime(time, &k) ) {
        bool ok;
        *x = k.getValue();
        ok = yCurve->getKeyFrameWithTime(time, &k);
        assert(ok);
        if (ok) {
            *y = k.getValue();
            ret = true;
        }
    } else {
        if (xCurve->isAnimated()) {
            *x = xCurve->getValueAt(time);
            *y = yCurve->getValueAt(time);
        } else {
            QMutexLocker l(&_imp->staticPositionMutex);
            if (!useGuiCurves) {
                *x = _imp->rightX;
                *y = _imp->rightY;
            } else {
                *x = _imp->guiRightX;
                *y = _imp->guiRightY;
            }
        }

        ret =  false;
    }

    // If the CP does not have broken tangents, realign the Bezier points.
    // Fixes https://github.com/NatronGitHub/Natron/issues/202
    if (reAlign && !_imp->broken) {
        double px, py, qx, qy;
        getPositionAtTime(useGuiCurves, time, view, &px, &py);
        getLeftBezierPointAtTime(useGuiCurves, time, view, &qx, &qy, false);
        // The vector between the two bezier points
        double vx = qx - *x;
        double vy = qy - *y;
        double v = std::sqrt(vx * vx + vy *vy);
        if (v > 0.) {
            // The normal vector
            double nx = vy / v;
            double ny = -vx / v;
            // The (signed) distance from the position to the segment
            double d = nx * (px - *x) + ny * (py - *y);
            // displace the key point in the normal direction.
            *x += d * nx;
            *y += d * ny;
            // Verify that d is now zero
            // d = nx * (px - *x) + ny * (py - *y);
            // qDebug() << 'd' << d;
        }
    }

    return ret;
} // BezierCP::getRightBezierPointAtTime

void
BezierCP::setLeftBezierPointAtTime(bool useGuiCurves,
                                   double time,
                                   double x,
                                   double y)
{
    {
        KeyFrame k(time, x);
        k.setInterpolation(BEZIER_KEYFRAME_INTERPOLATION_TYPE);
        if (!useGuiCurves) {
            _imp->curveLeftBezierX->addKeyFrame(k);
        } else {
            _imp->guiCurveLeftBezierX->addKeyFrame(k);
        }
    }
    {
        KeyFrame k(time, y);
        k.setInterpolation(BEZIER_KEYFRAME_INTERPOLATION_TYPE);
        if (!useGuiCurves) {
            _imp->curveLeftBezierY->addKeyFrame(k);
        } else {
            _imp->guiCurveLeftBezierY->addKeyFrame(k);
        }
    }
}

void
BezierCP::setRightBezierPointAtTime(bool useGuiCurves,
                                    double time,
                                    double x,
                                    double y)
{
    {
        KeyFrame k(time, x);
        k.setInterpolation(BEZIER_KEYFRAME_INTERPOLATION_TYPE);
        if (!useGuiCurves) {
            _imp->curveRightBezierX->addKeyFrame(k);
        }
        _imp->guiCurveRightBezierX->addKeyFrame(k);
    }
    {
        KeyFrame k(time, y);
        k.setInterpolation(BEZIER_KEYFRAME_INTERPOLATION_TYPE);
        if (!useGuiCurves) {
            _imp->curveRightBezierY->addKeyFrame(k);
        }
        _imp->guiCurveRightBezierY->addKeyFrame(k);
    }
}

void
BezierCP::setBroken(bool broken)
{
    _imp->broken = broken;
}

bool
BezierCP::getBroken() const
{
    return _imp->broken;
}

void
BezierCP::setOpenSplineWidth(double multiplier)
{
    _imp->openSplineWidth = multiplier;
}

void
BezierCP::setOpenSplineFeather(double feather)
{
    _imp->openSplineFeather = feather;
}

double
BezierCP::getOpenSplineWidth() const
{
    return _imp->openSplineWidth;
}

double
BezierCP::getOpenSplineFeather() const
{
    return _imp->openSplineFeather;
}

void
BezierCP::removeAnimation(bool useGuiCurves,
                          double currentTime)
{
    {
        QMutexLocker k(&_imp->staticPositionMutex);
        try {
            if (!useGuiCurves) {
                _imp->x = _imp->curveX->getValueAt(currentTime);
                _imp->y = _imp->curveY->getValueAt(currentTime);
                _imp->leftX = _imp->curveLeftBezierX->getValueAt(currentTime);
                _imp->leftY = _imp->curveLeftBezierY->getValueAt(currentTime);
                _imp->rightX = _imp->curveRightBezierX->getValueAt(currentTime);
                _imp->rightY = _imp->curveRightBezierY->getValueAt(currentTime);
            }
            _imp->guiX = _imp->guiCurveX->getValueAt(currentTime);
            _imp->guiY = _imp->guiCurveY->getValueAt(currentTime);
            _imp->guiLeftX = _imp->guiCurveLeftBezierX->getValueAt(currentTime);
            _imp->guiLeftY = _imp->guiCurveLeftBezierY->getValueAt(currentTime);
            _imp->guiRightX = _imp->guiCurveRightBezierX->getValueAt(currentTime);
            _imp->guiRightY = _imp->guiCurveRightBezierY->getValueAt(currentTime);
        } catch (const std::exception & e) {
            //
        }
    }
    if (!useGuiCurves) {
        _imp->curveX->clearKeyFrames();
        _imp->curveY->clearKeyFrames();
        _imp->curveLeftBezierX->clearKeyFrames();
        _imp->curveRightBezierX->clearKeyFrames();
        _imp->curveLeftBezierY->clearKeyFrames();
        _imp->curveRightBezierY->clearKeyFrames();
    } else {
        _imp->guiCurveX->clearKeyFrames();
        _imp->guiCurveY->clearKeyFrames();
        _imp->guiCurveLeftBezierX->clearKeyFrames();
        _imp->guiCurveRightBezierX->clearKeyFrames();
        _imp->guiCurveLeftBezierY->clearKeyFrames();
        _imp->guiCurveRightBezierY->clearKeyFrames();
    }
}

void
BezierCP::getDrawnPositionAtTime(bool useGuiCurves,
                                 double time,
                                 double positions[6]) const
{
    const ViewIdx view(0);

    getPositionAtTime(useGuiCurves, time, view, &positions[0], &positions[1]);
    getLeftBezierPointAtTime(useGuiCurves, time, view, &positions[2], &positions[3]);
    getRightBezierPointAtTime(useGuiCurves, time, view, &positions[4], &positions[5]);
}

bool
BezierCP::isOffPoint(bool useGuiCurves,
                     const BezierCP& other) const
{
    std::set<double> times;

    getKeyframeTimes(useGuiCurves, &times);
    other.getKeyframeTimes(useGuiCurves, &times);
    if ( times.empty() ) {
        times.insert(0.); // none of the curves is animated
    }
    for (std::set<double>::const_iterator it = times.begin(); it != times.end(); ++it) {
        double p[6], o[6];
        getDrawnPositionAtTime(useGuiCurves, *it, p);
        other.getDrawnPositionAtTime(useGuiCurves, *it, o);
        for (int i = 0; i < 6; ++i) {
            // a feather point dragged back to its control point keeps the rounding of the drags (about 1e-13)
            if ( std::abs(p[i] - o[i]) > 1e-9 * std::max( 1., std::abs(o[i]) ) ) {
                return true;
            }
        }
    }

    return false;
}

void
BezierCP::mirrorAround(bool useGuiCurves,
                       const BezierCP& center)
{
    if ( !isOffPoint(useGuiCurves, center) ) {
        return;
    }
    // the positions without a keyframe stand at one time, where none of the curves is animated
    std::map<double, KeyframeTypeEnum> keys;
    {
        std::list<std::pair<double, KeyframeTypeEnum> > centerKeys, pointKeys;
        center.getKeyFrames(useGuiCurves, &centerKeys);
        getKeyFrames(useGuiCurves, &pointKeys);
        keys.insert( pointKeys.begin(), pointKeys.end() );
        // a keyframe that only center has: the point needs it too, to stay opposite to it
        keys.insert( centerKeys.begin(), centerKeys.end() );
    }
    const bool animated = !keys.empty();
    if (!animated) {
        keys.insert( std::make_pair(0., eKeyframeTypeSmooth) );
    }

    // all the positions are read before one is set: a keyframe set changes the curve between the others
    struct Mirrored
    {
        double time, x, y, leftX, leftY, rightX, rightY;
    };
    std::vector<Mirrored> positions;
    bool aligned = true;
    for (std::map<double, KeyframeTypeEnum>::const_iterator it = keys.begin(); it != keys.end(); ++it) {
        const double time = it->first;
        double c[6], p[6];
        // the tangents as they are drawn: on a line through the point, unless they are broken
        center.getDrawnPositionAtTime(useGuiCurves, time, c);
        getDrawnPositionAtTime(useGuiCurves, time, p);
        for (int i = 0; i < 6; ++i) {
            p[i] = 2. * c[i] - p[i];
        }
        // the distance from the point to the line through its tangents
        const double vx = p[4] - p[2];
        const double vy = p[5] - p[3];
        const double v = std::sqrt(vx * vx + vy * vy);
        aligned = aligned && ( (v == 0.) || (std::abs( vy * (p[0] - p[2]) - vx * (p[1] - p[3]) ) <= 1e-6 * v) );
        const Mirrored m = {time, p[0], p[1], p[2], p[3], p[4], p[5]};
        positions.push_back(m);
    }
    if (!aligned) {
        // otherwise they would be drawn moved onto a line through the point
        setBroken(true);
    }

    for (std::vector<Mirrored>::const_iterator it = positions.begin(); it != positions.end(); ++it) {
        if (animated) {
            setPositionAtTime(useGuiCurves, it->time, it->x, it->y);
            setLeftBezierPointAtTime(useGuiCurves, it->time, it->leftX, it->leftY);
            setRightBezierPointAtTime(useGuiCurves, it->time, it->rightX, it->rightY);
        } else {
            setStaticPosition(useGuiCurves, it->x, it->y);
            setLeftBezierStaticPosition(useGuiCurves, it->leftX, it->leftY);
            setRightBezierStaticPosition(useGuiCurves, it->rightX, it->rightY);
        }
    }
    if (animated) {
        // a keyframe that is set is smooth: put the type of its interpolation back (a Free or Broken one, which only a
        // script can set on a shape, gets the slopes of a smooth one)
        for (std::map<double, KeyframeTypeEnum>::const_iterator it = keys.begin(); it != keys.end(); ++it) {
            const int index = getKeyFrameIndex(useGuiCurves, it->first);
            if (index >= 0) {
                setKeyFrameInterpolation(useGuiCurves, it->second, index);
            }
        }
    }
} // BezierCP::mirrorAround

void
BezierCP::removeKeyframe(bool useGuiCurves,
                         double time)
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    ///if the keyframe count reaches 0 update the "static" values which may be fetched
    if (_imp->curveX->getKeyFramesCount() == 1) {
        QMutexLocker l(&_imp->staticPositionMutex);
        if (!useGuiCurves) {
            _imp->x = _imp->curveX->getValueAt(time);
            _imp->y = _imp->curveY->getValueAt(time);
            _imp->leftX = _imp->curveLeftBezierX->getValueAt(time);
            _imp->leftY = _imp->curveLeftBezierY->getValueAt(time);
            _imp->rightX = _imp->curveRightBezierX->getValueAt(time);
            _imp->rightY = _imp->curveRightBezierY->getValueAt(time);
        }
        _imp->guiX = _imp->guiCurveX->getValueAt(time);
        _imp->guiY = _imp->guiCurveY->getValueAt(time);
        _imp->guiLeftX = _imp->guiCurveLeftBezierX->getValueAt(time);
        _imp->guiLeftY = _imp->guiCurveLeftBezierY->getValueAt(time);
        _imp->guiRightX = _imp->guiCurveRightBezierX->getValueAt(time);
        _imp->guiRightY = _imp->guiCurveRightBezierY->getValueAt(time);
    }

    try {
        if (!useGuiCurves) {
            _imp->curveX->removeKeyFrameWithTime(time);
            _imp->curveY->removeKeyFrameWithTime(time);
            _imp->curveLeftBezierX->removeKeyFrameWithTime(time);
            _imp->curveRightBezierX->removeKeyFrameWithTime(time);
            _imp->curveLeftBezierY->removeKeyFrameWithTime(time);
            _imp->curveRightBezierY->removeKeyFrameWithTime(time);
        }
        _imp->guiCurveX->removeKeyFrameWithTime(time);
        _imp->guiCurveY->removeKeyFrameWithTime(time);
        _imp->guiCurveLeftBezierX->removeKeyFrameWithTime(time);
        _imp->guiCurveRightBezierX->removeKeyFrameWithTime(time);
        _imp->guiCurveLeftBezierY->removeKeyFrameWithTime(time);
        _imp->guiCurveRightBezierY->removeKeyFrameWithTime(time);
    } catch (...) {
    }
}

bool
BezierCP::hasKeyFrameAtTime(bool useGuiCurves,
                            double time) const
{
    KeyFrame k;

    if (!useGuiCurves) {
        return _imp->curveX->getKeyFrameWithTime(time, &k);
    } else {
        return _imp->guiCurveX->getKeyFrameWithTime(time, &k);
    }
}

void
BezierCP::getKeyframeTimes(bool useGuiCurves,
                           std::set<double>* times) const
{
    KeyFrameSet set;

    if (!useGuiCurves) {
        set = _imp->curveX->getKeyFrames_mt_safe();
    } else {
        set = _imp->guiCurveX->getKeyFrames_mt_safe();
    }

    for (KeyFrameSet::iterator it = set.begin(); it != set.end(); ++it) {
        times->insert( it->getTime() );
    }
}

void
BezierCP::getKeyFrames(bool useGuiCurves,
                       std::list<std::pair<double, KeyframeTypeEnum> >* keys) const
{
    KeyFrameSet set;

    if (!useGuiCurves) {
        set = _imp->curveX->getKeyFrames_mt_safe();
    } else {
        set = _imp->guiCurveX->getKeyFrames_mt_safe();
    }
    for (KeyFrameSet::iterator it = set.begin(); it != set.end(); ++it) {
        keys->push_back( std::make_pair( it->getTime(), it->getInterpolation() ) );
    }
}

int
BezierCP::getKeyFrameIndex(bool useGuiCurves,
                           double time) const
{
    if (!useGuiCurves) {
        return _imp->curveX->keyFrameIndex(time);
    } else {
        return _imp->guiCurveX->keyFrameIndex(time);
    }
}

void
BezierCP::setKeyFrameInterpolation(bool useGuiCurves,
                                   KeyframeTypeEnum interp,
                                   int index)
{
    if (!useGuiCurves) {
        _imp->curveX->setKeyFrameInterpolation(interp, index);
        _imp->curveY->setKeyFrameInterpolation(interp, index);
        _imp->curveLeftBezierX->setKeyFrameInterpolation(interp, index);
        _imp->curveLeftBezierY->setKeyFrameInterpolation(interp, index);
        _imp->curveRightBezierX->setKeyFrameInterpolation(interp, index);
        _imp->curveRightBezierY->setKeyFrameInterpolation(interp, index);
    } else {
        _imp->guiCurveX->setKeyFrameInterpolation(interp, index);
        _imp->guiCurveY->setKeyFrameInterpolation(interp, index);
        _imp->guiCurveLeftBezierX->setKeyFrameInterpolation(interp, index);
        _imp->guiCurveLeftBezierY->setKeyFrameInterpolation(interp, index);
        _imp->guiCurveRightBezierX->setKeyFrameInterpolation(interp, index);
        _imp->guiCurveRightBezierY->setKeyFrameInterpolation(interp, index);
    }
}

double
BezierCP::getKeyframeTime(bool useGuiCurves,
                          int index) const
{
    KeyFrame k;
    bool ok;

    if (!useGuiCurves) {
        ok = _imp->curveX->getKeyFrameWithIndex(index, &k);
    } else {
        ok = _imp->guiCurveX->getKeyFrameWithIndex(index, &k);
    }

    if (ok) {
        return k.getTime();
    } else {
        return std::numeric_limits<int>::max();
    }
}

int
BezierCP::getKeyframesCount(bool useGuiCurves) const
{
    return !useGuiCurves ? _imp->curveX->getKeyFramesCount() : _imp->guiCurveX->getKeyFramesCount();
}

int
BezierCP::getControlPointsCount() const
{
    BezierPtr b = _imp->holder.lock();

    assert(b);

    return b->getControlPointsCount();
}

BezierPtr
BezierCP::getBezier() const
{
    BezierPtr b = _imp->holder.lock();

    assert(b);

    return b;
}

int
BezierCP::isNearbyTangent(bool useGuiCurves,
                          double time,
                          ViewIdx view,
                          double x,
                          double y,
                          double acceptance) const
{
    // a shape that crosses the line at infinity of its perspective transform has nothing to hit (#1943)
    if ( !getBezier()->hasFiniteImageAtTime(useGuiCurves, time) ) {
        return -1;
    }

    Transform::Point3D p, left, right;

    p.z = left.z = right.z = 1;

    Transform::Matrix3x3 transform;
    getBezier()->getTransformAtTime(time, &transform);

    getPositionAtTime(useGuiCurves, time, view, &p.x, &p.y);
    getLeftBezierPointAtTime(useGuiCurves, time, view, &left.x, &left.y);
    getRightBezierPointAtTime(useGuiCurves, time, view, &right.x, &right.y);

    if ( !Transform::mapPoint(transform, &p) || !Transform::mapPoint(transform, &left) || !Transform::mapPoint(transform, &right) ) {
        return -1; // no image, nothing to hit (#1943)
    }

    if ( (p.x != left.x) || (p.y != left.y) ) {
        if ( ( left.x >= (x - acceptance) ) && ( left.x <= (x + acceptance) ) && ( left.y >= (y - acceptance) ) && ( left.y <= (y + acceptance) ) ) {
            return 0;
        }
    }
    if ( (p.x != right.x) || (p.y != right.y) ) {
        if ( ( right.x >= (x - acceptance) ) && ( right.x <= (x + acceptance) ) && ( right.y >= (y - acceptance) ) && ( right.y <= (y + acceptance) ) ) {
            return 1;
        }
    }

    return -1;
}

#define TANGENTS_CUSP_LIMIT 25


NATRON_NAMESPACE_ANONYMOUS_ENTER

static void
cuspTangent(double x,
            double y,
            double *tx,
            double *ty,
            const std::pair<double, double>& pixelScale)
{
    ///decrease the tangents distance by 1 fourth
    ///if the tangents are equal to the control point, make them 10 pixels long
    double dx = *tx - x;
    double dy = *ty - y;
    double distSquare = dx * dx + dy * dy;

    if (distSquare <= pixelScale.first * pixelScale.second * TANGENTS_CUSP_LIMIT * TANGENTS_CUSP_LIMIT) {
        *tx = x;
        *ty = y;
    } else {
        double newDx = 0.9 * dx;
        double newDy = 0.9 * dy;
        *tx = x + newDx;
        *ty = y + newDy;
    }
}

static void
smoothTangent(bool useGuiCurves,
              double time,
              bool left,
              const BezierCP* p,
              const Transform::Matrix3x3& transform,
              double x,
              double y,
              double *tx,
              double *ty,
              const std::pair<double, double>& pixelScale)
{
    if ( (x == *tx) && (y == *ty) ) {
        const std::list<BezierCPPtr> & cps = ( p->isFeatherPoint() ?
                                                                  p->getBezier()->getFeatherPoints() :
                                                                  p->getBezier()->getControlPoints() );

        if (cps.size() == 1) {
            return;
        }

        std::list<BezierCPPtr>::const_iterator prev = cps.end();
        if ( prev != cps.begin() ) {
            --prev;
        }
        std::list<BezierCPPtr>::const_iterator next = cps.begin();
        if ( next != cps.end() ) {
            ++next;
        }

        int index = 0;
        int cpCount = (int)cps.size();
        for (std::list<BezierCPPtr>::const_iterator it = cps.begin();
             it != cps.end();
             ++it) {
            if ( prev == cps.end() ) {
                prev = cps.begin();
            }
            if ( next == cps.end() ) {
                next = cps.begin();
            }
            if (it->get() == p) {
                break;
            }

            // increment for next iteration
            if ( prev != cps.end() ) {
                ++prev;
            }
            if ( next != cps.end() ) {
                ++next;
            }
            ++index;
        } // for(it)
        if ( prev == cps.end() ) {
            prev = cps.begin();
        }
        if ( next == cps.end() ) {
            next = cps.begin();
        }

        assert(index < cpCount);
        Q_UNUSED(index);
        Q_UNUSED(cpCount);

        double leftDx, leftDy, rightDx, rightDy;
        Bezier::leftDerivativeAtPoint(useGuiCurves, time, *p, **prev, transform, &leftDx, &leftDy);
        Bezier::rightDerivativeAtPoint(useGuiCurves, time, *p, **next, transform, &rightDx, &rightDy);
        double norm = sqrt( (rightDx - leftDx) * (rightDx - leftDx) + (rightDy - leftDy) * (rightDy - leftDy) );
        Point delta;
        ///normalize derivatives by their norm
        if (norm != 0) {
            delta.x = ( (rightDx - leftDx) / norm ) * TANGENTS_CUSP_LIMIT * pixelScale.first;
            delta.y = ( (rightDy - leftDy) / norm ) * TANGENTS_CUSP_LIMIT * pixelScale.second;
        } else {
            ///both derivatives are the same, use the direction of the left one
            norm = sqrt( (leftDx - x) * (leftDx - x) + (leftDy - y) * (leftDy - y) );
            if (norm != 0) {
                delta.x = ( (rightDx - x) / norm ) * TANGENTS_CUSP_LIMIT * pixelScale.first;
                delta.y = ( (leftDy - y) / norm ) * TANGENTS_CUSP_LIMIT * pixelScale.second;
            } else {
                ///both derivatives and control point are equal, just use 0
                delta.x = delta.y = 0;
            }
        }

        if (!left) {
            *tx = x + delta.x;
            *ty = y + delta.y;
        } else {
            *tx = x - delta.x;
            *ty = y - delta.y;
        }
    } else {
        ///increase the tangents distance by 1 fourth
        ///if the tangents are equal to the control point, make them 10 pixels long
        double dx = *tx - x;
        double dy = *ty - y;
        double newDx, newDy;
        if ( (dx == 0) && (dy == 0) ) {
            dx = (dx < 0 ? -TANGENTS_CUSP_LIMIT : TANGENTS_CUSP_LIMIT) * pixelScale.first;
            dy = (dy < 0 ? -TANGENTS_CUSP_LIMIT : TANGENTS_CUSP_LIMIT) * pixelScale.second;
        }
        newDx = dx * 1.1;
        newDy = dy * 1.1;

        *tx = x + newDx;
        *ty = y + newDy;
    }
} // smoothTangent

NATRON_NAMESPACE_ANONYMOUS_EXIT


bool
BezierCP::cuspPoint(bool useGuiCurves,
                    double time,
                    ViewIdx view,
                    bool autoKeying,
                    bool rippleEdit,
                    const std::pair<double, double>& pixelScale)
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    double x, y, leftX, leftY, rightX, rightY;
    getPositionAtTime(useGuiCurves, time, view, &x, &y);
    getLeftBezierPointAtTime(useGuiCurves, time, view, &leftX, &leftY);
    bool isOnKeyframe = getRightBezierPointAtTime(useGuiCurves, time, view, &rightX, &rightY);
    double newLeftX = leftX, newLeftY = leftY, newRightX = rightX, newRightY = rightY;
    cuspTangent(x, y, &newLeftX, &newLeftY, pixelScale);
    cuspTangent(x, y, &newRightX, &newRightY, pixelScale);

    bool keyframeSet = false;

    if (autoKeying || isOnKeyframe) {
        setLeftBezierPointAtTime(useGuiCurves, time, newLeftX, newLeftY);
        setRightBezierPointAtTime(useGuiCurves, time, newRightX, newRightY);
        if (!isOnKeyframe) {
            keyframeSet = true;
        }
    }

    if (rippleEdit) {
        std::set<double> times;
        getKeyframeTimes(useGuiCurves, &times);
        for (std::set<double>::iterator it = times.begin(); it != times.end(); ++it) {
            setLeftBezierPointAtTime(useGuiCurves, *it, newLeftX, newLeftY);
            setRightBezierPointAtTime(useGuiCurves, *it, newRightX, newRightY);
        }
    }

    return keyframeSet;
}

bool
BezierCP::smoothPoint(bool useGuiCurves,
                      double time,
                      ViewIdx view,
                      bool autoKeying,
                      bool rippleEdit,
                      const std::pair<double, double>& pixelScale)
{
    ///only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    Transform::Matrix3x3 transform;
    getBezier()->getTransformAtTime(time, &transform);

    Transform::Point3D pos, left, right;
    pos.z = left.z = right.z = 1.;

    getPositionAtTime(useGuiCurves, time, view, &pos.x, &pos.y);

    getLeftBezierPointAtTime(useGuiCurves, time, view, &left.x, &left.y);
    bool isOnKeyframe = getRightBezierPointAtTime(useGuiCurves, time, view, &right.x, &right.y);

    if ( !Transform::mapPoint(transform, &pos) || !Transform::mapPoint(transform, &left) || !Transform::mapPoint(transform, &right) ) {
        return false; // no image (#1943)
    }

    smoothTangent(useGuiCurves, time, true, this, transform, pos.x, pos.y, &left.x, &left.y, pixelScale);
    smoothTangent(useGuiCurves, time, false, this, transform, pos.x, pos.y, &right.x, &right.y, pixelScale);

    // the smoothed tangents back where the point is stored (they were stored where the shape is drawn, which is the
    // same only if the shape has no transform)
    // (nothing is stored if the transform has no inverse: a shape that it flattens)
    const double det = Transform::matDeterminant(transform);
    if (det == 0.) {
        return false;
    }
    const Transform::Matrix3x3 inverse = Transform::matInverse(transform, det);
    if ( !Transform::mapPoint(inverse, &left) || !Transform::mapPoint(inverse, &right) ) {
        return false;
    }

    bool keyframeSet = false;

    if (autoKeying || isOnKeyframe) {
        setLeftBezierPointAtTime(useGuiCurves, time, left.x, left.y);
        setRightBezierPointAtTime(useGuiCurves, time, right.x, right.y);
        if (!isOnKeyframe) {
            keyframeSet = true;
        }
    }

    if (rippleEdit) {
        std::set<double> times;
        getKeyframeTimes(useGuiCurves, &times);
        for (std::set<double>::iterator it = times.begin(); it != times.end(); ++it) {
            setLeftBezierPointAtTime(useGuiCurves, *it, left.x, left.y);
            setRightBezierPointAtTime(useGuiCurves, *it, right.x, right.y);
        }
    }

    return keyframeSet;
} // BezierCP::smoothPoint

CurvePtr
BezierCP::getXCurve() const
{
    return _imp->curveX;
}

CurvePtr
BezierCP::getYCurve() const
{
    return _imp->curveY;
}

CurvePtr
BezierCP::getLeftXCurve() const
{
    return _imp->curveLeftBezierX;
}

CurvePtr
BezierCP::getLeftYCurve() const
{
    return _imp->curveLeftBezierY;
}

CurvePtr
BezierCP::getRightXCurve() const
{
    return _imp->curveRightBezierX;
}

CurvePtr
BezierCP::getRightYCurve() const
{
    return _imp->curveRightBezierY;
}

void
BezierCP::clone(const BezierCP & other)
{
    // The latest state of other is in its GUI curves: while its node renders, an edit changes only those, and the
    // internal curves, which the render reads, get it at the end of the render (Bezier::dequeueGuiActions()). This
    // point gets it in its GUI curves, and in its internal curves unless its own node renders: those then keep the
    // counterparts of other's until the end of the render, which gives them the GUI curves (#2714: a snapshot taken
    // during a render, by an undo command, had the point from before the edit).
    const BezierPtr holder = _imp->holder.lock();
    const bool internalFromGui = !holder || holder->canSetInternalPointsOrQueueCopy();
    const BezierCPPrivate& o = *other._imp;

    _imp->guiCurveX->clone(*o.guiCurveX);
    _imp->guiCurveY->clone(*o.guiCurveY);
    _imp->guiCurveLeftBezierX->clone(*o.guiCurveLeftBezierX);
    _imp->guiCurveLeftBezierY->clone(*o.guiCurveLeftBezierY);
    _imp->guiCurveRightBezierX->clone(*o.guiCurveRightBezierX);
    _imp->guiCurveRightBezierY->clone(*o.guiCurveRightBezierY);

    _imp->curveX->clone(internalFromGui ? *o.guiCurveX : *o.curveX);
    _imp->curveY->clone(internalFromGui ? *o.guiCurveY : *o.curveY);
    _imp->curveLeftBezierX->clone(internalFromGui ? *o.guiCurveLeftBezierX : *o.curveLeftBezierX);
    _imp->curveLeftBezierY->clone(internalFromGui ? *o.guiCurveLeftBezierY : *o.curveLeftBezierY);
    _imp->curveRightBezierX->clone(internalFromGui ? *o.guiCurveRightBezierX : *o.curveRightBezierX);
    _imp->curveRightBezierY->clone(internalFromGui ? *o.guiCurveRightBezierY : *o.curveRightBezierY);

    // read under other's lock, then written under this one's: never both locks at once (CP.21), and other's
    // position is consistent (a render thread may change it)
    double gui[6], internal[6];
    {
        QMutexLocker l(&o.staticPositionMutex);
        const double g[6] = { o.guiX, o.guiY, o.guiLeftX, o.guiLeftY, o.guiRightX, o.guiRightY };
        const double i[6] = { o.x, o.y, o.leftX, o.leftY, o.rightX, o.rightY };
        for (int k = 0; k < 6; ++k) {
            gui[k] = g[k];
            internal[k] = internalFromGui ? g[k] : i[k];
        }
    }
    {
        QMutexLocker l(&_imp->staticPositionMutex);
        _imp->guiX = gui[0];
        _imp->guiY = gui[1];
        _imp->guiLeftX = gui[2];
        _imp->guiLeftY = gui[3];
        _imp->guiRightX = gui[4];
        _imp->guiRightY = gui[5];
        _imp->x = internal[0];
        _imp->y = internal[1];
        _imp->leftX = internal[2];
        _imp->leftY = internal[3];
        _imp->rightX = internal[4];
        _imp->rightY = internal[5];
    }
    // the copies of the point (Bezier::save() and load(), Bezier::clone()) keep its broken tangents: they were
    // realigned after a save, a load or a copy of the shape
    _imp->broken = o.broken;
    _imp->openSplineWidth = o.openSplineWidth;
    _imp->openSplineFeather = o.openSplineFeather;
}

bool
BezierCP::equalsAtTime(bool useGuiCurves,
                       double time,
                       ViewIdx view,
                       const BezierCP & other) const
{
    double x, y, leftX, leftY, rightX, rightY;

    getPositionAtTime(useGuiCurves, time, view, &x, &y);
    getLeftBezierPointAtTime(useGuiCurves, time, view, &leftX, &leftY);
    getRightBezierPointAtTime(useGuiCurves, time, view, &rightX, &rightY);

    double ox, oy, oLeftX, oLeftY, oRightX, oRightY;
    other.getPositionAtTime(useGuiCurves, time, view, &ox, &oy);
    other.getLeftBezierPointAtTime(useGuiCurves, time, view, &oLeftX, &oLeftY);
    other.getRightBezierPointAtTime(useGuiCurves, time, view, &oRightX, &oRightY);

    if ( (x == ox) && (y == oy) && (leftX == oLeftX) && (leftY == oLeftY) && (rightX == oRightX) && (rightY == oRightY) ) {
        return true;
    }

    return false;
}

void
BezierCP::cloneInternalCurvesToGuiCurves()
{
    _imp->guiCurveX->clone(*_imp->curveX);
    _imp->guiCurveY->clone(*_imp->curveY);


    _imp->guiCurveLeftBezierX->clone(*_imp->curveLeftBezierX);
    _imp->guiCurveLeftBezierY->clone(*_imp->curveLeftBezierY);
    _imp->guiCurveRightBezierX->clone(*_imp->curveRightBezierX);
    _imp->guiCurveRightBezierY->clone(*_imp->curveRightBezierY);

    QMutexLocker k(&_imp->staticPositionMutex);
    _imp->guiX = _imp->x;
    _imp->guiY = _imp->y;
    _imp->guiLeftX = _imp->leftX;
    _imp->guiLeftY = _imp->leftY;
    _imp->guiRightX = _imp->rightX;
    _imp->guiRightY = _imp->rightY;
}

void
BezierCP::cloneGuiCurvesToInternalCurves()
{
    _imp->curveX->clone(*_imp->guiCurveX);
    _imp->curveY->clone(*_imp->guiCurveY);


    _imp->curveLeftBezierX->clone(*_imp->guiCurveLeftBezierX);
    _imp->curveLeftBezierY->clone(*_imp->guiCurveLeftBezierY);
    _imp->curveRightBezierX->clone(*_imp->guiCurveRightBezierX);
    _imp->curveRightBezierY->clone(*_imp->guiCurveRightBezierY);

    QMutexLocker k(&_imp->staticPositionMutex);
    _imp->x = _imp->guiX;
    _imp->y = _imp->guiY;
    _imp->leftX = _imp->guiLeftX;
    _imp->leftY = _imp->guiLeftY;
    _imp->rightX = _imp->guiRightX;
    _imp->rightY = _imp->guiRightY;
}

NATRON_NAMESPACE_EXIT

