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

// The project setting "Natron 2.5 Alpha to Color" on every node (#3059): with it, a node whose output is RGBA gets its
// alpha-only color inputs as (a, a, a, a), as in Natron 2.5, whatever components its plug-in asks for. openfx-misc's
// Merge 3, KeyMix 2 and AddMix ask for their inputs' own components and read an Alpha input as (0, 0, 0, a)
// (openfx-misc#742), and the bundled PyPlugs, which a project saved by Natron 2.5 gets from the installed scripts,
// create Merge 3. Without the setting (a new project), these nodes read an alpha-only input as (0, 0, 0, a). The other
// plug-ins get the components that they ask for, as Natron 2.5.0 gave them: ContactSheet renders an alpha-only input in
// red, as Natron 2.5.0 does.
// The Roto and RotoPaint trees: RotoRenderTest.AlphaOnlyImagesAreGreyInA25Project.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cmath>
#include <string>

#include <gtest/gtest.h>

#include <QString>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/Format.h"
#include "Engine/Image.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
const double kTime = 1.;
const char* const kKeyMixID = "net.sf.openfx.KeyMix";
const char* const kAddMixID = "net.sf.openfx.AddMix";
const char* const kRectangleID = "net.sf.openfx.Rectangle";
const char* const kGlowID = "fr.inria.Glow";
const double kMatteAlpha = 0.3;

// The pixel of an image, RGBA (0 for the channels that it doesn't have)
struct RGBA
{
    double c[4] = { 0., 0., 0., 0. };
};

RGBA
pixelAt(const ImagePtr& image,
        int x,
        int y)
{
    RGBA p;

    if ( !image || !image->getBounds().contains(x, y) ) {
        ADD_FAILURE() << "no pixel at (" << x << ", " << y << ")";

        return p;
    }
    const int nComps = (int)image->getComponentsCount();
    Image::ReadAccess access = image->getReadRights();
    const float* pixel = reinterpret_cast<const float*>( access.pixelAt(x, y) );
    for (int i = 0; i < nComps && i < 4; ++i) {
        p.c[ (nComps == 1) ? 3 : i ] = pixel[i];
    }

    return p;
}

class AlphaToColor25Test
    : public testing::Test
{
protected:
    virtual void SetUp() OVERRIDE FINAL
    {
        if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE, kKeyMixID, kAddMixID, PLUGINID_OFX_CONSTANT }, "openfx-misc") ) {
            return;
        }
        _project->reset(false, true);
        // 100x100, the format of the Glow values below; setOrAddProjectFormat() only changes the format if it may be
        // auto-set
        _project->setAutoSetProjectFormatEnabled(true);
        _project->setOrAddProjectFormat( Format(0, 0, 100, 100, "AlphaToColor25", 1.) );
        _setting = std::dynamic_pointer_cast<KnobBool>( _project->getKnobByName("natron25AlphaToColor") );
        ASSERT_TRUE( bool(_setting) );
        ASSERT_EQ( eAlphaToColorBlack, _project->getAlphaToColor() );
    }

    // Turns "Natron 2.5 Alpha to Color" on or off, as the user does in the Project Settings
    void setAlphaToColor25(bool on)
    {
        _setting->setValue(on, ViewSpec::all(), 0, eValueChangedReasonUserEdited, nullptr);
        ASSERT_EQ( on ? eAlphaToColorCopyAlpha : eAlphaToColorBlack, _project->getAlphaToColor() );
    }

    // A Constant of the project's size, alpha-only (its alpha) or RGBA
    NodePtr makeConstant(double r,
                         double g,
                         double b,
                         double a,
                         bool alphaOnly = false)
    {
        NodePtr node = _nodes.create(PLUGINID_OFX_CONSTANT);
        if (!node) {
            ADD_FAILURE() << "cannot make a Constant";

            return node;
        }
        if (alphaOnly) {
            KnobChoicePtr components = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("outputComponents") );
            EXPECT_TRUE( bool(components) );
            if (components) {
                components->setValueFromID("Alpha", 0);
            }
        }
        KnobColorPtr color = std::dynamic_pointer_cast<KnobColor>( node->getKnobByName("color") );
        EXPECT_TRUE( bool(color) );
        if (color) {
            color->setValues(r, g, b, a, ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        }

        return node;
    }

    // The input of node labelled label, -1 if none
    static int inputLabelled(const NodePtr& node,
                             const std::string& label)
    {
        for (int i = 0; i < node->getNInputs(); ++i) {
            if (node->getInputLabel(i) == label) {
                return i;
            }
        }
        ADD_FAILURE() << node->getPluginID() << " has no input " << label;

        return -1;
    }

    // A new node of pluginID (its latest version) with plate as its B and a as its A, and matte as its Mask if it has
    // one
    NodePtr makeMix(const std::string& pluginID,
                    const NodePtr& plate,
                    const NodePtr& a,
                    const NodePtr& matte)
    {
        NodePtr node = _nodes.create(pluginID);
        if (!node) {
            ADD_FAILURE() << "cannot make " << pluginID;

            return node;
        }
        EXPECT_TRUE( node->connectInput( plate, inputLabelled(node, "B") ) ) << pluginID;
        EXPECT_TRUE( node->connectInput( a, inputLabelled(node, "A") ) ) << pluginID;
        if (pluginID == kKeyMixID) {
            // KeyMix copies A where the mask is: a mask is alpha-only, never converted
            EXPECT_TRUE( node->connectInput( matte, inputLabelled(node, "Mask") ) ) << pluginID;
        }

        return node;
    }

    // The output of node at the pixel (x, y)
    static RGBA render(const NodePtr& node,
                       int x = 50,
                       int y = 50)
    {
        const RectI window(x, y, x + 1, y + 1);

        return pixelAt(NatronTestPlugin::renderFrame(node, kTime, false, AbortableRenderInfoPtr(), &window), x, y);
    }

    NatronTest::ProjectResetScope _projectReset;
    NatronTest::NodeScope _nodes;
    const ProjectPtr _project = appPTR->getTopLevelInstance()->getProject();
    KnobBoolPtr _setting;
};

void
expectNear(const RGBA& expected,
           const RGBA& actual,
           double tolerance,
           const std::string& what)
{
    for (int i = 0; i < 4; ++i) {
        EXPECT_NEAR(expected.c[i], actual.c[i], tolerance) << what << ", channel " << i;
    }
}
} // anonymous namespace

// A new Merge (Merge 3), KeyMix (KeyMix 2) and AddMix, each with an alpha-only A over an RGBA B, render as with an A
// of (a, a, a, a) with the setting, and of (0, 0, 0, a) without it.
TEST_F(AlphaToColor25Test, NewMergeKeyMixAndAddMixGetGreyAlphaOnlyInputs)
{
    NodePtr plate = makeConstant(0.2, 0.4, 0.6, 1.);
    NodePtr matte = makeConstant(0., 0., 0., kMatteAlpha, true);
    // what Natron makes of the alpha-only matte for an RGBA input, with and without the setting
    NodePtr grey = makeConstant(kMatteAlpha, kMatteAlpha, kMatteAlpha, kMatteAlpha);
    NodePtr black = makeConstant(0., 0., 0., kMatteAlpha);
    ASSERT_TRUE( plate && matte && grey && black );
    for (const char * pluginID : { PLUGINID_OFX_MERGE, kKeyMixID, kAddMixID }) {
        SCOPED_TRACE(pluginID);
        NodePtr node = makeMix(pluginID, plate, matte, matte);
        NodePtr withGrey = makeMix(pluginID, plate, grey, matte);
        NodePtr withBlack = makeMix(pluginID, plate, black, matte);
        ASSERT_TRUE( node && withGrey && withBlack );
        if (pluginID == std::string(PLUGINID_OFX_MERGE)) {
            ASSERT_GE( node->getMajorVersion(), 3 );
        } else if (pluginID == std::string(kKeyMixID)) {
            ASSERT_GE( node->getMajorVersion(), 2 );
        }
        // the two conversions render differently: the test can tell them apart
        const RGBA greyRender = render(withGrey);
        const RGBA blackRender = render(withBlack);
        EXPECT_GT( std::abs(greyRender.c[0] - blackRender.c[0]), 0.05 );

        setAlphaToColor25(true);
        expectNear(greyRender, render(node), 1e-6, "with the setting");
        setAlphaToColor25(false);
        expectNear(blackRender, render(node), 1e-6, "without the setting");
    }
}

// A plug-in other than Merge, KeyMix and AddMix that asks for an alpha-only input keeps it with the setting, as Natron
// 2.5.0 gave it: ContactSheet, whose output is RGBA, renders it in red in Natron 2.5.0.
TEST_F(AlphaToColor25Test, OtherNodesKeepTheirAlphaOnlyInputs)
{
    const char* const contactSheetID = "net.sf.openfx.ContactSheetOFX";
    if ( !NatronTest::requirePlugins({ contactSheetID }, "openfx-misc") ) {
        return;
    }
    NodePtr matte = makeConstant(0., 0., 0., kMatteAlpha, true);
    NodePtr sheet = _nodes.create(contactSheetID);
    ASSERT_TRUE( matte && sheet );
    ASSERT_TRUE( sheet->connectInput(matte, 0) );
    EffectInstancePtr effect = sheet->getEffectInstance();
    ASSERT_EQ( 4, effect->getMetadataNComps(-1) );
    EXPECT_EQ( 1, effect->getMetadataNComps(0) );
    setAlphaToColor25(true);
    EXPECT_EQ( 4, effect->getMetadataNComps(-1) );
    EXPECT_EQ( 1, effect->getMetadataNComps(0) ) << "with the setting";
}

// The bundled Glow PyPlug, whose inner Merges are Merge 3, over an alpha-only matte (a Rectangle over an alpha-only
// Constant): with the setting, the glow of Natron 2.5 (measured before openfx-misc#742, when Merge 3 asked Natron to
// map its inputs to RGBA); without it, black: in a new project, a matte renders black through the bundled PyPlugs
// that are built on Merge 3, which reads an Alpha input as (0, 0, 0, a), as
// https://github.com/NatronGitHub/openfx-misc/pull/742 intends.
TEST_F(AlphaToColor25Test, GlowPyPlugOverAnAlphaOnlyMatte)
{
    // the plug-ins of the Glow PyPlug
    if ( !NatronTest::requirePlugins({ kRectangleID, "net.sf.cimg.CImgBloom", "net.sf.openfx.Clamp", "net.sf.openfx.ColorCorrectPlugin",
                                       PLUGINID_OFX_GRADE, "net.sf.openfx.HSVToolPlugin", "net.sf.openfx.SaturationPlugin",
                                       PLUGINID_OFX_SHUFFLE, "net.sf.openfx.switchPlugin", PLUGINID_OFX_TRANSFORM }, "openfx-misc") ) {
        return;
    }
    NatronTest::ScopedPyPlugTestEnv env( QString::fromUtf8(NATRON_TESTS_DATA_DIR "/../../Gui/Resources/PyPlugs") ); // before the nodes
    ASSERT_TRUE( env.isValid() );
    ASSERT_TRUE( env.registerPyPlug(kGlowID, "Glow", false, 2) );
    NatronTest::NodeScope nodes; // destroyed before env
    NodePtr matte = makeConstant(0., 0., 0., kMatteAlpha, true);
    NodePtr rectangle = nodes.create(kRectangleID);
    ASSERT_TRUE( matte && rectangle );
    {
        KnobDoublePtr bottomLeft = std::dynamic_pointer_cast<KnobDouble>( rectangle->getKnobByName("bottomLeft") );
        KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( rectangle->getKnobByName("size") );
        ASSERT_TRUE( bottomLeft && size );
        bottomLeft->setValues(30., 30., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        size->setValues(40., 40., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
    }
    ASSERT_TRUE( rectangle->connectInput(matte, 0) );
    ASSERT_EQ( 1, rectangle->getEffectInstance()->getMetadataNComps(-1) ); // alpha-only, as its Source
    NodePtr glow = nodes.create(kGlowID);
    ASSERT_TRUE( bool(glow) );
    ASSERT_TRUE( glow->connectInput(rectangle, 0) );
    // what the nodes after the Glow get: the render of its Output node
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( glow->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    NodePtr output = group->getOutputNode(false);
    ASSERT_TRUE( bool(output) );

    // inside the rectangle, near it, and far from it
    const int points[3][2] = { { 50, 50 }, { 20, 50 }, { 5, 5 } };
    // the glow of Natron 2.5, grey (R = G = B), as Natron renders it with openfx-misc before openfx-misc#742 (Merge 3
    // then asked Natron to map its inputs to RGBA); the tolerance allows for the rounding of CImg's Bloom on other
    // compilers
    const double glow25[3] = { 1.63894, 0.39332, 0.32219 };
    setAlphaToColor25(true);
    for (int i = 0; i < 3; ++i) {
        const RGBA p = render(output, points[i][0], points[i][1]);
        for (int c = 0; c < 3; ++c) {
            EXPECT_NEAR( glow25[i], p.c[c], 1e-3 ) << "with the setting, at (" << points[i][0] << ", " << points[i][1] << "), channel " << c;
        }
    }
    setAlphaToColor25(false);
    for (int i = 0; i < 3; ++i) {
        const RGBA p = render(output, points[i][0], points[i][1]);
        for (int c = 0; c < 3; ++c) {
            EXPECT_NEAR( 0., p.c[c], 1e-6 ) << "without the setting, at (" << points[i][0] << ", " << points[i][1] << "), channel " << c;
        }
    }
}
