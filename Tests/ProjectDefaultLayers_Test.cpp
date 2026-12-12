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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <exception>
#include <list>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
bool
hasLayer(const std::list<ImagePlaneDesc>& layers,
         const std::string& planeID)
{
    for (std::list<ImagePlaneDesc>::const_iterator it = layers.begin(); it != layers.end(); ++it) {
        if (it->getPlaneID() == planeID) {
            return true;
        }
    }

    return false;
}

// whether the Output Layer menu of node has the layer of ID planeID
bool
outputMenuHasLayer(const NodePtr& node,
                   const std::string& planeID)
{
    KnobChoicePtr menu = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(kOutputChannelsKnobName) );
    if (!menu) {
        ADD_FAILURE() << "no " << kOutputChannelsKnobName << " menu";

        return false;
    }

    return menu->hasOption_mt_safe(planeID);
}

// Gives the "Default Layers" parameter of the project its value back when the test ends, also when an ASSERT
// fails, so that the next tests, which share the project, see the default layers (E.19).
class DefaultLayersRestore
{
public:
    explicit DefaultLayersRestore(const KnobLayersPtr& knob)
        : _knob(knob)
        , _value( knob->getValue() )
    {
    }

    DefaultLayersRestore(const DefaultLayersRestore&) = delete;
    DefaultLayersRestore& operator=(const DefaultLayersRestore&) = delete;

    // a destructor must not throw (C.36): a failure is reported as a test failure
    ~DefaultLayersRestore()
    {
        try {
            _knob->setValue(_value);
        } catch (const std::exception& e) {
            ADD_FAILURE() << "restoring the default layers of the project: " << e.what();
        }
    }

    // the value of the parameter when the guard was created
    const std::string& value() const
    {
        return _value;
    }

private:
    KnobLayersPtr _knob;
    std::string _value;
};
} // namespace

// Project::getProjectDefaultLayers() keeps the layers that it decoded from the "Default Layers" parameter of the
// project (it is called several times per node when the layer menus of the nodes are refreshed). It must still follow
// the parameter: a layer added by Project::addProjectDefaultLayer(), then a value given to the parameter itself.
// https://github.com/NatronGitHub/Natron/pull/2213
TEST(ProjectDefaultLayers, FollowTheParameter)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();

    ASSERT_TRUE( bool(app) );
    ProjectPtr project = app->getProject();
    ASSERT_TRUE( bool(project) );
    KnobLayersPtr knob = std::dynamic_pointer_cast<KnobLayers>( project->getKnobByName("defaultLayers") );
    ASSERT_TRUE( bool(knob) );
    const DefaultLayersRestore restore(knob);
    const std::list<ImagePlaneDesc> before = project->getProjectDefaultLayers();

    EXPECT_FALSE( before.empty() );
    EXPECT_TRUE( hasLayer(before, kNatronColorPlaneID) );
    EXPECT_FALSE( hasLayer(before, "NatronTestLayer") );
    // twice the same value of the parameter: the same layers
    EXPECT_TRUE(project->getProjectDefaultLayers() == before);

    std::vector<std::string> channels;
    channels.push_back("U");
    channels.push_back("V");
    project->addProjectDefaultLayer( ImagePlaneDesc("NatronTestLayer", "NatronTestLayer", "", channels) );
    const std::list<ImagePlaneDesc> added = project->getProjectDefaultLayers();
    EXPECT_EQ( before.size() + 1, added.size() );
    ASSERT_TRUE( hasLayer(added, "NatronTestLayer") );
    EXPECT_EQ( 2, added.back().getNumComponents() );

    // the parameter set directly: one layer
    std::list<std::vector<std::string> > table;
    std::vector<std::string> row(2);
    row[0] = "NatronTestOnlyLayer";
    row[1] = "X Y Z";
    table.push_back(row);
    knob->setTable(table);
    const std::list<ImagePlaneDesc> only = project->getProjectDefaultLayers();
    ASSERT_EQ( 1u, only.size() );
    EXPECT_EQ( "NatronTestOnlyLayer", only.front().getPlaneID() );
    EXPECT_EQ( 3, only.front().getNumComponents() );

    // back to the value of before (the guard also does it if an ASSERT fails)
    knob->setValue( restore.value() );
    EXPECT_TRUE(project->getProjectDefaultLayers() == before);
}

// The layer menus of the nodes follow the "Default Layers" after a change that is not a user edit too: a layer added
// by app.addProjectLayer() (Project::addProjectDefaultLayer()), and Restore Defaults in the Project Settings panel
// (RestoreDefaultsCommand::redo()). They were rebuilt after a user edit only (#2787).
TEST(ProjectDefaultLayers, LayerMenusFollowChangesThatAreNotUserEdits)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginParams);

        return;
    }
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    KnobLayersPtr knob = std::dynamic_pointer_cast<KnobLayers>( project->getKnobByName("defaultLayers") );
    ASSERT_TRUE( bool(knob) );
    const DefaultLayersRestore restore(knob);
    NatronTest::NodeScope nodes;
    const NodePtr node = nodes.create(kNatronTestPluginParams);
    ASSERT_TRUE( bool(node) );
    ASSERT_FALSE( outputMenuHasLayer(node, "NatronTestLayer") );

    std::vector<std::string> channels;
    channels.push_back("U");
    channels.push_back("V");
    project->addProjectDefaultLayer( ImagePlaneDesc("NatronTestLayer", "NatronTestLayer", "", channels) );
    EXPECT_TRUE( outputMenuHasLayer(node, "NatronTestLayer") ) << "the layer menu after app.addProjectLayer()";

    project->resetKnobsToDefaultValues(std::list<KnobIPtr>(1, knob), -1, 0.);
    EXPECT_FALSE( outputMenuHasLayer(node, "NatronTestLayer") ) << "the layer menu after Restore Defaults";
}

// The layers are decoded once per value of the "Default Layers" parameter, not at each call: decoding at each call
// made a parameter that refreshes the metadata of a long chain of nodes slow
// (https://github.com/NatronGitHub/Natron/pull/2213). The decodes are counted, so the test can't flake on a loaded
// machine as a timing could (https://github.com/NatronGitHub/Natron/issues/2215).
TEST(ProjectDefaultLayers, DecodedOncePerValue)
{
    const int kCalls = 20;
    AppInstancePtr app = appPTR->getTopLevelInstance();

    ASSERT_TRUE( bool(app) );
    ProjectPtr project = app->getProject();
    ASSERT_TRUE( bool(project) );
    KnobLayersPtr knob = std::dynamic_pointer_cast<KnobLayers>( project->getKnobByName("defaultLayers") );
    ASSERT_TRUE( bool(knob) );
    const DefaultLayersRestore restore(knob);

    // a value that no earlier call decoded
    std::list<std::vector<std::string> > table;
    std::vector<std::string> row(2);
    row[0] = "NatronTestCountedLayer";
    row[1] = "X Y";
    table.push_back(row);
    // each phase counts from before its change, so a decode done by the change itself is counted too
    project->takeDefaultLayersDecodeCountForTesting();
    knob->setTable(table);
    for (int i = 0; i < kCalls; ++i) {
        project->getProjectDefaultLayers();
    }
    EXPECT_EQ( 1u, project->takeDefaultLayersDecodeCountForTesting() ) << kCalls << " calls with the same value";

    std::vector<std::string> channels;
    channels.push_back("U");
    channels.push_back("V");
    project->addProjectDefaultLayer( ImagePlaneDesc("NatronTestAddedLayer", "NatronTestAddedLayer", "", channels) );
    for (int i = 0; i < kCalls; ++i) {
        project->getProjectDefaultLayers();
    }
    EXPECT_EQ( 1u, project->takeDefaultLayersDecodeCountForTesting() ) << "after addProjectDefaultLayer()";

    row[0] = "NatronTestOtherLayer";
    table.back() = row;
    knob->setTable(table);
    for (int i = 0; i < kCalls; ++i) {
        project->getProjectDefaultLayers();
    }
    EXPECT_EQ( 1u, project->takeDefaultLayersDecodeCountForTesting() ) << "after setTable()";
}

// The path measured in https://github.com/NatronGitHub/Natron/pull/2213: one change of the Disable parameter of the
// first node of a chain refreshes the metadata of all the nodes downstream, which ask for the default layers
// several times each. They must be decoded at most once, whatever the length of the chain
// (https://github.com/NatronGitHub/Natron/issues/2215). Grade nodes of openfx-misc, as in the measures; the test is
// skipped without them.
TEST(ProjectDefaultLayers, DecodedOnceAlongAChain)
{
    const char* const kGrade = "net.sf.openfx.GradePlugin";

    if ( !NatronTest::requirePlugins({kGrade}, "openfx-misc") ) {
        return;
    }
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    ASSERT_TRUE( bool(project) );
    const int chainLengths[] = {10, 50};
    for (int length : chainLengths) {
        NatronTest::NodeScope nodes;
        std::vector<NodePtr> chain;
        for (int i = 0; i < length; ++i) {
            NodePtr node = nodes.create(kGrade);
            ASSERT_TRUE( bool(node) );
            if ( !chain.empty() ) {
                ASSERT_TRUE( node->connectInput(chain.back(), 0) );
            }
            chain.push_back(node);
        }
        KnobBoolPtr disabled = chain.front()->getDisabledKnob();
        ASSERT_TRUE( bool(disabled) );

        project->getProjectDefaultLayers(); // the value is decoded, if it was not yet
        project->takeDefaultLayersDecodeCountForTesting();
        disabled->setValue(true);
        EXPECT_LE( project->takeDefaultLayersDecodeCountForTesting(), 1u ) << "Disable set on a chain of " << length << " nodes";
        disabled->setValue(false);
        EXPECT_LE( project->takeDefaultLayersDecodeCountForTesting(), 1u ) << "Disable unset on a chain of " << length << " nodes";
    }
}
