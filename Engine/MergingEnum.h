/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2023 The Natron developers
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

#ifndef MERGINGENUM_H
#define MERGINGENUM_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>
#include <vector>
#include "Global/Enums.h"
#include "Engine/ChoiceOption.h"
#include "Engine/EngineFwd.h"

NATRON_NAMESPACE_ENTER


namespace Merge {
/**
 * @brief Returns the name of the merge oeprator as described in @openfx-supportext/ofxsMerging.h
 * Keep this in sync with the Merge node's operators otherwise everything will fall apart.
 **/
inline std::string
getOperatorString(Natron::MergingFunctionEnum operation)
{
    switch (operation) {
    case eMergeATop:

        return "atop";
    case eMergeAverage:

        return "average";
    case eMergeColor:

        return "color";
    case eMergeColorBurn:

        return "color-burn";
    case eMergeColorDodge:

        return "color-dodge";
    case eMergeConjointOver:

        return "conjoint-over";
    case eMergeCopy:

        return "copy";
    case eMergeDifference:

        return "difference";
    case eMergeDisjointOver:

        return "disjoint-over";
    case eMergeDivide:

        return "divide";
    case eMergeExclusion:

        return "exclusion";
    case eMergeFreeze:

        return "freeze";
    case eMergeFrom:

        return "from";
    case eMergeGeometric:

        return "geometric";
    case eMergeGrainExtract:

        return "grain-extract";
    case eMergeGrainMerge:

        return "grain-merge";
    case eMergeHardLight:

        return "hard-light";
    case eMergeHue:

        return "hue";
    case eMergeHypot:

        return "hypot";
    case eMergeIn:

        return "in";
    case eMergeLuminosity:

        return "luminosity";
    case eMergeMask:

        return "mask";
    case eMergeMatte:

        return "matte";
    case eMergeMax:

        return "max";
    case eMergeMin:

        return "min";
    case eMergeMinus:

        return "minus";
    case eMergeMultiply:

        return "multiply";
    case eMergeOut:

        return "out";
    case eMergeOver:

        return "over";
    case eMergeOverlay:

        return "overlay";
    case eMergePinLight:

        return "pinlight";
    case eMergePlus:

        return "plus";
    case eMergeReflect:

        return "reflect";
    case eMergeSaturation:

        return "saturation";
    case eMergeScreen:

        return "screen";
    case eMergeSoftLight:

        return "soft-light";
    case eMergeStencil:

        return "stencil";
    case eMergeUnder:

        return "under";
    case eMergeXOR:

        return "xor";
    } // switch

    return "unknown";
} // getOperationString

inline std::string
getOperatorHelpString(Natron::MergingFunctionEnum operation)
{
    switch (operation) {
    case eMergeATop:

        return "Ab + B(1 - a)";
    case eMergeAverage:

        return "(A + B) / 2";
    case eMergeColor:

        return "SetLum(A, Lum(B))";
    case eMergeColorBurn:

        return "darken B towards A";
    case eMergeColorDodge:

        return "brighten B towards A";
    case eMergeConjointOver:

        return "A + B(1-a/b), A if a > b";
    case eMergeCopy:

        return "A";
    case eMergeDifference:

        return "abs(A-B)";
    case eMergeDisjointOver:

        return "A if a >= 1, A+B if a+b < 1, A+B(1-a)/b otherwise";
    case eMergeDivide:

        return "A/B, 0 if B <= 0";
    case eMergeExclusion:

        return "A+B-2AB";
    case eMergeFreeze:

        return "max(0, 1-sqrt(1-A)/B), 0 if B <= 0";
    case eMergeFrom:

        return "B-A";
    case eMergeGeometric:

        return "2AB/(A+B)";
    case eMergeGrainMerge:

        return "B + A - 0.5";
    case eMergeGrainExtract:

        return "B - A + 0.5";
    case eMergeHardLight:

        return "multiply if A < 0.5, screen if A > 0.5";
    case eMergeHue:

        return "SetLum(SetSat(A, Sat(B)), Lum(B))";
    case eMergeHypot:

        return "sqrt(A*A+B*B)";
    case eMergeIn:

        return "Ab";
    case eMergeLuminosity:

        return "SetLum(B, Lum(A))";
    case eMergeMask:

        return "Ba";
    case eMergeMatte:

        return "Aa + B(1-a) (unpremultiplied over)";
    case eMergeMax:

        return "max(A, B)";
    case eMergeMin:

        return "min(A, B)";
    case eMergeMinus:

        return "A-B";
    case eMergeMultiply:

        return "AB, A if A < 0 and B < 0";
    case eMergeOut:

        return "A(1-b)";
    case eMergeOver:

        return "A+B(1-a)";
    case eMergeOverlay:

        return "multiply if B<0.5, screen if B>0.5";
    case eMergePinLight:

        return "max(B, 2*A - 1) if A >= 0.5, min(B, 2*A) otherwise";
    case eMergePlus:

        return "A+B";
    case eMergeReflect:

        return "min(1, A*A / (1 - B)), 1 if B >= 1";
    case eMergeSaturation:

        return "SetLum(SetSat(B, Sat(A)), Lum(B))";
    case eMergeScreen:

        return "A+B-AB, max(A, B) if A > 1 and B > 1";
    case eMergeSoftLight:

        return "burn-in if A < 0.5, lighten if A > 0.5";
    case eMergeStencil:

        return "B(1-a)";
    case eMergeUnder:

        return "A(1-b)+B";
    case eMergeXOR:

        return "A(1-b)+B(1-a)";
    } // switch

    return "unknown";
} // getOperationHelpString

inline
Natron::PixmapEnum
getOperatorPixmap(Natron::MergingFunctionEnum operation)
{
    switch (operation) {
    case eMergeATop:

        return NATRON_PIXMAP_MERGE_ATOP;
    case eMergeAverage:

        return NATRON_PIXMAP_MERGE_AVERAGE;
    case eMergeColor:

        return NATRON_PIXMAP_MERGE_COLOR;
    case eMergeColorBurn:

        return NATRON_PIXMAP_MERGE_COLOR_BURN;
    case eMergeColorDodge:

        return NATRON_PIXMAP_MERGE_COLOR_DODGE;
    case eMergeConjointOver:

        return NATRON_PIXMAP_MERGE_CONJOINT_OVER;
    case eMergeCopy:

        return NATRON_PIXMAP_MERGE_COPY;
    case eMergeDifference:

        return NATRON_PIXMAP_MERGE_DIFFERENCE;
    case eMergeDisjointOver:

        return NATRON_PIXMAP_MERGE_DISJOINT_OVER;
    case eMergeDivide:

        return NATRON_PIXMAP_MERGE_DIVIDE;
    case eMergeExclusion:

        return NATRON_PIXMAP_MERGE_EXCLUSION;
    case eMergeFreeze:

        return NATRON_PIXMAP_MERGE_FREEZE;
    case eMergeFrom:

        return NATRON_PIXMAP_MERGE_FROM;
    case eMergeGeometric:

        return NATRON_PIXMAP_MERGE_GEOMETRIC;
    case eMergeGrainExtract:

        return NATRON_PIXMAP_MERGE_GRAIN_EXTRACT;
    case eMergeGrainMerge:

        return NATRON_PIXMAP_MERGE_GRAIN_MERGE;
    case eMergeHardLight:

        return NATRON_PIXMAP_MERGE_HARD_LIGHT;
    case eMergeHue:

        return NATRON_PIXMAP_MERGE_HUE;
    case eMergeHypot:

        return NATRON_PIXMAP_MERGE_HYPOT;
    case eMergeIn:

        return NATRON_PIXMAP_MERGE_IN;
    case eMergeLuminosity:

        return NATRON_PIXMAP_MERGE_LUMINOSITY;
    case eMergeMask:

        return NATRON_PIXMAP_MERGE_MASK;
    case eMergeMatte:

        return NATRON_PIXMAP_MERGE_MATTE;
    case eMergeMax:

        return NATRON_PIXMAP_MERGE_MAX;
    case eMergeMin:

        return NATRON_PIXMAP_MERGE_MIN;
    case eMergeMinus:

        return NATRON_PIXMAP_MERGE_MINUS;
    case eMergeMultiply:

        return NATRON_PIXMAP_MERGE_MULTIPLY;
    case eMergeOut:

        return NATRON_PIXMAP_MERGE_OUT;
    case eMergeOver:

        return NATRON_PIXMAP_MERGE_OVER;
    case eMergeOverlay:

        return NATRON_PIXMAP_MERGE_OVERLAY;
    case eMergePinLight:

        return NATRON_PIXMAP_MERGE_PINLIGHT;
    case eMergePlus:

        return NATRON_PIXMAP_MERGE_PLUS;
    case eMergeReflect:

        return NATRON_PIXMAP_MERGE_REFLECT;
    case eMergeSaturation:

        return NATRON_PIXMAP_MERGE_SATURATION;
    case eMergeScreen:

        return NATRON_PIXMAP_MERGE_SCREEN;
    case eMergeSoftLight:

        return NATRON_PIXMAP_MERGE_SOFT_LIGHT;
    case eMergeStencil:

        return NATRON_PIXMAP_MERGE_STENCIL;
    case eMergeUnder:

        return NATRON_PIXMAP_MERGE_UNDER;
    case eMergeXOR:

        return NATRON_PIXMAP_MERGE_XOR;
    } // switch
    return NATRON_PIXMAP_MERGE_OVER;
} // getOperatorPixmap

///Keep this in sync with the MergeOperatorEnum !
inline void
getOperatorStrings(std::vector<ChoiceOption>* operators)
{
    operators->resize((int)eMergeXOR + 1);

    for (std::size_t i = 0; i < operators->size(); ++i) {

        ChoiceOption& option = (*operators)[i];

        option.id = Merge::getOperatorString( (MergingFunctionEnum)i );
        option.tooltip = Merge::getOperatorHelpString( (MergingFunctionEnum)i );
    }
}

/**
 * @brief Whether the operator is a blending mode: a function of the colours of A and B, channel by channel, that does
 * not use their alphas (multiply, plus...), as opposed to the compositing operators (over, in, mask...) and the HSL
 * modes. The same list as isMaskable() in openfx-misc's SupportExt/ofxsMerging.h, for which the Merge node enables
 * its Alpha masking parameter.
 **/
inline bool
isMaskable(MergingFunctionEnum operation)
{
    switch (operation) {
    case eMergeAverage:
    case eMergeColorBurn:
    case eMergeColorDodge:
    case eMergeDifference:
    case eMergeDivide:
    case eMergeExclusion:
    case eMergeFrom:
    case eMergeFreeze:
    case eMergeGeometric:
    case eMergeGrainExtract:
    case eMergeGrainMerge:
    case eMergeHardLight:
    case eMergeHypot:
    case eMergeMax:
    case eMergeMin:
    case eMergeMinus:
    case eMergeMultiply:
    case eMergeOverlay:
    case eMergePinLight:
    case eMergePlus:
    case eMergeReflect:
    case eMergeSoftLight:

        return true;
    case eMergeATop:
    case eMergeColor:
    case eMergeConjointOver:
    case eMergeCopy:
    case eMergeDisjointOver:
    case eMergeHue:
    case eMergeIn:
    case eMergeLuminosity:
    case eMergeMask:
    case eMergeMatte:
    case eMergeOut:
    case eMergeOver:
    case eMergeSaturation:
    case eMergeScreen:
    case eMergeStencil:
    case eMergeUnder:
    case eMergeXOR:

        return false;
    }

    return false;
} // isMaskable
} // namespace Merge

NATRON_NAMESPACE_EXIT

#endif // MERGINGENUM_H
