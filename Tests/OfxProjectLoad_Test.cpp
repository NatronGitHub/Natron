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

// After a project load, when the inputs are connected and the clip preferences computed, Natron sends each OFX
// effect one kOfxActionInstanceChanged per input clip with an input node, with kOfxTypeClip and
// kOfxChangePluginEdited (#1107; openfx main, after 1.5.1, asks for it in the kOfxActionInstanceChanged doc, while its
// kOfxActionCreateInstance doc still says kOfxChangeUserEdited: see kProjectLoadChangeReason in
// Engine/OfxEffectInstance.cpp and https://github.com/AcademySoftwareFoundation/openfx/issues/294). The same after a
// PyPlug instance and a Python project (#1100). The test plug-in net.natron.test.ProjectLoad
// (Tests/OfxTestPlugin/NatronTestPluginProjectLoad.cpp) counts these actions and, like a writer, sets parameters from
// its source clip when the user connects it: the values saved in the project must be the ones it has after the
// project is loaded.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <map>
#include <string>
#include <vector>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>

#include <gtest/gtest.h>

#include <ofxCore.h>
#include <ofxImageEffect.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/Settings.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

#define kNatronTestPluginProjectLoad "net.natron.test.ProjectLoad"

NATRON_NAMESPACE_USING

namespace {
const char* const kCounters[] = {
    "ProjectLoad.created",
    "ProjectLoad.begin." kOfxChangeUserEdited, "ProjectLoad.begin." kOfxChangePluginEdited,
    "ProjectLoad.end." kOfxChangeUserEdited, "ProjectLoad.end." kOfxChangePluginEdited,
    "ProjectLoad.clip." kOfxImageEffectSimpleSourceClipName "." kOfxChangeUserEdited,
    "ProjectLoad.clip." kOfxImageEffectSimpleSourceClipName "." kOfxChangePluginEdited,
    "ProjectLoad.clip.Mask." kOfxChangeUserEdited, "ProjectLoad.clip.Mask." kOfxChangePluginEdited,
    "ProjectLoad.clip." kOfxImageEffectOutputClipName "." kOfxChangeUserEdited,
    "ProjectLoad.clip." kOfxImageEffectOutputClipName "." kOfxChangePluginEdited,
    "ProjectLoad.param." kOfxChangeUserEdited, "ProjectLoad.param." kOfxChangePluginEdited,
    "ProjectLoad.connected", "ProjectLoad.rod", "ProjectLoad.sourcePAR100", "ProjectLoad.sourceFrameRate",
    "ProjectLoad.error.outsideBracket", "ProjectLoad.error.reasonMismatch",
};

std::map<std::string, int>
readCounters()
{
    std::map<std::string, int> values;

    for (std::size_t i = 0; i < sizeof(kCounters) / sizeof(kCounters[0]); ++i) {
        values[kCounters[i]] = NatronTestPlugin::counter(kCounters[i]);
    }

    return values;
}

// the counters that changed since start
std::map<std::string, int>
countersSince(const std::map<std::string, int>& start)
{
    std::map<std::string, int> delta;
    const std::map<std::string, int> now = readCounters();

    for (std::map<std::string, int>::const_iterator it = now.begin(); it != now.end(); ++it) {
        std::map<std::string, int>::const_iterator found = start.find(it->first);
        const int d = it->second - ( found == start.end() ? 0 : found->second );
        if (d != 0) {
            delta[it->first] = d;
        }
    }

    return delta;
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

bool
pluginsAvailable()
{
    return NatronTestPlugin::requireTestPlugins({ kNatronTestPluginProjectLoad, kNatronTestPluginGenerator });
}

template <typename KNOB>
std::shared_ptr<KNOB>
knob(const NodePtr& node,
     const std::string& name)
{
    return std::dynamic_pointer_cast<KNOB>( node->getKnobByName(name) );
}

// the "Project load: ..." line of output that starts with prefix, or an empty string
std::string
loggedLine(const std::string& output,
           const std::string& prefix)
{
    const std::size_t logged = output.find(prefix);

    if (logged == std::string::npos) {
        return std::string();
    }

    return output.substr( logged, output.find('\n', logged) - logged );
}

#define kChangedLog "Project load: plug-ins changed parameter values in: "
#define kAnimatedLog "Project load: plug-ins tried to change animated parameters, which keep their animation, in: "

using NatronTest::readFile;
using NatronTest::writeFile;
} // anonymous namespace

// A project with a source connected to the plug-in, whose parameters the user changed after connecting it: after the
// load, the plug-in gets exactly one kOfxActionInstanceChanged, on the connected Source clip, with
// kOfxChangePluginEdited, in a bracket, with a working clipGetRegionOfDefinition and the clip preferences of the source
// (its pixel aspect ratio); a plug-in without connected inputs gets none; every value is the one that was saved, and
// the node keeps its age (hence its hash).
TEST(OfxProjectLoad, InstanceChangedAfterLoadKeepsSavedValues)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();

    NodePtr generator = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
    NodePtr connected = NatronTestPlugin::createNode(kNatronTestPluginProjectLoad);
    NodePtr alone = NatronTestPlugin::createNode(kNatronTestPluginProjectLoad);
    ASSERT_TRUE(generator && connected && alone);
    const int source = inputNamed(connected, kOfxImageEffectSimpleSourceClipName);
    ASSERT_GE(source, 0);

    // the user connects the source: the plug-in sets premult and frameRate from it
    std::map<std::string, int> start = readCounters();
    ASSERT_TRUE( connected->connectInput(generator, source) );
    std::map<std::string, int> delta = countersSince(start);
    EXPECT_EQ( 1, delta["ProjectLoad.clip." kOfxImageEffectSimpleSourceClipName "." kOfxChangeUserEdited] );
    EXPECT_EQ( 1, delta["ProjectLoad.rod"] );
    EXPECT_TRUE( knob<KnobBool>(connected, "premult")->getValue() );
    EXPECT_EQ( 50., knob<KnobDouble>(connected, "frameRate")->getValue() );

    // then changes them, and saves the project
    knob<KnobBool>(connected, "premult")->setValue(false);
    knob<KnobDouble>(connected, "frameRate")->setValue(12.5);
    knob<KnobString>(connected, "file")->setValue("/path/to/out_####.exr");
    knob<KnobDouble>(alone, "frameRate")->setValue(30.);
    knob<KnobDouble>(generator, "par")->setValue(2.);
    const U64 savedAge = connected->getKnobsAge();
    const double generatorFrameRate = generator->getEffectInstance()->getFrameRate();
    const std::string connectedName = connected->getScriptName();
    const std::string aloneName = alone->getScriptName();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("ProjectLoad.ntp"), &savedPath ) );
    generator.reset();
    connected.reset();
    alone.reset();

    start = readCounters();
    testing::internal::CaptureStdout();
    const bool loaded = project->loadProject( dir, QString::fromUtf8("ProjectLoad.ntp") );
    const std::string output = testing::internal::GetCapturedStdout();
    ASSERT_TRUE(loaded);
    delta = countersSince(start);
    // no value changed: not modified, nothing logged
    EXPECT_TRUE( project->isSaveUpToDate() );
    EXPECT_EQ( std::string::npos, output.find("Project load: plug-ins changed parameter values") ) << output;

    std::map<std::string, int> expected;
    expected["ProjectLoad.created"] = 2;
    expected["ProjectLoad.begin." kOfxChangePluginEdited] = 1;
    expected["ProjectLoad.end." kOfxChangePluginEdited] = 1;
    expected["ProjectLoad.clip." kOfxImageEffectSimpleSourceClipName "." kOfxChangePluginEdited] = 1;
    expected["ProjectLoad.connected"] = 1;
    expected["ProjectLoad.rod"] = 1;
    expected["ProjectLoad.sourcePAR100"] = 200;
    expected["ProjectLoad.sourceFrameRate"] = (int)( generatorFrameRate + 0.5 );
    EXPECT_EQ(expected, delta);

    connected = project->getNodeByName(connectedName);
    alone = project->getNodeByName(aloneName);
    ASSERT_TRUE(connected && alone);
    EXPECT_TRUE( bool( connected->getInput(source) ) );
    EXPECT_FALSE( knob<KnobBool>(connected, "premult")->getValue() );
    EXPECT_EQ( 12.5, knob<KnobDouble>(connected, "frameRate")->getValue() );
    EXPECT_EQ( std::string("/path/to/out_####.exr"), knob<KnobString>(connected, "file")->getValue() );
    EXPECT_FALSE( knob<KnobBool>(alone, "premult")->getValue() );
    EXPECT_EQ( 30., knob<KnobDouble>(alone, "frameRate")->getValue() );
    EXPECT_EQ( savedAge, connected->getKnobsAge() );
    connected.reset();
    alone.reset();

    // leave the shared app with an untitled empty project, before the directory is removed
    project->resetProject();
}

// Like AppendClip's "lastFrame", the plug-in sets a value derived from its source in the action, whatever the reason:
// the saved value was stale (the user, or a shorter input). After the load, the project is marked modified and the
// changed nodes are logged. The node has a new age (hence hash), and
// its clip preferences, which read that value, and those of the node downstream, are computed again. The downstream
// node was created first, but its action comes after the one of its input, and sees the new metadata; its hash
// changes. The nodes that follow the value through a link or an expression, but are not downstream, also get a new
// age.
TEST(OfxProjectLoad, ValueChangedAfterLoadRefreshesMetadataAndHash)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();

    // created downstream first, so that the order of the project is not the order of the graph
    NodePtr downstream = NatronTestPlugin::createNode(kNatronTestPluginProjectLoad);
    NodePtr follower = NatronTestPlugin::createNode(kNatronTestPluginProjectLoad);
    NodePtr exprFollower = NatronTestPlugin::createNode(kNatronTestPluginProjectLoad);
    NodePtr generator = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
    NodePtr deriving = NatronTestPlugin::createNode(kNatronTestPluginProjectLoad);
    ASSERT_TRUE(generator && deriving && downstream && follower && exprFollower);
    const int source = inputNamed(deriving, kOfxImageEffectSimpleSourceClipName);
    ASSERT_GE(source, 0);
    knob<KnobBool>(deriving, "setDerived")->setValue(true);
    ASSERT_TRUE( deriving->connectInput(generator, source) );
    ASSERT_TRUE( downstream->connectInput(deriving, source) );
    const double height = knob<KnobDouble>(deriving, "derived")->getValue();
    ASSERT_GT(height, 7.);

    // a stale value is saved; the follower's frameRate is linked to it, the exprFollower's follows it by an expression
    knob<KnobDouble>(deriving, "derived")->setValue(7.);
    ASSERT_TRUE( knob<KnobDouble>(follower, "frameRate")->slaveTo( 0, deriving->getKnobByName("derived"), 0 ) );
    knob<KnobDouble>(exprFollower, "frameRate")->setExpression(0, deriving->getScriptName() + ".derived.get()", false /*hasRetVariable*/, true /*failIfInvalid*/);
    ASSERT_EQ( 7., knob<KnobDouble>(exprFollower, "frameRate")->getValue() );
    const U64 savedAge = deriving->getKnobsAge();
    const U64 savedFollowerAge = follower->getKnobsAge();
    const U64 savedExprFollowerAge = exprFollower->getKnobsAge();
    const U64 savedDownstreamHash = downstream->getHashValue();
    const std::string derivingName = deriving->getScriptName();
    const std::string downstreamName = downstream->getScriptName();
    const std::string followerName = follower->getScriptName();
    const std::string exprFollowerName = exprFollower->getScriptName();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("ProjectLoadDerived.ntp"), &savedPath ) );
    generator.reset();
    deriving.reset();
    downstream.reset();
    follower.reset();
    exprFollower.reset();

    const std::map<std::string, int> start = readCounters();
    testing::internal::CaptureStdout();
    const bool loaded = project->loadProject( dir, QString::fromUtf8("ProjectLoadDerived.ntp") );
    const std::string output = testing::internal::GetCapturedStdout();
    ASSERT_TRUE(loaded);
    std::map<std::string, int> delta = countersSince(start);
    // the values are not the saved ones: the project is modified, and the changed nodes are logged (stdout in
    // background mode, the Script Editor in the GUI), the follower too, but not the node downstream
    EXPECT_FALSE( project->isSaveUpToDate() );
    const std::size_t logged = output.find("Project load: plug-ins changed parameter values in: ");
    ASSERT_NE(std::string::npos, logged) << output;
    const std::string line = output.substr( logged, output.find('\n', logged) - logged );
    EXPECT_NE( std::string::npos, line.find(derivingName) ) << line;
    EXPECT_NE( std::string::npos, line.find(followerName) ) << line;
    EXPECT_NE( std::string::npos, line.find(exprFollowerName) ) << line;
    EXPECT_EQ( std::string::npos, line.find(downstreamName) ) << line;
    EXPECT_NE( std::string::npos, line.find("(the project is marked modified)") ) << line;
    // a change of the project's settings keeps it modified: all invalid QDateTimes are equal, and the change made the
    // project count as saved (ProjectPrivate::markModified(), #2316)
    KnobBoolPtr lockRange = std::dynamic_pointer_cast<KnobBool>( project->getKnobByName("lockRange") );
    ASSERT_TRUE( bool(lockRange) );
    lockRange->setValue( !lockRange->getValue() );
    EXPECT_FALSE( project->isSaveUpToDate() );
    deriving = project->getNodeByName(derivingName);
    downstream = project->getNodeByName(downstreamName);
    follower = project->getNodeByName(followerName);
    ASSERT_TRUE(deriving && downstream && follower);
    EXPECT_EQ( height, knob<KnobDouble>(deriving, "derived")->getValue() );
    EXPECT_NE( savedAge, deriving->getKnobsAge() );
    EXPECT_EQ( height, deriving->getEffectInstance()->getFrameRate() );
    EXPECT_EQ( height, downstream->getEffectInstance()->getFrameRate() );
    EXPECT_NE( savedDownstreamHash, downstream->getHashValue() );
    // the actions of deriving (Source: the generator) and of downstream (Source: deriving, already refreshed)
    EXPECT_EQ( 2, delta["ProjectLoad.clip." kOfxImageEffectSimpleSourceClipName "." kOfxChangePluginEdited] );
    EXPECT_EQ( (int)( deriving->getInput(source)->getEffectInstance()->getFrameRate() + 0.5 ) + (int)(height + 0.5),
               delta["ProjectLoad.sourceFrameRate"] );
    EXPECT_EQ( height, knob<KnobDouble>(follower, "frameRate")->getValue() );
    EXPECT_NE( savedFollowerAge, follower->getKnobsAge() );
    NodePtr exprFollowerLoaded = project->getNodeByName(exprFollowerName);
    ASSERT_TRUE( bool(exprFollowerLoaded) );
    EXPECT_EQ( height, knob<KnobDouble>(exprFollowerLoaded, "frameRate")->getValue() );
    EXPECT_NE( savedExprFollowerAge, exprFollowerLoaded->getKnobsAge() );
    exprFollowerLoaded.reset();
    deriving.reset();
    downstream.reset();
    follower.reset();

    project->resetProject();
}

// A node inside a Group, connected to the GroupInput, gets the action too, with the RoD of the source outside the
// group; and so does a project loaded as an auto-save (the path of Project::loadProject() for a recovered project).
TEST(OfxProjectLoad, NodeInsideGroupAndAutoSaveLoad)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();

    NodePtr generator = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
    CreateNodeArgs groupArgs( PLUGINID_NATRON_GROUP, project );
    groupArgs.setProperty<bool>(kCreateNodeArgsPropNodeGroupDisableCreateInitialNodes, true);
    groupArgs.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    groupArgs.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    NodePtr groupNode = app->createNode(groupArgs);
    ASSERT_TRUE(generator && groupNode);
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    NodePtr inside[2];
    const char* insideIDs[2] = { PLUGINID_NATRON_INPUT, kNatronTestPluginProjectLoad };
    for (int i = 0; i < 2; ++i) {
        CreateNodeArgs args(insideIDs[i], group);
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        inside[i] = app->createNode(args);
        ASSERT_TRUE( bool(inside[i]) );
    }
    const int source = inputNamed(inside[1], kOfxImageEffectSimpleSourceClipName);
    ASSERT_GE(source, 0);
    ASSERT_TRUE( inside[1]->connectInput(inside[0], source) );
    ASSERT_TRUE( groupNode->connectInput(generator, 0) );
    knob<KnobDouble>(inside[1], "frameRate")->setValue(12.5);
    const QString dir = tmpDir.path() + QLatin1Char('/');
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("ProjectLoadGroup.ntp"), &savedPath ) );
    generator.reset();
    groupNode.reset();
    group.reset();
    inside[0].reset();
    inside[1].reset();

    for (int autoSave = 0; autoSave < 2; ++autoSave) {
        const std::map<std::string, int> start = readCounters();
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("ProjectLoadGroup.ntp"), autoSave != 0 ) );
        std::map<std::string, int> delta = countersSince(start);
        EXPECT_EQ( 1, delta["ProjectLoad.clip." kOfxImageEffectSimpleSourceClipName "." kOfxChangePluginEdited] ) << "autoSave " << autoSave;
        EXPECT_EQ( 0, delta["ProjectLoad.clip." kOfxImageEffectSimpleSourceClipName "." kOfxChangeUserEdited] ) << "autoSave " << autoSave;
        EXPECT_EQ( 1, delta["ProjectLoad.rod"] ) << "autoSave " << autoSave;
        EXPECT_EQ( 0, delta["ProjectLoad.error.outsideBracket"] + delta["ProjectLoad.error.reasonMismatch"] );
    }

    project->resetProject();
}


// Like WriteFFmpeg with its info parameters, the plug-in sets a display-only value (neither saved nor rendered) from
// its source in the action: the value is set, but the project is not modified, nothing is logged, and neither the
// node nor the node downstream gets a new age or hash (their cached images stay valid).
TEST(OfxProjectLoad, DisplayOnlyValueChangedAfterLoadKeepsProjectUnmodified)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();

    NodePtr generator = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
    NodePtr informing = NatronTestPlugin::createNode(kNatronTestPluginProjectLoad);
    NodePtr downstream = NatronTestPlugin::createNode(kNatronTestPluginProjectLoad);
    ASSERT_TRUE(generator && informing && downstream);
    const int source = inputNamed(informing, kOfxImageEffectSimpleSourceClipName);
    ASSERT_GE(source, 0);
    knob<KnobBool>(informing, "setInfo")->setValue(true);
    ASSERT_TRUE( informing->connectInput(generator, source) );
    ASSERT_TRUE( downstream->connectInput(informing, source) );
    const double width = knob<KnobDouble>(informing, "info")->getValue();
    ASSERT_GT(width, 0.);
    ASSERT_FALSE( informing->getKnobByName("info")->getIsPersistent() );
    ASSERT_FALSE( informing->getKnobByName("info")->getEvaluateOnChange() );

    const U64 savedAge = informing->getKnobsAge();
    const U64 savedHash = informing->getHashValue();
    const U64 savedDownstreamHash = downstream->getHashValue();
    const std::string informingName = informing->getScriptName();
    const std::string downstreamName = downstream->getScriptName();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("ProjectLoadInfo.ntp"), &savedPath ) );
    generator.reset();
    informing.reset();
    downstream.reset();

    testing::internal::CaptureStdout();
    const bool loaded = project->loadProject( dir, QString::fromUtf8("ProjectLoadInfo.ntp") );
    const std::string output = testing::internal::GetCapturedStdout();
    ASSERT_TRUE(loaded);
    informing = project->getNodeByName(informingName);
    downstream = project->getNodeByName(downstreamName);
    ASSERT_TRUE(informing && downstream);
    // the value is not saved: the plug-in set it again in the action
    EXPECT_EQ( width, knob<KnobDouble>(informing, "info")->getValue() );
    EXPECT_TRUE( project->isSaveUpToDate() );
    EXPECT_EQ( std::string::npos, output.find("Project load: plug-ins") ) << output;
    EXPECT_EQ( savedAge, informing->getKnobsAge() );
    EXPECT_EQ( savedHash, informing->getHashValue() );
    EXPECT_EQ( savedDownstreamHash, downstream->getHashValue() );
    informing.reset();
    downstream.reset();

    project->resetProject();
}

// The plug-in sets its saved value "derived" in the action, but the user animated it: no keyframe is set while a
// project is loading, so the animation is kept, the project is not modified, and the node is logged.
TEST(OfxProjectLoad, AnimatedValueChangedAfterLoadIsLogged)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();

    NodePtr generator = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
    NodePtr deriving = NatronTestPlugin::createNode(kNatronTestPluginProjectLoad);
    ASSERT_TRUE(generator && deriving);
    const int source = inputNamed(deriving, kOfxImageEffectSimpleSourceClipName);
    ASSERT_GE(source, 0);
    knob<KnobBool>(deriving, "setDerived")->setValue(true);
    ASSERT_TRUE( deriving->connectInput(generator, source) );
    ASSERT_GT(knob<KnobDouble>(deriving, "derived")->getValue(), 7.);
    KnobDoublePtr derived = knob<KnobDouble>(deriving, "derived");
    derived->setValue(7.); // the static value, which the plug-in sets in the action
    derived->setValueAtTime(0., 7., ViewSpec::all(), 0);
    derived->setValueAtTime(100., 7., ViewSpec::all(), 0);
    derived.reset();
    const std::string derivingName = deriving->getScriptName();
    const U64 savedAge = deriving->getKnobsAge();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("ProjectLoadAnimated.ntp"), &savedPath ) );
    generator.reset();
    deriving.reset();

    testing::internal::CaptureStdout();
    const bool loaded = project->loadProject( dir, QString::fromUtf8("ProjectLoadAnimated.ntp") );
    const std::string output = testing::internal::GetCapturedStdout();
    ASSERT_TRUE(loaded);
    deriving = project->getNodeByName(derivingName);
    ASSERT_TRUE( bool(deriving) );
    derived = knob<KnobDouble>(deriving, "derived");
    EXPECT_TRUE( derived->isAnimated(0) );
    EXPECT_EQ( 7., derived->getValueAtTime(50.) );
    EXPECT_TRUE( project->isSaveUpToDate() );
    EXPECT_EQ( std::string(), loggedLine(output, kChangedLog) ) << output;
    const std::string line = loggedLine(output, kAnimatedLog);
    EXPECT_NE( std::string::npos, line.find(derivingName) ) << output;
    EXPECT_EQ( savedAge, deriving->getKnobsAge() );
    derived.reset();
    deriving.reset();

    project->resetProject();
}

// The same with the 2D "derived2D", which the plug-in sets in one paramSetValue(): the write of several dimensions is one
// change (KnobDimensionsChange_RAII), reported after the static values are set, as each setValue() would report it, so
// the project is still not modified and the node keeps its age.
TEST(OfxProjectLoad, AnimatedValuesChangedAfterLoadAreLogged)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();

    NodePtr generator = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
    NodePtr deriving = NatronTestPlugin::createNode(kNatronTestPluginProjectLoad);
    ASSERT_TRUE(generator && deriving);
    const int source = inputNamed(deriving, kOfxImageEffectSimpleSourceClipName);
    ASSERT_GE(source, 0);
    knob<KnobBool>(deriving, "setDerived2D")->setValue(true);
    ASSERT_TRUE( deriving->connectInput(generator, source) );
    KnobDoublePtr derived = knob<KnobDouble>(deriving, "derived2D");
    ASSERT_GT(derived->getValue(0), 7.);
    ASSERT_GT(derived->getValue(1), 7.);
    derived->setValues(7., 5., ViewSpec::all(), eValueChangedReasonNatronInternalEdited); // the static values, which the plug-in sets in the action
    for (int i = 0; i < 2; ++i) {
        derived->setValueAtTime(0., 7. - 2 * i, ViewSpec::all(), i);
        derived->setValueAtTime(100., 7. - 2 * i, ViewSpec::all(), i);
    }
    derived.reset();
    const std::string derivingName = deriving->getScriptName();
    const U64 savedAge = deriving->getKnobsAge();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("ProjectLoadAnimated2D.ntp"), &savedPath ) );
    generator.reset();
    deriving.reset();

    testing::internal::CaptureStdout();
    const bool loaded = project->loadProject( dir, QString::fromUtf8("ProjectLoadAnimated2D.ntp") );
    const std::string output = testing::internal::GetCapturedStdout();
    ASSERT_TRUE(loaded);
    deriving = project->getNodeByName(derivingName);
    ASSERT_TRUE( bool(deriving) );
    derived = knob<KnobDouble>(deriving, "derived2D");
    EXPECT_TRUE( derived->isAnimated(0) );
    EXPECT_TRUE( derived->isAnimated(1) );
    EXPECT_EQ( 7., derived->getValueAtTime(50., 0) );
    EXPECT_EQ( 5., derived->getValueAtTime(50., 1) );
    EXPECT_TRUE( project->isSaveUpToDate() );
    EXPECT_EQ( std::string(), loggedLine(output, kChangedLog) ) << output;
    const std::string line = loggedLine(output, kAnimatedLog);
    EXPECT_NE( std::string::npos, line.find(derivingName) ) << output;
    EXPECT_EQ( savedAge, deriving->getKnobsAge() );
    derived.reset();
    deriving.reset();

    project->resetProject();
}

// Regression test (#2705): the plug-in sets "derived" in kOfxActionCreateInstance ("setOnCreate"), which a project load
// calls after the saved values and the saved age are restored. The value is not the saved one: the project is marked
// modified, the node is logged and gets a new age (hence a new hash: no image cached with the saved value is used). A
// node whose "derived" is animated keeps its animation (no keyframe is set while a project is loading): it is logged
// as such and keeps its age. A node that gets the value it saved changes nothing. Before, the three kept their ages,
// nothing was logged and the project was not modified.
TEST(OfxProjectLoad, ValueChangedByCreateInstanceAtLoadIsAChange)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // also when an ASSERT fails; destroyed before tmpDir
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();

    NodePtr changed = NatronTestPlugin::createNode(kNatronTestPluginProjectLoad);
    NodePtr animated = NatronTestPlugin::createNode(kNatronTestPluginProjectLoad);
    NodePtr same = NatronTestPlugin::createNode(kNatronTestPluginProjectLoad);
    ASSERT_TRUE(changed && animated && same);
    for (const NodePtr& node : { changed, animated, same }) {
        knob<KnobBool>(node, "setOnCreate")->setValue(true);
    }
    knob<KnobDouble>(changed, "derived")->setValue(7.);
    KnobDoublePtr derived = knob<KnobDouble>(animated, "derived");
    derived->setValue(7.);
    derived->setValueAtTime(0., 7., ViewSpec::all(), 0);
    derived->setValueAtTime(100., 7., ViewSpec::all(), 0);
    derived.reset();
    knob<KnobDouble>(same, "derived")->setValue(99.);
    const U64 savedAge = changed->getKnobsAge();
    const U64 savedHash = changed->getHashValue();
    const U64 savedAnimatedAge = animated->getKnobsAge();
    const U64 savedSameAge = same->getKnobsAge();
    const std::string changedName = changed->getScriptName();
    const std::string animatedName = animated->getScriptName();
    const std::string sameName = same->getScriptName();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("ProjectLoadOnCreate.ntp"), &savedPath ) );
    changed.reset();
    animated.reset();
    same.reset();

    testing::internal::CaptureStdout();
    const bool loaded = project->loadProject( dir, QString::fromUtf8("ProjectLoadOnCreate.ntp") );
    const std::string output = testing::internal::GetCapturedStdout();
    ASSERT_TRUE(loaded);
    changed = project->getNodeByName(changedName);
    animated = project->getNodeByName(animatedName);
    same = project->getNodeByName(sameName);
    ASSERT_TRUE(changed && animated && same);
    EXPECT_EQ( 99., knob<KnobDouble>(changed, "derived")->getValue() );
    EXPECT_FALSE( project->isSaveUpToDate() );
    const std::string line = loggedLine(output, kChangedLog);
    EXPECT_NE( std::string::npos, line.find(changedName) ) << output;
    EXPECT_EQ( std::string::npos, line.find(animatedName) ) << output;
    EXPECT_EQ( std::string::npos, line.find(sameName) ) << output;
    EXPECT_NE( savedAge, changed->getKnobsAge() );
    EXPECT_NE( savedHash, changed->getHashValue() );
    derived = knob<KnobDouble>(animated, "derived");
    EXPECT_TRUE( derived->isAnimated(0) );
    EXPECT_EQ( 7., derived->getValueAtTime(50.) );
    derived.reset();
    const std::string animatedLine = loggedLine(output, kAnimatedLog);
    EXPECT_NE( std::string::npos, animatedLine.find(animatedName) ) << output;
    EXPECT_EQ( std::string::npos, animatedLine.find(changedName) ) << output;
    EXPECT_EQ( savedAnimatedAge, animated->getKnobsAge() );
    EXPECT_EQ( savedSameAge, same->getKnobsAge() );
}

// Regression test (#2705): a value that the plug-in sets in the clip changed action of an input change ("derived",
// the height of Source, "setDerived") gives the node a new age. Before, the node kept its age while it changed its
// input: after the user set "derived" and the input was disconnected and connected again, the plug-in set "derived" to
// the height of Source again, and the node had the hash it had with the user's value.
TEST(OfxProjectLoad, ValueChangedByInputChangeGivesANewHash)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.add( NatronTestPlugin::createNode(kNatronTestPluginGenerator) );
    NodePtr deriving = nodes.add( NatronTestPlugin::createNode(kNatronTestPluginProjectLoad) );
    ASSERT_TRUE(generator && deriving);
    const int source = inputNamed(deriving, kOfxImageEffectSimpleSourceClipName);
    ASSERT_GE(source, 0);
    knob<KnobBool>(deriving, "setDerived")->setValue(true);
    ASSERT_TRUE( deriving->connectInput(generator, source) );
    const double height = knob<KnobDouble>(deriving, "derived")->getValue();
    ASSERT_GT(height, 7.);

    // the user's value, with Source connected
    knob<KnobDouble>(deriving, "derived")->setValue(7.);
    const U64 userHash = deriving->getHashValue();
    ASSERT_EQ( 0, deriving->disconnectInput(source) );
    EXPECT_EQ( 7., knob<KnobDouble>(deriving, "derived")->getValue() ) << "no RoD: not set";
    ASSERT_TRUE( deriving->connectInput(generator, source) );
    EXPECT_EQ( height, knob<KnobDouble>(deriving, "derived")->getValue() );
    EXPECT_NE( userHash, deriving->getHashValue() );
}

// A project whose PyPlug was updated at load is not saved by the load, which never writes the file (#2424): it is
// modified, and the user decides, also when the plug-ins changed saved values in the actions after the load. Only a
// project saved by Natron 2.5 is updated: a later one keeps its PyPlug versions (#2950, PyPlugSavedVersion_Test.cpp).
// The PyPlug makes a node that derives "derived" from its Source, through the GroupInput: the action changes it only
// when the PyPlug is connected.
TEST(OfxProjectLoad, PyPlugUpdateIsNotSaved)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const char* const pyPlugID = "net.natron.test.ProjectLoadPyPlug";
    const QString moduleName = QString::fromUtf8("NatronTestProjectLoadPyPlug");
    const std::string script = std::string("from NatronEngine import *\n"
                                           "def getPluginID():\n"
                                           "    return '") + pyPlugID + "'\n"
                               "def getLabel():\n"
                               "    return 'ProjectLoadPyPlug'\n"
                               "def getVersion():\n"
                               "    return 2\n"
                               "def getGrouping():\n"
                               "    return 'Other/Test'\n"
                               "def createInstance(app, group):\n"
                               "    inp = app.createNode('" + PLUGINID_NATRON_INPUT + "', -1, group)\n"
                               "    n = app.createNode('" kNatronTestPluginProjectLoad "', -1, group)\n"
                               "    n.getParam('setDerived').setValue(True)\n"
                               "    for i in range(n.getMaxInputCount()):\n"
                               "        if n.getInputLabel(i) == '" kOfxImageEffectSimpleSourceClipName "':\n"
                               "            n.connectInput(i, inp)\n"
                               "    out = app.createNode('" + PLUGINID_NATRON_OUTPUT + "', -1, group)\n"
                               "    out.connectInput(0, n)\n";
    ASSERT_TRUE( writeFile( dir + moduleName + QString::fromUtf8(".py"), QByteArray( script.c_str() ) ) );
    std::string err, output;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\nsys.path.insert(0, '" + tmpDir.path().toStdString() + "')\n", &err, &output) ) << err;
    Plugin* plugin = appPTR->registerPlugin( dir, QStringList() << QString::fromUtf8("Other") << QString::fromUtf8("Test"),
                                             QString::fromUtf8(pyPlugID), QString::fromUtf8("ProjectLoadPyPlug"), QString(), QStringList(),
                                             false, false, 0, false, 2, 0, false, true ); // replaces that of a previous run
    ASSERT_TRUE(plugin);
    plugin->setPythonModule(dir + moduleName);
    // NodeCollectionSerialization::restoreFromSerialization() updates the PyPlug only when the preference
    // "loadFromPyFile" is on, as its tooltip says (it was the reverse from 2.2.3 to 2.6, #1646)
    KnobBoolPtr loadFromPyFile = std::dynamic_pointer_cast<KnobBool>( appPTR->getCurrentSettings()->getKnobByName("loadFromPyFile") );
    ASSERT_TRUE( bool(loadFromPyFile) );
    const bool oldLoadFromPyFile = loadFromPyFile->getValue();
    loadFromPyFile->setValue(true);

    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    // two projects of Natron 2.5 with the PyPlug, version 1: connected to a source (the action changes "derived") or not
    for (int connected = 0; connected < 2; ++connected) {
        const QString name = QString::fromUtf8("ProjectLoadPyPlug%1.ntp").arg(connected);
        project->resetProject();
        CreateNodeArgs args( pyPlugID, project );
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        NodePtr pyPlug = app->createNode(args);
        ASSERT_TRUE( bool(pyPlug) );
        ASSERT_EQ( 1, pyPlug->getNInputs() );
        if (connected) {
            NodePtr generator = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
            ASSERT_TRUE( pyPlug->connectInput(generator, 0) );
        }
        pyPlug.reset();
        QString savedPath;
        // saved as text (binary is the default since #1056), to edit the PyPlug version below; the project keeps
        // that format, so the save after the PyPlug update at load is text too
        ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
        QByteArray contents = readFile(dir + name);
        const QByteArray version2("<PythonModuleVersion>2</PythonModuleVersion>");
        const QByteArray version1("<PythonModuleVersion>1</PythonModuleVersion>");
        ASSERT_EQ( 1, contents.count(version2) );
        contents.replace(version2, version1);
        ASSERT_TRUE( NatronTest::markSavedByNatron25(&contents) );
        ASSERT_TRUE( writeFile(dir + name, contents) );
    }
    project->resetProject();

    for (int connected = 0; connected < 2; ++connected) {
        const QString name = QString::fromUtf8("ProjectLoadPyPlug%1.ntp").arg(connected);
        testing::internal::CaptureStdout();
        const bool loaded = project->loadProject(dir, name);
        output = testing::internal::GetCapturedStdout();
        ASSERT_TRUE(loaded) << output;
        // the PyPlug was updated, and not saved: the file is unchanged (no backup either), and the project is modified
        EXPECT_NE( std::string::npos, output.find("uses the installed version 2; the project, saved by a Natron older than 2.6, has version 1.") ) << output;
        EXPECT_EQ( 1, readFile(dir + name).count("<PythonModuleVersion>1</PythonModuleVersion>") ) << "connected " << connected;
        EXPECT_FALSE( QFile::exists( dir + name + QString::fromUtf8(".~1~") ) ) << "connected " << connected;
        EXPECT_FALSE( project->isSaveUpToDate() ) << "connected " << connected;
        EXPECT_NE( std::string::npos, output.find("the project uses the updated PyPlugs") ) << output;
        // the plug-in changed "derived" only when connected
        EXPECT_EQ( connected != 0, !loggedLine(output, kChangedLog).empty() ) << output;
    }

    project->resetProject();
    loadFromPyFile->setValue(oldLoadFromPyFile);
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\nsys.path.remove('" + tmpDir.path().toStdString() + "')\n", &err, &output) ) << err;
}

// The same instanceChanged after the creation of a PyPlug instance, a toolset and a Python project (#1100,
// https://github.com/NatronGitHub/Natron/issues/1100): their scripts connect the nodes while the node tree is created,
// when Natron calls no instanceChanged (Node::onInputChanged()), so that the plug-in never heard of its connected
// input. It gets one, on Source, with kOfxChangePluginEdited, once the clip preferences are computed (the pixel aspect
// ratio of the source), in a bracket, and none later. The values that the script set are kept: the plug-in would set
// premult and frameRate from its source on kOfxChangeUserEdited. A Python project that fails gets none, then or later:
// its nodes stay, and are discarded from the queue (InputsConnectedInNodeTree_RAII). (A paste
// in the node graph goes through the same code, NodeCollection::forceComputeInputDependentDataOnAllTrees(), but needs
// the GUI.)
TEST(OfxProjectLoad, InstanceChangedAfterPyPlugToolsetAndPythonProject)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    // in group: a generator with a pixel aspect ratio of 2, connected to the Source of a plug-in named "connected",
    // whose premult and frameRate the script sets
    const std::string nodes = std::string("    gen = app.createNode('" kNatronTestPluginGenerator "', -1, group)\n"
                                          "    gen.getParam('par').setValue(2.)\n"
                                          "    n = app.createNode('" kNatronTestPluginProjectLoad "', -1, group)\n"
                                          "    n.setScriptName('connected')\n"
                                          "    n.getParam('premult').setValue(False)\n"
                                          "    n.getParam('frameRate').setValue(12.5)\n"
                                          "    for i in range(n.getMaxInputCount()):\n"
                                          "        if n.getInputLabel(i) == '" kOfxImageEffectSimpleSourceClipName "':\n"
                                          "            n.connectInput(i, gen)\n");
    std::map<std::string, int> expected;
    expected["ProjectLoad.created"] = 1;
    expected["ProjectLoad.begin." kOfxChangePluginEdited] = 1;
    expected["ProjectLoad.end." kOfxChangePluginEdited] = 1;
    expected["ProjectLoad.clip." kOfxImageEffectSimpleSourceClipName "." kOfxChangePluginEdited] = 1;
    expected["ProjectLoad.connected"] = 1;
    expected["ProjectLoad.rod"] = 1;
    expected["ProjectLoad.sourcePAR100"] = 200;
    std::map<std::string, int> createdOnly;
    createdOnly["ProjectLoad.created"] = 1;
    // the counters that changed, but the frame rate of the source (the project's)
    const auto changedSince = [](const std::map<std::string, int>& start) {
        std::map<std::string, int> delta = countersSince(start);
        delta.erase("ProjectLoad.sourceFrameRate");

        return delta;
    };
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    // the values that the script set, then no second notification at the next refresh of the project
    const auto checkKeptAndNotNotifiedAgain = [&project](const NodePtr& connected,
                                                         const char* what) {
        ASSERT_TRUE( bool(connected) ) << what;
        EXPECT_FALSE( knob<KnobBool>(connected, "premult")->getValue() ) << what;
        EXPECT_EQ( 12.5, knob<KnobDouble>(connected, "frameRate")->getValue() ) << what;
        const std::map<std::string, int> start = readCounters();
        project->forceComputeInputDependentDataOnAllTrees();
        EXPECT_EQ( (std::map<std::string, int>()), countersSince(start) ) << what;
    };

    // PyPlugs and a toolset: module NatronTestInstanceChanged<name>, plug-in net.natron.test.InstanceChanged<name>
    std::string err, output;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\nsys.path.insert(0, '" + tmpDir.path().toStdString() + "')\n", &err, &output) ) << err;
    std::vector<Plugin*> registered;
    std::vector<std::string> modules;
    // Also when an assertion fails: an empty project, the plug-ins deactivated (there is no way to unregister a
    // plug-in), their modules unloaded and the directory out of sys.path, before the directory is removed.
    struct Cleanup
    {
        ProjectPtr project;
        const std::vector<Plugin*>& plugins;
        const std::vector<std::string>& modules;
        std::string path;

        ~Cleanup()
        {
            project->resetProject();
            for (Plugin* plugin : plugins) {
                plugin->setActivated(false);
            }
            std::string script = "import sys\nif '" + path + "' in sys.path:\n    sys.path.remove('" + path + "')\n";
            for (const std::string& module : modules) {
                script += "sys.modules.pop('" + module + "', None)\n";
            }
            std::string error;
            NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, 0);
        }
    } cleanup = { project, registered, modules, tmpDir.path().toStdString() };
    const auto registerPyPlug = [&](const std::string& name,
                                    const std::string& createInstance,
                                    bool toolset) -> std::string {
        const std::string pluginID = "net.natron.test.InstanceChanged" + name;
        const QString moduleName = QString::fromUtf8( ("NatronTestInstanceChanged" + name).c_str() );
        const std::string script = std::string("from NatronEngine import *\n"
                                               "def getPluginID():\n"
                                               "    return '") + pluginID + "'\n"
                                   "def getLabel():\n"
                                   "    return 'InstanceChanged" + name + "'\n"
                                   "def getVersion():\n"
                                   "    return 1\n"
                                   "def getGrouping():\n"
                                   "    return 'Other/Test'\n"
                                   "def createInstance(app, group):\n" + createInstance;
        if ( !writeFile( dir + moduleName + QString::fromUtf8(".py"), QByteArray( script.c_str() ) ) ) {
            ADD_FAILURE() << "could not write " << moduleName.toStdString() << ".py";

            return std::string();
        }
        // The import system caches the directory listing, which a file written in the same clock tick as the previous
        // import from this directory may not be in: the toolset import below, or the PyPlug import at node creation,
        // then fails. It failed in the Windows packages (#2431).
        std::string error;
        if ( !NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import importlib\nimportlib.invalidate_caches()\n", &error, 0) ) {
            ADD_FAILURE() << "importlib.invalidate_caches(): " << error;

            return std::string();
        }
        Plugin* plugin = appPTR->registerPlugin( dir, QStringList() << QString::fromUtf8("Other") << QString::fromUtf8("Test"),
                                                 QString::fromUtf8( pluginID.c_str() ), QString::fromUtf8( ("InstanceChanged" + name).c_str() ),
                                                 QString(), QStringList(), false, false, 0, false, 1, 0, false, true ); // replaces that of a previous run
        if (!plugin) {
            ADD_FAILURE() << "could not register " << pluginID;

            return std::string();
        }
        plugin->setPythonModule(dir + moduleName);
        plugin->setToolsetScript(toolset);
        registered.push_back(plugin);
        modules.push_back( moduleName.toStdString() );
        // the PyPlug scan imports the toolsets at startup (a PyPlug is imported when its node is created)
        if ( toolset && !NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import " + moduleName.toStdString() + "\n", &error, 0) ) {
            ADD_FAILURE() << "import " << moduleName.toStdString() << ": " << error;

            return std::string();
        }

        return pluginID;
    };
    const auto createPyPlug = [&](const std::string& pluginID) {
        CreateNodeArgs args( pluginID, project );
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);

        return app->createNode(args);
    };

    // a PyPlug: the nodes are inside it, and its output is not connected
    {
        const std::string pyPlugID = registerPyPlug("PyPlug", nodes, false);
        ASSERT_FALSE( pyPlugID.empty() );
        project->resetProject();
        const std::map<std::string, int> start = readCounters();
        NodePtr pyPlug = createPyPlug(pyPlugID);
        ASSERT_TRUE( bool(pyPlug) );
        EXPECT_EQ( expected, changedSince(start) ) << "PyPlug";
        NodeGroup* group = pyPlug->isEffectGroup();
        ASSERT_TRUE(group);
        checkKeptAndNotNotifiedAgain(group->getNodeByName("connected"), "PyPlug");
    }
    // a toolset: the nodes are in the project, and nothing else refreshes them
    {
        const std::string toolsetID = registerPyPlug("Toolset", "    group = app\n" + nodes, true);
        ASSERT_FALSE( toolsetID.empty() );
        project->resetProject();
        const std::map<std::string, int> start = readCounters();
        EXPECT_FALSE( bool( createPyPlug(toolsetID) ) ); // a toolset creates no node of its own
        EXPECT_EQ( expected, changedSince(start) ) << "toolset";
        checkKeptAndNotNotifiedAgain(project->getNodeByName("connected"), "toolset");
    }
    // a PyPlug whose script fails after it connected its nodes: it is destroyed with its nodes, which the notification
    // skips (this case doesn't test the discard of the queue: the failing Python project below does)
    {
        const std::string failingID = registerPyPlug("Failing", nodes + "    raise RuntimeError('failing PyPlug')\n", false);
        ASSERT_FALSE( failingID.empty() );
        project->resetProject();
        const std::map<std::string, int> start = readCounters();
        testing::internal::CaptureStdout();
        testing::internal::CaptureStderr();
        EXPECT_FALSE( bool( createPyPlug(failingID) ) );
        testing::internal::GetCapturedStderr();
        testing::internal::GetCapturedStdout();
        project->forceComputeInputDependentDataOnAllTrees();
        EXPECT_EQ( createdOnly, changedSince(start) ) << "failing PyPlug";
    }
    project->resetProject();

    // a Python project (Project::exportToPython(): a createProject(app) function, run by runPythonProjectScript())
    const QString projectScript = dir + QString::fromUtf8("InstanceChangedProject.py");
    const std::string projectContents = "def createProject(app):\n"
                                        "    group = app\n" + nodes +
                                        "createProject(app)\n";
    ASSERT_TRUE( writeFile( projectScript, QByteArray( projectContents.c_str() ) ) );
    {
        const std::map<std::string, int> start = readCounters();
        ASSERT_TRUE( app->runPythonProjectScript(projectScript, &err) ) << err;
        EXPECT_EQ( expected, changedSince(start) ) << "Python project";
        checkKeptAndNotNotifiedAgain(project->getNodeByName("connected"), "Python project");
    }
    project->resetProject();
    // a Python project that fails after it connected its nodes: they stay, but are not told, then or later
    const QString failingScript = dir + QString::fromUtf8("InstanceChangedFailingProject.py");
    const std::string failingContents = "def createProject(app):\n"
                                        "    group = app\n" + nodes +
                                        "    raise RuntimeError('failing project')\n"
                                        "createProject(app)\n";
    ASSERT_TRUE( writeFile( failingScript, QByteArray( failingContents.c_str() ) ) );
    {
        const std::map<std::string, int> start = readCounters();
        EXPECT_FALSE( app->runPythonProjectScript(failingScript, &err) );
        project->forceComputeInputDependentDataOnAllTrees();
        EXPECT_EQ( createdOnly, changedSince(start) ) << "failing Python project";
    }
}

// A project's PyPlug whose file moved since the project was saved is found by its file name in the PyPlug search
// paths (NATRON_PLUGIN_PATH, recursively), so its version is compared and, in a project of Natron 2.5, the PyPlug
// updated (#1645): the search
// was given the saved absolute path, which can't be found, and it looked in sub-directories relative to the current
// directory.
TEST(OfxProjectLoad, MovedPyPlugIsFoundInSearchPaths)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString savedDir = dir + QString::fromUtf8("saved/");
    const QString searchDir = dir + QString::fromUtf8("search");
    const QString movedDir = searchDir + QString::fromUtf8("/sub/");
    ASSERT_TRUE( QDir().mkpath(savedDir) );
    ASSERT_TRUE( QDir().mkpath(movedDir) );
    const char* const pyPlugID = "net.natron.test.MovedPyPlug";
    const QString moduleName = QString::fromUtf8("NatronTestMovedPyPlug");
    const std::string script = std::string("from NatronEngine import *\n"
                                           "def getPluginID():\n"
                                           "    return '") + pyPlugID + "'\n"
                               "def getLabel():\n"
                               "    return 'MovedPyPlug'\n"
                               "def getVersion():\n"
                               "    return 2\n"
                               "def createInstance(app, group):\n"
                               "    inp = app.createNode('" + PLUGINID_NATRON_INPUT + "', -1, group)\n"
                               "    out = app.createNode('" + PLUGINID_NATRON_OUTPUT + "', -1, group)\n"
                               "    out.connectInput(0, inp)\n";
    ASSERT_TRUE( writeFile( savedDir + moduleName + QString::fromUtf8(".py"), QByteArray( script.c_str() ) ) );
    std::string err, output;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\nsys.path.insert(0, r'" + savedDir.toStdString() + "')\n", &err, &output) ) << err;
    Plugin* plugin = appPTR->registerPlugin( savedDir, QStringList() << QString::fromUtf8("Other") << QString::fromUtf8("Test"),
                                             QString::fromUtf8(pyPlugID), QString::fromUtf8("MovedPyPlug"), QString(), QStringList(),
                                             false, false, 0, false, 2, 0, false, true ); // replaces that of a previous run
    ASSERT_TRUE(plugin);
    plugin->setPythonModule(savedDir + moduleName);
    // NodeCollectionSerialization::restoreFromSerialization() loads the PyPlugs from their file, and updates them,
    // only when the preference "loadFromPyFile" is on, as its tooltip says (it was the reverse from 2.2.3 to 2.6, #1646)
    KnobBoolPtr loadFromPyFile = std::dynamic_pointer_cast<KnobBool>( appPTR->getCurrentSettings()->getKnobByName("loadFromPyFile") );
    ASSERT_TRUE( bool(loadFromPyFile) );
    const bool oldLoadFromPyFile = loadFromPyFile->getValue();
    loadFromPyFile->setValue(true);

    // a project of Natron 2.5 with the PyPlug, version 1
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    const QString name = QString::fromUtf8("MovedPyPlug.ntp");
    project->resetProject();
    {
        CreateNodeArgs args( pyPlugID, project );
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        ASSERT_TRUE( bool( app->createNode(args) ) );
    }
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
    QByteArray contents = readFile(dir + name);
    const QByteArray version2("<PythonModuleVersion>2</PythonModuleVersion>");
    const QByteArray version1("<PythonModuleVersion>1</PythonModuleVersion>");
    ASSERT_EQ( 1, contents.count(version2) );
    contents.replace(version2, version1);
    ASSERT_TRUE( NatronTest::markSavedByNatron25(&contents) );
    ASSERT_TRUE( writeFile(dir + name, contents) );
    project->resetProject();

    // the PyPlug moves to a sub-directory of a PyPlug search path, which is on the Python path as at startup
    ASSERT_TRUE( QFile::rename( savedDir + moduleName + QString::fromUtf8(".py"), movedDir + moduleName + QString::fromUtf8(".py") ) );
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys, importlib\n"
                                                                                "sys.path.remove(r'" + savedDir.toStdString() + "')\n"
                                                                                "sys.path.insert(0, r'" + movedDir.toStdString() + "')\n"
                                                                                "sys.modules.pop('" + moduleName.toStdString() + "', None)\n"
                                                                                "importlib.invalidate_caches()\n", &err, &output) ) << err;
    const QByteArray oldPluginPath = qgetenv(NATRON_PLUGIN_PATH_ENV_VAR);
    const bool hadPluginPath = qEnvironmentVariableIsSet(NATRON_PLUGIN_PATH_ENV_VAR);
    qputenv( NATRON_PLUGIN_PATH_ENV_VAR, searchDir.toUtf8() );

    testing::internal::CaptureStdout();
    const bool loaded = project->loadProject(dir, name);
    output = testing::internal::GetCapturedStdout();
    EXPECT_TRUE(loaded) << output;
    // the PyPlug was found and updated; the load doesn't write the file (#2424)
    EXPECT_NE( std::string::npos, output.find("uses the installed version 2; the project, saved by a Natron older than 2.6, has version 1.") ) << output;
    EXPECT_EQ( contents, readFile(dir + name) ) << output;
    EXPECT_FALSE( project->isSaveUpToDate() );

    project->resetProject();
    if (hadPluginPath) {
        qputenv(NATRON_PLUGIN_PATH_ENV_VAR, oldPluginPath);
    } else {
        qunsetenv(NATRON_PLUGIN_PATH_ENV_VAR);
    }
    loadFromPyFile->setValue(oldLoadFromPyFile);
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\nsys.path.remove(r'" + movedDir.toStdString() + "')\n"
                                                                                "sys.modules.pop('" + moduleName.toStdString() + "', None)\n", &err, &output) ) << err;
}

namespace {
QString
canonicalDir(const QString& path)
{
    return QDir( QFileInfo(path).absolutePath() ).canonicalPath();
}
} // namespace

// A project's PyPlug is the one of the Natron that loads it, found by the file name of its script, even when the
// project saved only that file name, or a path of another machine where a file of that name exists, e.g. another
// Natron's older PyPlug (#1920). The node keeps the directory of this Natron's PyPlug (for its resources and the
// PyPlug export dialog) also when it is loaded as a Group (preference "loadFromPyFile" off): a saved file name alone
// gave it an empty module name, so it lost its PyPlug, and a path of another machine gave it that directory.
TEST(OfxProjectLoad, ProjectPyPlugIsFoundByFileName)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString thisDir = dir + QString::fromUtf8("this/");
    const QString otherDir = dir + QString::fromUtf8("other/");
    ASSERT_TRUE( QDir().mkpath(thisDir) );
    ASSERT_TRUE( QDir().mkpath(otherDir) );
    const char* const pyPlugID = "net.natron.test.PyPlugByFileName";
    const QString moduleName = QString::fromUtf8("NatronTestPyPlugByFileName");
    // version is the PyPlug's version; the other Natron's copy is older
    const auto script = [&](int version) {
        return std::string("from NatronEngine import *\n"
                           "def getPluginID():\n"
                           "    return '") + pyPlugID + "'\n"
               "def getLabel():\n"
               "    return 'PyPlugByFileName'\n"
               "def getVersion():\n"
               "    return " + std::to_string(version) + "\n"
               "def createInstance(app, group):\n"
               "    inp = app.createNode('" + PLUGINID_NATRON_INPUT + "', -1, group)\n"
               "    out = app.createNode('" + PLUGINID_NATRON_OUTPUT + "', -1, group)\n"
               "    out.connectInput(0, inp)\n";
    };
    const QString scriptName = moduleName + QString::fromUtf8(".py");
    ASSERT_TRUE( writeFile( thisDir + scriptName, QByteArray( script(2).c_str() ) ) );
    ASSERT_TRUE( writeFile( otherDir + scriptName, QByteArray( script(1).c_str() ) ) );
    NatronTest::ScopedPyPlugTestEnv env(thisDir, moduleName);
    ASSERT_TRUE( env.isValid() );
    Plugin* plugin = appPTR->registerPlugin( thisDir, QStringList() << QString::fromUtf8("Other") << QString::fromUtf8("Test"),
                                             QString::fromUtf8(pyPlugID), QString::fromUtf8("PyPlugByFileName"), QString(), QStringList(),
                                             false, false, 0, false, 2, 0, false, true ); // replaces that of a previous run
    ASSERT_TRUE(plugin);
    plugin->setPythonModule(thisDir + moduleName);

    // a project with the PyPlug, saved as text; then the same project with the PyPlug saved at a path of another
    // machine, and with its file name alone
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    project->resetProject();
    {
        CreateNodeArgs args( pyPlugID, project );
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        ASSERT_TRUE( bool( app->createNode(args) ) );
    }
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("saved.ntp"), &savedPath, eProjectFileFormatText ) );
    project->resetProject();
    const QByteArray contents = readFile( dir + QString::fromUtf8("saved.ntp") );
    // the script of this Natron's PyPlug, saved by its file name (pyPlugModuleToSave())
    const QByteArray savedModule = "<PythonModule>" + scriptName.toUtf8() + "</PythonModule>";
    ASSERT_EQ( 1, contents.count(savedModule) ) << contents.constData();
    EXPECT_EQ( -1, contents.indexOf( thisDir.toUtf8() ) ) << contents.constData();
    const auto savedAt = [&savedModule, &contents](const QString & path) {
        return QByteArray(contents).replace( savedModule, "<PythonModule>" + path.toUtf8() + "</PythonModule>" );
    };
    const char* const names[] = { "otherpath.ntp", "filename.ntp" };
    ASSERT_TRUE( writeFile( dir + QString::fromUtf8(names[0]), savedAt(otherDir + scriptName) ) );
    ASSERT_TRUE( writeFile(dir + QString::fromUtf8(names[1]), contents) );

    for (const char* name : names) {
        for (int fromPyFile = 0; fromPyFile < 2; ++fromPyFile) {
            env.setLoadFromPyFile( fromPyFile != 0 );
            project->resetProject();
            testing::internal::CaptureStdout();
            const bool loaded = project->loadProject( dir, QString::fromUtf8(name) );
            const std::string output = testing::internal::GetCapturedStdout();
            EXPECT_TRUE(loaded) << name << ", loadFromPyFile " << fromPyFile << ": " << output;
            // the saved version is the version of this Natron's PyPlug: nothing to list
            EXPECT_EQ( std::string::npos, output.find("Project load: PyPlugs saved with another version") ) << name << ", loadFromPyFile " << fromPyFile << ": " << output;
            const NodesList nodes = project->getNodes();
            ASSERT_EQ( 1, (int)nodes.size() ) << name << ", loadFromPyFile " << fromPyFile;
            const QString module = QString::fromUtf8( nodes.front()->getPluginPythonModule().c_str() );
            EXPECT_EQ( canonicalDir(thisDir + scriptName).toStdString(), canonicalDir(module).toStdString() )
                << name << ", loadFromPyFile " << fromPyFile << ": module " << module.toStdString() << "\n" << output;
        }
    }

    // a PyPlug whose saved script exists but can't be imported (not on the Python path), with an ID that this Natron
    // doesn't have: the node is the Group saved in the project; it was dropped, with its children
    const QString unimportable = QString::fromUtf8("NatronTestUnimportablePyPlug");
    ASSERT_TRUE( writeFile( otherDir + unimportable + QString::fromUtf8(".py"), QByteArray( script(1).c_str() ) ) );
    ASSERT_TRUE( writeFile( dir + QString::fromUtf8("unimportable.ntp"),
                            savedAt( otherDir + unimportable + QString::fromUtf8(".py") )
                            .replace( QByteArray(pyPlugID), QByteArray("net.natron.test.UnregisteredPyPlug") ) ) );
    env.setLoadFromPyFile(true);
    project->resetProject();
    testing::internal::CaptureStdout();
    const bool loaded = project->loadProject( dir, QString::fromUtf8("unimportable.ntp") );
    const std::string output = testing::internal::GetCapturedStdout();
    EXPECT_TRUE(loaded) << output;
    EXPECT_EQ( 1, (int)project->getNodes().size() ) << output;
    project->resetProject();
}

// The afterProjectLoad callback runs once the project no longer counts as loading, as after the script of a Python
// project (#2703, https://github.com/NatronGitHub/Natron/issues/2703): the plug-in is told of a value that the
// callback sets (one kOfxActionInstanceChanged, kOfxChangeUserEdited, in a bracket), and the node of an .ntp project
// gets a new knobs age, so that no image cached for the saved value is used. It ran while the .ntp load was still
// flagged, when Natron calls no action and gives no new age (KnobHolder::endChanges()).
TEST(OfxProjectLoad, AfterProjectLoadCallbackChangesAreHandled)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const NatronTest::ProjectResetScope resetProject; // also when an ASSERT fails; destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    std::string err, output;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("def natronTestAfterLoadSetsFrameRate(app):\n"
                                                                                  "    app.getNode('natronTestEdited').getParam('frameRate').set(30.)\n",
                                                                                  &err, &output) ) << err;
    const struct ProjectFormatCase
    {
        const char* file;
        ProjectFileFormatEnum format;
    } cases[] = {
        { "AfterLoad.ntp", eProjectFileFormatText },
        { "AfterLoad.py", eProjectFileFormatPython },
    };
    for (const ProjectFormatCase& c : cases) {
        project->resetProject();
        NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginProjectLoad);
        ASSERT_TRUE( bool(node) ) << c.file;
        node->setScriptName("natronTestEdited");
        const U64 savedAge = node->getKnobsAge();
        node.reset();
        KnobStringPtr callback = std::dynamic_pointer_cast<KnobString>( project->getKnobByName("afterProjectLoad") );
        ASSERT_TRUE( bool(callback) );
        callback->setValue("natronTestAfterLoadSetsFrameRate");
        callback.reset();
        QString savedPath;
        ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8(c.file), &savedPath, c.format ) ) << c.file;
        project->resetProject();

        const std::map<std::string, int> start = readCounters();
        testing::internal::CaptureStdout();
        const bool loaded = project->loadProject( dir, QString::fromUtf8(c.file) );
        output = testing::internal::GetCapturedStdout();
        ASSERT_TRUE(loaded) << c.file << ": " << output;
        EXPECT_EQ( std::string::npos, output.find("onProjectLoaded callback") ) << c.file << ": " << output;
        std::map<std::string, int> delta = countersSince(start);
        EXPECT_EQ( 1, delta["ProjectLoad.param." kOfxChangeUserEdited] ) << c.file;
        EXPECT_EQ( 1, delta["ProjectLoad.begin." kOfxChangeUserEdited] ) << c.file;
        EXPECT_EQ( 1, delta["ProjectLoad.end." kOfxChangeUserEdited] ) << c.file;
        EXPECT_EQ( 0, delta["ProjectLoad.error.outsideBracket"] ) << c.file;
        node = project->getNodeByName("natronTestEdited");
        ASSERT_TRUE( bool(node) ) << c.file;
        EXPECT_EQ( 30., knob<KnobDouble>(node, "frameRate")->getValue() ) << c.file;
        if (c.format == eProjectFileFormatText) {
            // (a Python project makes its nodes anew: their age is not the saved one)
            EXPECT_NE( savedAge, node->getKnobsAge() ) << c.file;
        }
        node.reset();
    }
    project->resetProject();
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del natronTestAfterLoadSetsFrameRate\n", &err, &output) ) << err;
}

// The nodes of a PyPlug, which its script makes while a project loads, get the values of the script and then those of
// the project after their create instance action, and no action followed them (none while a PyPlug is created or a
// project loads), so that a plug-in that sets up its state from its values in its create instance action kept the
// state of its defaults (#2796, https://github.com/NatronGitHub/Natron/issues/2796, OFX host conformance row A1). Once
// the inputs are restored, the plug-in is now told of each parameter whose value differs from what it saw then, a
// value that the script set and the project kept included: one kOfxActionInstanceChanged each, with
// kOfxChangePluginEdited as for the clips of a loaded project (not kOfxChangeUserEdited, on which plug-ins apply the
// side effects of a user edit), in one bracket, before the clips' actions. An expression that the script set and the
// project kept, whose value is the default, is not a change, although the load clears expressions and restores them
// later. Nothing of this marks the project as modified.
TEST(OfxProjectLoad, PyPlugNodesAreToldOfLoadedValues)
{
    if ( !pluginsAvailable() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const char* const pyPlugID = "net.natron.test.LoadedOverScript";
    const std::string moduleName = "NatronTestLoadedOverScript";
    // nodes of the plug-in, tagged by "file": the project changes two values of "edited", whose Source is connected,
    // and keeps the frame rate that the script set on "kept"; "expression" keeps the expression of the script, whose
    // value is the default
    const std::string script = std::string("from NatronEngine import *\n"
                                           "def getPluginID():\n"
                                           "    return '") + pyPlugID + "'\n"
                                           "def getLabel():\n"
                                           "    return 'LoadedOverScript'\n"
                                           "def getVersion():\n"
                                           "    return 1\n"
                                           "def getGrouping():\n"
                                           "    return 'Other/Test'\n"
                                           "def createInstance(app, group):\n"
                                           "    for name in ('edited', 'kept'):\n"
                                           "        n = app.createNode('" kNatronTestPluginProjectLoad "', -1, group)\n"
                                           "        n.setScriptName(name)\n"
                                           "        n.getParam('file').setValue(name)\n"
                                           "        n.getParam('frameRate').setValue(12.5)\n"
                                           "        n.getParam('premult').setValue(False)\n"
                                           "    generator = app.createNode('" kNatronTestPluginGenerator "', -1, group)\n"
                                           "    group.getNode('edited').connectInput(0, generator)\n"
                                           "    n = app.createNode('" kNatronTestPluginProjectLoad "', -1, group)\n"
                                           "    n.setScriptName('expression')\n"
                                           "    n.getParam('file').setValue('expression')\n"
                                           "    n.getParam('frameRate').setExpression('24', False)\n"
                                           "    out = app.createNode('" + PLUGINID_NATRON_OUTPUT + "', -1, group)\n";
    ASSERT_TRUE( writeFile( dir + QString::fromUtf8( moduleName.c_str() ) + QString::fromUtf8(".py"), QByteArray( script.c_str() ) ) );
    std::string err, output;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\nsys.path.insert(0, '" + tmpDir.path().toStdString() + "')\n", &err, &output) ) << err;
    Plugin* plugin = appPTR->registerPlugin( dir, QStringList() << QString::fromUtf8("Other") << QString::fromUtf8("Test"),
                                             QString::fromUtf8(pyPlugID), QString::fromUtf8("LoadedOverScript"), QString(), QStringList(),
                                             false, false, 0, false, 1, 0, false, true ); // replaces that of a previous run
    ASSERT_TRUE(plugin);
    plugin->setPythonModule( dir + QString::fromUtf8( moduleName.c_str() ) );
    // the PyPlug is made by its script only when the preference "loadFromPyFile" is on
    KnobBoolPtr loadFromPyFile = std::dynamic_pointer_cast<KnobBool>( appPTR->getCurrentSettings()->getKnobByName("loadFromPyFile") );
    ASSERT_TRUE( bool(loadFromPyFile) );
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    // also when an assertion fails: an empty project, the preference back, the plug-in deactivated (there is no way to
    // unregister a plug-in), its module unloaded and the directory out of sys.path, before the directory is removed
    struct Cleanup
    {
        ProjectPtr project;
        Plugin* plugin;
        KnobBoolPtr loadFromPyFile;
        bool oldLoadFromPyFile;
        std::string path, module;

        ~Cleanup()
        {
            project->resetProject();
            plugin->setActivated(false);
            loadFromPyFile->setValue(oldLoadFromPyFile);
            std::string error;
            NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\nif '" + path + "' in sys.path:\n    sys.path.remove('" + path + "')\n"
                                                                             "sys.modules.pop('" + module + "', None)\n", &error, 0);
        }
    } cleanup = { project, plugin, loadFromPyFile, loadFromPyFile->getValue(), tmpDir.path().toStdString(), moduleName };
    loadFromPyFile->setValue(true);

    project->resetProject();
    CreateNodeArgs args( pyPlugID, project );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    NodePtr pyPlug = app->createNode(args);
    ASSERT_TRUE( bool(pyPlug) );
    const std::string pyPlugName = pyPlug->getScriptName();
    NodeGroup* group = pyPlug->isEffectGroup();
    ASSERT_TRUE(group);
    NodePtr edited = group->getNodeByName("edited");
    ASSERT_TRUE( bool(edited) );
    knob<KnobDouble>(edited, "frameRate")->setValue(30.);
    knob<KnobBool>(edited, "premult")->setValue(true);
    edited.reset();
    pyPlug.reset();
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("LoadedOverScript.ntp"), &savedPath, eProjectFileFormatText ) );
    project->resetProject();

    const std::map<std::string, int> start = readCounters();
    // the counters of the tags and of the order, which the other tests don't list (kCounters)
    const char* const tagged[] = {
        "ProjectLoad.param@edited", "ProjectLoad.param@edited.file", "ProjectLoad.param@edited.frameRate",
        "ProjectLoad.param@edited.premult", "ProjectLoad.begin@edited", "ProjectLoad.param@kept",
        "ProjectLoad.param@kept.file", "ProjectLoad.param@kept.frameRate", "ProjectLoad.param@kept.premult",
        "ProjectLoad.begin@kept", "ProjectLoad.param@expression", "ProjectLoad.param@expression.file",
        "ProjectLoad.param@expression.frameRate", "ProjectLoad.clip.afterParam",
    };
    std::map<std::string, int> taggedStart;
    for (const char * name : tagged) {
        taggedStart[name] = NatronTestPlugin::counter(name);
    }
    testing::internal::CaptureStdout();
    const bool loaded = project->loadProject( dir, QString::fromUtf8("LoadedOverScript.ntp") );
    output = testing::internal::GetCapturedStdout();
    ASSERT_TRUE(loaded) << output;
    std::map<std::string, int> delta = countersSince(start);
    for (const char * name : tagged) {
        delta[name] = NatronTestPlugin::counter(name) - taggedStart[name];
    }
    EXPECT_EQ( 3, delta["ProjectLoad.created"] );
    // "edited": the tag, the frame rate and premult, in one bracket, then its Source in another
    EXPECT_EQ( 3, delta["ProjectLoad.param@edited"] );
    EXPECT_EQ( 1, delta["ProjectLoad.param@edited.file"] );
    EXPECT_EQ( 1, delta["ProjectLoad.param@edited.frameRate"] );
    EXPECT_EQ( 1, delta["ProjectLoad.param@edited.premult"] );
    EXPECT_EQ( 2, delta["ProjectLoad.begin@edited"] );
    EXPECT_EQ( 1, delta["ProjectLoad.clip." kOfxImageEffectSimpleSourceClipName "." kOfxChangePluginEdited] );
    EXPECT_EQ( 1, delta["ProjectLoad.clip.afterParam"] ) << "the parameters before the clips";
    // "kept": the tag and the frame rate that the script set, not premult, which it set to its default
    EXPECT_EQ( 2, delta["ProjectLoad.param@kept"] );
    EXPECT_EQ( 1, delta["ProjectLoad.param@kept.file"] );
    EXPECT_EQ( 1, delta["ProjectLoad.param@kept.frameRate"] );
    EXPECT_EQ( 0, delta["ProjectLoad.param@kept.premult"] );
    EXPECT_EQ( 1, delta["ProjectLoad.begin@kept"] );
    // "expression": its tag only, not the expression that it kept, whose value is the default
    EXPECT_EQ( 1, delta["ProjectLoad.param@expression"] );
    EXPECT_EQ( 1, delta["ProjectLoad.param@expression.file"] );
    EXPECT_EQ( 0, delta["ProjectLoad.param@expression.frameRate"] );
    EXPECT_EQ( 6, delta["ProjectLoad.param." kOfxChangePluginEdited] );
    EXPECT_EQ( 0, delta["ProjectLoad.param." kOfxChangeUserEdited] );
    EXPECT_EQ( 0, delta["ProjectLoad.begin." kOfxChangeUserEdited] );
    EXPECT_EQ( 4, delta["ProjectLoad.begin." kOfxChangePluginEdited] );
    EXPECT_EQ( 4, delta["ProjectLoad.end." kOfxChangePluginEdited] );
    EXPECT_EQ( 0, delta["ProjectLoad.error.outsideBracket"] );
    EXPECT_EQ( 0, delta["ProjectLoad.error.reasonMismatch"] );
    EXPECT_TRUE( project->isSaveUpToDate() ) << "the load changed no saved value";
    pyPlug = project->getNodeByName(pyPlugName);
    ASSERT_TRUE( bool(pyPlug) );
    ASSERT_TRUE( pyPlug->isPyPlug() ) << "made by its script";
    group = pyPlug->isEffectGroup();
    ASSERT_TRUE(group);
    edited = group->getNodeByName("edited");
    NodePtr kept = group->getNodeByName("kept");
    ASSERT_TRUE(edited && kept);
    EXPECT_EQ( 30., knob<KnobDouble>(edited, "frameRate")->getValue() );
    EXPECT_EQ( 12.5, knob<KnobDouble>(kept, "frameRate")->getValue() );
    EXPECT_TRUE( knob<KnobBool>(edited, "premult")->getValue() ) << "kept by the clip's action (kOfxChangePluginEdited)";
    NodePtr expression = group->getNodeByName("expression");
    ASSERT_TRUE( bool(expression) );
    EXPECT_EQ( std::string("24"), knob<KnobDouble>(expression, "frameRate")->getExpression(0) );
    // told once: not again at the next refresh of the project
    const std::map<std::string, int> afterLoad = readCounters();
    project->forceComputeInputDependentDataOnAllTrees();
    EXPECT_EQ( (std::map<std::string, int>()), countersSince(afterLoad) );
}
