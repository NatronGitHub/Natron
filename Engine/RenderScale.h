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

#ifndef RENDERSCALE_H
#define RENDERSCALE_H

#include <cassert>
#include <optional>
#include <string>

#include "Global/Macros.h"

#include "ofxCore.h"

NATRON_NAMESPACE_ENTER

class RenderScale {
public:
    // Default constructed object has x & y scale set to 1.
    constexpr RenderScale() = default;

    // Named constant where x & y scale are both 1. (i.e the identity scale factor in both directions.)
    static const RenderScale identity;

    bool operator==(const RenderScale& rhs) const { return mipmapLevel == rhs.mipmapLevel; }
    bool operator!=(const RenderScale& rhs) const { return !(*this == rhs); }

    OfxPointD toOfxPointD() const
    {
        assert(mipmapLevel < 8 * sizeof(mipmapLevel));
        const double scale = 1. / (1 << mipmapLevel);
        return { scale, scale };
    }

    static RenderScale fromMipmapLevel(unsigned int mipmapLevel) { return RenderScale(mipmapLevel); }

    // The largest mipmap level of the viewer's proxy mode (a scale of 1/32)
    static constexpr unsigned int kMaxProxyMipmapLevel = 5;

    // The render scale of a render to disk at the scale factor scale (NatronRenderer --render-scale, App.render()):
    // one of the scales of the viewer's proxy mode, 1, 1/2, 1/4, 1/8, 1/16 or 1/32, none for another factor
    static std::optional<RenderScale> fromProxyScale(double scale)
    {
        for (unsigned int level = 0; level <= kMaxProxyMipmapLevel; ++level) {
            if ( scale == 1. / (1 << level) ) {
                return RenderScale(level);
            }
        }

        return std::nullopt;
    }

    // The scales that fromProxyScale() accepts, for the error messages: "1, 0.5, 0.25, 0.125, 0.0625 or 0.03125"
    static std::string proxyScalesText();

    unsigned int toMipmapLevel() const { return mipmapLevel; }

private:
    RenderScale(unsigned int mipmapLevel_) : mipmapLevel(mipmapLevel_) {}

    unsigned int mipmapLevel = 0;
};

NATRON_NAMESPACE_EXIT

#endif // RENDERSCALE_H
