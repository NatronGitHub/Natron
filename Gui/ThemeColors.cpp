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

#include "ThemeColors.h"

#include <algorithm> // clamp, max, min
#include <cmath> // pow, sqrt

#include "Engine/AppManager.h"
#include "Engine/Settings.h"

NATRON_NAMESPACE_ENTER

namespace ThemeColors {
static double
relativeLuminance(const QColor& c)
{
    const auto linear = [](double v) {
        return (v <= 0.04045) ? (v / 12.92) : std::pow( (v + 0.055) / 1.055, 2.4 );
    };

    return 0.2126 * linear( c.redF() ) + 0.7152 * linear( c.greenF() ) + 0.0722 * linear( c.blueF() );
}

double
contrastRatio(const QColor& a,
              const QColor& b)
{
    const double la = relativeLuminance(a);
    const double lb = relativeLuminance(b);

    return ( std::max(la, lb) + 0.05 ) / ( std::min(la, lb) + 0.05 );
}

QColor
readableOn(const QColor& color,
           const QColor& background,
           double minContrast)
{
    // black has the most contrast with a background lighter than this luminance, white with a darker one
    const bool towardsBlack = relativeLuminance(background) > 0.179;
    QColor mixed = color;

    for (int step = 1; step <= 10 && contrastRatio(mixed, background) < minContrast; ++step) {
        const double t = step / 10.;
        const double target = towardsBlack ? 0. : 1.;
        mixed.setRgbF( color.redF() * (1. - t) + target * t,
                       color.greenF() * (1. - t) + target * t,
                       color.blueF() * (1. - t) + target * t,
                       color.alphaF() );
    }

    return mixed;
}

QColor
pickReadable(std::initializer_list<QColor> candidates,
             const QColor& background,
             double minContrast,
             const QColor& avoid)
{
    for (const QColor& c : candidates) {
        const double dr = c.redF() - avoid.redF();
        const double dg = c.greenF() - avoid.greenF();
        const double db = c.blueF() - avoid.blueF();
        if ( (contrastRatio(c, background) >= minContrast) && (std::sqrt(dr * dr + dg * dg + db * db) >= 0.4) ) {
            return c;
        }
    }

    return blackOrWhiteOn(background);
}

QColor
blackOrWhiteOn(const QColor& background)
{
    const QColor black(Qt::black), white(Qt::white);

    return ( contrastRatio(black, background) >= contrastRatio(white, background) ) ? black : white;
}

QColor
settingsColor(void (Settings::*getter)(double*, double*, double*) const)
{
    double r, g, b;

    ( appPTR->getCurrentSettings().get()->*getter )(&r, &g, &b);
    QColor c;
    c.setRgbF( std::clamp(r, 0., 1.), std::clamp(g, 0., 1.), std::clamp(b, 0., 1.) );

    return c;
}

QColor
disabledTextColor(bool light)
{
    return light ? QColor(128, 128, 128) : QColor(Qt::black);
}
} // namespace ThemeColors

NATRON_NAMESPACE_EXIT
