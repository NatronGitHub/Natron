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

#include "RenderScale.h"

#include <sstream>

#include "Global/Macros.h"

#include "Engine/Image.h"

NATRON_NAMESPACE_ENTER

// static
const RenderScale RenderScale::identity;

// static
std::string
RenderScale::proxyScalesText()
{
    std::ostringstream text;

    for (unsigned int level = 0; level <= kMaxProxyMipmapLevel; ++level) {
        text << ( (level == 0) ? "" : (level == kMaxProxyMipmapLevel) ? " or " : ", " ) << 1. / (1 << level);
    }

    return text.str();
}

NATRON_NAMESPACE_EXIT
