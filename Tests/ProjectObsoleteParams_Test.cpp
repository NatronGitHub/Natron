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

// Regression test: a project saved by Natron 2.0 has parameters that the plug-ins no longer have (functional).
// Tests/data/ObsoleteParams-2.0.ntp, in the format of Natron 2.0.5, holds the parameters that loading the BayMax
// example project reported as missing in the Error Log, and the ones of the Natron-Tests projects of Natron 2.0:
// - Shuffle 2's helper strings of its multi-plane choices ("outputRChoice"...), whose values the load gives to the
//   choices, and "outputChannelsChoice", the helper of "outputChannels", now "outputLayer": the saved layer is kept;
// - LensDistortion 2's secret "k3" and "p1" saved as 0, and "p2" saved as 0.1, a value that is lost: still reported;
// - Premult's "Source_channels", the host's channel selector of its Source input, which became the plug-in's own
//   "inputPlane": the saved plane is kept;
// - WriteOIIO's output layer "outputChannelsChoice", the Color plane, which writers write today.
// Tests/data/ObsoleteParams-2.0.0.ntp, in the format of Natron 2.0.0, whose writers had no "outputComponents" yet
// and wrote the components of their output layer: WriteOIIO's "Color.RGB" layer gives the RGB components.
// Needs the Shuffle, LensDistortion and Premult plug-ins of openfx-misc and WriteOIIO of openfx-io (in
// OFX_PLUGIN_PATH); skipped otherwise.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QString>
#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/KnobTypes.h"
#include "Engine/LogEntry.h"
#include "Engine/Node.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// the parameters of the Error Log lines "Could not find a parameter named <name>" of node
std::list<std::string>
missingParams(const std::list<LogEntry>& log,
              const char* node)
{
    const QString prefix = QString::fromUtf8("Could not find a parameter named ");
    std::list<std::string> names;

    for (const LogEntry& e : log) {
        if ( (e.context == QString::fromUtf8(node)) && e.message.startsWith(prefix) ) {
            names.push_back( e.message.mid( prefix.size() ).toStdString() );
        }
    }

    return names;
}

// loads a copy of the project file name of Tests/data into the shared app; returns the Error Log of the load
std::list<LogEntry>
loadCopy(const QTemporaryDir& tmpDir,
         const char* name,
         bool* loaded)
{
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString fileName = QString::fromUtf8(name);
    std::list<LogEntry> log;

    // a copy: the project is not modified by the test
    *loaded = QFile::copy(QString::fromUtf8(NATRON_TESTS_DATA_DIR "/") + fileName, dir + fileName);
    if (!*loaded) {
        return log;
    }
    appPTR->clearErrorLog_mt_safe();
    *loaded = appPTR->getTopLevelInstance()->getProject()->loadProject(dir, fileName);
    appPTR->getErrorLog_mt_safe(&log);

    return log;
}

// leaves the shared app with an untitled empty project, as the other tests find it, before the temporary directory
// of the project is removed
void
closeProject()
{
    appPTR->getTopLevelInstance()->getProject()->resetProject();
    appPTR->clearErrorLog_mt_safe();
}

// closeProject() at the end of the scope, also when an ASSERT returns early (declared after the temporary directory,
// so that it runs first)
struct ProjectCloser
{
    ProjectCloser() = default;
    ProjectCloser(const ProjectCloser&) = delete;
    ProjectCloser& operator=(const ProjectCloser&) = delete;
    ~ProjectCloser() { closeProject(); }
};

// the active entry of the choice name of node, the saved option that it may not have yet
std::string
activeOption(const char* node,
             const char* name)
{
    NodePtr n = appPTR->getTopLevelInstance()->getProject()->getNodeByName(node);
    KnobChoicePtr choice = n ? std::dynamic_pointer_cast<KnobChoice>( n->getKnobByName(name) ) : KnobChoicePtr();

    return choice ? choice->getActiveEntry().id : std::string("(no ") + node + "." + name + ")";
}

// Shuffle2's output layer and Premult1's plane of ObsoleteParams-2.0.ntp, layers of an input that is not there
void
expectPendingLayers(const char* when)
{
    EXPECT_EQ( std::string(kNatronBackwardMotionVectorsPlaneID "." kNatronMotionComponentsLabel), activeOption("Shuffle2", "outputLayer") ) << when;
    EXPECT_EQ( std::string("RenderLayer.DiffCol"), activeOption("Premult1", "inputPlane") ) << when;
}
} // anonymous namespace

TEST(ProjectObsoleteParams, Natron20ParamsLoadWithoutErrors)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_SHUFFLE, "net.sf.openfx.LensDistortion", "net.sf.openfx.Premult", PLUGINID_OFX_WRITEOIIO }, "openfx-misc and openfx-io") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const ProjectCloser closer;
    bool loaded = false;
    const std::list<LogEntry> log = loadCopy(tmpDir, "ObsoleteParams-2.0.ntp", &loaded);

    EXPECT_TRUE(loaded);
    EXPECT_EQ( std::list<std::string>(), missingParams(log, "Shuffle1") );
    EXPECT_EQ( std::list<std::string>(), missingParams(log, "Shuffle2") );
    // p2 was not 0: its value is lost, and the load says so
    EXPECT_EQ( std::list<std::string>{ "p2" }, missingParams(log, "LensDistortion1") );
    EXPECT_EQ( std::list<std::string>(), missingParams(log, "Premult1") );
    EXPECT_EQ( std::list<std::string>(), missingParams(log, "WriteOIIO1") );

    AppInstancePtr app = appPTR->getTopLevelInstance();
    {
        NodePtr writer = app->getProject()->getNodeByName("WriteOIIO1");
        ASSERT_TRUE( bool(writer) );
        KnobChoicePtr components = std::dynamic_pointer_cast<KnobChoice>( writer->getKnobByName("outputComponents") );
        ASSERT_TRUE( bool(components) );
        // Natron 2.0.5 saved the output components on their own (here the default): the layer does not change them
        EXPECT_EQ( components->getDefaultValue(0), components->getValue() );
    }
    // the saved layers, which the menus don't have yet (the nodes have no input): used once the input has them, and
    // kept by a save, here as a .ntp (the .py: NtpPythonRoundTripTest)
    expectPendingLayers("loaded");
    {
        const QString dir = tmpDir.path() + QLatin1Char('/');
        const QString saved = QString::fromUtf8("saved.ntp");
        ASSERT_TRUE( app->getProject()->saveProject(dir, saved, 0, eProjectFileFormatText) );
        ASSERT_TRUE( app->getProject()->loadProject(dir, saved) );
        expectPendingLayers("saved as .ntp");
    }
}

// Natron 2.0 to 2.2 saved the layer of a multi-plane menu in a helper string parameter ("<menu>Choice"), with or
// without the menu itself. Tests/data/LayerHelpers-2.0.ntp, written by hand in the format of Natron 2.0.5, has a node
// of the test plug-in ChoiceRestore without input (Tests/OfxTestPlugin/NatronTestPluginChoice.cpp), with the helpers
// of:
// - keptLayers, layer z, which the menu lacks (options x, y, w) and keeps
//   (kNatronOfxParamPropChoiceKeepsMissingOption): its default (y), with z pending, as Natron 2.5 restored it (a
//   project of Natron 2.2 or older renders as in Natron 2.5: the load of such a project appends no missing option);
// - unkeptLayers, the same without the property: its default, with z pending (not an option), as before;
// - firstLayer, layer w, one of its options: w, as before;
// - keptOnDemand, layer z, saved with the menu (2, z) as Natron 2.0.5 saved both: its saved index (w), with z pending;
// - keptEmpty (no options in its describe, as the Support library's layer menus), layer z, saved with the menu at
//   another option (0, x): the menu's option x, and no z among its options (the helper's layer was appended, an
//   option that nobody selected, which a newer file can't give).
// The node has no input: the menus keep z pending when the load has finished. Once the input is connected, z is an
// option: the menus that kept it select it there, as in Natron 2.5.
TEST(ProjectObsoleteParams, Natron20LayerHelperOfAMenuThatKeepsAMissingOption)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginChoiceRestore, kNatronTestPluginGenerator }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const ProjectCloser closer;
    bool loaded = false;
    const std::list<LogEntry> log = loadCopy(tmpDir, "LayerHelpers-2.0.ntp", &loaded);

    ASSERT_TRUE(loaded);
    EXPECT_EQ( std::list<std::string>(), missingParams(log, "ChoiceRestore1") );
    AppInstancePtr app = appPTR->getTopLevelInstance();
    NodePtr node = app->getProject()->getNodeByName("ChoiceRestore1");
    ASSERT_TRUE( bool(node) );
    auto menu = [&node](const char* name) {
        return std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(name) );
    };
    const KnobChoicePtr kept = menu("keptLayers"), unkept = menu("unkeptLayers"), first = menu("firstLayer"),
                        keptEmpty = menu("keptEmpty"), keptOnDemand = menu("keptOnDemand");
    ASSERT_TRUE(kept && unkept && first && keptEmpty && keptOnDemand);
    for (const KnobChoicePtr& k : { kept, keptOnDemand }) {
        SCOPED_TRACE( k->getName() );
        ASSERT_EQ( 3, k->getNumEntries() );
        EXPECT_EQ( std::string("w"), k->getEntry(2).id );
        EXPECT_EQ( (k == kept) ? 1 : 2, k->getValue() );
        EXPECT_EQ( std::string("z"), k->getActiveEntry().id );
        EXPECT_FALSE( k->isActiveEntryPresentInEntries() );
    }
    ASSERT_EQ( 3, unkept->getNumEntries() );
    EXPECT_EQ( 1, unkept->getValue() );
    EXPECT_EQ( std::string("z"), unkept->getActiveEntry().id );
    EXPECT_FALSE( unkept->isActiveEntryPresentInEntries() );
    ASSERT_EQ( 3, first->getNumEntries() );
    EXPECT_EQ( 2, first->getValue() );
    EXPECT_EQ( std::string("w"), first->getActiveEntry().id );
    {
        std::vector<std::string> ids;
        for (const ChoiceOption& o : keptEmpty->getEntries_mt_safe()) {
            ids.push_back(o.id);
        }
        EXPECT_EQ( (std::vector<std::string> { "x", "y", "w" }), ids );
    }
    EXPECT_EQ( 0, keptEmpty->getValue() );
    EXPECT_EQ( std::string("x"), keptEmpty->getActiveEntry().id );

    // saved before the input is connected: see below
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString saved = QString::fromUtf8("saved.ntp");
    ASSERT_TRUE( app->getProject()->saveProject(dir, saved, 0, eProjectFileFormatText) );

    NodePtr generator = NatronTest::createNode(kNatronTestPluginGenerator);
    ASSERT_TRUE( bool(generator) );
    ASSERT_TRUE( node->connectInput(generator, 0) );
    for (const KnobChoicePtr& k : { kept, keptOnDemand }) {
        SCOPED_TRACE( k->getName() );
        ASSERT_EQ( 3, k->getNumEntries() );
        EXPECT_EQ( 2, k->getValue() );
        EXPECT_EQ( std::string("z"), k->getActiveEntry().id );
    }
    EXPECT_EQ( 3, keptEmpty->getNumEntries() );
    EXPECT_EQ( 0, keptEmpty->getValue() );
    EXPECT_EQ( std::string("x"), keptEmpty->getActiveEntry().id );

    // The project saved before: z, which a file of Natron 2.6 restores as Natron 2.6 does (Node::loadKnob()), where
    // the menus that keep a missing option append it. keptOnDemand, whose options were still those of its describe,
    // saved z too, not the option at its index (w), as its Python project does (NtpPythonRoundTripTest).
    ASSERT_TRUE( app->getProject()->loadProject(dir, saved) );
    node = app->getProject()->getNodeByName("ChoiceRestore1");
    ASSERT_TRUE( bool(node) );
    for (const char * name : { "keptLayers", "keptOnDemand" }) {
        SCOPED_TRACE(name);
        const KnobChoicePtr k = menu(name);
        ASSERT_TRUE( bool(k) );
        EXPECT_EQ( std::string("z"), k->getActiveEntry().id );
        EXPECT_TRUE( k->isActiveEntryPresentInEntries() );
    }
}

TEST(ProjectObsoleteParams, Natron200WriterWritesTheComponentsOfItsLayer)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_WRITEOIIO }, "openfx-io") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const ProjectCloser closer;
    bool loaded = false;
    const std::list<LogEntry> log = loadCopy(tmpDir, "ObsoleteParams-2.0.0.ntp", &loaded);

    EXPECT_TRUE(loaded);
    EXPECT_EQ( std::list<std::string>(), missingParams(log, "WriteOIIO1") );
    {
        NodePtr writer = appPTR->getTopLevelInstance()->getProject()->getNodeByName("WriteOIIO1");
        ASSERT_TRUE( bool(writer) );
        KnobChoicePtr components = std::dynamic_pointer_cast<KnobChoice>( writer->getKnobByName("outputComponents") );
        ASSERT_TRUE( bool(components) );
        EXPECT_EQ( std::string("RGB"), components->getActiveEntry().id );
    }
}
