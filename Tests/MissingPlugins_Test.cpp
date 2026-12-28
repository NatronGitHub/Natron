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

// A project whose nodes have a plug-in that is missing or unsupported on this machine (#2134, #2174): the load fails
// with the list of these nodes, unless it is told to delete them, or to keep a placeholder node for each one
// (PlaceholderNode), which keeps the node's name, connections and serialization, so that saving the project writes
// it back unchanged, and which is disabled: it passes its input through (#2800).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <map>
#include <optional>
#include <string>

#include <gtest/gtest.h>

#include <ofxImageEffect.h>

#include <QtCore/QByteArray>
#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QString>
#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Bezier.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeSerialization.h"
#include "Engine/PlaceholderNode.h"
#include "Engine/Project.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoItem.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
const char* const kMissingPluginID = "net.natron.test.NoSuchPlugin";

// contents, where the plug-in of the node scriptName (the first one of that name) is kMissingPluginID instead of
// pluginID; empty if the file doesn't have it
QByteArray
withMissingPlugin(const QByteArray& contents,
                  const std::string& scriptName,
                  const std::string& pluginID)
{
    const QByteArray nameTag = QByteArray("<Plugin_script_name>") + scriptName.c_str() + "</Plugin_script_name>";
    const QByteArray idTag = QByteArray("<Plugin_id>") + pluginID.c_str() + "</Plugin_id>";
    const int name = contents.indexOf(nameTag);
    const int id = (name < 0) ? -1 : contents.indexOf(idTag, name);

    if (id < 0) {
        return QByteArray();
    }

    return QByteArray(contents).replace( id, idTag.size(), QByteArray("<Plugin_id>") + kMissingPluginID + "</Plugin_id>" );
}

// contents, with the value of the project's lastSaveDate parameter removed: every save writes the current time,
// to the second, so two saves of the same project only match without it
QByteArray
withoutSaveDate(const QByteArray& contents)
{
    const QByteArray valueTag("<Value>");
    const int name = contents.indexOf("<Name>lastSaveDate</Name>");
    const int value = (name < 0) ? -1 : contents.indexOf(valueTag, name);
    const int end = (value < 0) ? -1 : contents.indexOf("</Value>", value);

    if (end < 0) {
        return contents;
    }
    const int begin = value + valueTag.size();

    return QByteArray(contents).remove(begin, end - begin);
}

bool
isPlaceholder(const NodePtr& node)
{
    return node && dynamic_cast<PlaceholderNode*>( node->getEffectInstance().get() );
}

// stdout and stderr of loadProject()
struct LoadResult
{
    bool loaded = false;
    std::string output;
};

LoadResult
load(const ProjectPtr& project,
     const QString& dir,
     const QString& name,
     const std::optional<MissingPluginsActionEnum>& action)
{
    LoadResult ret;

    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    ret.loaded = project->loadProject(dir, name, false, true, action);
    ret.output = testing::internal::GetCapturedStdout();
    ret.output += testing::internal::GetCapturedStderr();

    return ret;
}
} // anonymous namespace

// A -> B -> C, and Group1 with D: B and Group1.D have a plug-in that this Natron doesn't have.
// - Told to fail, or not told (the app answers: NatronRenderer's --missing-plugins option, which the Tests binary
//   doesn't have, so it fails): the load fails, the error lists both nodes with their plug-in, and the project is
//   empty.
// - Told to delete them: A, C and Group1 are loaded, C has no input, and the project lost something.
// - Told to keep placeholders: B and D are placeholders with their names and connections, the project lost
//   nothing, and saving it writes the same file.
TEST(MissingPlugins, LoadFailsOrDeletesOrKeepsPlaceholders)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    NatronTest::ProjectResetScope resetProject; // removes the nodes, also when an ASSERT fails

    {
        NodePtr a = NatronTest::createNode(PLUGINID_NATRON_DOT);
        NodePtr b = NatronTest::createNode(PLUGINID_NATRON_DOT);
        NodePtr c = NatronTest::createNode(PLUGINID_NATRON_DOT);
        NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, NatronTest::GroupInitialNodes::eNone);
        ASSERT_TRUE(a && b && c && groupNode);
        NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
        ASSERT_TRUE( bool(group) );
        NodePtr d = NatronTest::createNode(PLUGINID_NATRON_DOT, group, NatronTest::GroupInitialNodes::eNone);
        ASSERT_TRUE( bool(d) );
        a->setScriptName("A");
        b->setScriptName("B");
        c->setScriptName("C");
        groupNode->setScriptName("Group1");
        d->setScriptName("D");
        ASSERT_TRUE( b->connectInput(a, 0) );
        ASSERT_TRUE( c->connectInput(b, 0) );
    }
    QString savedPath;
    const QString name = QString::fromUtf8("missing.ntp");
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
    QByteArray contents = withMissingPlugin(NatronTest::readFile(dir + name), "B", PLUGINID_NATRON_DOT);
    contents = withMissingPlugin(contents, "D", PLUGINID_NATRON_DOT);
    ASSERT_FALSE( contents.isEmpty() );
    ASSERT_TRUE( NatronTest::writeFile(dir + name, contents) );
    project->resetProject();

    // fails, also when the app is asked
    for (int asked = 0; asked < 2; ++asked) {
        const LoadResult result = load( project, dir, name, asked ? std::nullopt : std::optional<MissingPluginsActionEnum>(eMissingPluginsActionFail) );
        EXPECT_FALSE(result.loaded) << result.output;
        EXPECT_NE( std::string::npos, result.output.find(std::string("B: the plug-in ") + kMissingPluginID + " version 1.0 is not installed") ) << result.output;
        EXPECT_NE( std::string::npos, result.output.find(std::string("Group1.D: the plug-in ") + kMissingPluginID) ) << result.output;
        EXPECT_NE( std::string::npos, result.output.find("--missing-plugins") ) << result.output;
        EXPECT_TRUE( project->getNodes().empty() ) << "asked " << asked;
        EXPECT_TRUE( project->fileLoadedWithErrors() );
    }

    // deleted
    {
        const LoadResult result = load(project, dir, name, eMissingPluginsActionDelete);
        ASSERT_TRUE(result.loaded) << result.output;
        EXPECT_TRUE( project->fileLoadedWithErrors() );
        NodePtr a = project->getNodeByName("A");
        NodePtr c = project->getNodeByName("C");
        ASSERT_TRUE(a && c);
        EXPECT_FALSE( project->getNodeByName("B") );
        EXPECT_FALSE( c->getInput(0) );
        NodePtr groupNode = project->getNodeByName("Group1");
        ASSERT_TRUE( bool(groupNode) );
        EXPECT_FALSE( project->getNodeByFullySpecifiedName("Group1.D") );
        project->resetProject();
    }

    // placeholders
    {
        const LoadResult result = load(project, dir, name, eMissingPluginsActionPlaceholder);
        ASSERT_TRUE(result.loaded) << result.output;
        EXPECT_FALSE( project->fileLoadedWithErrors() ) << result.output;
        NodePtr a = project->getNodeByName("A");
        NodePtr b = project->getNodeByName("B");
        NodePtr c = project->getNodeByName("C");
        NodePtr d = project->getNodeByFullySpecifiedName("Group1.D");
        ASSERT_TRUE(a && b && c && d);
        EXPECT_FALSE( isPlaceholder(a) );
        ASSERT_TRUE( isPlaceholder(b) );
        ASSERT_TRUE( isPlaceholder(d) );
        EXPECT_EQ( std::string(kMissingPluginID), dynamic_cast<PlaceholderNode*>( b->getEffectInstance().get() )->getMissingPluginID() );
        ASSERT_EQ( 1, b->getNInputs() );
        EXPECT_EQ( a, b->getInput(0) );
        EXPECT_EQ( b, c->getInput(0) );
        EXPECT_EQ( 0, d->getNInputs() ); // its input was not connected

        // saved unchanged
        ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
        const QByteArray saved = withoutSaveDate( NatronTest::readFile(dir + name) );
        const QByteArray expected = withoutSaveDate(contents);
        EXPECT_EQ( expected.size(), saved.size() );
        EXPECT_TRUE( saved == expected ) << saved.constData();

        // a Python project can't keep it
        EXPECT_FALSE( project->saveProject( dir, QString::fromUtf8("missing.py"), &savedPath, eProjectFileFormatPython ) );
        project->resetProject();
    }
}

// A placeholder saves the cache ID that its node holds, as the other nodes do, not the one of the file (#2173): in a
// file whose cache IDs lack the prefix of the project (as Natron 2.5 saves them), every node, the placeholder included,
// gets a cache ID with the prefix, and saving the project writes it. The placeholder used to write the file's cache
// ID, so that a project with placeholders saved a different file than the same project with its plug-ins.
TEST(MissingPlugins, PlaceholderSavesItsCacheID)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    NatronTest::ProjectResetScope resetProject;
    const QByteArray cacheIDTag("<CacheID>");
    QByteArray unprefixedB; // the cache ID of B in the file, without the prefix

    {
        NodePtr a = NatronTest::createNode(PLUGINID_NATRON_DOT);
        NodePtr b = NatronTest::createNode(PLUGINID_NATRON_DOT);
        ASSERT_TRUE(a && b);
        a->setScriptName("A");
        b->setScriptName("B");
        ASSERT_TRUE( b->connectInput(a, 0) );
        // the cache ID that the node got when it was made (such as Dot2), which a rename keeps
        const std::string prefix = project->getCacheIDPrefix();
        const std::string cacheIDB = b->getCacheID();
        ASSERT_EQ( 0, cacheIDB.compare(0, prefix.size(), prefix) ) << cacheIDB;
        unprefixedB = cacheIDTag + cacheIDB.substr( prefix.size() ).c_str() + "</CacheID>";
    }
    QString savedPath;
    const QString name = QString::fromUtf8("cacheid.ntp");
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
    QByteArray contents = withMissingPlugin(NatronTest::readFile(dir + name), "B", PLUGINID_NATRON_DOT);
    contents.replace( cacheIDTag + project->getCacheIDPrefix().c_str(), cacheIDTag );
    ASSERT_TRUE( contents.contains(unprefixedB) ) << contents.constData();
    ASSERT_TRUE( NatronTest::writeFile(dir + name, contents) );
    project->resetProject();

    const LoadResult result = load(project, dir, name, eMissingPluginsActionPlaceholder);
    ASSERT_TRUE(result.loaded) << result.output;
    NodePtr a = project->getNodeByName("A");
    NodePtr b = project->getNodeByName("B");
    ASSERT_TRUE(a && b);
    ASSERT_TRUE( isPlaceholder(b) );
    const std::string prefix = project->getCacheIDPrefix();
    EXPECT_EQ( prefix + "A", a->getCacheID() );
    EXPECT_EQ( prefix + "B", b->getCacheID() );

    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
    const QByteArray saved = NatronTest::readFile(dir + name);
    for (const NodePtr& node : { a, b }) {
        EXPECT_TRUE( saved.contains( cacheIDTag + node->getCacheID().c_str() + "</CacheID>" ) )
                << node->getScriptName() << "\n" << saved.constData();
    }
    EXPECT_FALSE( saved.contains(unprefixedB) ) << saved.constData();
    project->resetProject();
}

// A placeholder is disabled from the load on, with an error message that names its plug-in, before any render: it
// passes its input through, as a disabled node does, so that what is downstream renders; one with no input renders
// nothing. Its Disable parameter is not changed (saving the project writes the node as it was). It failed to render,
// with its message set by the failed render only, and so did what is downstream of it (#2800).
TEST(MissingPlugins, PlaceholderIsDisabledAndPassesItsInputThrough)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    NatronTest::ProjectResetScope resetProject;

    {
        NodePtr generator = NatronTest::createNode(kNatronTestPluginGenerator);
        NodePtr missing = NatronTest::createNode(PLUGINID_NATRON_DOT);
        NodePtr downstream = NatronTest::createNode(PLUGINID_NATRON_DOT);
        NodePtr alone = NatronTest::createNode(PLUGINID_NATRON_DOT);
        ASSERT_TRUE(generator && missing && downstream && alone);
        generator->setScriptName("Generator");
        missing->setScriptName("Missing");
        downstream->setScriptName("Downstream");
        alone->setScriptName("Alone");
        ASSERT_TRUE( missing->connectInput(generator, 0) );
        ASSERT_TRUE( downstream->connectInput(missing, 0) );
    }
    QString savedPath;
    const QString name = QString::fromUtf8("render.ntp");
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
    QByteArray contents = withMissingPlugin(NatronTest::readFile(dir + name), "Missing", PLUGINID_NATRON_DOT);
    contents = withMissingPlugin(contents, "Alone", PLUGINID_NATRON_DOT);
    ASSERT_FALSE( contents.isEmpty() );
    ASSERT_TRUE( NatronTest::writeFile(dir + name, contents) );
    project->resetProject();

    const LoadResult result = load(project, dir, name, eMissingPluginsActionPlaceholder);
    ASSERT_TRUE(result.loaded) << result.output;
    NodePtr generator = project->getNodeByName("Generator");
    NodePtr missing = project->getNodeByName("Missing");
    NodePtr downstream = project->getNodeByName("Downstream");
    NodePtr alone = project->getNodeByName("Alone");
    ASSERT_TRUE(generator && missing && downstream && alone);
    ASSERT_TRUE( isPlaceholder(missing) && isPlaceholder(alone) );

    // from the load on, before any render
    for (const NodePtr& node : { missing, alone }) {
        EXPECT_TRUE( node->isNodeDisabled() ) << node->getScriptName();
        const KnobBoolPtr disable = node->getDisabledKnob();
        EXPECT_TRUE( disable && !disable->getValue() ) << node->getScriptName() << ": its Disable parameter is not changed";
        QString message;
        int type = 0;
        node->getPersistentMessage(&message, &type, false);
        EXPECT_EQ( (int)eMessageTypeError, type ) << node->getScriptName();
        EXPECT_TRUE( message.startsWith( QString::fromUtf8("This node is a placeholder: the plug-in ") ) ) << message.toStdString();
        EXPECT_TRUE( message.contains( QString::fromUtf8(kMissingPluginID) ) ) << message.toStdString();
        EXPECT_TRUE( message.contains( QString::fromUtf8("It is disabled, and passes its input through.") ) ) << message.toStdString();
    }
    EXPECT_FALSE( generator->isNodeDisabled() );
    EXPECT_FALSE( downstream->isNodeDisabled() );

    // the input of the placeholder, through it and downstream of it: the Generator's 0.5
    for (const NodePtr& node : { generator, missing, downstream }) {
        testing::internal::CaptureStdout();
        const ImagePtr image = NatronTestPlugin::renderFrame(node, 1.);
        const std::string output = testing::internal::GetCapturedStdout();
        ASSERT_TRUE( bool(image) ) << node->getScriptName() << ": " << output;
        EXPECT_EQ( std::string::npos, output.find("Persistent message") ) << node->getScriptName() << ": " << output;
        const RectI bounds = image->getBounds();
        ASSERT_FALSE( bounds.isNull() ) << node->getScriptName();
        Image::ReadAccess access = image->getReadRights();
        const float* pixel = reinterpret_cast<const float*>( access.pixelAt(bounds.x1, bounds.y1) );
        ASSERT_TRUE(pixel) << node->getScriptName();
        EXPECT_FLOAT_EQ( 0.5f, pixel[0] ) << node->getScriptName();
    }
    // no input: nothing, and no failure
    testing::internal::CaptureStdout();
    EXPECT_FALSE( bool( NatronTestPlugin::renderFrame(alone, 1.) ) );
    const std::string output = testing::internal::GetCapturedStdout();
    EXPECT_EQ( std::string::npos, output.find("Persistent message") ) << output;
    project->resetProject();
}

// A placeholder passes through the input that a disabled node passes (Node::getPreferredInput()), never a mask: its
// inputs are the saved ones, in the order of their labels, and those labelled "Mask" or "...Mask" are its masks. Of a
// masked filter with its Source and its Mask connected, it passes the Source; with only its Mask connected, it outputs
// nothing (it used to pass the mask through).
TEST(MissingPlugins, PlaceholderPassesItsSourceAndNeverItsMask)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, "net.natron.test.MaskIdentity" }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    NatronTest::ProjectResetScope resetProject;
    const auto inputNamed = [](const NodePtr& node, const std::string& label) {
        for (int i = 0; i < node->getNInputs(); ++i) {
            if (node->getInputLabel(i) == label) {
                return i;
            }
        }

        return -1;
    };
    {
        NodePtr generator = NatronTest::createNode(kNatronTestPluginGenerator);
        NodePtr masked = NatronTest::createNode("net.natron.test.MaskIdentity");
        NodePtr maskOnly = NatronTest::createNode("net.natron.test.MaskIdentity");
        ASSERT_TRUE(generator && masked && maskOnly);
        generator->setScriptName("Generator");
        masked->setScriptName("Masked");
        maskOnly->setScriptName("MaskOnly");
        const int source = inputNamed(masked, kOfxImageEffectSimpleSourceClipName);
        const int mask = inputNamed(masked, "Mask");
        ASSERT_TRUE(source >= 0 && mask >= 0);
        ASSERT_TRUE( masked->connectInput(generator, source) );
        ASSERT_TRUE( masked->connectInput(generator, mask) );
        ASSERT_TRUE( maskOnly->connectInput(generator, mask) );
    }
    QString savedPath;
    const QString name = QString::fromUtf8("masks.ntp");
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
    QByteArray contents = withMissingPlugin(NatronTest::readFile(dir + name), "Masked", "net.natron.test.MaskIdentity");
    contents = withMissingPlugin(contents, "MaskOnly", "net.natron.test.MaskIdentity");
    ASSERT_FALSE( contents.isEmpty() );
    ASSERT_TRUE( NatronTest::writeFile(dir + name, contents) );
    project->resetProject();

    const LoadResult result = load(project, dir, name, eMissingPluginsActionPlaceholder);
    ASSERT_TRUE(result.loaded) << result.output;
    NodePtr masked = project->getNodeByName("Masked");
    NodePtr maskOnly = project->getNodeByName("MaskOnly");
    ASSERT_TRUE( isPlaceholder(masked) && isPlaceholder(maskOnly) );
    ASSERT_EQ( 2, masked->getNInputs() ) << "its Source and its Mask";
    ASSERT_EQ( 1, maskOnly->getNInputs() ) << "its Mask";
    const int mask = inputNamed(masked, "Mask");
    const int source = inputNamed(masked, kOfxImageEffectSimpleSourceClipName);
    ASSERT_TRUE(source >= 0 && mask >= 0);
    EXPECT_TRUE( masked->getEffectInstance()->isInputMask(mask) );
    EXPECT_FALSE( masked->getEffectInstance()->isInputMask(source) );
    EXPECT_EQ( source, masked->getPreferredInput() );
    EXPECT_EQ( -1, maskOnly->getPreferredInput() ) << "never the mask";

    testing::internal::CaptureStdout();
    const ImagePtr image = NatronTestPlugin::renderFrame(masked, 1.);
    EXPECT_FALSE( bool( NatronTestPlugin::renderFrame(maskOnly, 1.) ) ) << "nothing, rather than the mask";
    const std::string output = testing::internal::GetCapturedStdout();
    ASSERT_TRUE( bool(image) ) << output;
    EXPECT_EQ( std::string::npos, output.find("Persistent message") ) << output;
    const RectI bounds = image->getBounds();
    ASSERT_FALSE( bounds.isNull() );
    Image::ReadAccess access = image->getReadRights();
    const float* pixel = reinterpret_cast<const float*>( access.pixelAt(bounds.x1, bounds.y1) );
    ASSERT_TRUE(pixel);
    EXPECT_FLOAT_EQ( 0.5f, pixel[0] ) << "the Source";
    project->resetProject();
}

// A placeholder for a node of an OFX plug-in with parameters (#2174 review): an animated parameter, one with an
// expression that reads another node, a string, a user parameter, one linked to another node. Another node links to
// two of its parameters, one of them never changed (so the project file doesn't have it), and reads another one in
// an expression: the placeholder has a knob for each saved parameter, with its values, and one for the link to the
// unsaved one, so that the links and the expressions are restored (a link to a missing knob failed the load), and
// saving writes the same file. After the node that the placeholder links to and reads is renamed, the save has its new
// name, and loading it again restores the placeholder's link (it used to write the links of the file, not the live
// ones). A parameter of the placeholder that is an alias of another node's, unaliased, is saved without the alias.
// The user parameter's page is saved as loaded, with no knob of its own (the save asserted that it had one, in
// builds with assertions).
TEST(MissingPlugins, PlaceholderKeepsParametersLinksAndExpressions)
{
    if ( !NatronTestPlugin::requireTestPlugins({ "net.natron.test.ProjectLoad" }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    NatronTest::ProjectResetScope resetProject;

    {
        NodePtr missing = NatronTest::createNode("net.natron.test.ProjectLoad");
        NodePtr reader = NatronTest::createNode("net.natron.test.ProjectLoad");
        NodePtr other = NatronTest::createNode("net.natron.test.ProjectLoad");
        ASSERT_TRUE(missing && reader && other);
        missing->setScriptName("Missing");
        reader->setScriptName("Reader");
        other->setScriptName("Other");
        const std::string a = app->getAppIDString();
        const std::string script =
            "m = " + a + ".Missing\n"
            "r = " + a + ".Reader\n"
            "o = " + a + ".Other\n"
            "m.getParam('frameRate').setValueAtTime(10., 1)\n"
            "m.getParam('frameRate').setValueAtTime(20., 5)\n"
            "m.getParam('derived').setExpression('Other.frameRate.get() + frame', False)\n"
            // a link of the missing node to another node, and an alias
            "m.getParam('premult').slaveTo(o.getParam('premult'), 0, 0)\n"
            "o.getParam('file').setAsAlias(m.getParam('file'))\n"
            "m.getParam('file').set('/path/to/file_####.exr')\n"
            "u = m.createDoubleParam('myUser', 'My user')\n"
            "u.set(3.5)\n"
            "m.refreshUserParamsGUI()\n"
            // a link to a parameter of the plug-in, an expression that reads another one
            "r.getParam('derived').slaveTo(m.getParam('frameRate'), 0, 0)\n"
            "r.getParam('frameRate').setExpression('" + std::string("Missing") + ".myUser.get() * 2', False)\n"
            // a link to a parameter that was never changed
            "r.getParam('premult').slaveTo(m.getParam('setDerived'), 0, 0)\n";
        std::string error, output;
        ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output) ) << error << output;
    }
    QString savedPath;
    const QString name = QString::fromUtf8("params.ntp");
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
    const QByteArray contents = withMissingPlugin(NatronTest::readFile(dir + name), "Missing", "net.natron.test.ProjectLoad");
    ASSERT_FALSE( contents.isEmpty() );
    ASSERT_TRUE( NatronTest::writeFile(dir + name, contents) );
    project->resetProject();

    const LoadResult result = load(project, dir, name, eMissingPluginsActionPlaceholder);
    ASSERT_TRUE(result.loaded) << result.output;
    EXPECT_FALSE( project->fileLoadedWithErrors() ) << result.output;
    NodePtr missing = project->getNodeByName("Missing");
    NodePtr reader = project->getNodeByName("Reader");
    ASSERT_TRUE(missing && reader);
    ASSERT_TRUE( isPlaceholder(missing) );
    // the placeholder's knobs have the saved values
    KnobDoublePtr frameRate = std::dynamic_pointer_cast<KnobDouble>( missing->getKnobByName("frameRate") );
    ASSERT_TRUE( bool(frameRate) );
    EXPECT_EQ( 10., frameRate->getValueAtTime(1.) );
    EXPECT_EQ( 20., frameRate->getValueAtTime(5.) );
    KnobIPtr derived = missing->getKnobByName("derived");
    ASSERT_TRUE( bool(derived) );
    EXPECT_EQ( std::string("Other.frameRate.get() + frame"), derived->getExpression(0) );
    NodePtr other = project->getNodeByName("Other");
    ASSERT_TRUE( bool(other) );
    KnobIPtr premult = missing->getKnobByName("premult");
    ASSERT_TRUE( bool(premult) );
    EXPECT_EQ( other->getKnobByName("premult"), premult->getMaster(0).second );
    KnobIPtr user = missing->getKnobByName("myUser");
    ASSERT_TRUE( bool(user) );
    // the link and the expression of the other node read them
    KnobIPtr readerDerived = reader->getKnobByName("derived");
    ASSERT_TRUE( bool(readerDerived) );
    EXPECT_EQ( KnobIPtr(frameRate), readerDerived->getMaster(0).second );
    KnobDoublePtr readerFrameRate = std::dynamic_pointer_cast<KnobDouble>( reader->getKnobByName("frameRate") );
    ASSERT_TRUE( bool(readerFrameRate) );
    EXPECT_EQ( 7., readerFrameRate->getValueAtTime(1.) );
    // the link to the parameter that the file doesn't have: to a knob made for it
    KnobIPtr setDerived = missing->getKnobByName("setDerived");
    ASSERT_TRUE( bool(setDerived) );
    EXPECT_EQ( setDerived, reader->getKnobByName("premult")->getMaster(0).second );

    // saved unchanged
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
    const QByteArray saved = withoutSaveDate( NatronTest::readFile(dir + name) );
    EXPECT_TRUE( saved == withoutSaveDate(contents) ) << saved.constData();

    // the node that the placeholder links to and reads is renamed: the save has the new name
    other->setScriptName("Renamed");
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
    const QByteArray renamed = NatronTest::readFile(dir + name);
    EXPECT_TRUE( renamed.contains("Renamed.frameRate.get() + frame") ) << renamed.constData();
    EXPECT_FALSE( renamed.contains("Other.") ) << renamed.constData();
    project->resetProject();
    const LoadResult reloaded = load(project, dir, name, eMissingPluginsActionPlaceholder);
    ASSERT_TRUE(reloaded.loaded) << reloaded.output;
    missing = project->getNodeByName("Missing");
    other = project->getNodeByName("Renamed");
    ASSERT_TRUE(missing && other);
    premult = missing->getKnobByName("premult");
    ASSERT_TRUE( bool(premult) );
    EXPECT_EQ( other->getKnobByName("premult"), premult->getMaster(0).second );
    EXPECT_EQ( std::string("Renamed.frameRate.get() + frame"), missing->getKnobByName("derived")->getExpression(0) );

    // the alias, then without it
    KnobIPtr file = missing->getKnobByName("file");
    ASSERT_TRUE( bool(file) );
    ASSERT_EQ( other->getKnobByName("file"), file->getAliasMaster() );
    ASSERT_TRUE( renamed.contains("<MasterIsAlias>1</MasterIsAlias>") ) << renamed.constData();
    file->setKnobAsAliasOfThis(other->getKnobByName("file"), false);
    ASSERT_FALSE( bool( file->getAliasMaster() ) );
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
    const QByteArray unaliased = NatronTest::readFile(dir + name);
    EXPECT_FALSE( unaliased.contains("<MasterIsAlias>1</MasterIsAlias>") ) << unaliased.constData();
    project->resetProject();
}

// A save of a placeholder writes copies of its saved parameters, with the links and expressions of now, and leaves the
// saved node as loaded: two saves at once (an auto-save and a save) no longer update and write the same serializations
// (#2512). A copy of the placeholder, after a rename of the node that its link and its expression name, pasted as the
// node graph pastes it (a node made from the serialization, then its links restored), links to that node by its new
// name and has the expression with the new name: the copy restored the old names.
TEST(MissingPlugins, PlaceholderCopyAfterARenameHasTheNewNames)
{
    if ( !NatronTestPlugin::requireTestPlugins({ "net.natron.test.ProjectLoad" }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    NatronTest::ProjectResetScope resetProject;
    project->resetProject();

    {
        NodePtr missing = NatronTest::createNode("net.natron.test.ProjectLoad");
        NodePtr other = NatronTest::createNode("net.natron.test.ProjectLoad");
        ASSERT_TRUE(missing && other);
        missing->setScriptName("Missing");
        other->setScriptName("Other");
        const std::string a = app->getAppIDString();
        const std::string script =
            "m = " + a + ".Missing\n"
            "o = " + a + ".Other\n"
            "m.getParam('derived').setExpression('Other.frameRate.get() + 1', False)\n"
            "m.getParam('premult').slaveTo(o.getParam('premult'), 0, 0)\n"
            "del m, o\n";
        std::string error, output;
        ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output) ) << error << output;
    }
    QString savedPath;
    const QString name = QString::fromUtf8("copy.ntp");
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
    const QByteArray contents = withMissingPlugin(NatronTest::readFile(dir + name), "Missing", "net.natron.test.ProjectLoad");
    ASSERT_FALSE( contents.isEmpty() );
    ASSERT_TRUE( NatronTest::writeFile(dir + name, contents) );
    project->resetProject();

    const LoadResult result = load(project, dir, name, eMissingPluginsActionPlaceholder);
    ASSERT_TRUE(result.loaded) << result.output;
    NodePtr missing = project->getNodeByName("Missing");
    NodePtr other = project->getNodeByName("Other");
    ASSERT_TRUE(other && isPlaceholder(missing));
    const PlaceholderNode* placeholder = dynamic_cast<PlaceholderNode*>( missing->getEffectInstance().get() );
    const NodeSerializationPtr savedNode = placeholder->getSavedNode();
    ASSERT_TRUE( bool(savedNode) );
    other->setScriptName("Renamed");

    // what a save writes: its own copies of the saved parameters
    const NodeSerialization forSave(missing);
    ASSERT_EQ( savedNode->getKnobsValues().size(), forSave.getKnobsValues().size() );
    for (NodeSerialization::KnobValues::const_iterator s = savedNode->getKnobsValues().begin(), c = forSave.getKnobsValues().begin();
         s != savedNode->getKnobsValues().end(); ++s, ++c) {
        EXPECT_NE( s->get(), c->get() ) << (*s)->getName() << ": the save writes the saved serialization itself";
    }
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
    const QByteArray renamed = NatronTest::readFile(dir + name);
    EXPECT_TRUE( renamed.contains("Renamed.frameRate.get() + 1") ) << renamed.constData();
    EXPECT_FALSE( renamed.contains("Other.") ) << renamed.constData();

    // a copy, pasted
    NodeSerializationPtr copy = std::make_shared<NodeSerialization>(missing);
    CreateNodeArgs args(PLUGINID_NATRON_PLACEHOLDER, project);
    args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, copy);
    args.setProperty<bool>(kCreateNodeArgsPropSilent, true);
    args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
    NodePtr pasted = app->createNode(args);
    ASSERT_TRUE( isPlaceholder(pasted) );
    ASSERT_NE( missing, pasted );
    // the links and the expressions of the serialization (storeKnobsLinks()), then restored (restoreKnobsLinks())
    pasted->restoreSerializationLinks(*copy);
    KnobIPtr premult = pasted->getKnobByName("premult");
    ASSERT_TRUE( bool(premult) );
    EXPECT_EQ( other->getKnobByName("premult"), premult->getMaster(0).second );
    KnobIPtr derived = pasted->getKnobByName("derived");
    ASSERT_TRUE( bool(derived) );
    EXPECT_EQ( std::string("Renamed.frameRate.get() + 1"), derived->getExpression(0) );
    pasted.reset();
    missing.reset();
    other.reset();
    project->resetProject();
}

// Told to delete the nodes whose plug-in is missing: the links, the alias and the expressions of the other nodes to
// the parameters of a deleted node are dropped with a warning that names them, and the rest of the project loads. The
// link to the deleted node failed the load as a damaged file (#2280). The same for the parameters of a Group linked to
// a node inside it, which a deletion keeps for undo (NodeGroup.DeletingAChildKeepsTheGroupParametersForUndo): the
// load unlinks them, else the next save could not be loaded. A Roto shape's expression:
// DeleteKeepsTheExpressionOfARotoShapeToADeletedNode.
TEST(MissingPlugins, DeleteDropsTheLinksAndExpressionsToDeletedNodes)
{
    if ( !NatronTestPlugin::requireTestPlugins({ "net.natron.test.ProjectLoad" }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    NatronTest::ProjectResetScope resetProject;
    project->resetProject();

    {
        NodePtr missing = NatronTest::createNode("net.natron.test.ProjectLoad");
        NodePtr reader = NatronTest::createNode("net.natron.test.ProjectLoad");
        NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, NatronTest::GroupInitialNodes::eNone);
        ASSERT_TRUE(missing && reader && groupNode);
        missing->setScriptName("Missing");
        reader->setScriptName("Reader");
        groupNode->setScriptName("Grp");
        NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
        ASSERT_TRUE( bool(group) );
        NodePtr inner = NatronTest::createNode("net.natron.test.ProjectLoad", group, NatronTest::GroupInitialNodes::eNone);
        ASSERT_TRUE( bool(inner) );
        inner->setScriptName("Inner");
        const std::string a = app->getAppIDString();
        const std::string script =
            "m = " + a + ".Missing\n"
            "r = " + a + ".Reader\n"
            "m.getParam('frameRate').set(12.)\n"
            "r.getParam('derived').slaveTo(m.getParam('frameRate'), 0, 0)\n"
            "r.getParam('frameRate').setExpression('Missing.frameRate.get() * 2', False)\n"
            // the file of the deleted node controls Reader's
            "m.getParam('file').setAsAlias(r.getParam('file'))\n"
            "m.getParam('file').set('/path/to/file_####.exr')\n"
            // the exposed parameters of a Group: an alias and a link to a node inside it, which is deleted
            "g = " + a + ".Grp\n"
            "i = " + a + ".Grp.Inner\n"
            "i.getParam('frameRate').set(14.)\n"
            "galias = g.createDoubleParam('natronTestAlias', 'Alias')\n"
            "i.getParam('frameRate').setAsAlias(galias)\n"
            "g.createDoubleParam('natronTestLink', 'Link').slaveTo(i.getParam('derived'), 0, 0)\n"
            "g.refreshUserParamsGUI()\n"
            "del m, r, g, i, galias\n";
        std::string error, output;
        ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output) ) << error << output;
    }
    QString savedPath;
    const QString name = QString::fromUtf8("links.ntp");
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
    const QByteArray contents = withMissingPlugin( withMissingPlugin(NatronTest::readFile(dir + name), "Missing", "net.natron.test.ProjectLoad"),
                                                   "Inner", "net.natron.test.ProjectLoad" );
    ASSERT_FALSE( contents.isEmpty() );
    ASSERT_TRUE( NatronTest::writeFile(dir + name, contents) );
    project->resetProject();

    const LoadResult result = load(project, dir, name, eMissingPluginsActionDelete);
    ASSERT_TRUE(result.loaded) << result.output;
    EXPECT_EQ( std::string::npos, result.output.find("Could not restore") ) << result.output;
    EXPECT_FALSE( project->getNodeByName("Missing") );
    NodePtr reader = project->getNodeByName("Reader");
    ASSERT_TRUE( bool(reader) );
    for (const char* knobName : { "derived", "frameRate", "file" }) {
        SCOPED_TRACE(knobName);
        KnobIPtr knob = reader->getKnobByName(knobName);
        ASSERT_TRUE( bool(knob) );
        EXPECT_FALSE( knob->getMaster(0).second );
        EXPECT_FALSE( knob->getAliasMaster() );
        EXPECT_NE( std::string::npos, result.output.find(std::string("Reader.") + knobName) ) << result.output;
    }
    // the expression is kept, invalid
    EXPECT_EQ( std::string("Missing.frameRate.get() * 2"), reader->getKnobByName("frameRate")->getExpression(0) );
    EXPECT_FALSE( reader->getKnobByName("frameRate")->isExpressionValid(0, nullptr) );
    // the link left its value
    EXPECT_EQ( 12., std::dynamic_pointer_cast<KnobDouble>( reader->getKnobByName("derived") )->getValue() );
    NodePtr groupNode = project->getNodeByName("Grp");
    ASSERT_TRUE( bool(groupNode) );
    EXPECT_FALSE( project->getNodeByFullySpecifiedName("Grp.Inner") );
    for (const char* knobName : { "natronTestAlias", "natronTestLink" }) {
        SCOPED_TRACE(knobName);
        KnobIPtr knob = groupNode->getKnobByName(knobName);
        ASSERT_TRUE( bool(knob) );
        EXPECT_FALSE( knob->getMaster(0).second );
        EXPECT_FALSE( knob->getAliasMaster() );
        EXPECT_NE( std::string::npos, result.output.find(std::string("Grp.") + knobName) ) << result.output;
    }
    EXPECT_EQ( 14., std::dynamic_pointer_cast<KnobDouble>( groupNode->getKnobByName("natronTestAlias") )->getValue() );
    groupNode.reset();
    reader.reset();

    // saved without the links to the deleted nodes, and loaded again
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("resaved.ntp"), &savedPath, eProjectFileFormatText ) );
    EXPECT_FALSE( NatronTest::readFile( dir + QString::fromUtf8("resaved.ntp") ).contains("<HasMaster>1</HasMaster>") );
    const LoadResult reloaded = load( project, dir, QString::fromUtf8("resaved.ntp"), eMissingPluginsActionFail );
    EXPECT_TRUE(reloaded.loaded) << reloaded.output;
    EXPECT_EQ( std::string::npos, reloaded.output.find("Could not restore") ) << reloaded.output;
}

// Told to delete the nodes whose plug-in is missing: the expression of a Roto shape that reads a deleted node is kept,
// invalid, the warning names the shape with its parameter (#3156), and the project, saved again, reloads with it and
// without a "Could not restore". Skipped without openfx-misc, which renders the shapes (RotoDrawableItem::createNodes()).
TEST(MissingPlugins, DeleteKeepsTheExpressionOfARotoShapeToADeletedNode)
{
    if ( !NatronTestPlugin::requireTestPlugins({ "net.natron.test.ProjectLoad" }) ||
         !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE, PLUGINID_OFX_CONSTANT }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    NatronTest::ProjectResetScope resetProject;
    project->resetProject();

    {
        NodePtr missing = NatronTest::createNode("net.natron.test.ProjectLoad");
        ASSERT_TRUE(missing);
        missing->setScriptName("Missing");
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE( roto && roto->getRotoContext() );
        roto->setScriptName("RotoReader");
        BezierPtr shape = roto->getRotoContext()->makeBezier(100., 100., "Bezier", 0., false);
        ASSERT_TRUE(shape);
        shape->addControlPoint(400., 100., 0.);
        shape->addControlPoint(400., 400., 0.);
        shape->setCurveFinished(true);
        shape->setScriptName("Bezier1");
        roto->getRotoContext()->clearSelection(RotoItem::eSelectionReasonOther);
        const std::string a = app->getAppIDString();
        const std::string script =
            a + ".Missing.getParam('frameRate').set(12.)\n"
            "assert " + a + ".RotoReader.getRotoContext().getItemByName('Bezier1').getOpacityParam().setExpression('Missing.frameRate.get() / 100', False)\n";
        std::string error, output;
        ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output) ) << error << output;
    }
    QString savedPath;
    const QString name = QString::fromUtf8("roto.ntp");
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
    const QByteArray contents = withMissingPlugin(NatronTest::readFile(dir + name), "Missing", "net.natron.test.ProjectLoad");
    ASSERT_FALSE( contents.isEmpty() );
    ASSERT_TRUE( NatronTest::writeFile(dir + name, contents) );
    project->resetProject();

    const LoadResult result = load(project, dir, name, eMissingPluginsActionDelete);
    ASSERT_TRUE(result.loaded) << result.output;
    EXPECT_FALSE( project->getNodeByName("Missing") );
    const NodePtr roto = project->getNodeByName("RotoReader");
    ASSERT_TRUE( roto && roto->getRotoContext() );
    const BezierPtr shape = std::dynamic_pointer_cast<Bezier>( roto->getRotoContext()->getItemByName("Bezier1") );
    ASSERT_TRUE(shape);
    EXPECT_EQ( std::string("Missing.frameRate.get() / 100"), shape->getOpacityKnob()->getExpression(0) ) << "a shape's expression";
    EXPECT_FALSE( shape->getOpacityKnob()->isExpressionValid(0, nullptr) ) << "a shape's expression";
    EXPECT_NE( std::string::npos, result.output.find("RotoReader.Bezier1.opacity") ) << result.output;
    EXPECT_EQ( std::string::npos, result.output.find("Could not restore") ) << result.output;

    // Saved again with its invalid expression, the shape reloads, without the plug-in and without a warning.
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("resaved.ntp"), &savedPath, eProjectFileFormatText ) );
    EXPECT_FALSE( NatronTest::readFile( dir + QString::fromUtf8("resaved.ntp") ).contains("<HasMaster>1</HasMaster>") );
    const LoadResult reloaded = load( project, dir, QString::fromUtf8("resaved.ntp"), eMissingPluginsActionFail );
    ASSERT_TRUE(reloaded.loaded) << reloaded.output;
    EXPECT_EQ( std::string::npos, reloaded.output.find("Could not restore") ) << reloaded.output;
    const NodePtr reloadedRoto = project->getNodeByName("RotoReader");
    ASSERT_TRUE( reloadedRoto && reloadedRoto->getRotoContext() );
    const BezierPtr reloadedShape = std::dynamic_pointer_cast<Bezier>( reloadedRoto->getRotoContext()->getItemByName("Bezier1") );
    ASSERT_TRUE(reloadedShape);
    EXPECT_EQ( std::string("Missing.frameRate.get() / 100"), reloadedShape->getOpacityKnob()->getExpression(0) ) << "a resaved shape's expression";
}

// A placeholder saves the static value of an animated parameter as the file had it, wherever the timeline is: here
// the value at frame 51, where the project was saved, which the save wrote as the value of the time 0 (#2354).
TEST(MissingPlugins, PlaceholderKeepsTheStaticValueOfAnimatedParameters)
{
    if ( !NatronTestPlugin::requireTestPlugins({ "net.natron.test.ProjectLoad" }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    NatronTest::ProjectResetScope resetProject; // resets the timeline too
    project->resetProject();

    {
        NodePtr missing = NatronTest::createNode("net.natron.test.ProjectLoad");
        ASSERT_TRUE(missing);
        missing->setScriptName("Missing");
        KnobDoublePtr frameRate = std::dynamic_pointer_cast<KnobDouble>( missing->getKnobByName("frameRate") );
        ASSERT_TRUE( bool(frameRate) );
        frameRate->setValueAtTime(1., 10., ViewSpec::all(), 0);
        frameRate->setValueAtTime(5., 20., ViewSpec::all(), 0);
    }
    app->getTimeLine()->seekFrame(51, false, NULL, eTimelineChangeReasonOtherSeek);
    QString savedPath;
    const QString name = QString::fromUtf8("animated.ntp");
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
    const QByteArray contents = withMissingPlugin(NatronTest::readFile(dir + name), "Missing", "net.natron.test.ProjectLoad");
    ASSERT_FALSE( contents.isEmpty() );
    // the static value after the curve: the value at frame 51
    ASSERT_TRUE( QString::fromUtf8(contents).contains( QRegularExpression( QString::fromUtf8("</Curve>\\s*<Value>2.00000000000000000e\\+01</Value>") ) ) )
        << contents.constData();
    ASSERT_TRUE( NatronTest::writeFile(dir + name, contents) );
    project->resetProject();

    const LoadResult result = load(project, dir, name, eMissingPluginsActionPlaceholder);
    ASSERT_TRUE(result.loaded) << result.output;
    ASSERT_TRUE( isPlaceholder( project->getNodeByName("Missing") ) );
    // saved unchanged, at another frame
    for (int frame : { 51, 1 }) {
        SCOPED_TRACE(frame);
        app->getTimeLine()->seekFrame(frame, false, NULL, eTimelineChangeReasonOtherSeek);
        ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
        const QByteArray saved = NatronTest::readFile(dir + name);
        // only the current frame of the timeline differs
        EXPECT_TRUE( withoutSaveDate(saved).replace("<Timeline_current_time>1</Timeline_current_time>", "<Timeline_current_time>51</Timeline_current_time>") == withoutSaveDate(contents) )
            << saved.constData();
    }
}

// A load that fails (here a missing plug-in, as when the user cancels) after it used an auto-save (the user chose to
// restore it): the project that is left doesn't own that auto-save, which removeLastAutosave() (its next auto-save,
// discard, quit) must not delete: it may be the user's crash recovery (review of #2134). It is renamed
// <name>.failed, which is no longer offered at every start (#1744) but can be renamed back.
TEST(MissingPlugins, FailedLoadKeepsTheAutoSave)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    NatronTest::ProjectResetScope resetProject;

    {
        NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT);
        ASSERT_TRUE( bool(dot) );
        dot->setScriptName("B");
    }
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("p.ntp"), &savedPath, eProjectFileFormatText ) );
    const QByteArray contents = withMissingPlugin(NatronTest::readFile( dir + QString::fromUtf8("p.ntp") ), "B", PLUGINID_NATRON_DOT);
    ASSERT_FALSE( contents.isEmpty() );
    const QString autoSave = QString::fromUtf8("p.ntp.autosave");
    ASSERT_TRUE( NatronTest::writeFile(dir + autoSave, contents) );
    project->resetProject();

    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    const bool loaded = project->restoreAutoSave(dir, autoSave);
    const std::string output = testing::internal::GetCapturedStdout() + testing::internal::GetCapturedStderr();
    EXPECT_FALSE(loaded) << output;
    EXPECT_TRUE( project->getLastAutoSaveFilePath().isEmpty() ) << project->getLastAutoSaveFilePath().toStdString();
    project->removeLastAutosave();
    EXPECT_TRUE( QFile::exists(dir + autoSave + QString::fromUtf8(".failed")) ) << "the auto-save is kept, renamed";
    EXPECT_FALSE( QFile::exists(dir + autoSave) ) << "the auto-save that failed is offered again";
    QString found;
    EXPECT_FALSE( project->findAutoSaveForProject(dir, QString::fromUtf8("p.ntp"), &found, true /*includeOlderThanProject*/) )
            << found.toStdString();
    EXPECT_NE( std::string::npos, output.find(".failed") ) << "the user is told where it is: " << output;
}

// A placeholder in a project saved before Natron 2.3 (review of #2174): the load converts the old parameter names and
// options for the real plug-in only (Node::loadKnob()), and the placeholder would save them unconverted in a 2.6
// project: the load says so, and counts as having lost data. The version of a project saved here is edited.
TEST(MissingPlugins, PlaceholderInAProjectBefore23)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    NatronTest::ProjectResetScope resetProject;

    {
        NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT);
        ASSERT_TRUE( bool(dot) );
        dot->setScriptName("B");
    }
    QString savedPath;
    const QString name = QString::fromUtf8("old.ntp");
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
    QByteArray contents = withMissingPlugin(NatronTest::readFile(dir + name), "B", PLUGINID_NATRON_DOT);
    ASSERT_FALSE( contents.isEmpty() );
    const QByteArray minor = QByteArray("<VersionMinor>") + QByteArray::number(NATRON_VERSION_MINOR) + "</VersionMinor>";
    const int at = contents.indexOf(minor);
    ASSERT_GE(at, 0) << contents.constData();
    contents.replace( at, minor.size(), QByteArray("<VersionMinor>2</VersionMinor>") );
    ASSERT_TRUE( NatronTest::writeFile(dir + name, contents) );
    project->resetProject();

    const LoadResult result = load(project, dir, name, eMissingPluginsActionPlaceholder);
    ASSERT_TRUE(result.loaded) << result.output;
    EXPECT_TRUE( isPlaceholder( project->getNodeByName("B") ) );
    EXPECT_TRUE( project->fileLoadedWithErrors() );
    EXPECT_NE( std::string::npos, result.output.find("The project was saved by Natron 2.2: some parameters of B may not be restored") ) << result.output;
    project->resetProject();
}
