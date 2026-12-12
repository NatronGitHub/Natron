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

// What a node gets from a one-channel plane that it selects as its RGBA input (Image::convertToFormat()), in a
// Natron 2.6 project:
// - a plane that isn't alpha (depth.Z = 5) has its value in every channel: (5, 5, 5, 5), as in Natron 2.5 and the
//   reference host (#2554), also in a channel that the node doesn't process;
// - an alpha-only image has no colour: (0, 0, 0, a) (#2351);
// - so has an alpha plane that the node selects explicitly, the color plane of an alpha-only input or the A of
//   another layer (matte.A).
// Tests/data/PlaneToColor.exr is 8x8, with R, G, B, A = 0.2, 0.3, 0.4, 0.6, depth.Z = 5 and matte.A = 0.7, made with
// oiiotool --pattern constant:color=0.2,0.3,0.4,0.6,5,0.7 8x8 6 --chnames R,G,B,A,depth.Z,matte.A -d float
//   -o PlaneToColor.exr

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <ofxImageEffect.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/Image.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
const double kTime = 1.;

class PlaneToColorTest
    : public testing::Test
{
protected:
    virtual void SetUp() OVERRIDE FINAL
    {
        if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READOIIO, PLUGINID_OFX_GRADE, PLUGINID_OFX_CONSTANT }, "openfx-io, openfx-misc") ) {
            return;
        }
        ASSERT_EQ( eAlphaToColorBlack, appPTR->getTopLevelInstance()->getProject()->getAlphaToColor() );
    }

    // A Grade of input that reads the plane of ID planeID as its RGBA (its Source layer)
    NodePtr makeGrade(const NodePtr& input,
                      const std::string& planeID)
    {
        NodePtr grade = _nodes.create(PLUGINID_OFX_GRADE);
        if ( !grade || !grade->connectInput(input, 0) ) {
            ADD_FAILURE() << "cannot make the Grade";

            return NodePtr();
        }
        // a Grade that does something, not an identity that would give its input's color plane
        KnobColorPtr multiply = std::dynamic_pointer_cast<KnobColor>( grade->getKnobByName("multiply") );
        if (!multiply) {
            ADD_FAILURE() << "Grade has no multiply";

            return NodePtr();
        }
        multiply->setValues(2., 2., 2., 2., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        KnobChoicePtr layer = std::dynamic_pointer_cast<KnobChoice>( grade->getKnobByName("Source_channels") );
        if (!layer) {
            ADD_FAILURE() << "Grade has no Source_channels";

            return NodePtr();
        }
        grade->refreshChannelSelectors();
        std::string entries;
        for (const ChoiceOption& option : layer->getEntries_mt_safe()) {
            entries += " " + option.id;
        }
        if ( !layer->hasOption_mt_safe(planeID) ) {
            ADD_FAILURE() << "no " << planeID << " in Source_channels:" << entries;

            return NodePtr();
        }
        layer->setValueFromID(planeID, 0);

        return grade;
    }

    NodePtr makeRead()
    {
        AppInstancePtr app = appPTR->getTopLevelInstance();
        CreateNodeArgs args( PLUGINID_NATRON_READ, app->getProject() );
        args.addParamDefaultValue<std::string>(kOfxImageEffectFileParamName, NATRON_TESTS_DATA_DIR "/PlaneToColor.exr");
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
        NodePtr read = _nodes.add( app->createNode(args) );
        if (!read) {
            ADD_FAILURE() << "cannot make the Read";
        }

        return read;
    }

    // Checks that every pixel of the output of node at kTime is the RGBA expected, or its R, G and B for an RGB output
    // (Grade multiplies R, G and B by 2, and doesn't process A)
    void checkRender(const NodePtr& node,
                     const double expected[4])
    {
        ASSERT_TRUE( bool(node) );
        const ImagePtr image = NatronTestPlugin::renderFrame(node, kTime, false);
        ASSERT_TRUE( bool(image) );
        // RGBA, or RGB for a Grade of an alpha-only input
        const int nComps = (int)image->getComponentsCount();
        ASSERT_TRUE(nComps == 3 || nComps == 4) << nComps;
        ASSERT_EQ( eImageBitDepthFloat, image->getBitDepth() );
        const RectI bounds = image->getBounds();
        ASSERT_FALSE( bounds.isNull() );
        Image::ReadAccess access = image->getReadRights();
        for (int y = bounds.y1; y < bounds.y2; ++y) {
            for (int x = bounds.x1; x < bounds.x2; ++x) {
                const float* pixel = reinterpret_cast<const float*>( access.pixelAt(x, y) );
                for (int c = 0; c < nComps; ++c) {
                    ASSERT_NEAR( expected[c], pixel[c], 1e-5 ) << "channel " << c << " at (" << x << "," << y << ")";
                }
            }
        }
    }

    NatronTest::SmallProjectScope _project{ "PlaneToColor" }; // the Read doesn't change the format of the next tests
    NatronTest::NodeScope _nodes; // destroyed before the project is reset
};
} // anonymous namespace

// depth.Z = 5 as RGBA: (5, 5, 5, 5), R, G and B multiplied by 2; Natron 2.6 gave (0, 0, 0, 5) before #2554
TEST_F(PlaneToColorTest, DepthPlaneInEveryChannel)
{
    NodePtr read = makeRead();
    ASSERT_TRUE( bool(read) );
    const double expected[4] = { 10., 10., 10., 5. };
    checkRender(makeGrade(read, "depth"), expected);
}

// The same, with R not processed: R is the red of depth.Z converted, 5 (it was 0, the red of an alpha-only image)
TEST_F(PlaneToColorTest, DepthPlaneInTheChannelsNotProcessed)
{
    NodePtr read = makeRead();
    ASSERT_TRUE( bool(read) );
    NodePtr grade = makeGrade(read, "depth");
    ASSERT_TRUE( bool(grade) );
    KnobBoolPtr processR = std::dynamic_pointer_cast<KnobBool>( grade->getKnobByName("NatronOfxParamProcessR") );
    ASSERT_TRUE( bool(processR) );
    processR->setValue(false);
    const double expected[4] = { 5., 10., 10., 5. };
    checkRender(grade, expected);
}

// matte.A = 0.7 as RGBA: an alpha plane, black (0, 0, 0, 0.7)
TEST_F(PlaneToColorTest, AlphaLayerIsBlack)
{
    NodePtr read = makeRead();
    ASSERT_TRUE( bool(read) );
    const double expected[4] = { 0., 0., 0., 0.7 };
    checkRender(makeGrade(read, "matte"), expected);
}

// An alpha-only Constant (alpha 0.6) as RGBA, through its color plane, which the Grade selects explicitly: black (the
// Grade of an alpha-only input outputs RGB, so the alpha 0.6 of expected isn't checked)
TEST_F(PlaneToColorTest, AlphaOnlyImageIsBlack)
{
    NodePtr constant = _nodes.create(PLUGINID_OFX_CONSTANT);
    ASSERT_TRUE( bool(constant) );
    KnobChoicePtr components = std::dynamic_pointer_cast<KnobChoice>( constant->getKnobByName("outputComponents") );
    KnobColorPtr color = std::dynamic_pointer_cast<KnobColor>( constant->getKnobByName("color") );
    ASSERT_TRUE(components && color);
    components->setValueFromID("Alpha", 0);
    color->setValues(0.2, 0.3, 0.4, 0.6, ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    ASSERT_EQ( 1, constant->getEffectInstance()->getMetadataNComps(-1) );
    const double expected[4] = { 0., 0., 0., 0.6 };
    checkRender(makeGrade(constant, kNatronColorPlaneID), expected);
}
