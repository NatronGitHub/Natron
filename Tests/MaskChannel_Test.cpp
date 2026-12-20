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

// The mask channel of a mask input is the alpha channel by default, also when the input is alpha-only (#1685):
// its menu is then None, Color.A, and the default (the 5th entry, Color.A of an RGBA input) selected nothing, so
// that the mask had no effect (e.g. in the EdgeBlur PyPlug). The test plug-ins are in
// Tests/OfxTestPlugin/NatronTestPluginMaskChannel.cpp.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cmath>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QByteArray>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Image.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

#define kNatronTestPluginAlphaGenerator "net.natron.test.AlphaGenerator"
#define kNatronTestPluginMasked "net.natron.test.Masked"
#define kNatronTestPluginRGBGenerator "net.natron.test.RGBGenerator"

NATRON_NAMESPACE_USING

namespace {
bool
pluginsAvailable()
{
    return NatronTestPlugin::requireTestPlugins({ kNatronTestPluginAlphaGenerator, kNatronTestPluginMasked, kNatronTestPluginGenerator, kNatronTestPluginRGBGenerator });
}

int
inputNamed(const NodePtr& node,
           const std::string& label)
{
    for (int i = 0; i < node->getNInputs(); ++i) {
        if (node->getInputLabel(i) == label) {
            return i;
        }
    }

    return -1;
}

KnobChoicePtr
maskChannel(const NodePtr& masked)
{
    return std::dynamic_pointer_cast<KnobChoice>( masked->getKnobByName("maskChannel_Mask") );
}

// connect source to the Mask input of masked
bool
connectMask(const NodePtr& masked,
            const NodePtr& source)
{
    const int mask = inputNamed(masked, "Mask");

    return (mask >= 0) && masked->connectInput(source, mask);
}
} // anonymous namespace

TEST(MaskChannel, DefaultIsAlpha)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    const std::string alphaID = ImagePlaneDesc::getRGBAComponents().getChannelOption(3).id;
    NodePtr alphaGenerator = NatronTestPlugin::createNode(kNatronTestPluginAlphaGenerator);
    NodePtr rgbaGenerator = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
    NodePtr alphaMasked = NatronTestPlugin::createNode(kNatronTestPluginMasked);
    NodePtr rgbaMasked = NatronTestPlugin::createNode(kNatronTestPluginMasked);
    NodePtr chosenMasked = NatronTestPlugin::createNode(kNatronTestPluginMasked);
    ASSERT_TRUE(alphaGenerator && rgbaGenerator && alphaMasked && rgbaMasked && chosenMasked);
    KnobChoicePtr alphaOnly = maskChannel(alphaMasked);
    KnobChoicePtr rgba = maskChannel(rgbaMasked);
    KnobChoicePtr chosen = maskChannel(chosenMasked);
    ASSERT_TRUE(alphaOnly && rgba && chosen);

    // not connected: the menu has no Color.A, and none is selected (no "no longer exists" warning)
    EXPECT_TRUE( alphaOnly->isActiveEntryPresentInEntries() );

    // alpha-only input: None, Color.A
    ASSERT_TRUE( connectMask(alphaMasked, alphaGenerator) );
    ASSERT_EQ( 2, alphaOnly->getNumEntries() );
    EXPECT_EQ( 1, alphaOnly->getValue() );
    EXPECT_EQ( alphaID, alphaOnly->getActiveEntry().id );

    // RGBA input: None, Color.R, Color.G, Color.B, Color.A
    ASSERT_TRUE( connectMask(rgbaMasked, rgbaGenerator) );
    ASSERT_EQ( 5, rgba->getNumEntries() );
    EXPECT_EQ( 4, rgba->getValue() );
    EXPECT_EQ( alphaID, rgba->getActiveEntry().id );

    // a channel chosen before the input is connected (e.g. by a script), out of the range of the
    // menu then, is kept
    chosen->setValue(2); // Color.G of an RGBA input
    ASSERT_TRUE( connectMask(chosenMasked, rgbaGenerator) );
    EXPECT_EQ( 2, chosen->getValue() );
    EXPECT_EQ( ImagePlaneDesc::getRGBAComponents().getChannelOption(1).id, chosen->getActiveEntry().id );
}

// A channel chosen in the menu of a connected mask input, the first change from the default, stays chosen: the menu,
// refreshed while the change was handled, selected Color.A again (the host masking then read alpha, #2196)
TEST(MaskChannel, ChoiceOfAConnectedInputIsKept)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    NodePtr rgbaGenerator = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
    NodePtr masked = NatronTestPlugin::createNode(kNatronTestPluginMasked);
    ASSERT_TRUE(rgbaGenerator && masked);
    KnobChoicePtr channel = maskChannel(masked);
    ASSERT_TRUE(channel);
    ASSERT_TRUE( connectMask(masked, rgbaGenerator) );
    ASSERT_EQ( 5, channel->getNumEntries() );
    ASSERT_EQ( 4, channel->getValue() );

    // Color.R, as the user chooses it
    channel->setValue(1, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    EXPECT_EQ( 1, channel->getValue() );
    EXPECT_EQ( ImagePlaneDesc::getRGBAComponents().getChannelOption(0).id, channel->getActiveEntry().id ) << "Color.A selected again";
}

// A mask channel reset to its default (Reset to default, Restore Defaults, ChoiceParam.restoreDefaultValue()) on an
// alpha-only input is Color.A, also in the menu of an RGBA input connected afterwards: the reset kept the index of
// Color.A in the alpha-only menu, which is Color.R of an RGBA input (#3098)
TEST(MaskChannel, ResetOnAnAlphaOnlyInputKeepsTheAlpha)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    const std::string alphaID = ImagePlaneDesc::getRGBAComponents().getChannelOption(3).id;
    NodePtr alphaGenerator = NatronTestPlugin::createNode(kNatronTestPluginAlphaGenerator);
    NodePtr rgbaGenerator = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
    NodePtr masked = NatronTestPlugin::createNode(kNatronTestPluginMasked);
    ASSERT_TRUE(alphaGenerator && rgbaGenerator && masked);
    KnobChoicePtr channel = maskChannel(masked);
    ASSERT_TRUE(channel);
    ASSERT_TRUE( connectMask(masked, alphaGenerator) );
    ASSERT_EQ( 2, channel->getNumEntries() );
    ASSERT_EQ( alphaID, channel->getActiveEntry().id );

    channel->resetToDefaultValue(0);
    EXPECT_EQ( alphaID, channel->getActiveEntry().id ) << "alpha-only input, after the reset";

    // the RGBA input instead: Color.A, the 5th entry
    ASSERT_TRUE( masked->replaceInput( rgbaGenerator, inputNamed(masked, "Mask") ) );
    ASSERT_EQ( 5, channel->getNumEntries() );
    EXPECT_EQ( 4, channel->getValue() );
    EXPECT_EQ( alphaID, channel->getActiveEntry().id ) << "RGBA input connected after the reset";

    // Restore Defaults of the node
    NodePtr restored = NatronTestPlugin::createNode(kNatronTestPluginMasked);
    ASSERT_TRUE(restored);
    ASSERT_TRUE( connectMask(restored, alphaGenerator) );
    restored->getEffectInstance()->restoreDefaultValues();
    ASSERT_TRUE( restored->replaceInput( rgbaGenerator, inputNamed(restored, "Mask") ) );
    EXPECT_EQ( 4, maskChannel(restored)->getValue() );
    EXPECT_EQ( alphaID, maskChannel(restored)->getActiveEntry().id ) << "RGBA input connected after Restore Defaults";
}

namespace {
// Saves the project in dir, then writes two copies of it in which the Mask inputs connected to standIn are connected to
// alphaGenerator: name, as saved by this version, and name25, as saved by Natron 2.5. Connected to standIn, an RGBA
// input, the mask channels have their default value, which a project doesn't save, as in a project that Natron 2.5
// saved with an alpha-only mask (in this version, an alpha-only mask has Color.A, the 2nd entry, which a project saves).
::testing::AssertionResult
saveWithAlphaOnlyMasks(const ProjectPtr& project,
                       const QString& dir,
                       const QByteArray& standIn,
                       const QByteArray& alphaGenerator,
                       const QString& name,
                       const QString& name25)
{
    const QString saved = dir + QString::fromUtf8("saved.ntp");
    if ( !project->saveProject_imp(dir, QString::fromUtf8("saved.ntp"), false, false, 0, 0, eProjectFileFormatText) ) {
        return ::testing::AssertionFailure() << "the project could not be saved to " << saved.toStdString();
    }
    QFile file(saved);
    // text mode: a text project is written with the platform's line ends (CRLF on Windows), read here as "\n"
    if ( !file.open(QIODevice::ReadOnly | QIODevice::Text) ) {
        return ::testing::AssertionFailure() << saved.toStdString() << " could not be read: " << file.errorString().toStdString();
    }
    QByteArray text = file.readAll();
    file.close();
    const QByteArray mask = "<first>Mask</first>\n";
    const QByteArray input = "<second>" + standIn + "</second>";
    int at = text.indexOf(mask);
    if (at < 0) {
        return ::testing::AssertionFailure() << saved.toStdString() << " has no Mask input (" << mask.trimmed().constData() << ")";
    }
    for (; at >= 0; at = text.indexOf(mask, at + 1) ) {
        const int second = text.indexOf("<second>", at);
        if ( (second >= 0) && (text.mid( second, input.size() ) == input) ) {
            text.replace( second, input.size(), "<second>" + alphaGenerator + "</second>" );
        }
    }
    QFile file26(dir + name);
    if ( !file26.open(QIODevice::WriteOnly) || (file26.write(text) != text.size()) ) {
        return ::testing::AssertionFailure() << (dir + name).toStdString() << " could not be written: " << file26.errorString().toStdString();
    }
    file26.close();
    const QByteArray minor = QString::fromUtf8("<VersionMinor>%1</VersionMinor>").arg(NATRON_VERSION_MINOR).toUtf8();
    if ( !text.contains(minor) ) {
        return ::testing::AssertionFailure() << saved.toStdString() << " has no " << minor.constData();
    }
    text.replace( minor, QByteArray("<VersionMinor>5</VersionMinor>") );
    QFile file25(dir + name25);
    if ( !file25.open(QIODevice::WriteOnly) || (file25.write(text) != text.size()) ) {
        return ::testing::AssertionFailure() << (dir + name25).toStdString() << " could not be written: " << file25.errorString().toStdString();
    }
    file25.close();

    return ::testing::AssertionSuccess();
}
} // anonymous namespace

// A project saved by Natron 2.5 renders as it did: a mask channel that it left at its default is the 5th entry of the
// menu, which an alpha-only or RGB input doesn't have, so that the mask had no image and the node's effect was masked out
// (MaskChannel.MaskedFiltersOfA25ProjectOutputTheirSource): it becomes None, with the mask's checkbox checked, as in
// Natron 2.5, and a save by Natron 2.6 keeps it. This applies also to a mask connected after the load. An RGBA input
// keeps Color.A, and a project saved by Natron 2.6, or a node made after the load, selects Color.A of an alpha-only input
// (#1685).
TEST(MaskChannel, ProjectSavedBy25KeepsItsDefault)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const std::string noneID = "None";
    const std::string alphaID = ImagePlaneDesc::getRGBAComponents().getChannelOption(3).id;
    {
        // not kept: loading the project below destroys them
        NodePtr alphaGenerator = NatronTestPlugin::createNode(kNatronTestPluginAlphaGenerator);
        NodePtr standIn = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
        NodePtr rgbaGenerator = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
        NodePtr rgbGenerator = NatronTestPlugin::createNode(kNatronTestPluginRGBGenerator);
        NodePtr alphaMasked = NatronTestPlugin::createNode(kNatronTestPluginMasked);
        NodePtr rgbaMasked = NatronTestPlugin::createNode(kNatronTestPluginMasked);
        NodePtr rgbMasked = NatronTestPlugin::createNode(kNatronTestPluginMasked);
        NodePtr lateMasked = NatronTestPlugin::createNode(kNatronTestPluginMasked);
        ASSERT_TRUE(alphaGenerator && standIn && rgbaGenerator && rgbGenerator && alphaMasked && rgbaMasked && rgbMasked && lateMasked);
        alphaGenerator->setScriptName("AlphaGenerator");
        standIn->setScriptName("StandIn");
        alphaMasked->setScriptName("AlphaMasked");
        rgbaMasked->setScriptName("RGBAMasked");
        rgbMasked->setScriptName("RGBMasked");
        lateMasked->setScriptName("LateMasked");
        // (an RGB mask: None, Color.R, Color.G, Color.B, where the default has no entry and is not saved)
        ASSERT_TRUE( connectMask(alphaMasked, standIn) && connectMask(rgbaMasked, rgbaGenerator) && connectMask(rgbMasked, rgbGenerator) );
        ASSERT_EQ( 4, maskChannel(rgbMasked)->getNumEntries() );
        ASSERT_TRUE( saveWithAlphaOnlyMasks( project, dir, "StandIn", "AlphaGenerator",
                                             QString::fromUtf8("masks.ntp"), QString::fromUtf8("masks-2.5.ntp") ) );
    }
    // the mask channel of name, whose checkbox is checked and enabled (a checked mask whose channel is None masks the
    // node's effect out; unchecked, the mask would be disconnected)
    const auto expectMask = [&project](const char* name, const std::string & entry, const char* what) {
        const NodePtr node = project->getNodeByName(name);
        ASSERT_TRUE(node) << what << ": " << name;
        EXPECT_EQ( entry, maskChannel(node)->getActiveEntry().id ) << what << ": " << name;
        const KnobBoolPtr checkbox = std::dynamic_pointer_cast<KnobBool>( node->getKnobByName("enableMask_Mask") );
        ASSERT_TRUE(checkbox) << what << ": " << name;
        EXPECT_TRUE( checkbox->getValue() ) << what << ": " << name;
        EXPECT_TRUE( checkbox->isEnabled(0) ) << what << ": " << name;
    };
    // the mask of LateMasked, connected after the load to an alpha-only input
    const auto connectLateMask = [&project]() {
        const NodePtr late = project->getNodeByName("LateMasked");

        return late && connectMask( late, project->getNodeByName("AlphaGenerator") );
    };

    // saved by 2.6
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("masks.ntp") ) );
    ASSERT_EQ( 2, maskChannel( project->getNodeByName("AlphaMasked") )->getNumEntries() ) << "the mask is alpha-only";
    ASSERT_TRUE( connectLateMask() );
    expectMask("AlphaMasked", alphaID, "saved by 2.6");
    expectMask("RGBAMasked", alphaID, "saved by 2.6");
    expectMask("LateMasked", alphaID, "saved by 2.6");

    // saved by 2.5: no mask on the alpha-only and RGB inputs, as in 2.5
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("masks-2.5.ntp") ) );
    ASSERT_TRUE( connectLateMask() );
    expectMask("AlphaMasked", noneID, "saved by 2.5");
    expectMask("RGBMasked", noneID, "saved by 2.5");
    expectMask("LateMasked", noneID, "saved by 2.5");
    expectMask("RGBAMasked", alphaID, "saved by 2.5");
    EXPECT_EQ( 4, maskChannel( project->getNodeByName("RGBAMasked") )->getValue() );

    // a node made after the load gets the alpha
    {
        NodePtr alphaGenerator = NatronTestPlugin::createNode(kNatronTestPluginAlphaGenerator);
        NodePtr newMasked = NatronTestPlugin::createNode(kNatronTestPluginMasked);
        ASSERT_TRUE(alphaGenerator && newMasked);
        ASSERT_TRUE( connectMask(newMasked, alphaGenerator) );
        EXPECT_EQ( alphaID, maskChannel(newMasked)->getActiveEntry().id ) << "a new node";
        newMasked->destroyNode(false, false);
        alphaGenerator->destroyNode(false, false);
    }

    // saved again, by 2.6: None stays
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("masks-resaved.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("masks-resaved.ntp") ) );
    expectMask("AlphaMasked", noneID, "saved by 2.5, then by 2.6");
    expectMask("RGBMasked", noneID, "saved by 2.5, then by 2.6");
    expectMask("LateMasked", noneID, "saved by 2.5, then by 2.6");
    expectMask("RGBAMasked", alphaID, "saved by 2.5, then by 2.6");
}

namespace {
// the output of node at the pixel (50, 50), RGB
std::vector<float>
renderedRGB(const NodePtr& node)
{
    const RectI window(50, 50, 51, 51);
    const ImagePtr image = NatronTestPlugin::renderFrame(node, 1., false, AbortableRenderInfoPtr(), &window);
    std::vector<float> rgb;

    if ( !image || !image->getBounds().contains(50, 50) || (image->getComponentsCount() < 3) ) {
        ADD_FAILURE() << "no RGB pixel rendered by " << ( node ? node->getScriptName() : std::string("a missing node") );

        return rgb;
    }
    Image::ReadAccess access = image->getReadRights();
    const float* pixel = reinterpret_cast<const float*>( access.pixelAt(50, 50) );
    rgb.assign(pixel, pixel + 3);

    return rgb;
}

// a Constant named name, alpha-only or RGBA
NodePtr
makeConstant(const char* name,
             double r,
             double g,
             double b,
             double a,
             bool alphaOnly)
{
    NodePtr node = NatronTestPlugin::createNode("net.sf.openfx.ConstantPlugin");
    if (!node) {
        return node;
    }
    node->setScriptName(name);
    KnobChoicePtr components = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("outputComponents") );
    KnobColorPtr color = std::dynamic_pointer_cast<KnobColor>( node->getKnobByName("color") );
    if (!components || !color) {
        return NodePtr();
    }
    if (alphaOnly) {
        components->setValueFromID("Alpha", 0);
    }
    color->setValues(r, g, b, a, ViewSpec::all(), eValueChangedReasonNatronInternalEdited);

    return node;
}
} // anonymous namespace

// The masked filters of a project saved by Natron 2.5 whose alpha-only masks were left at their default channel: the
// mask had no image, so the filters (Grade, Invert..., which mask with SupportExt's ofxsMaskMix) output their Source,
// also with a mask connected after the load, and after a reset of the mask channel to its default. When the matte
// becomes RGBA, the 5th entry of the menu is its alpha, which masks them, and they keep its alpha, Color.A, when it
// becomes alpha-only again, also after a save by Natron 2.6. A project saved by Natron 2.5 with an RGBA matte is masked
// by its alpha, also when the matte becomes alpha-only. Natron 2.5.0 renders them so (measured with the official
// Natron 2.5.0 Linux release, #3059).
TEST(MaskChannel, MaskedFiltersOfA25ProjectOutputTheirSource)
{
    const char* const gradeID = "net.sf.openfx.GradePlugin";
    const char* const invertID = "net.sf.openfx.Invert";
    if ( !NatronTest::requirePlugins({ "net.sf.openfx.ConstantPlugin", gradeID, invertID }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const float source[3] = { 0.2f, 0.4f, 0.6f };
    const char* const filters[] = { "Grade1", "Invert1", "GradeLate" };
    {
        // not kept: loading the project below destroys them
        NodePtr plate = makeConstant("Plate", source[0], source[1], source[2], 1., false);
        NodePtr matte = makeConstant("AlphaGenerator", 0., 0., 0., 0.3, true);
        NodePtr standIn = makeConstant("StandIn", 0.3, 0.3, 0.3, 0.3, false);
        ASSERT_TRUE(plate && matte && standIn);
        for (const char * name : filters) {
            const bool isGrade = (std::string(name) != "Invert1");
            NodePtr node = NatronTestPlugin::createNode(isGrade ? gradeID : invertID);
            ASSERT_TRUE(node) << name;
            node->setScriptName(name);
            ASSERT_TRUE( node->connectInput( plate, inputNamed(node, "Source") ) ) << name;
            // GradeLate: its mask is connected after the load
            if (std::string(name) != "GradeLate") {
                ASSERT_TRUE( connectMask(node, standIn) ) << name;
            }
            if (isGrade) {
                KnobColorPtr white = std::dynamic_pointer_cast<KnobColor>( node->getKnobByName("white") );
                ASSERT_TRUE(white) << name;
                white->setValues(2., 2., 2., 2., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
            }
        }
        ASSERT_TRUE( saveWithAlphaOnlyMasks( project, dir, "StandIn", "AlphaGenerator",
                                             QString::fromUtf8("filters.ntp"), QString::fromUtf8("filters-2.5.ntp") ) );
        // the masks left on StandIn, an RGBA matte
        ASSERT_TRUE( saveWithAlphaOnlyMasks( project, dir, "StandIn", "StandIn",
                                             QString::fromUtf8("filters-rgba.ntp"), QString::fromUtf8("filters-rgba-2.5.ntp") ) );
    }
    // Grade, white 2, masked by an alpha of 0.3: 1.3 times the Source; Invert: not the Source
    const auto expectMasked = [&project, &source](const char* what) {
        for (const char * name : { "Grade1", "GradeLate" }) {
            const std::vector<float> rgb = renderedRGB( project->getNodeByName(name) );
            ASSERT_EQ( 3u, rgb.size() ) << what << ": " << name;
            for (int c = 0; c < 3; ++c) {
                EXPECT_NEAR( source[c] * 1.3f, rgb[c], 1e-5 ) << what << ": " << name << ", channel " << c;
            }
        }
        const std::vector<float> rgb = renderedRGB( project->getNodeByName("Invert1") );
        ASSERT_EQ( 3u, rgb.size() ) << what << ": Invert1";
        EXPECT_GT( std::fabs(rgb[0] - source[0]) + std::fabs(rgb[1] - source[1]) + std::fabs(rgb[2] - source[2]), 0.05f ) << what << ": Invert1 is not masked";
    };
    // the components of the matte, RGBA or Alpha, as the user sets them
    const auto setComponents = [&project](const char* matte, const char* components) {
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( project->getNodeByName(matte)->getKnobByName("outputComponents") );
        ASSERT_TRUE(knob);
        const int index = knob->matchOption_mt_safe(components);
        ASSERT_GE(index, 0) << components;
        knob->setValue(index, ViewSpec::all(), 0, eValueChangedReasonUserEdited, nullptr);
    };
    const auto setMatte = [&setComponents](const char* components) {
        setComponents("AlphaGenerator", components);
    };
    const auto expectSource = [&project, &source, &filters](const char* what) {
        for (const char * name : filters) {
            const std::vector<float> rgb = renderedRGB( project->getNodeByName(name) );
            ASSERT_EQ( 3u, rgb.size() ) << what << ": " << name;
            for (int c = 0; c < 3; ++c) {
                EXPECT_NEAR( source[c], rgb[c], 1e-5 ) << what << ": " << name << ", channel " << c;
            }
        }
    };

    // saved by 2.6: masked by the alpha of the matte (Color.A)
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("filters.ntp") ) );
    ASSERT_TRUE( connectMask( project->getNodeByName("GradeLate"), project->getNodeByName("AlphaGenerator") ) );
    expectMasked("saved by 2.6");

    // saved by 2.5: the Source, as in 2.5
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("filters-2.5.ntp") ) );
    ASSERT_TRUE( connectMask( project->getNodeByName("GradeLate"), project->getNodeByName("AlphaGenerator") ) );
    expectSource("saved by 2.5");
    // a reset of the mask channel to its default (Reset to default) keeps the default of 2.5
    for (const char * name : filters) {
        maskChannel( project->getNodeByName(name) )->resetToDefaultValue(0);
    }
    expectSource("saved by 2.5, the mask channels reset to their default");
    // the matte becomes RGBA: its alpha, the 5th entry, masks them, as in 2.5; alpha-only again: they keep its alpha,
    // Color.A, as in 2.5
    setMatte("RGBA");
    expectMasked("saved by 2.5, the matte made RGBA");
    setMatte("Alpha");
    expectMasked("saved by 2.5, the matte made RGBA, then alpha-only again");

    // saved again, by 2.6: Color.A, which the project saves
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("filters-resaved.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("filters-resaved.ntp") ) );
    expectMasked("saved by 2.5 after the matte was RGBA, then by 2.6");

    // saved by 2.5 with an RGBA matte: its alpha, also when it becomes alpha-only, as in 2.5
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("filters-rgba-2.5.ntp") ) );
    ASSERT_TRUE( connectMask( project->getNodeByName("GradeLate"), project->getNodeByName("StandIn") ) );
    expectMasked("saved by 2.5 with an RGBA matte");
    setComponents("StandIn", "Alpha");
    expectMasked("saved by 2.5 with an RGBA matte, then made alpha-only");
}
