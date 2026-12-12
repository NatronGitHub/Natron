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

// Planes created on a node whose layer menus are its own params, to which the host can add options
// (kNatronOfxParamPropChoiceHostCanAddOptions: Natron shows a "New" entry in them), and that has no output plane menu
// (no kNatronOfxParamOutputChannels param, and no channel selector of the host, which a multi-planar effect doesn't
// get), as openfx-misc's Copy with its "To" menus (#2617). ofxNatron.h: the property "indicate[s] whether the host can
// add a new choice on its own (probably via a GUI specific to this parameter)... This property primarily targets image
// plane choices, where the host should be able to create a new plane and add it to the menu", and
// kNatronOfxExtraCreatedPlanes lists "a set of extraneous planes that were created by the user though some sort of
// interface which should be made available in output of this effect". Node::addUserComponents() creates the plane, as
// Effect.addUserPlane() and the "New" entry of a menu (Gui/KnobGuiChoice.cpp) do; the "New" entry also selects the
// plane in its menu. The test plug-in is Tests/OfxTestPlugin/NatronTestPluginHostCanAddPlanes.cpp.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QTemporaryDir>

#include <ofxNatron.h>

#include "Engine/EffectInstance.h" // PLUGINID_NATRON_DOT
#include "Engine/ImagePlaneDesc.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/PyNode.h"

#include "OfxTestPlugin.h"

#define kNatronTestPluginHostCanAddPlanes "net.natron.test.HostCanAddPlanes"

NATRON_NAMESPACE_USING

namespace {
KnobChoicePtr
choiceKnob(const NodePtr& node,
           const char* name)
{
    return std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(name) );
}

// the ID of the option that the menu shows
std::string
activeID(const KnobChoicePtr& knob)
{
    return knob->getActiveEntry().id;
}

// the counters of the planes that the tests create, which an earlier test may have set
void
resetCreatedCounters()
{
    const std::vector<std::string> planes = { "depth", "mv", "extra" };

    for (const std::string& plane : planes) {
        NatronTestPlugin::setCounter("HostCanAddPlanes.created." + plane, 0);
    }
}
} // anonymous namespace

// Effect.addUserPlane() creates the plane on a node without an output plane menu: the plug-in sees it in
// kNatronOfxExtraCreatedPlanes and lists it in its menus, and no menu is changed.
TEST(OfxHostCanAddPlanes, AddUserPlaneWithoutOutputChannels)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginHostCanAddPlanes }) ) {
        return;
    }
    resetCreatedCounters();
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginHostCanAddPlanes);
    ASSERT_TRUE( bool(node) );
    // the case of #2617: neither of the output plane menus that addUserComponents() used to require
    EXPECT_FALSE( node->getKnobByName(kNatronOfxParamOutputChannels) );
    EXPECT_FALSE( node->getChannelSelectorKnob(-1) );
    KnobChoicePtr toLayer = choiceKnob(node, "toLayer");
    KnobChoicePtr toChannel = choiceKnob(node, "toChannel");
    KnobChoicePtr fixed = choiceKnob(node, "fixed");
    ASSERT_TRUE(toLayer && toChannel && fixed);
    EXPECT_TRUE( toLayer->getHostCanAddOptions() );
    EXPECT_TRUE( toChannel->getHostCanAddOptions() );
    EXPECT_FALSE( fixed->getHostCanAddOptions() );
    EXPECT_FALSE( toLayer->hasOption_mt_safe("depth") );

    NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::Effect effect(node);
    ASSERT_TRUE( effect.addUserPlane( QString::fromUtf8("depth"), QStringList() << QString::fromUtf8("Z") ) );
    EXPECT_EQ( 1, NatronTestPlugin::counter("HostCanAddPlanes.created.depth") );
    std::list<ImagePlaneDesc> created;
    node->getUserCreatedComponents(&created);
    ASSERT_EQ( 1u, created.size() );
    EXPECT_EQ( "depth", created.front().getPlaneID() );
    EXPECT_TRUE( toLayer->hasOption_mt_safe("depth") );
    EXPECT_TRUE( toChannel->hasOption_mt_safe("depth.Z") );
    EXPECT_EQ( "Layer rgba", toLayer->getActiveEntry().label ); // the IDs are not the labels
    // no menu is the output plane menu: none is changed
    EXPECT_EQ( "rgba", activeID(toLayer) );
    EXPECT_EQ( "rgba.r", activeID(toChannel) );
    EXPECT_EQ( "rgba", activeID(fixed) );

    // a plane with the same ID is refused
    EXPECT_FALSE( effect.addUserPlane( QString::fromUtf8("depth"), QStringList() << QString::fromUtf8("Z") ) );
    node->getUserCreatedComponents(&created);
    EXPECT_EQ( 1u, created.size() );
}

// The "New" entry of a menu (Gui/KnobGuiChoice.cpp) selects the new plane in that menu: its plane option in a menu of
// planes, the option of its first channel in a menu of channels, by their IDs only (not an option whose label is the
// plane ID). A menu without the "New" entry is not changed.
TEST(OfxHostCanAddPlanes, NewSelectsThePlaneInItsMenu)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginHostCanAddPlanes }) ) {
        return;
    }
    resetCreatedCounters();
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginHostCanAddPlanes);
    ASSERT_TRUE( bool(node) );
    KnobChoicePtr toLayer = choiceKnob(node, "toLayer");
    KnobChoicePtr toChannel = choiceKnob(node, "toChannel");
    KnobChoicePtr fixed = choiceKnob(node, "fixed");
    ASSERT_TRUE(toLayer && toChannel && fixed);

    const std::vector<std::string> uv = { "U", "V" };
    ASSERT_TRUE( node->addUserComponents(ImagePlaneDesc("mv", "mv", "UV", uv), toChannel) );
    // (the option "other" has the label "mv")
    EXPECT_EQ( "mv.U", activeID(toChannel) );
    EXPECT_EQ( "rgba", activeID(toLayer) );

    const std::vector<std::string> z = { "Z" };
    ASSERT_TRUE( node->addUserComponents(ImagePlaneDesc("depth", "depth", "Z", z), toLayer) );
    EXPECT_EQ( "depth", activeID(toLayer) );
    EXPECT_EQ( "mv.U", activeID(toChannel) );

    // a menu to which the host can't add options: the plane is created, the menu stays as it is
    const std::vector<std::string> x = { "X" };
    ASSERT_TRUE( node->addUserComponents(ImagePlaneDesc("extra", "extra", "X", x), fixed) );
    EXPECT_TRUE( fixed->hasOption_mt_safe("extra") );
    EXPECT_EQ( "rgba", activeID(fixed) );
    EXPECT_EQ( "depth", activeID(toLayer) );
    EXPECT_EQ( 1, NatronTestPlugin::counter("HostCanAddPlanes.created.extra") );
}

// A node with no menu that can show a new plane gets none.
TEST(OfxHostCanAddPlanes, NoLayerMenuNoPlane)
{
    NatronTest::NodeScope nodes;
    NodePtr dot = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( bool(dot) );
    const std::vector<std::string> z = { "Z" };
    EXPECT_FALSE( dot->addUserComponents( ImagePlaneDesc("depth", "depth", "Z", z) ) );
    std::list<ImagePlaneDesc> created;
    dot->getUserCreatedComponents(&created);
    EXPECT_TRUE( created.empty() );
}

// A project keeps the planes created on the node and the menus where they are selected, in both formats (the Python
// one creates them with Effect.addUserPlane()).
TEST(OfxHostCanAddPlanes, ProjectKeepsThePlanesAndTheirMenus)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginHostCanAddPlanes }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const struct
    {
        ProjectFileFormatEnum format;
        const char* fileName;
    } formats[] = {
        { eProjectFileFormatText, "HostCanAddPlanes.ntp" },
        { eProjectFileFormatPython, "HostCanAddPlanes.py" },
    };

    for (const auto& f : formats) {
        SCOPED_TRACE(f.fileName);
        ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
        project->resetProject();
        NodePtr node = NatronTest::createNode(kNatronTestPluginHostCanAddPlanes);
        ASSERT_TRUE( bool(node) );
        const std::vector<std::string> z = { "Z" };
        const std::vector<std::string> uv = { "U", "V" };
        ASSERT_TRUE( node->addUserComponents( ImagePlaneDesc("depth", "depth", "Z", z), choiceKnob(node, "toLayer") ) );
        ASSERT_TRUE( node->addUserComponents( ImagePlaneDesc("mv", "mv", "UV", uv), choiceKnob(node, "toChannel") ) );
        const std::string name = node->getScriptName();
        node.reset();

        QString savedPath;
        ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8(f.fileName), &savedPath, f.format) );
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(f.fileName) ) );
        node = project->getNodeByName(name);
        ASSERT_TRUE( bool(node) );
        std::list<ImagePlaneDesc> created;
        node->getUserCreatedComponents(&created);
        ASSERT_EQ( 2u, created.size() );
        EXPECT_EQ( "depth", created.front().getPlaneID() );
        EXPECT_EQ( "mv", created.back().getPlaneID() );
        EXPECT_EQ( 2, created.back().getNumComponents() );
        EXPECT_EQ( "depth", activeID( choiceKnob(node, "toLayer") ) );
        EXPECT_EQ( "mv.U", activeID( choiceKnob(node, "toChannel") ) );
        EXPECT_EQ( "rgba", activeID( choiceKnob(node, "fixed") ) );
        node.reset();
    }
}
