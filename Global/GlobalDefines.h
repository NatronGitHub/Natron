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

#ifndef NATRON_GLOBAL_GLOBALDEFINES_H
#define NATRON_GLOBAL_GLOBALDEFINES_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include <cstdint>
#include <utility>
#if defined(_WIN32)
#include <string>
#include <windows.h>
#include <fcntl.h>
#include <sys/stat.h>
#else
#include <cstdlib>
#endif
#include <fstream>

#include "Global/Macros.h"

#include <ofxCore.h>
#include <ofxPixels.h>

#undef toupper
#undef tolower
#undef isalpha
#undef isalnum

#include <QtGlobal>
#include <QString>
CLANG_DIAG_OFF(deprecated)
#include <QMetaType>
CLANG_DIAG_ON(deprecated)
#include "Global/Enums.h"


#if QT_VERSION < QT_VERSION_CHECK(5, 15, 3)
#error "Qt versions earlier than 5.15.3 are not supported."
#endif

// boost and C++11 also have a foreach. this breaks it. DON'T UNCOMMENT THIS.
//#undef foreach
//#define foreach Q_FOREACH


typedef std::uint32_t U32;
typedef std::uint64_t U64;
typedef std::uint8_t U8;
typedef std::uint16_t U16;


NATRON_NAMESPACE_ENTER

typedef int SequenceTime;
typedef OfxPointD Point;
typedef OfxRGBAColourF RGBAColourF;
typedef OfxRGBAColourD RGBAColourD;
typedef OfxRangeD RangeD;


///these are used between process to communicate via the pipes
#define kRenderingStartedShort "-b"

#define kFrameRenderedStringShort "-r"

#define kProgressChangedStringShort "-p"

#define kRenderingFinishedStringShort "-e"

#define kAbortRenderingStringShort "-a"

#define kBgProcessServerCreatedShort "--bg_server_created"

//Increment this to wipe all disk cache structure and ensure that the user has a clean cache when starting the next version of Natron
// 5: viewer tile files could share tiles before #1125/#1126
// 6: viewer tiles that the image only partly covered kept stale pixels before #2143
// 7: one-channel planes that aren't alpha (depth.Z) were cached black in color before #2554
// 8: the images converted to 16 bits were too bright, and white was black in them
#define NATRON_CACHE_VERSION 8
#define kNatronCacheVersionSettingsKey "NatronCacheVersionSettingsKey"
// The cache version of a disk cache folder that is not the default one (see AppManager::exchangeCacheVersionInFolder())
#define kNatronCacheVersionFileName "NatronCacheVersion.txt"


#define kNodeGraphObjectName "nodeGraph"
#define kCurveEditorObjectName "curveEditor"
#define kDopeSheetEditorObjectName "dopeSheetEditor"

// Default fonts, used by the Gui and by the Engine settings (which must not include Gui headers).
#define NATRON_FONT "Droid Sans"
#define NATRON_FONT_ALT "Droid Sans"
#define NATRON_SCRIPT_FONT "Courier New"
#define NATRON_FONT_SIZE_6 6
#define NATRON_FONT_SIZE_8 8
#define NATRON_FONT_SIZE_10 10
#define NATRON_FONT_SIZE_11 11
#define NATRON_FONT_SIZE_12 12
#define NATRON_FONT_SIZE_13 13
#define NATRON_FONT_SIZE_DEFAULT NATRON_FONT_SIZE_11 // the sliders font becomes undreadable below 11 on non-HiDPI mac displays

#define kCurveEditorMoveMultipleKeysCommandCompressionID 2
#define kKnobUndoChangeCommandCompressionID 3
#define kNodeGraphMoveNodeCommandCompressionID 4
#define kRotoMoveControlPointsCompressionID 5
#define kRotoMoveTangentCompressionID 6
#define kRotoCuspSmoothCompressionID 7
#define kRotoMoveFeatherBarCompressionID 8
#define kRotoMakeBezierCompressionID 9
#define kRotoMakeEllipseCompressionID 10
#define kRotoMakeRectangleCompressionID 11
#define kRotoTransformCompressionID 12
#define kMultipleKnobsUndoChangeCommandCompressionID 13
#define kNodeGraphMoveNodeBackdropCommandCompressionID 14
#define kNodeGraphResizeNodeBackdropCommandCompressionID 15
#define kCurveEditorMoveTangentsCommandCompressionID 16
#define kCurveEditorTransformKeysCommandCompressionID 17
#define kDopeSheetEditorMoveKeysCommandCompressionID 18
#define kDopeSheetEditorLeftTrimCommandCompressionID 19
#define kDopeSheetEditorRightTrimCommandCompressionID 20
#define kDopeSheetEditorTransformKeysCommandCompressionID 21
#define kDopeSheetEditorSlipReaderCommandCompressionID 23
#define kNodeUndoChangeCommandCompressionID 24

#define PY_VERSION_STRINGIZE_(major, minor) \
    # major "." # minor

#define PY_VERSION_STRINGIZE(major, minor) \
    PY_VERSION_STRINGIZE_(major, minor)

#define NATRON_PY_VERSION_STRING PY_VERSION_STRINGIZE(PY_MAJOR_VERSION, PY_MINOR_VERSION)

#define PY_VERSION_STRINGIZE_NO_DOT_(major, minor) \
    # major # minor

#define PY_VERSION_STRINGIZE_NO_DOT(major, minor) \
    PY_VERSION_STRINGIZE_NO_DOT_(major, minor)

#define NATRON_PY_VERSION_STRING_NO_DOT PY_VERSION_STRINGIZE_NO_DOT(PY_MAJOR_VERSION, PY_MINOR_VERSION)

NATRON_NAMESPACE_EXIT

Q_DECLARE_METATYPE(NATRON_NAMESPACE::SequenceTime)

#endif // ifndef NATRON_GLOBAL_GLOBALDEFINES_H
