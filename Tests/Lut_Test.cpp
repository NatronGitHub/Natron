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

#include "Global/Macros.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <cstdlib>
#include <regex>
#include <string>

#include <gtest/gtest.h>

#include "Global/FloatingPointExceptions.h"
#include "Engine/Lut.h"
#include "Gui/Shaders.h"

NATRON_NAMESPACE_USING
using namespace NATRON_NAMESPACE::Color;

TEST(Lut, IntConversions) {
    for (int i = 0; i < 0x10000; ++i) {
        //printf("%x -> %x,%x\n", i, uint16ToChar(i), floatToInt<256>(intToFloat<65536>(i)));
        EXPECT_EQ ( uint16ToChar(i), floatToInt<256>( intToFloat<65536>(i) ) );
    }
    for (int i = 0; i < 0x100; ++i) {
        //printf("%x -> %x,%x\n", i, charToUint16(i), floatToInt<65536>(intToFloat<256>(i)));
        EXPECT_EQ( charToUint16(i), floatToInt<65536>( intToFloat<256>(i) ) );
        EXPECT_EQ( i, uint16ToChar( charToUint16(i) ) );
    }
    for (int i = 0; i < 0xff01; ++i) {
        //printf("%x -> %x,%x, err=%d\n", i, uint8xxToChar(i), floatToInt<256>(intToFloat<0xff01>(i)),i - charToUint8xx(uint8xxToChar(i)));
        EXPECT_EQ( uint8xxToChar(i), floatToInt<256>( intToFloat<0xff01>(i) ) );
    }
    for (int i = 0; i < 0x100; ++i) {
        //printf("%x -> %x,%x\n", i, charToUint8xx(i), floatToInt<0xff01>(intToFloat<256>(i)));
        EXPECT_EQ( charToUint8xx(i), floatToInt<0xff01>( intToFloat<256>(i) ) );
        EXPECT_EQ( i, uint8xxToChar( charToUint8xx(i) ) );
    }
}

// The conversion of a linear float to 16 bits interpolates between 8-bit values. Over the floats of 0..1, it is at most
// 3 (of 65535) from the sRGB curve and 1 from the Rec.709 one, and 81 from the BT.1886 one, near 3.4e-7: the slope of
// that curve is infinite at 0. The bounds below leave 1 more for the rounding of pow(). The conversion never decreases,
// is the exact inverse of the one from 16 bits, and keeps the values out of 0..1 at the ends. It was up to 508 too
// large, which made white wrap around to black.
TEST(Lut, LinearFloatToUint16)
{
    const struct
    {
        const Color::Lut* lut;
        int bound;
    } curves[] = { { Color::LutManager::sRGBLut(), 4 }, { Color::LutManager::Rec709Lut(), 2 }, { Color::LutManager::BT1886Lut(), 82 } };
    const float infinity = std::numeric_limits<float>::infinity();
    const float nan = std::numeric_limits<float>::quiet_NaN();

    for (const auto& curve : curves) {
        const Color::Lut* lut = curve.lut;
        lut->validate();
        int largestError = 0, decreases = 0, previous = 0;
        // one float in 1021 of those from 0 to 1, in increasing order: as many in each power of 2
        for (std::uint32_t bits = 0; bits <= 0x3f800000u; bits += 1021) {
            float v;
            std::memcpy( &v, &bits, sizeof(v) );
            const int converted = lut->toColorSpaceUint16FromLinearFloatFast(v);
            largestError = std::max( largestError, std::abs( converted - floatToInt<65536>( lut->toColorSpaceFloatFromLinearFloat(v) ) ) );
            decreases += (converted < previous) ? 1 : 0;
            previous = converted;
        }
        EXPECT_LE(largestError, curve.bound) << lut->getName();
        EXPECT_EQ(0, decreases) << lut->getName();

        int changed = 0;
        for (int i = 0; i < 0x10000; ++i) {
            changed += (lut->toColorSpaceUint16FromLinearFloatFast( lut->fromColorSpaceUint16ToLinearFloatFast(i) ) != i) ? 1 : 0;
        }
        EXPECT_EQ(0, changed) << lut->getName() << ": 16-bit values changed by a round trip";

        for (float v : { 1.f, 1.0001f, 2.f, 1000.f, infinity }) {
            EXPECT_EQ( 65535, lut->toColorSpaceUint16FromLinearFloatFast(v) ) << lut->getName() << " at " << v;
        }
        for (float v : { 0.f, -0.0001f, -1.f, -1000.f, -infinity, nan }) {
            EXPECT_EQ( 0, lut->toColorSpaceUint16FromLinearFloatFast(v) ) << lut->getName() << " at " << v;
        }
    }
}

namespace {
// Whether fragRGB makes the values 0 after the gain and the offset, before the display curve and the gamma
bool
shaderClampsAfterGain()
{
    const std::string source(fragRGB);
    const std::regex clamp("color_tmp\\.rgb = max\\(\\(color_tmp\\.rgb \\* gain\\) \\+ offset, 0\\.0\\);");
    std::smatch match;

    return std::regex_search(source, match, clamp) && ( (std::size_t)match.position(0) < source.find("if (lut == 0)") );
}

// linear_to_rec709() of fragRGB, read from its source and computed in float
struct ShaderRec709
{
    float threshold, slope, scale, exponent, offset;

    float operator()(float c) const
    {
        return (c < threshold) ? (slope * c) : (scale * std::pow(c, exponent) - offset);
    }
};

ShaderRec709
shaderRec709()
{
    const std::regex formula("float linear_to_rec709\\(float c\\) \\{\\s*return \\(c<([0-9.]+)\\) \\? \\(([0-9.]+)\\*c\\) : "
                             "\\(([0-9.]+)\\*pow\\(c,([0-9.]+)\\) - ([0-9.]+)\\);");
    const std::string source(fragRGB);
    std::smatch match;

    if ( !std::regex_search(source, match, formula) ) {
        ADD_FAILURE() << "linear_to_rec709() not found in fragRGB";

        return ShaderRec709 {0.f, 0.f, 0.f, 0.f, 0.f};
    }

    return ShaderRec709 { std::stof(match[1]), std::stof(match[2]), std::stof(match[3]), std::stof(match[4]), std::stof(match[5]) };
}
} // anon namespace

// The viewer's Rec.709 curve is the same with 8-bit textures, which the CPU converts (Color::LutManager::Rec709Lut()),
// and with float textures, which the shader converts (linear_to_rec709() of fragRGB): the shader used the Rec.709
// constants 1.099 and 0.018, the CPU the more precise ones of Rec.2020, 1.0993 and 0.0181 (#2821). Negative values
// are 0 on both (the shader makes them 0 before the curve).
TEST(Lut, Rec709ShaderMatchesTheCPU)
{
    const ShaderRec709 rec709 = shaderRec709();
    const bool clamps = shaderClampsAfterGain();
    const Color::Lut* lut = Color::LutManager::Rec709Lut();
    // negative, around the threshold of both sets of constants, and above
    const float values[] = {
        -1.f, -0.01f, 0.f, 0.001f, 0.01f, 0.0179f, 0.018f, 0.01805f, 0.0181f, 0.0182f, 0.05f, 0.1f, 0.18f, 0.5f, 0.9f, 1.f
    };
    for (float c : values) {
        const float shader = rec709( clamps ? std::max(c, 0.f) : c );
        const float cpu = lut->toColorSpaceFloatFromLinearFloat(c);
        EXPECT_NEAR(cpu, shader, 1e-6f) << "at " << c;
    }
}

// A negative value (after the gain and the offset) shows as 0 with every display curve, Linear included, and every
// gamma, with float textures (the shader) as with 8-bit ones (the CPU: the curves, GammaLut and floatToInt() make it
// 0): the shader gave pow() of a negative value, undefined in GLSL
TEST(Lut, ShaderMakesNegativeValuesZero)
{
    const bool clamps = shaderClampsAfterGain();
    EXPECT_TRUE(clamps) << "fragRGB doesn't make the values 0 after the gain and the offset";
    const ShaderRec709 rec709 = shaderRec709();
    // the display curves of fragRGB, as main() applies them for each value of lut
    const std::function<float(float)> curves[] = {
        [](float c) { return (c <= 0.0031308f) ? (12.92f * c) : ( ( (1.f + 0.055f) * std::pow(c, 1.f / 2.4f) ) - 0.055f ); }, // sRGB
        [](float c) { return c; }, // Linear
        rec709,
        [](float c) { return std::pow(c, 1.f / 2.4f); }, // BT.1886
    };
    for (int lut = 0; lut < 4; ++lut) {
        for (float gamma : { 1.f, 2.2f }) {
            for (float c : { -1.f, -0.01f }) {
                const float shader = std::pow( curves[lut]( clamps ? std::max(c, 0.f) : c ), 1.f / gamma );
                EXPECT_EQ(0.f, shader) << "lut " << lut << ", gamma " << gamma << ", at " << c;
            }
        }
    }
    for (const Color::Lut * lut : { Color::LutManager::sRGBLut(), Color::LutManager::Rec709Lut(), Color::LutManager::BT1886Lut() }) {
        EXPECT_EQ( 0.f, lut->toColorSpaceFloatFromLinearFloat(-0.5f) );
    }
    EXPECT_EQ( 0, Color::floatToInt<256>(-0.5f) ); // Linear
}

// The Debug configuration traps division by zero, invalid and overflow on the render threads (RenderThreadTask::run()),
// where a viewer fills its LUT (ViewerInstance::lutFromColorspace(), Lut::fillTables()). Every LUT's curves are computed
// here under that trapping, at the values with which fillTables() computes them: a trapped exception ends the test
// program with SIGFPE. Clang at -O1 computed the v * 12.92f of to_func_srgb() for the negative values too, which
// overflows below -2.6e37, until the Debug configuration used -ffp-exception-behavior=maytrap (CMakeLists.txt); the
// AlexaV3LogC, S-Log and V-Log curves overflowed for the largest floats with every compiler (toFiniteFloat() in
// Lut.cpp) (#3238).
TEST(Lut, CurvesRaiseNoTrappedFloatingPointException)
{
#ifndef DEBUG
    GTEST_SKIP() << "only the Debug configuration traps floating point exceptions";
#else
    using boost_adaptbx::floating_point::exception_trapping;
    exception_trapping trap(exception_trapping::division_by_zero | exception_trapping::invalid | exception_trapping::overflow);
    if ( !boost_adaptbx::floating_point::is_overflow_trapped() ) {
        GTEST_SKIP() << "floating point exceptions are not trapped on this platform (Global/FloatingPointExceptions.h)";
    }
    const Color::Lut* luts[] = {
        Color::LutManager::sRGBLut(), Color::LutManager::Rec709Lut(), Color::LutManager::BT1886Lut(),
        Color::LutManager::CineonLut(), Color::LutManager::Gamma1_8Lut(), Color::LutManager::Gamma2_2Lut(),
        Color::LutManager::PanalogLut(), Color::LutManager::ViperLogLut(), Color::LutManager::REDLogLut(),
        Color::LutManager::AlexaV3LogCLut(), Color::LutManager::SLog1Lut(), Color::LutManager::SLog2Lut(),
        Color::LutManager::SLog3Lut(), Color::LutManager::VLogLut(),
    };
    for (const Color::Lut * lut : luts) {
        // the trapping already turns an invalid operation (the source of a NaN) into SIGFPE
        int nans = 0;
        // the values of index_to_float() in Lut.cpp: the middle of the floats with each 16 high bits, the largest finite
        // float for the infinities and NaNs, 0 for the zeros and the denormals
        for (std::uint32_t i = 0; i < 0x10000; ++i) {
            float v;
            if ( (i < 0x80) || ( (i >= 0x8000) && (i < 0x8080) ) ) {
                v = 0.f;
            } else if ( (i >= 0x7f80) && (i < 0x8000) ) {
                v = FLT_MAX;
            } else if (i >= 0xff80) {
                v = -FLT_MAX;
            } else {
                const std::uint32_t bits = (i << 16) | 0x8000U;
                std::memcpy( &v, &bits, sizeof(v) );
            }
            nans += std::isnan( lut->toColorSpaceFloatFromLinearFloat(v) ) ? 1 : 0;
        }
        for (int b = 0; b < 256; ++b) {
            nans += std::isnan( lut->fromColorSpaceFloatToLinearFloat( Color::intToFloat<256>(b) ) ) ? 1 : 0;
        }
        EXPECT_EQ(0, nans) << lut->getName();
        lut->validate();
    }
#endif
}
