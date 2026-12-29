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

#ifndef Engine_RotoStrokeItem_h
#define Engine_RotoStrokeItem_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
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
#include "Engine/RotoDrawableItem.h"
#include "Engine/EngineFwd.h"

NATRON_NAMESPACE_ENTER

/**
 * @class A base class for all items made by the roto context
 **/


/**
 * @class Base class for all strokes
 **/
struct RotoStrokeItemPrivate;
class RotoStrokeItem
    : public RotoDrawableItem
{
public:

    RotoStrokeItem(RotoStrokeType type,
                   const RotoContextPtr& context,
                   const std::string & name,
                   const RotoLayerPtr& parent);

    virtual ~RotoStrokeItem();


    RotoStrokeType getBrushType() const;

    // The values of a new stroke (made in the viewer or by Python, not loaded, pasted or duplicated) that differ from
    // the defaults of its parameters: a Clone or Reveal stroke extends the edges of its source (#2417), with Black
    // Outside off, when its Transform plug-in has Extend Edges, and its clone transform is centred on the format of
    // the RotoPaint node (#2492). Call after createNodes().
    void setNewStrokeDefaults();

    bool isEmpty() const;

    /**
     * @brief Appends to the paint stroke the raw points list.
     * @returns True if the number of points is > 1
     **/
    bool appendPoint(bool newStroke, const RotoPoint& p);

    void addStroke(const CurvePtr& xCurve,
                   const CurvePtr& yCurve,
                   const CurvePtr& pCurve);

    /**
     * @brief Adds a stroke made of points, with the interpolation that appendPoint() gives them (Catmull-Rom).
     * The timestamps of the points are the times of the keyframes of the stroke's curves.
     **/
    void addStroke(const std::vector<RotoPoint>& points);

    /**
     * @brief The points of each stroke: the keyframes of its x, y and pressure curves
     **/
    std::vector<std::vector<RotoPoint> > getStrokesPoints() const;

    /**
     * @brief Returns true if the stroke should be removed
     **/
    bool removeLastStroke(CurvePtr* xCurve,
                          CurvePtr* yCurve,
                          CurvePtr* pCurve);

    std::vector<cairo_pattern_t*> getPatternCache() const;
    void updatePatternCache(const std::vector<cairo_pattern_t*>& cache);

    double renderSingleStroke(const RectD& rod,
                              const std::list<std::pair<Point, double> >& points,
                              unsigned int mipmapLevel,
                              double par,
                              const ImagePlaneDesc& components,
                              ImageBitDepthEnum depth,
                              double distToNext,
                              ImagePtr *wholeStrokeImage);


    bool getMostRecentStrokeChangesSinceAge(double time,
                                            int lastAge,
                                            int lastMultiStrokeIndex,
                                            std::list<std::pair<Point, double> >* points,
                                            RectD* pointsBbox,
                                            RectD* wholeStrokeBbox,
                                            int* newAge,
                                            int* strokeIndex);

    RectD getWholeStrokeRoDWhilePainting() const;

    void setStrokeFinished();


    virtual void clone(const RotoItem* other) OVERRIDE FINAL;

    /**
     * @brief Must be implemented by the derived class to save the state into
     * the serialization object.
     * Derived implementations must call the parent class implementation.
     **/
    virtual void save(RotoItemSerialization* obj) const OVERRIDE FINAL;

    /**
     * @brief Must be implemented by the derived class to load the state from
     * the serialization object.
     * Derived implementations must call the parent class implementation.
     **/
    virtual void load(const RotoItemSerialization & obj) OVERRIDE FINAL;
    virtual RectD getBoundingBox(double time) const OVERRIDE FINAL;


    /**
     * @brief The points of the stroke at time, in pixels at mipmapLevel, and its bounding box (in canonical
     * coordinates).
     * @param window If not null, the render window, in canonical coordinates: the segments far from it are sampled
     * only where they may draw in it (Bezier::sampleSegmentInWindow()). Without it, a segment gets at most 100000
     * points. A part of the stroke left out of the window becomes its chord, which is shorter: the length along the
     * stroke after it, and so the places of the dabs after it, then depend on the window. This happens only after a
     * segment whose control points are more than Bezier::kSamplingSafeMargin pixels from the window: the render of
     * such a stroke used to take hours or more. The mask of a render tile inside the node's format is sampled in that
     * whole format, the same window for every such tile (RotoContext.cpp, samplingWindow()); only tiles that reach
     * past the format (No Clip, or a region grown by a Mask or a Mix), straddling its edge or not, may differ, by
     * rounding.
     * @param visiblePortions If not null, the Visible portion of each stroke, as the fractions of its points that
     * cut it where the stroke sampled without the window is cut (Bezier::visiblePortionInWindow()), so that the cut
     * doesn't move from a render tile to the next: by length along it, or by count of points with the Natron 2.5
     * brush.
     **/
    void evaluateStroke(unsigned int mipmapLevel, double time,
                        std::list<std::list<std::pair<Point, double> > >* strokes,
                        RectD* bbox = 0,
                        const RectD* window = 0,
                        std::vector<std::pair<double, double> >* visiblePortions = 0) const;

    std::list<CurvePtr> getXControlPoints() const;
    std::list<CurvePtr> getYControlPoints() const;

private:

    void endPaintStrokeCreation();

    RectD computeBoundingBox(double time) const;

    // Called with itemMutex held: the parameters (transform, Pressure affects size, brush size) are read before
    RectD computeBoundingBoxInternal(const Transform::Matrix3x3& transform, bool pressureAffectsSize, double halfBrushSize) const;

    std::unique_ptr<RotoStrokeItemPrivate> _imp;
};

NATRON_NAMESPACE_EXIT

#endif // Engine_RotoStrokeItem_h
