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

#include "RectD.h"

#include <cmath>
#include <cassert>
#include <stdexcept>

#include "Engine/RectI.h"
#include "Engine/RenderScale.h"

NATRON_NAMESPACE_ENTER

RectI
RectD::toPixelEnclosing(const RenderScale& renderScale,
                        double par) const
{
    return toPixelEnclosing(renderScale.toMipmapLevel(), par);
}

// The int of a whole number v, saturated to the infinite flags of OpenFX: a coordinate beyond the range of int is
// infinite (#1942: a Roto shape sent close to the line at infinity by a perspective transform has a finite but huge
// box, and converting it to int was undefined). NaN is infinite too, on the side given by nanValue.
static int
saturatedPixelCoordinate(double v,
                         int nanValue)
{
    if ( std::isnan(v) ) {
        return nanValue;
    }
    if (v <= kOfxFlagInfiniteMin) {
        return kOfxFlagInfiniteMin;
    }
    if (v >= kOfxFlagInfiniteMax) {
        return kOfxFlagInfiniteMax;
    }

    return (int)v;
}

RectI
RectD::toPixelEnclosing(unsigned int mipmapLevel,
                        double par) const
{
    const double scale = 1. / (1 << mipmapLevel);
    return RectI(saturatedPixelCoordinate(std::floor(x1 * scale / par), kOfxFlagInfiniteMin),
                 saturatedPixelCoordinate(std::floor(y1 * scale), kOfxFlagInfiniteMin),
                 saturatedPixelCoordinate(std::ceil(x2 * scale / par), kOfxFlagInfiniteMax),
                 saturatedPixelCoordinate(std::ceil(y2 * scale), kOfxFlagInfiniteMax));
}

NATRON_NAMESPACE_EXIT
