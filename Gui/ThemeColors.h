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


#ifndef Gui_ThemeColors_h
#define Gui_ThemeColors_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <initializer_list>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QColor>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/EngineFwd.h"

NATRON_NAMESPACE_ENTER

/**
 * @brief The colours that the views draw themselves (not through the stylesheet) and that must stay readable in
 * every theme.
 **/
namespace ThemeColors {
/// The contrast ratio of two colours, from 1 to 21, as WCAG 2 defines it (3 is its minimum for graphics, 4.5 for text).
double contrastRatio(const QColor& a, const QColor& b);

/// color, or, if its contrast with background is below minContrast, color mixed with black (white on a dark
/// background) in steps of a tenth until it reaches minContrast, black (white) at most.
QColor readableOn(const QColor& color, const QColor& background, double minContrast);

/// Black or white, whichever has the more contrast with background: the text drawn on a colour that the theme or
/// the user chose (a node's colour, the interpolated and keyframe colours of the parameters).
QColor blackOrWhiteOn(const QColor& background);

/// The first of candidates that has a contrast of at least minContrast with background and differs from avoid (by a
/// distance of at least 0.4 between their RGB values, from 0 to 1 each), or, if none does, the one of black and white
/// that has the most contrast with background.
QColor pickReadable(std::initializer_list<QColor> candidates, const QColor& background, double minContrast,
                    const QColor& avoid);

/// A colour of the preferences, such as &Settings::getTextColor, clamped to [0, 1].
QColor settingsColor(void (Settings::*getter)(double*, double*, double*) const);

/// The text colour of a disabled control: black on the dark backgrounds of the Dark theme, grey in a light theme,
/// where black is the text colour. The stylesheet's @disabledText@ is this colour too.
QColor disabledTextColor(bool light);
} // namespace ThemeColors

NATRON_NAMESPACE_EXIT

#endif // Gui_ThemeColors_h
