/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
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

#include "RenderTimeHold.h"

#include "Engine/ParallelRenderArgs.h"
#include "Engine/ViewIdx.h"

NATRON_NAMESPACE_ENTER

RenderTimeHold::RenderTimeHold(NodePtr node)
    : EffectInstance(node)
{
    setSupportsRenderScaleMaybe(eSupportsYes);
}

RenderTimeHold::~RenderTimeHold()
{
}

void
RenderTimeHold::addAcceptedComponents(int /*inputNb*/,
                                      std::list<ImagePlaneDesc>* comps)
{
    comps->push_back( ImagePlaneDesc::getRGBComponents() );
    comps->push_back( ImagePlaneDesc::getRGBAComponents() );
    comps->push_back( ImagePlaneDesc::getAlphaComponents() );
}

void
RenderTimeHold::addSupportedBitDepth(std::list<ImageBitDepthEnum>* depths) const
{
    depths->push_back(eImageBitDepthByte);
    depths->push_back(eImageBitDepthShort);
    depths->push_back(eImageBitDepthFloat);
}

bool
RenderTimeHold::isHostChannelSelectorSupported(bool* /*defaultR*/,
                                               bool* /*defaultG*/,
                                               bool* /*defaultB*/,
                                               bool* /*defaultA*/) const
{
    return false;
}

double
RenderTimeHold::getHoldTime(double time) const
{
    ParallelRenderArgsPtr args = getParallelRenderArgsTLS();

    return args ? args->time : time;
}

StatusEnum
RenderTimeHold::getRegionOfDefinition(U64 hash,
                                      double time,
                                      const RenderScale & scale,
                                      ViewIdx view,
                                      RectD* rod)
{
    // the RoD of the input at the time it is held
    return EffectInstance::getRegionOfDefinition( hash, getHoldTime(time), scale, view, rod );
}

FramesNeededMap
RenderTimeHold::getFramesNeeded(double time,
                                ViewIdx view)
{
    return EffectInstance::getFramesNeeded(getHoldTime(time), view);
}

bool
RenderTimeHold::isIdentity(double time,
                           const RenderScale & /*scale*/,
                           const RectI & /*roi*/,
                           ViewIdx view,
                           double* inputTime,
                           ViewIdx* inputView,
                           int* inputNb)
{
    *inputTime = getHoldTime(time);
    *inputNb = 0;
    *inputView = view;

    return true;
}

NATRON_NAMESPACE_EXIT
