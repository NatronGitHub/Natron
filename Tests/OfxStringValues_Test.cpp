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

// The strings that Natron returns to a plug-in stay valid while their value doesn't change: each read replaced the
// stored strings, so a const char* from an earlier read dangled (#2183, as #2030 for kNatronOfxExtraCreatedPlanes).
// This covers the value of a String or Custom parameter (paramGetValue, OfxParameterSuiteV1) and the planes of a
// clip (kFnOfxImageEffectPropComponentsPresent, nuke/fnOfxExtensions.h). The test plug-in is net.natron.test.Params
// (Tests/OfxTestPlugin). OFX only asks for "The scope of the string's validity is until the next OFX API function is
// called" (ofxCoreAPI.rst), but plug-ins keep them longer, e.g. across the reads of a multi-dimensional property.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>
#include <thread>

#include <gtest/gtest.h>

#include <ofxImageEffect.h>
#include <ofxParam.h>
#include <ofxhClip.h>
#include <ofxhImageEffect.h>
#include <ofxhParam.h>
#include <nuke/fnOfxExtensions.h>

#include "Engine/OfxEffectInstance.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

namespace {
typedef NatronTestPlugin::ParamsNodeTest OfxStringValuesTest;
}

// Two reads of an unchanged value give the same pointer, which still holds the value; a new value is returned too.
// The value is longer than the short-string buffer of std::string, so a replaced string gets another buffer.
TEST_F(OfxStringValuesTest, UnchangedValueStaysValid)
{
    if ( skipped() ) {
        return;
    }
    const std::string value = "a value longer than the short-string buffer of std::string";
    const std::string other = "another value, also longer than the short-string buffer";
    for (const char * name : { "stringFrom", "customFrom" }) {
        OFX::Host::Param::Instance* param = NatronTestPlugin::ofxParam(_node, name);
        ASSERT_TRUE(param != 0) << name;
        const OfxParamHandle handle = param->getHandle();
        ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue( handle, value.c_str() ) ) << name;

        const char* first = 0;
        ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValue(handle, &first) ) << name;
        const char* again = 0;
        ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValue(handle, &again) ) << name;
        const char* atTime = 0;
        ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValueAtTime(handle, 1., &atTime) ) << name;
        ASSERT_TRUE(first && again && atTime) << name;
        EXPECT_EQ(first, again) << name;
        EXPECT_EQ(first, atTime) << name;
        EXPECT_EQ( value, std::string(again) ) << name; // (first may dangle if the test fails)

        ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue( handle, other.c_str() ) ) << name;
        const char* changed = 0;
        ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValue(handle, &changed) ) << name;
        ASSERT_TRUE(changed != 0) << name;
        EXPECT_EQ( other, std::string(changed) ) << name;
    }
}

// A NULL string given to paramSetValue or paramSetValueAtTime of a String or Custom parameter is refused with
// kOfxStatErrValue and leaves the value unchanged, as for a StrChoice parameter (OfxStrChoiceInstance::set()). The
// spec gives no meaning to NULL here (paramSetValue, ofxParam.h); Natron built a std::string from it, which is
// undefined behaviour: a crash with libc++, a caught exception with libstdc++ (#1913).
TEST_F(OfxStringValuesTest, NullStringIsRefused)
{
    if ( skipped() ) {
        return;
    }
    const std::string value = "the value before";
    for (const char * name : { "stringFrom", "customFrom" }) {
        OFX::Host::Param::Instance* param = NatronTestPlugin::ofxParam(_node, name);
        ASSERT_TRUE(param != 0) << name;
        const OfxParamHandle handle = param->getHandle();
        ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue( handle, value.c_str() ) ) << name;
        const char* const null = nullptr;
        EXPECT_EQ( kOfxStatErrValue, NatronTestPlugin::parameterSuite()->paramSetValue(handle, null) ) << name;
        EXPECT_EQ( kOfxStatErrValue, NatronTestPlugin::parameterSuite()->paramSetValueAtTime(handle, 1., null) ) << name;
        const char* now = 0;
        ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValue(handle, &now) ) << name;
        ASSERT_TRUE(now != 0) << name;
        EXPECT_EQ( value, std::string(now) ) << name;
    }
}

// The planes of the output clip (the project's default planes, at least): read again after every value, the first
// one is at the same address with the same value; and a thread that reads a value without reading the dimension
// first gets it (only propGetDimension computed the planes: the thread got an empty list, kOfxStatErrBadIndex).
TEST_F(OfxStringValuesTest, ComponentsPresentStayValid)
{
    if ( skipped() ) {
        return;
    }
    OfxEffectInstance* effect = dynamic_cast<OfxEffectInstance*>( _node->getEffectInstance().get() );
    ASSERT_TRUE( effect && effect->effectInstance() );
    OFX::Host::ImageEffect::ClipInstance* clip = effect->effectInstance()->getClip(kOfxImageEffectOutputClipName);
    ASSERT_TRUE(clip != 0);
    const OfxPropertySetHandle props = clip->getPropHandle();
    const OfxPropertySuiteV1* suite = NatronTestPlugin::propertySuite();

    int n = 0;
    ASSERT_EQ( kOfxStatOK, suite->propGetDimension(props, kFnOfxImageEffectPropComponentsPresent, &n) );
    ASSERT_GT(n, 0);
    const char* first = 0;
    ASSERT_EQ( kOfxStatOK, suite->propGetString(props, kFnOfxImageEffectPropComponentsPresent, 0, &first) );
    ASSERT_TRUE(first != 0);
    const std::string firstCopy = first;
    for (int i = 0; i < n; ++i) {
        const char* plane = 0;
        EXPECT_EQ( kOfxStatOK, suite->propGetString(props, kFnOfxImageEffectPropComponentsPresent, i, &plane) ) << i;
    }
    int again = 0;
    EXPECT_EQ( kOfxStatOK, suite->propGetDimension(props, kFnOfxImageEffectPropComponentsPresent, &again) );
    EXPECT_EQ(n, again);
    const char* firstAgain = 0;
    ASSERT_EQ( kOfxStatOK, suite->propGetString(props, kFnOfxImageEffectPropComponentsPresent, 0, &firstAgain) );
    EXPECT_EQ(first, firstAgain); // (first may dangle if this fails: only firstAgain is read)
    EXPECT_EQ( firstCopy, std::string(firstAgain) );

    OfxStatus otherStatus = kOfxStatFailed;
    std::string otherFirst;
    std::thread other([&]() {
        const char* plane = 0;
        otherStatus = suite->propGetString(props, kFnOfxImageEffectPropComponentsPresent, 0, &plane);
        otherFirst = plane ? plane : "<NULL>";
    });
    other.join();
    EXPECT_EQ(kOfxStatOK, otherStatus);
    EXPECT_EQ(firstCopy, otherFirst);
}
