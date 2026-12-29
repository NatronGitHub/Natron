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

// Regression test: the load of a node with thousands of params (a plug-in that stores a grid of points in its params,
// as openfx-misc's GridWarp) took seconds, as each knob looked at every saved knob, through the compat name filters
// (filterKnobNameCompat()) and the case variants (Node::getSavedCaseVariant()), before its own. Node::loadKnobs() now
// indexes the saved knobs once (Node::SavedKnobs). The test plug-in net.natron.test.ManyParams
// (Tests/OfxTestPlugin/NatronTestPluginManyParamsLoad.cpp) has 1000 Double2D params; every value is restored, also those
// of params saved under a name that differs by letter case only (#2935), and the load calls filterKnobNameCompat()
// a few times per saved knob, not once per pair of a knob and a saved knob. The filters themselves, and the rules
// of the case variants, are tested with the plug-ins that they are about (ProjectObsoleteParams_Test.cpp,
// OfxStrChoiceParam_Test.cpp).
// The same plug-in, edited whole (every param set in one beginChanges()/endChanges() block, as a script that moves
// every point of the grid): each instance changed action no longer copies every knob of the node to find its
// parametric ones (KnobHolder::getParametricKnobs()), and each change no longer looks for the knob among the pending
// changes by a pass over them (KnobHolder::appendValueChange()), nor goes over every knob to find the parameter
// interacts to redraw (KnobHolder::getKnobsWithCustomInteract()). The test counts the knobs copied, the pending
// changes gone over and the knobs whose interact was looked at.
// The creation of the node lays its params out in their groups and page as the plug-in describes them, in their
// order: each param is no longer looked for among those added before it, in its group's children
// (KnobGroup::addKnob()) and in the main page's list (OfxImageEffectInstance::addParamsToTheirParents()).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <iterator>
#include <list>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobSerialization.h"
#include "Engine/KnobTypes.h"
#include "Engine/LogEntry.h"
#include "Engine/Node.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

#define kNatronTestPluginManyParams "net.natron.test.ManyParams"

NATRON_NAMESPACE_USING

namespace {
const int kParamCount = 1000; // as in NatronTestPluginManyParamsLoad.cpp
const int kAnimatedCount = 10; // p0 to p9 have two keyframes
// the params saved under a name that differs by letter case only: P3 and P500
const int kCaseVariants[] = { 3, 500 };

std::string
paramName(int i)
{
    return "p" + std::to_string(i);
}

double
valueOf(int i,
        int dimension,
        double time)
{
    return dimension == 0 ? 0.5 * i + time : -i - 0.25 * time;
}

// leaves the shared app with an untitled empty project, as the other tests find it, also when an ASSERT returns early
// (declared after the temporary directory, so that it runs first)
struct ProjectCloser
{
    ProjectCloser() = default;
    ProjectCloser(const ProjectCloser&) = delete;
    ProjectCloser& operator=(const ProjectCloser&) = delete;
    ~ProjectCloser()
    {
        appPTR->getTopLevelInstance()->getProject()->resetProject();
        appPTR->clearErrorLog_mt_safe();
    }
};
} // anonymous namespace

TEST(ProjectLoadManyParams, ValuesRestoredInLinearTime)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginManyParams }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const ProjectCloser closer;
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();

    NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginManyParams);
    ASSERT_TRUE( bool(node) );
    for (int i = 0; i < kParamCount; ++i) {
        KnobDoublePtr knob = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName( paramName(i) ) );
        ASSERT_TRUE( knob && (knob->getDimension() == 2) ) << paramName(i);
        for (int d = 0; d < 2; ++d) {
            if (i < kAnimatedCount) {
                knob->setValueAtTime( 1., valueOf(i, d, 1.), ViewSpec::all(), d );
                knob->setValueAtTime( 10., valueOf(i, d, 10.), ViewSpec::all(), d );
            } else {
                knob->setValue( valueOf(i, d, 0.), ViewSpec::all(), d );
            }
        }
    }
    const std::string nodeName = node->getScriptName();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString fileName = QString::fromUtf8("ManyParams.ntp");
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, fileName, &savedPath, eProjectFileFormatText) );
    const std::size_t savedKnobs = node->getKnobs().size(); // at most
    node.reset();

    // params renamed by letter case only since the project was saved
    QByteArray contents = NatronTest::readFile(dir + fileName);
    for (int i : kCaseVariants) {
        const QByteArray saved = QByteArray("<Name>") + paramName(i).c_str() + "</Name>";
        ASSERT_EQ( 1, contents.count(saved) ) << paramName(i);
        contents.replace( saved, QByteArray("<Name>P") + std::to_string(i).c_str() + "</Name>" );
    }
    ASSERT_TRUE( NatronTest::writeFile(dir + fileName, contents) );

    appPTR->clearErrorLog_mt_safe();
    const unsigned long long callsBefore = filterKnobNameCompatCalls();
    testing::internal::CaptureStdout();
    const bool loaded = project->loadProject(dir, fileName);
    testing::internal::GetCapturedStdout();
    const unsigned long long calls = filterKnobNameCompatCalls() - callsBefore;
    ASSERT_TRUE(loaded);

    node = project->getNodeByName(nodeName);
    ASSERT_TRUE( bool(node) );
    int wrong = 0;
    for (int i = 0; i < kParamCount; ++i) {
        KnobDoublePtr knob = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName( paramName(i) ) );
        ASSERT_TRUE( bool(knob) ) << paramName(i);
        for (int d = 0; d < 2; ++d) {
            if (i < kAnimatedCount) {
                wrong += (knob->getKeyFramesCount(ViewSpec::current(), d) != 2) ||
                         ( knob->getValueAtTime(1., d) != valueOf(i, d, 1.) ) ||
                         ( knob->getValueAtTime(10., d) != valueOf(i, d, 10.) );
            } else {
                wrong += knob->isAnimated(d) || ( knob->getValue(d) != valueOf(i, d, 0.) );
            }
        }
        if (wrong) {
            ADD_FAILURE() << paramName(i) << " not restored";
            break;
        }
    }
    EXPECT_EQ(0, wrong);

    // one warning per case variant (#2964), and no missing param
    std::list<LogEntry> log;
    appPTR->getErrorLog_mt_safe(&log);
    int warnings = 0;
    for (const LogEntry& e : log) {
        EXPECT_FALSE( e.message.startsWith( QString::fromUtf8("Could not find a parameter named ") ) ) << e.message.toStdString();
        for (int i : kCaseVariants) {
            const std::string message = "Warning: parameter \"P" + std::to_string(i) + "\" loaded as \"" + paramName(i) + "\".";
            warnings += (e.message.toStdString() == message);
        }
    }
    EXPECT_EQ( (int)( sizeof(kCaseVariants) / sizeof(kCaseVariants[0]) ), warnings );

    // A few calls per saved knob: the node indexes its saved knobs before the create instance action of the plug-in,
    // after it (Node::loadKnobs()), and for the links (Node::storeKnobsLinks()). One call per pair of a knob and a
    // saved knob before it is half a million.
    EXPECT_LE( calls, 4 * savedKnobs ) << savedKnobs << " saved knobs at most";
}

TEST(ProjectLoadManyParams, SetAllValuesInLinearTime)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginManyParams }) ) {
        return;
    }
    NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginManyParams);
    ASSERT_TRUE( bool(node) );
    EffectInstancePtr effect = node->getEffectInstance();
    std::vector<KnobDoublePtr> knobs;
    for (int i = 0; i < kParamCount; ++i) {
        knobs.push_back( std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName( paramName(i) ) ) );
        ASSERT_TRUE( bool( knobs.back() ) ) << paramName(i);
    }
    const std::size_t nodeKnobs = node->getKnobs().size();

    const unsigned long long copiedBefore = KnobHolder::knobsCopied();
    const unsigned long long visitedBefore = KnobHolder::pendingChangesVisited();
    const unsigned long long interactsBefore = EffectInstance::paramInteractsChecked();
    effect->beginChanges();
    for (int i = 0; i < kParamCount; ++i) {
        knobs[i]->setValues( valueOf(i, 0, 0.), valueOf(i, 1, 0.), ViewSpec::current(), eValueChangedReasonNatronInternalEdited );
    }
    effect->endChanges();
    const unsigned long long copied = KnobHolder::knobsCopied() - copiedBefore;
    const unsigned long long visited = KnobHolder::pendingChangesVisited() - visitedBefore;
    const unsigned long long interacts = EffectInstance::paramInteractsChecked() - interactsBefore;

    int wrong = 0;
    for (int i = 0; i < kParamCount; ++i) {
        wrong += ( knobs[i]->getValue(0) != valueOf(i, 0, 0.) ) || ( knobs[i]->getValue(1) != valueOf(i, 1, 0.) );
    }
    EXPECT_EQ(0, wrong);
    // One copy of the knobs of the node per edited param is a million knobs here
    EXPECT_LE( copied, 4 * nodeKnobs ) << nodeKnobs << " knobs";
    // nor a pass over the pending changes, nor over the knobs to find their parameter interacts (it has none)
    EXPECT_LE( visited, 4 * nodeKnobs ) << nodeKnobs << " knobs";
    EXPECT_LE( interacts, 4 * nodeKnobs ) << nodeKnobs << " knobs";

    knobs.clear();
    effect.reset();
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

TEST(ProjectLoadManyParams, ParamsLaidOutInTheirGroups)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginManyParams }) ) {
        return;
    }
    NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginManyParams);
    ASSERT_TRUE( bool(node) );
    KnobPagePtr page = std::dynamic_pointer_cast<KnobPage>( node->getKnobByName("Controls") );
    ASSERT_TRUE( bool(page) );
    KnobGroupPtr groups[2];
    for (int g = 0; g < 2; ++g) {
        groups[g] = std::dynamic_pointer_cast<KnobGroup>( node->getKnobByName( "grid" + std::to_string(g) ) );
        ASSERT_TRUE( bool(groups[g]) ) << g;
        EXPECT_EQ( page, groups[g]->getParentKnob() ) << g;
    }
    // the groups are on the page once each, in their order (after the knobs that Natron adds to a generator's page)
    const KnobsVec pageChildren = page->getChildren();
    const KnobsVec::const_iterator first = std::find( pageChildren.begin(), pageChildren.end(), KnobIPtr(groups[0]) );
    ASSERT_TRUE( first != pageChildren.end() );
    ASSERT_TRUE( std::next(first) != pageChildren.end() );
    EXPECT_EQ( KnobIPtr(groups[1]), *std::next(first) );
    EXPECT_EQ( 1, std::count( pageChildren.begin(), pageChildren.end(), KnobIPtr(groups[0]) ) );
    EXPECT_EQ( 1, std::count( pageChildren.begin(), pageChildren.end(), KnobIPtr(groups[1]) ) );
    // each group has its half of the params, in their order, once
    for (int g = 0; g < 2; ++g) {
        const KnobsVec children = groups[g]->getChildren();
        ASSERT_EQ( (std::size_t)(kParamCount / 2), children.size() ) << g;
        int wrong = 0;
        for (int i = 0; i < kParamCount / 2; ++i) {
            wrong += !children[i] || ( children[i]->getName() != paramName(g * kParamCount / 2 + i) );
        }
        EXPECT_EQ(0, wrong) << g;
    }
    // adding a child again doesn't add it twice
    groups[0]->addKnob(groups[0]->getChildren()[0]);
    EXPECT_EQ( (std::size_t)(kParamCount / 2), groups[0]->getChildren().size() );

    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}
