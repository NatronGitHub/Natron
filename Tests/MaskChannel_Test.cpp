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
#include <map>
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
#include "Engine/NodeGroup.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

#define kNatronTestPluginAlphaGenerator "net.natron.test.AlphaGenerator"
#define kNatronTestPluginMasked "net.natron.test.Masked"
#define kNatronTestPluginMaskedAll "net.natron.test.MaskedAll"
#define kNatronTestPluginRGBGenerator "net.natron.test.RGBGenerator"

NATRON_NAMESPACE_USING

namespace {
bool
pluginsAvailable()
{
    return NatronTestPlugin::requireTestPlugins({ kNatronTestPluginAlphaGenerator, kNatronTestPluginMasked, kNatronTestPluginGenerator, kNatronTestPluginRGBGenerator });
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
    const int mask = NatronTest::inputNamed(masked, "Mask");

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
    const int mask = NatronTest::inputNamed(masked, "Mask");
    ASSERT_GE(mask, 0);
    ASSERT_TRUE( masked->replaceInput(rgbaGenerator, mask) );
    ASSERT_EQ( 5, channel->getNumEntries() );
    EXPECT_EQ( 4, channel->getValue() );
    EXPECT_EQ( alphaID, channel->getActiveEntry().id ) << "RGBA input connected after the reset";

    // Restore Defaults of the node
    NodePtr restored = NatronTestPlugin::createNode(kNatronTestPluginMasked);
    ASSERT_TRUE(restored);
    ASSERT_TRUE( connectMask(restored, alphaGenerator) );
    restored->getEffectInstance()->restoreDefaultValues();
    const int restoredMask = NatronTest::inputNamed(restored, "Mask");
    ASSERT_GE(restoredMask, 0);
    ASSERT_TRUE( restored->replaceInput(rgbaGenerator, restoredMask) );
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
            const int source = NatronTest::inputNamed(node, "Source");
            ASSERT_GE(source, 0) << name;
            ASSERT_TRUE( node->connectInput(plate, source) ) << name;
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

// Regression test (#3026): a mask whose channel is one of its input's (Color.R), saved as Python and loaded again. The
// script sets the channel before it connects the mask input, when the menu doesn't have the option yet: the menu takes
// its first option (None) until the input is connected, then the channel again, without the handler of a channel
// change. That handler (Node::Implementation::onMaskSelectorChanged()), which runs for the values that the script sets,
// disabled the checkbox for None and nothing enabled it again: the mask stayed checked but disabled, unlike after an
// .ntp load (Natron-Tests' BayMax projects, Add_Dust_in_Light). The checkbox now keeps the state that the script sets,
// as an .ntp load restores it.
TEST(MaskChannel, PythonProjectKeepsTheStateOfTheMaskCheckbox)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const std::string redID = ImagePlaneDesc::getRGBAComponents().getChannelOption(0).id;
    std::string maskedName;
    {
        NodePtr rgbaGenerator = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
        NodePtr masked = NatronTestPlugin::createNode(kNatronTestPluginMasked);
        ASSERT_TRUE(rgbaGenerator && masked);
        maskedName = masked->getScriptName();
        ASSERT_TRUE( connectMask(masked, rgbaGenerator) );
        KnobChoicePtr channel = maskChannel(masked);
        ASSERT_TRUE(channel);
        channel->setValue(1, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
        ASSERT_EQ( redID, channel->getActiveEntry().id );
        KnobBoolPtr enabled = std::dynamic_pointer_cast<KnobBool>( masked->getKnobByName("enableMask_Mask") );
        ASSERT_TRUE(enabled);
        ASSERT_TRUE( enabled->getValue() );
        ASSERT_TRUE( enabled->isEnabled(0) );
    }
    for (ProjectFileFormatEnum format : { eProjectFileFormatText, eProjectFileFormatPython }) {
        const bool python = (format == eProjectFileFormatPython);
        SCOPED_TRACE(python ? "py" : "ntp");
        const QString name = QString::fromUtf8(python ? "MaskState.py" : "MaskState.ntp");
        ASSERT_TRUE( project->saveProject_imp(dir, name, false, false, 0, 0, format) );
        ASSERT_TRUE( project->loadProject(dir, name) );
        NodePtr masked = project->getNodeByName(maskedName);
        ASSERT_TRUE(masked);
        KnobChoicePtr channel = maskChannel(masked);
        KnobBoolPtr enabled = std::dynamic_pointer_cast<KnobBool>( masked->getKnobByName("enableMask_Mask") );
        ASSERT_TRUE(channel && enabled);
        EXPECT_EQ( 1, channel->getValue() );
        EXPECT_EQ( redID, channel->getActiveEntry().id );
        EXPECT_TRUE( enabled->getValue() );
        EXPECT_TRUE( enabled->isEnabled(0) );
    }
}

namespace {
// The knobs whose states the handlers of the mask and layer menus derive (Node::onEffectKnobValueChanged())
const char* const kDerivedStateKnobs[] = {
    "enableMask_Mask", "NatronOfxParamProcessR", "NatronOfxParamProcessG", "NatronOfxParamProcessB", "NatronOfxParamProcessA",
    "Source_channels", "channels",
};

// The states of node's kDerivedStateKnobs (hidden or shown, enabled or disabled, label), and the values of the
// checkboxes, one line per knob
std::string
derivedStatesOf(const NodePtr& node)
{
    std::string states;
    for (const auto name : kDerivedStateKnobs) {
        const KnobIPtr knob = node ? node->getKnobByName(name) : KnobIPtr();
        states += name;
        if (!knob) {
            states += ": none\n";
            continue;
        }
        states += knob->getIsSecret() ? ": hidden" : ": shown";
        states += knob->isEnabled(0) ? ", enabled" : ", disabled";
        states += ", '" + knob->getLabel() + "'";
        KnobBool* const isBool = dynamic_cast<KnobBool*>( knob.get() );
        if (isBool) {
            states += isBool->getValue() ? ", checked" : ", unchecked";
        }
        states += '\n';
    }

    return states;
}

// Sets knob, a menu or a checkbox, to value as a user edit does
void
userEdit(const KnobIPtr& knob,
         int value)
{
    KnobChoice* const isChoice = dynamic_cast<KnobChoice*>( knob.get() );
    KnobBool* const isBool = dynamic_cast<KnobBool*>( knob.get() );
    if (isChoice) {
        isChoice->setValue(value, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    } else if (isBool) {
        isBool->setValue(value != 0, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    } else {
        ADD_FAILURE() << "no knob to edit";
    }
}

// A Generator and, in group, the nodes that it feeds whose derived states differ from their defaults, made by user
// edits, by name:
// - "maskNone": its mask's channel is None, which disables the checkbox of the mask;
// - "maskRed": its mask's channel is Color.R;
// - "maskRedOff": its mask's channel is Color.R, and its checkbox is unchecked (the default: an .ntp doesn't save it);
// - "maskRedUnconnected": its mask's channel is Color.R, then its mask input is disconnected: the menu no longer has the
//   channel, which stays the active entry, with the index of None;
// - "layerRGB": its output layer is Color.RGB (the plug-in outputs RGBA only: its R, G, B, A checkboxes stay shown);
// - "layerUV": its output layer is "mv" (U, V), a plane that the user added to the Generator, which hides the B and A
//   checkboxes; a script sets it before it connects the input, when the menu doesn't have it yet (HSVTool1 of the
//   BayMax projects, #3026);
// - "all": its output is All, which hides the R, G, B, A checkboxes and the layer menus (Source's and the output's).
// Empty on failure.
std::map<std::string, NodePtr>
makeDerivedStatesScene(const NodeCollectionPtr& group)
{
    std::map<std::string, NodePtr> nodes;
    const NodePtr generator = NatronTestPlugin::createNode(kNatronTestPluginGenerator, group);
    if (!generator) {
        ADD_FAILURE() << "no Generator";

        return nodes;
    }
    const std::vector<std::string> uvChannels = { "U", "V" };
    const ImagePlaneDesc uv("mv", "mv", "UV", uvChannels);
    if ( !generator->addUserComponents(uv) ) {
        ADD_FAILURE() << "cannot add the mv plane to the Generator";

        return nodes;
    }
    for (const auto name : { "maskNone", "maskRed", "maskRedOff", "maskRedUnconnected", "layerRGB", "layerUV", "all" }) {
        const NodePtr masked = NatronTestPlugin::createNode(kNatronTestPluginMasked, group);
        if (masked) {
            masked->setScriptName(name);
        }
        if ( !masked || (masked->getScriptName() != name) ) {
            ADD_FAILURE() << "no " << name;

            return std::map<std::string, NodePtr>();
        }
        nodes[name] = masked;
    }
    for (const auto name : { "maskNone", "maskRed", "maskRedOff", "maskRedUnconnected" }) {
        if ( !connectMask(nodes[name], generator) ) {
            ADD_FAILURE() << "cannot connect the mask of " << name;

            return std::map<std::string, NodePtr>();
        }
        userEdit( maskChannel(nodes[name]), std::string(name) == "maskNone" ? 0 : 1 );
    }
    userEdit(nodes["maskRedOff"]->getKnobByName("enableMask_Mask"), 0);
    const int mask = NatronTest::inputNamed(nodes["maskRedUnconnected"], "Mask");
    if ( (mask < 0) || (nodes["maskRedUnconnected"]->disconnectInput(mask) < 0) ) {
        ADD_FAILURE() << "cannot disconnect the mask of maskRedUnconnected";

        return std::map<std::string, NodePtr>();
    }
    for (const auto name : { "layerRGB", "layerUV", "all" }) {
        const int source = NatronTest::inputNamed(nodes[name], kOfxImageEffectSimpleSourceClipName);
        if ( (source < 0) || !nodes[name]->connectInput(generator, source) ) {
            ADD_FAILURE() << "cannot connect the Source of " << name;

            return std::map<std::string, NodePtr>();
        }
    }
    const KnobIPtr outputLayer = nodes["layerRGB"]->getKnobByName("channels");
    KnobChoice* layerChoice = dynamic_cast<KnobChoice*>( outputLayer.get() );
    const int rgb = layerChoice ? layerChoice->matchOption_mt_safe( ImagePlaneDesc::getRGBComponents().getPlaneOption().id ) : -1;
    if (rgb < 0) {
        ADD_FAILURE() << "no Color.RGB in the output layer menu";

        return std::map<std::string, NodePtr>();
    }
    userEdit(outputLayer, rgb);
    const KnobIPtr uvLayer = nodes["layerUV"]->getKnobByName("channels");
    KnobChoice* uvChoice = dynamic_cast<KnobChoice*>( uvLayer.get() );
    const int mv = uvChoice ? uvChoice->matchOption_mt_safe( uv.getPlaneOption().id ) : -1;
    if (mv < 0) {
        ADD_FAILURE() << "no mv in the output layer menu";

        return std::map<std::string, NodePtr>();
    }
    userEdit(uvLayer, mv);
    userEdit(nodes["all"]->getKnobByName(kNodeParamProcessAllLayers), 1);

    return nodes;
}

// The lines of script without those that set the visible and enabled states of the parameters, as in a script that
// Natron 2.5 exported (it wrote them for the user parameters only) or a hand-written one
QByteArray
withoutStateLines(const QByteArray& script)
{
    QByteArray stripped;
    for ( const QByteArray& line : script.split('\n') ) {
        if ( !line.contains("param.setVisible(") && !line.contains("param.setEnabled(") ) {
            stripped += line + '\n';
        }
    }

    return stripped;
}
} // anonymous namespace

// Regression test (#3026): the states that the handlers of the mask and layer menus derive, after a Python project is
// loaded, are those of the .ntp load. The script sets the menus before it connects the inputs: the handlers, which ran
// for its values, derived the states from options that the menus didn't have yet (the R, G, B, A checkboxes of
// Natron-Tests' BayMax projects, HSVTool1 and Invert1, were hidden). A script without the lines of these states (one
// that Natron 2.5 would write, or a hand-written one) gets the states that the handlers derive from the final values,
// once it has ended: the disabled checkbox of a mask whose channel is None, and the hidden checkboxes of All.
TEST(MaskChannel, PythonProjectHasTheDerivedStatesOfTheNtpLoad)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    std::map<std::string, std::string> made;
    {
        const std::map<std::string, NodePtr> nodes = makeDerivedStatesScene(project);
        ASSERT_FALSE( nodes.empty() );
        for (const auto& node : nodes) {
            made[node.first] = derivedStatesOf(node.second);
        }
    }
    // the scene is what the test needs
    EXPECT_NE( std::string::npos, made["maskNone"].find("enableMask_Mask: shown, disabled") ) << made["maskNone"];
    EXPECT_NE( std::string::npos, made["all"].find("NatronOfxParamProcessR: hidden") ) << made["all"];
    EXPECT_NE( std::string::npos, made["all"].find("\nchannels: hidden") ) << made["all"];
    EXPECT_NE( std::string::npos, made["layerUV"].find("NatronOfxParamProcessB: hidden") ) << made["layerUV"];
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("Derived.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("Derived.py"), false, false, 0, 0, eProjectFileFormatPython) );
    const QByteArray script = NatronTest::readFile( dir + QString::fromUtf8("Derived.py") );
    ASSERT_FALSE( script.isEmpty() );
    ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8("DerivedWithoutStates.py"), withoutStateLines(script) ) );

    // the states of the .ntp load (connecting the mask input checks the checkbox of maskNone, also in an .ntp load)
    std::map<std::string, std::string> ntp;
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("Derived.ntp") ) );
    for (const auto& node : made) {
        ntp[node.first] = derivedStatesOf( project->getNodeByName(node.first) );
    }
    EXPECT_NE( std::string::npos, ntp["maskNone"].find("enableMask_Mask: shown, disabled") ) << ntp["maskNone"];
    EXPECT_NE( std::string::npos, ntp["all"].find("NatronOfxParamProcessR: hidden") ) << ntp["all"];
    EXPECT_NE( std::string::npos, ntp["all"].find("\nchannels: hidden") ) << ntp["all"];
    for ( const auto name : { "Derived.py", "DerivedWithoutStates.py" } ) {
        SCOPED_TRACE(name);
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(name) ) );
        for (const auto& node : ntp) {
            EXPECT_EQ( node.second, derivedStatesOf( project->getNodeByName(node.first) ) ) << node.first;
        }
    }
}

// Regression test (#3026): a node whose output is All and whose R, G, B, A checkboxes and output layer menu are shown,
// their default state, which an .ntp file doesn't save: the state of a plug-in that renders all the planes by default
// (openfx-misc's LensDistortion, whose All is its default, in Natron's Tests/data/ObsoleteParams-2.0.ntp and
// WriteWithFile-2.6.ntp), which an .ntp load keeps. The Python project wrote no state for them, and the derivation that
// follows the script hid them (Node::refreshStatesDerivedFromSelectors()): a Python project now writes the states that
// the derivation sets, also the default ones, so that it applies only to the scripts that don't (a PyPlug that Natron
// 2.5 exported, a hand-written script).
TEST(MaskChannel, PythonProjectKeepsTheShownCheckboxesOfAll)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    std::string name;
    {
        const NodePtr generator = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
        const NodePtr all = NatronTestPlugin::createNode(kNatronTestPluginMasked);
        ASSERT_TRUE(generator && all);
        name = all->getScriptName();
        const int source = NatronTest::inputNamed(all, kOfxImageEffectSimpleSourceClipName);
        ASSERT_GE(source, 0);
        ASSERT_TRUE( all->connectInput(generator, source) );
        userEdit(all->getKnobByName(kNodeParamProcessAllLayers), 1);
        // shown again: the default state, as the plug-in's checkboxes and output layer menu are when All is its default
        for (const auto channel : { "NatronOfxParamProcessR", "NatronOfxParamProcessG", "NatronOfxParamProcessB", "NatronOfxParamProcessA", "channels" }) {
            const KnobIPtr checkbox = all->getKnobByName(channel);
            ASSERT_TRUE(checkbox) << channel;
            checkbox->setSecret(false);
            ASSERT_FALSE( checkbox->hasModificationsForSerialization() ) << channel;
        }
    }
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("All.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("All.py"), false, false, 0, 0, eProjectFileFormatPython) );
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("All.ntp") ) );
    const std::string ntp = derivedStatesOf( project->getNodeByName(name) );
    EXPECT_NE( std::string::npos, ntp.find("NatronOfxParamProcessR: shown") ) << ntp;
    EXPECT_NE( std::string::npos, ntp.find("\nchannels: shown") ) << ntp;
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("All.py") ) );
    EXPECT_EQ( ntp, derivedStatesOf( project->getNodeByName(name) ) );
}

// Regression test (#3026): the same for the nodes of a PyPlug, whose script also runs the handlers on its values
// before it connects the inputs: the instance of a Group exported as a PyPlug has the states that the Group's nodes have
// after an .ntp load, also when its script doesn't set them (a PyPlug that Natron 2.5 exported, or a hand-written one).
TEST(MaskChannel, PyPlugHasTheDerivedStatesOfItsGroup)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    NatronTest::ScopedPyPlugTestEnv env( tmpDir.path() );
    ASSERT_TRUE( env.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before env and tmpDir
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    // the states of the Group's nodes after an .ntp load (connecting the mask input checks the checkbox of maskNone)
    std::map<std::string, std::string> ntp;
    QString exported;
    {
        std::string groupName;
        {
            const NodePtr groupNode = NatronTestPlugin::createNode(PLUGINID_NATRON_GROUP, project, NatronTest::GroupInitialNodes::eNone);
            const NodeGroupPtr group = groupNode ? std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() ) : NodeGroupPtr();
            ASSERT_TRUE( bool(group) );
            groupName = groupNode->getScriptName();
            for ( const auto& node : makeDerivedStatesScene(group) ) {
                ntp[node.first];
            }
            ASSERT_FALSE( ntp.empty() );
        }
        ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("DerivedGroup.ntp"), false, false, 0, 0, eProjectFileFormatText) );
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("DerivedGroup.ntp") ) );
        const NodePtr groupNode = project->getNodeByName(groupName);
        const NodeGroupPtr group = groupNode ? std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() ) : NodeGroupPtr();
        ASSERT_TRUE( bool(group) );
        for (auto& node : ntp) {
            node.second = derivedStatesOf( group->getNodeByName(node.first) );
        }
        EXPECT_NE( std::string::npos, ntp["maskNone"].find("enableMask_Mask: shown, disabled") ) << ntp["maskNone"];
        EXPECT_NE( std::string::npos, ntp["all"].find("NatronOfxParamProcessR: hidden") ) << ntp["all"];
        EXPECT_NE( std::string::npos, ntp["all"].find("\nchannels: hidden") ) << ntp["all"];
        group->exportGroupToPython( QString::fromUtf8("net.natron.test.DerivedStates"), QString::fromUtf8("DerivedStates"), QString(), QString(),
                                    QString::fromUtf8("Other/Test"), 1, exported );
    }
    ASSERT_FALSE( exported.isEmpty() );
    const QByteArray script = exported.toUtf8();
    // the same without the states, as another PyPlug
    const QByteArray withoutStates = withoutStateLines(script).replace("net.natron.test.DerivedStates", "net.natron.test.DerivedStatesWithoutStates");
    const struct
    {
        const char* id;
        const char* module;
        const QByteArray& script;
    } pyPlugs[] = {
        { "net.natron.test.DerivedStates", "NatronTestDerivedStates", script },
        { "net.natron.test.DerivedStatesWithoutStates", "NatronTestDerivedStatesWithoutStates", withoutStates },
    };
    // the children of each instance (by its name) have the states of the Group's nodes
    std::vector<std::string> instances;
    const auto checkInstances = [&]() {
        for (const std::string& name : instances) {
            SCOPED_TRACE(name);
            const NodePtr instance = project->getNodeByName(name);
            NodeGroup* group = instance ? instance->isEffectGroup() : nullptr;
            ASSERT_TRUE(group);
            for (const auto& node : ntp) {
                EXPECT_EQ( node.second, derivedStatesOf( group->getNodeByName(node.first) ) ) << node.first;
            }
        }
    };
    for (const auto& pyPlug : pyPlugs) {
        SCOPED_TRACE(pyPlug.module);
        const std::string id = pyPlug.id;
        ASSERT_TRUE( NatronTest::writeFile(dir + QString::fromUtf8(pyPlug.module) + QString::fromUtf8(".py"), pyPlug.script) );
        ASSERT_TRUE( env.registerPyPlug(id, pyPlug.module) != nullptr );
        const NodePtr instance = NatronTestPlugin::createNode(id, project);
        ASSERT_TRUE( instance && instance->isEffectGroup() );
        instances.push_back( instance->getScriptName() );
    }
    {
        SCOPED_TRACE("instantiated");
        checkInstances();
    }
    // an .ntp load creates each instance from its PyPlug and its serialization, before the inputs of the trees are
    // refreshed
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("Instances.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("Instances.py"), false, false, 0, 0, eProjectFileFormatPython) );
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("Instances.ntp") ) );
    {
        SCOPED_TRACE("Instances.ntp");
        checkInstances();
    }
    // a Python project that Natron 2.6 saved, without state lines: it writes each instance as a Group with its
    // parameters and nodes (exportGroupInternal()), so that no PyPlug script runs
    const QByteArray projectScript = NatronTest::readFile( dir + QString::fromUtf8("Instances.py") );
    ASSERT_FALSE( projectScript.isEmpty() );
    ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8("InstancesWithoutStates.py"), withoutStateLines(projectScript) ) );
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("InstancesWithoutStates.py") ) );
    {
        SCOPED_TRACE("InstancesWithoutStates.py");
        checkInstances();
    }

    // A PyPlug script inside the script of a Python project, without state lines: a hand-written project, or one that
    // earlier builds wrote, that creates an instance by its ID (AppInstance::createNodeInternal() runs the PyPlug's
    // script), after the nodes of the scene and before their connections. The PyPlug's script ends first and leaves
    // its nodes and those that the project's script created before it to the project's script
    // (RefreshStatesNotDerived_RAII), whose end derives their states once, from their final values: those of layerUV
    // depend on the plane that its connected input offers.
    project->resetProject();
    std::map<std::string, std::string> sceneNtp;
    {
        const std::map<std::string, NodePtr> nodes = makeDerivedStatesScene(project);
        ASSERT_FALSE( nodes.empty() );
        for (const auto& node : nodes) {
            sceneNtp[node.first];
        }
    }
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("Scene.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("Scene.py"), false, false, 0, 0, eProjectFileFormatPython) );
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("Scene.ntp") ) );
    for (auto& node : sceneNtp) {
        node.second = derivedStatesOf( project->getNodeByName(node.first) );
    }
    EXPECT_NE( std::string::npos, sceneNtp["layerUV"].find("NatronOfxParamProcessB: hidden") ) << sceneNtp["layerUV"];
    const QByteArray sceneScript = withoutStateLines( NatronTest::readFile( dir + QString::fromUtf8("Scene.py") ) );
    const QByteArray connections = "# Now that all nodes are created we can connect them together";
    const int at = sceneScript.indexOf(connections);
    ASSERT_GT(at, 0) << sceneScript.constData();
    const int lineStart = sceneScript.lastIndexOf('\n', at) + 1;
    const QByteArray indent = sceneScript.mid(lineStart, at - lineStart);
    const QByteArray handWritten = sceneScript.left(lineStart) +
                                   indent + "lastNode = app.createNode(\"net.natron.test.DerivedStatesWithoutStates\", -1, group)\n" +
                                   indent + "lastNode.setScriptName(\"handWritten\")\n" +
                                   indent + "del lastNode\n" +
                                   sceneScript.mid(lineStart);
    ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8("HandWritten.py"), handWritten ) );
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("HandWritten.py") ) );
    {
        SCOPED_TRACE("HandWritten.py");
        instances = { "handWritten" };
        checkInstances();
        for (const auto& node : sceneNtp) {
            EXPECT_EQ( node.second, derivedStatesOf( project->getNodeByName(node.first) ) ) << node.first;
        }
    }
}

// Regression test (#3026): a PyPlug with nodes whose output is All by default (a plug-in that renders all the requested
// planes, as openfx-misc's LensDistortion). A PyPlug that Natron 2.5 exported writes neither the states of the
// parameters nor the values at their defaults, and Natron 2.5's handler ran only for the values that the script set:
// - "allDefault": All and the output layer menu at their defaults: the script sets neither, and Natron 2.5 didn't hide
//   the R, G, B, A checkboxes or the output layer menu; the derivation that follows the script leaves them shown, as an
//   .ntp load does;
// - "allLayer": All at its default and another output layer, mv, a plane that the user created on the node, which
//   selects it in the output layer menu: the script creates the plane (addUserPlane()), which selects it again, and
//   sets the layer; Natron 2.5's handler then hid the checkboxes and the layer menus with All on, as the .ntp saves
//   them; the derivation hides them. (The handler doesn't run for a layer that the menu doesn't offer yet, as a plane of
//   an input before the input is connected: the script's value doesn't change the menu then, in Natron 2.5 too.)
// A PyPlug that Natron 2.6 exports writes the states.
TEST(MaskChannel, PyPlugKeepsTheStatesOfAnOutputAllByDefault)
{
    if ( !pluginsAvailable() || !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMaskedAll }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    NatronTest::ScopedPyPlugTestEnv env( tmpDir.path() );
    ASSERT_TRUE( env.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before env and tmpDir
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const std::vector<std::string> names = { "allDefault", "allLayer" };
    const ImagePlaneDesc uv( "mv", "mv", "UV", std::vector<std::string> { "U", "V" } ); // the plane of allLayer's output
    std::map<std::string, std::string> ntp; // the states of the nodes after an .ntp load
    QString exported;
    {
        std::string groupName;
        {
            const NodePtr groupNode = NatronTestPlugin::createNode(PLUGINID_NATRON_GROUP, project, NatronTest::GroupInitialNodes::eNone);
            const NodeGroupPtr group = groupNode ? std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() ) : NodeGroupPtr();
            ASSERT_TRUE( bool(group) );
            groupName = groupNode->getScriptName();
            const NodePtr generator = NatronTestPlugin::createNode(kNatronTestPluginGenerator, group);
            ASSERT_TRUE(generator);
            for (const std::string& name : names) {
                const NodePtr all = NatronTestPlugin::createNode(kNatronTestPluginMaskedAll, group);
                ASSERT_TRUE(all);
                all->setScriptName(name);
                ASSERT_EQ( name, all->getScriptName() );
                const KnobBoolPtr processAll = std::dynamic_pointer_cast<KnobBool>( all->getKnobByName(kNodeParamProcessAllLayers) );
                ASSERT_TRUE(processAll);
                ASSERT_TRUE( processAll->getDefaultValue(0) ); // the plug-in's output is All by default
                ASSERT_TRUE( processAll->getValue() );
                const int source = NatronTest::inputNamed(all, kOfxImageEffectSimpleSourceClipName);
                ASSERT_GE(source, 0);
                ASSERT_TRUE( all->connectInput(generator, source) );
            }
            // the plane that the user creates is selected in the output layer menu (Node::addUserComponents())
            const NodePtr allLayer = group->getNodeByName("allLayer");
            ASSERT_TRUE( allLayer->addUserComponents(uv) );
            const KnobChoicePtr outputLayer = std::dynamic_pointer_cast<KnobChoice>( allLayer->getKnobByName("channels") );
            ASSERT_TRUE(outputLayer);
            ASSERT_EQ( uv.getPlaneOption().id, outputLayer->getActiveEntry().id );
        }
        ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("DefaultAll.ntp"), false, false, 0, 0, eProjectFileFormatText) );
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("DefaultAll.ntp") ) );
        const NodePtr groupNode = project->getNodeByName(groupName);
        const NodeGroupPtr group = groupNode ? std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() ) : NodeGroupPtr();
        ASSERT_TRUE( bool(group) );
        for (const std::string& name : names) {
            ntp[name] = derivedStatesOf( group->getNodeByName(name) );
        }
        EXPECT_NE( std::string::npos, ntp["allDefault"].find("NatronOfxParamProcessR: shown") ) << ntp["allDefault"];
        EXPECT_NE( std::string::npos, ntp["allDefault"].find("\nchannels: shown") ) << ntp["allDefault"];
        EXPECT_NE( std::string::npos, ntp["allLayer"].find("NatronOfxParamProcessR: hidden") ) << ntp["allLayer"];
        EXPECT_NE( std::string::npos, ntp["allLayer"].find("\nchannels: hidden") ) << ntp["allLayer"];
        group->exportGroupToPython( QString::fromUtf8("net.natron.test.DefaultAll"), QString::fromUtf8("DefaultAll"), QString(), QString(),
                                    QString::fromUtf8("Other/Test"), 1, exported );
    }
    ASSERT_FALSE( exported.isEmpty() );
    const QByteArray script = exported.toUtf8();
    // as Natron 2.5 exports it: no states, and no value for processAllPlanes, which is at its default; the plane and the
    // output layer of allLayer
    const QByteArray as25 = withoutStateLines(script).replace("net.natron.test.DefaultAll", "net.natron.test.DefaultAll25");
    EXPECT_FALSE( as25.contains(kNodeParamProcessAllLayers) ) << as25.constData();
    EXPECT_TRUE( as25.contains( QByteArray("param.set(\"") + uv.getPlaneOption().id.c_str() + "\")" ) ) << as25.constData();
    EXPECT_TRUE( as25.contains("addUserPlane(") ) << as25.constData();
    const struct
    {
        const char* id;
        const char* module;
        const QByteArray& script;
    } pyPlugs[] = {
        { "net.natron.test.DefaultAll", "NatronTestDefaultAll", script },
        { "net.natron.test.DefaultAll25", "NatronTestDefaultAll25", as25 },
    };
    for (const auto& pyPlug : pyPlugs) {
        SCOPED_TRACE(pyPlug.module);
        ASSERT_TRUE( NatronTest::writeFile(dir + QString::fromUtf8(pyPlug.module) + QString::fromUtf8(".py"), pyPlug.script) );
        ASSERT_TRUE( env.registerPyPlug(pyPlug.id, pyPlug.module) != nullptr );
        const NodePtr instance = NatronTestPlugin::createNode(pyPlug.id, project);
        NodeGroup* group = instance ? instance->isEffectGroup() : nullptr;
        ASSERT_TRUE(group);
        for (const std::string& name : names) {
            EXPECT_EQ( ntp[name], derivedStatesOf( group->getNodeByName(name) ) ) << name;
        }
    }
}

namespace {
// The mask checkbox of node
KnobBoolPtr
maskCheckbox(const NodePtr& node)
{
    return node ? std::dynamic_pointer_cast<KnobBool>( node->getKnobByName("enableMask_Mask") ) : KnobBoolPtr();
}

// A Grade of white 2 named name, with source on its Source input and matte on its Mask input
NodePtr
makeGrade(const char* name,
          const NodePtr& source,
          const NodePtr& matte,
          const NodeCollectionPtr& group = NodeCollectionPtr())
{
    NodePtr node = NatronTest::createNode("net.sf.openfx.GradePlugin", group);
    KnobColorPtr white = node ? std::dynamic_pointer_cast<KnobColor>( node->getKnobByName("white") ) : KnobColorPtr();
    const int sourceInput = node ? NatronTest::inputNamed(node, "Source") : -1;
    if ( !white || (sourceInput < 0) || !node->connectInput(source, sourceInput) || !connectMask(node, matte) ) {
        return NodePtr();
    }
    node->setScriptName(name);
    white->setValues(2., 2., 2., 2., ViewSpec::all(), eValueChangedReasonNatronInternalEdited);

    return node;
}

// The RGB that node renders is expected * factor
void
expectRendered(const NodePtr& node,
               const float* expected,
               float factor,
               const std::string& what)
{
    const std::vector<float> rgb = renderedRGB(node);
    ASSERT_EQ( 3u, rgb.size() ) << what;
    for (int c = 0; c < 3; ++c) {
        EXPECT_NEAR( expected[c] * factor, rgb[c], 1e-5 ) << what << ", channel " << c;
    }
}
} // anonymous namespace

// A mask set to None unchecks its checkbox, and the node applies its effect everywhere (Grade, white 2: 2 times the
// Source); a project saved by Natron 2.6 keeps the checkbox as it was saved, so that the node renders the same after
// the project is loaded again, as does a connected mask that the user unchecked. Before, the load checked every
// connected mask, and the None mask then masked the effect out (the Source). A project saved by Natron 2.5 keeps that
// rule of Natron 2.5.0 (measured with its official Linux release, #3088): its None mask is checked, the node outputs its
// Source, and its unchecked mask is checked, masked by the alpha of the matte (0.3: 1.3 times the Source).
TEST(MaskChannel, ProjectSavedBy26KeepsTheCheckbox)
{
    if ( !NatronTest::requirePlugins({ "net.sf.openfx.ConstantPlugin", "net.sf.openfx.GradePlugin" }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const float source[3] = { 0.2f, 0.4f, 0.6f };
    {
        // not kept: loading the project below destroys them
        NodePtr plate = makeConstant("Plate", source[0], source[1], source[2], 1., false);
        NodePtr matte = makeConstant("Matte", 0.3, 0.3, 0.3, 0.3, false);
        ASSERT_TRUE(plate && matte);
        NodePtr none = makeGrade("GradeNone", plate, matte);
        NodePtr off = makeGrade("GradeOff", plate, matte);
        ASSERT_TRUE(none && off);
        // as the user does
        maskChannel(none)->setValue(0, ViewSpec::all(), 0, eValueChangedReasonUserEdited, nullptr); // None
        maskCheckbox(off)->setValue(false, ViewSpec::all(), 0, eValueChangedReasonUserEdited, nullptr);
        ASSERT_FALSE( maskCheckbox(none)->getValue() ) << "None unchecks the mask";
        expectRendered(none, source, 2.f, "None, in the session");
        expectRendered(off, source, 2.f, "unchecked, in the session");
        ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("checkbox.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    }
    QFile file( dir + QString::fromUtf8("checkbox.ntp") );
    ASSERT_TRUE( file.open(QIODevice::ReadOnly | QIODevice::Text) );
    QByteArray text = file.readAll();
    file.close();
    ASSERT_TRUE( NatronTest::markSavedByNatron25(&text) );
    ASSERT_TRUE( NatronTest::writeFile(dir + QString::fromUtf8("checkbox-2.5.ntp"), text) );

    // saved by 2.6: as in the session
    for (int load = 0; load < 2; ++load) {
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("checkbox.ntp") ) );
        const std::string what = (load == 0) ? "saved by 2.6" : "saved by 2.6, loaded again";
        EXPECT_FALSE( maskCheckbox( project->getNodeByName("GradeNone") )->getValue() ) << what;
        EXPECT_FALSE( maskCheckbox( project->getNodeByName("GradeOff") )->getValue() ) << what;
        expectRendered(project->getNodeByName("GradeNone"), source, 2.f, what + ": None");
        expectRendered(project->getNodeByName("GradeOff"), source, 2.f, what + ": unchecked");
    }
    // the load has finished: a mask connected again is checked, as in the session
    {
        const NodePtr off = project->getNodeByName("GradeOff");
        const NodePtr matte = project->getNodeByName("Matte");
        ASSERT_TRUE(off && matte);
        const int offMask = NatronTest::inputNamed(off, "Mask");
        ASSERT_GE(offMask, 0);
        off->disconnectInput(offMask);
        ASSERT_TRUE( connectMask(off, matte) );
        EXPECT_TRUE( maskCheckbox(off)->getValue() ) << "a mask connected after the load";
        expectRendered(off, source, 1.3f, "a mask connected after the load");
    }

    // saved by 2.5: every connected mask is checked, as in 2.5.0
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("checkbox-2.5.ntp") ) );
    EXPECT_TRUE( maskCheckbox( project->getNodeByName("GradeNone") )->getValue() ) << "saved by 2.5";
    EXPECT_TRUE( maskCheckbox( project->getNodeByName("GradeOff") )->getValue() ) << "saved by 2.5";
    expectRendered(project->getNodeByName("GradeNone"), source, 1.f, "saved by 2.5: None");
    expectRendered(project->getNodeByName("GradeOff"), source, 1.3f, "saved by 2.5: unchecked");
}

// In a project saved by Natron 2.5, a mask left at its default on an alpha-only matte shows None with its checkbox
// checked, and the node outputs its Source (MaskChannel.MaskedFiltersOfA25ProjectOutputTheirSource). A script that
// sets None, by index or by name, unchecks it, and the node applies its effect everywhere, as in Natron 2.5.0, where
// the value was the out-of-range default, which the set changed (#3088). Here the value is already None: before, the set
// changed nothing, and the node kept its Source.
TEST(MaskChannel, ScriptSettingNoneOnA25MaskUnchecksIt)
{
    if ( !NatronTest::requirePlugins({ "net.sf.openfx.ConstantPlugin", "net.sf.openfx.GradePlugin" }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const float source[3] = { 0.2f, 0.4f, 0.6f };
    const char* const grades[] = { "GradeIndex", "GradeName", "GradeSetValue", "GradeAtFrame", "GradeSetValueAtTime" };
    {
        NodePtr plate = makeConstant("Plate", source[0], source[1], source[2], 1., false);
        NodePtr matte = makeConstant("AlphaGenerator", 0., 0., 0., 0.3, true);
        NodePtr standIn = makeConstant("StandIn", 0.3, 0.3, 0.3, 0.3, false);
        ASSERT_TRUE(plate && matte && standIn);
        for (const char * name : grades) {
            ASSERT_TRUE( makeGrade(name, plate, standIn) ) << name;
        }
        ASSERT_TRUE( saveWithAlphaOnlyMasks( project, dir, "StandIn", "AlphaGenerator",
                                             QString::fromUtf8("script.ntp"), QString::fromUtf8("script-2.5.ntp") ) );
    }
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("script-2.5.ntp") ) );
    for (const char * name : grades) {
        const NodePtr node = project->getNodeByName(name);
        ASSERT_TRUE(node) << name;
        ASSERT_EQ( std::string("None"), maskChannel(node)->getActiveEntry().id ) << name;
        ASSERT_TRUE( maskCheckbox(node)->getValue() ) << name;
        expectRendered(node, source, 1.f, std::string("saved by 2.5: ") + name);
    }
    const std::string app = appPTR->getTopLevelInstance()->getAppIDString();
    const std::string script = app + ".GradeIndex.maskChannel_Mask.set(0)\n" +
                               app + ".GradeName.maskChannel_Mask.set(\"None\")\n" +
                               app + ".GradeSetValue.maskChannel_Mask.setValue(0)\n" +
                               app + ".GradeAtFrame.maskChannel_Mask.set(0, 1)\n" +
                               app + ".GradeSetValueAtTime.maskChannel_Mask.setValueAtTime(0, 1)\n";
    std::string error, output;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output) ) << error << output;
    for (const char * name : grades) {
        const NodePtr node = project->getNodeByName(name);
        EXPECT_FALSE( maskCheckbox(node)->getValue() ) << name;
        expectRendered(node, source, 2.f, std::string("None set by a script: ") + name);
    }
}

// Export as PyPlug, and the Python projects that the same exporter writes, write the checkbox of each mask after the
// connections, which check it: a node whose mask channel is None, unchecked (a node of this version), or checked (a
// mask of a project of Natron 2.5 at its default on an alpha-only matte), renders the same in the PyPlug (#3088).
// Before, the checkbox was written before the channel, whose None unchecked it, and the connection checked it again.
TEST(MaskChannel, ExportedPyPlugKeepsTheCheckbox)
{
    if ( !NatronTest::requirePlugins({ "net.sf.openfx.ConstantPlugin", "net.sf.openfx.GradePlugin" }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    NatronTest::ScopedPyPlugTestEnv env( tmpDir.path() );
    ASSERT_TRUE( env.isValid() );
    env.setLoadFromPyFile(true);
    const NatronTest::ProjectResetScope resetProject; // after env: its nodes go first
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const float source[3] = { 0.2f, 0.4f, 0.6f };
    NodePtr plate = makeConstant("Plate", source[0], source[1], source[2], 1., false);
    NodePtr matte = makeConstant("Matte", 0.3, 0.3, 0.3, 0.3, false);
    ASSERT_TRUE(plate && matte);
    // The group has its inputs connected, as the user has them; its mask is set to None (which unchecks it), and
    // checked again in the second case. The PyPlug made from it gets the same checkbox, which its script writes after
    // the connections: these check a connected mask and uncheck a disconnected one (refreshMaskEnabledNess()).
    for (const bool checked : { false, true }) {
        const std::string what = checked ? "None, checked" : "None, unchecked";
        const NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, NatronTest::GroupInitialNodes::eNone);
        const NodeGroupPtr group = groupNode ? std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() ) : NodeGroupPtr();
        ASSERT_TRUE(group) << what;
        const NodePtr sourceInput = NatronTest::createNode(PLUGINID_NATRON_INPUT, group);
        const NodePtr maskInput = NatronTest::createNode(PLUGINID_NATRON_INPUT, group);
        const NodePtr output = NatronTest::createNode(PLUGINID_NATRON_OUTPUT, group);
        ASSERT_TRUE(sourceInput && maskInput && output) << what;
        ASSERT_TRUE( groupNode->connectInput(plate, 0) && groupNode->connectInput(matte, 1) ) << what;
        const NodePtr grade = makeGrade("GradeInGroup", sourceInput, maskInput, group);
        ASSERT_TRUE(grade) << what;
        ASSERT_TRUE( output->connectInput(grade, 0) ) << what;
        ASSERT_TRUE( maskCheckbox(grade)->getValue() ) << what << ": the mask, connected through the group";
        maskChannel(grade)->setValue(0, ViewSpec::all(), 0, eValueChangedReasonUserEdited, nullptr); // None
        if (checked) {
            maskCheckbox(grade)->setValue(true, ViewSpec::all(), 0, eValueChangedReasonUserEdited, nullptr);
        }
        ASSERT_EQ( checked, maskCheckbox(grade)->getValue() ) << what;
        // checked with no channel: the Source; unchecked: the effect everywhere
        expectRendered(grade, source, checked ? 1.f : 2.f, what + ", the exported group");

        const std::string id = checked ? "net.natron.test.MaskNoneChecked" : "net.natron.test.MaskNoneUnchecked";
        const std::string module = checked ? "NatronTestMaskNoneChecked" : "NatronTestMaskNoneUnchecked";
        QString script;
        group->exportGroupToPython( QString::fromUtf8( id.c_str() ), QString::fromUtf8( module.c_str() ), QString(), QString(),
                                    QString::fromUtf8("Other/Test"), 1, script );
        // after the channel and the connection
        const int channelAt = script.indexOf( QString::fromUtf8("getParam(\"maskChannel_Mask\")") );
        const int connectAt = script.indexOf( QString::fromUtf8(".connectInput(") );
        const int checkboxAt = script.lastIndexOf( QString::fromUtf8("getParam(\"enableMask_Mask\")") );
        EXPECT_GE(channelAt, 0) << what << script.toStdString();
        EXPECT_GT(connectAt, channelAt) << what << script.toStdString();
        EXPECT_GT(checkboxAt, connectAt) << what << script.toStdString();
        ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8( module.c_str() ) + QString::fromUtf8(".py"), script.toUtf8() ) );
        ASSERT_TRUE( env.registerPyPlug(id, module) != nullptr ) << what;

        // made with its inputs disconnected: its script connects the mask to the input of the group, then sets the
        // checkbox
        const NodePtr pyPlug = NatronTest::createNode(id, project);
        ASSERT_TRUE(pyPlug) << what;
        const NodeGroupPtr made = std::dynamic_pointer_cast<NodeGroup>( pyPlug->getEffectInstance() );
        const NodePtr madeGrade = made ? made->getNodeByName("GradeInGroup") : NodePtr();
        ASSERT_TRUE(madeGrade) << what;
        EXPECT_EQ( checked, maskCheckbox(madeGrade)->getValue() ) << what << ", the PyPlug";
        ASSERT_TRUE( pyPlug->connectInput(plate, 0) ) << what;
        EXPECT_EQ( checked, maskCheckbox(madeGrade)->getValue() ) << what << ", the PyPlug, its Source connected";
        expectRendered(madeGrade, source, 2.f, what + ", the PyPlug without its mask");
        if (checked) {
            ASSERT_TRUE( pyPlug->connectInput(matte, 1) ) << what;
            expectRendered(madeGrade, source, 1.f, what + ", the PyPlug");
        }
        pyPlug->destroyNode(true, false);
        groupNode->destroyNode(true, false);
    }
}
