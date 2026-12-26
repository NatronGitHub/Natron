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

// Regression tests: what a project saved as Python (App.saveProjectAsPython(), Project::exportToPython()) keeps of
// the parameters of its nodes, compared with the .ntp format, each test with its issue. The weekly .ntp → .py →
// .ntp check on Natron-Tests (Tests/gui/run_ntp_python_roundtrip_test.py) compares whole projects; these tests
// check each case with the openfx-misc plug-ins only.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <iterator>
#include <list>
#include <map>
#include <string>
#include <vector>

#include <QtCore/QFileInfo>
#include <QtCore/QRegularExpression>
#include <QtCore/QTemporaryDir>

#include <gtest/gtest.h>

#include <ofxImageEffect.h>
#include <ofxNatron.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Bezier.h"
#include "Engine/BezierCP.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Curve.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/PyNode.h"
#include "Engine/PyParameter.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoPoint.h"
#include "Engine/RotoStrokeItem.h"
#include "Engine/WriteNode.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// Saves the project of the top-level app in dir as fileName, in format, and loads it
bool
saveAndLoad(const QString& dir,
            const char* fileName,
            ProjectFileFormatEnum format)
{
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    QString savedPath;

    return project->saveProject( dir, QString::fromUtf8(fileName), &savedPath, format ) &&
           project->loadProject( dir, QString::fromUtf8(fileName) );
}

// The project formats, the Python one last
const struct
{
    ProjectFileFormatEnum format;
    const char* fileName;
} kFormats[] = {
    { eProjectFileFormatText, "RoundTrip.ntp" },
    { eProjectFileFormatPython, "RoundTrip.py" },
};

KnobIPtr
knobOf(const std::string& nodeName,
       const char* knobName)
{
    NodePtr node = appPTR->getTopLevelInstance()->getProject()->getNodeByName(nodeName);

    return node ? node->getKnobByName(knobName) : KnobIPtr();
}
} // anonymous namespace

// The value of a parameter that an .ntp saves although it is its default, because of the disabled state that a
// plug-in gives it: the plug-in may set it again from other values when the project loads. A Python project didn't
// write it (#2017).
TEST(ProjectPythonRoundTrip, ValuesThatTheNtpSavesAreWritten)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    project->resetProject();

    NodePtr merge = NatronTest::createNode(PLUGINID_OFX_MERGE);
    ASSERT_TRUE(merge);
    KnobIPtr mix = merge->getKnobByName("mix");
    ASSERT_TRUE(mix);
    mix->setEnabled(0, false);
    ASSERT_FALSE( mix->hasModifications() );
    ASSERT_TRUE( mix->hasModificationsForSerialization() ); // the .ntp saves it
    mix.reset();
    merge.reset();

    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("Values.py"), &savedPath, eProjectFileFormatPython ) );
    const QString script = QString::fromUtf8( NatronTest::readFile( dir + QString::fromUtf8("Values.py") ) );
    ASSERT_FALSE( script.isEmpty() );
    // the lines of a parameter, up to its "del param"
    auto paramLines = [&script](const char* paramName) {
        const QString start = QString::fromUtf8("lastNode.getParam(\"%1\")").arg( QString::fromUtf8(paramName) );
        const int begin = script.indexOf(start);
        const int end = (begin < 0) ? -1 : script.indexOf(QString::fromUtf8("del param"), begin);

        return (end < 0) ? QString() : script.mid(begin, end - begin);
    };
    EXPECT_TRUE( paramLines("mix").contains( QString::fromUtf8("param.setValue(") ) ) << script.toStdString();
}

// A menu's default is written by the ID of its option (#2010). A Python project whose option is missing when it
// loads (e.g. a colorspace of another OCIO config, or an option that a plug-in renamed) still loads, with the
// plug-in's default: the exception of ChoiceParam.setDefaultValue() stopped the whole script.
TEST(ProjectPythonRoundTrip, UnknownMenuDefaultDoesNotStopTheLoad)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE, PLUGINID_OFX_CONSTANT }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    project->resetProject();

    NodePtr merge = NatronTest::createNode(PLUGINID_OFX_MERGE);
    NodePtr constant = NatronTest::createNode(PLUGINID_OFX_CONSTANT);
    ASSERT_TRUE(merge && constant);
    KnobChoicePtr operation = std::dynamic_pointer_cast<KnobChoice>( merge->getKnobByName("operation") );
    ASSERT_TRUE(operation);
    ASSERT_GE(operation->getNumEntries(), 2);
    const int pluginDefault = operation->getDefaultValue(0);
    const int otherDefault = (pluginDefault + 1) % operation->getNumEntries();
    const std::string otherID = operation->getEntry(otherDefault).id;
    operation->setDefaultValueWithoutApplying(otherDefault, 0);
    operation.reset();
    const std::string mergeName = merge->getScriptName();
    const std::string constantName = constant->getScriptName();
    merge.reset();
    constant.reset();

    const QString name = QString::fromUtf8("UnknownDefault.py");
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatPython ) );
    QByteArray script = NatronTest::readFile(dir + name);
    const QByteArray line = QByteArray("param.setDefaultValue(\"") + QByteArray( otherID.c_str() ) + QByteArray("\")");
    ASSERT_EQ( 1, script.count(line) ) << script.constData();
    script.replace( line, QByteArray("param.setDefaultValue(\"NoSuchOption\")") );
    ASSERT_TRUE( NatronTest::writeFile(dir + name, script) );

    ASSERT_TRUE( project->loadProject(dir, name) );
    EXPECT_TRUE( project->getNodeByName(mergeName) );
    EXPECT_TRUE( project->getNodeByName(constantName) );
    operation = std::dynamic_pointer_cast<KnobChoice>( knobOf(mergeName, "operation") );
    ASSERT_TRUE(operation);
    EXPECT_EQ( pluginDefault, operation->getDefaultValue(0) );
}

// A default set on a string parameter of a plug-in whose declared default is empty is kept by both formats, in each
// string mode (a string, an existing file, an output file, a directory). Such a default comes from a project or preset
// load that restores a saved one (e.g. the colorspace of a reader from a Natron 2.5 .ntp file, which openfx-io's
// readers now declare with an empty default), from a script's setDefaultValue() or from the plug-in's setDefault().
// Natron gave an OFX string parameter no default when the declared one was empty, so the first default set later
// became its initial default (the defaultValueSet flag of Knob<T>, set by setDefaultValue() and
// setDefaultValueWithoutApplying()), and the Python project didn't write it (#2010). The parameters of
// net.natron.test.ProjectLoad are declared with an empty default.
TEST(ProjectPythonRoundTrip, DefaultSetOnAnEmptyStringDefaultIsKept)
{
    const char* const projectLoadID = "net.natron.test.ProjectLoad";
    if ( !NatronTestPlugin::requireTestPlugins({ projectLoadID }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const struct
    {
        const char* name;
        const char* knobType; // the knob type that the mode gives
        const char* defaultValue; // set as a load or the plug-in sets it
    } params[] = {
        { "file", KnobString::typeNameStatic().c_str(), "set by the plug-in" },
        { "inputFile", KnobFile::typeNameStatic().c_str(), "/default/input.png" },
        { "outputFile", KnobOutputFile::typeNameStatic().c_str(), "/default/output.png" },
        { "directory", KnobPath::typeNameStatic().c_str(), "/default/directory" },
    };
    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        project->resetProject();
        NodePtr node = NatronTest::createNode(projectLoadID);
        ASSERT_TRUE(node);
        for (const auto& p : params) {
            KnobStringBasePtr knob = std::dynamic_pointer_cast<KnobStringBase>( node->getKnobByName(p.name) );
            ASSERT_TRUE(knob) << p.name;
            ASSERT_EQ( std::string(p.knobType), knob->typeName() ) << p.name;
            ASSERT_EQ( std::string(), knob->getDefaultValue(0) ) << p.name; // the declared default
            knob->setDefaultValueWithoutApplying(p.defaultValue, 0);
            EXPECT_TRUE( std::static_pointer_cast<KnobHelper>(knob)->hasDefaultValueChanged(0) ) << p.name;
        }
        const std::string nodeName = node->getScriptName();
        node.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        for (const auto& p : params) {
            KnobStringBasePtr knob = std::dynamic_pointer_cast<KnobStringBase>( knobOf(nodeName, p.name) );
            ASSERT_TRUE(knob) << p.name;
            EXPECT_EQ( std::string(p.defaultValue), knob->getDefaultValue(0) ) << p.name;
            EXPECT_EQ( std::string(), knob->getValue(0) ) << p.name;
        }
    }
}

// The visible and enabled state that a plug-in gives a parameter of its own (here set as the plug-in does), which
// an .ntp restores: a Python project wrote it only for the user parameters (#2006).
TEST(ProjectPythonRoundTrip, VisibleAndEnabledStateAreKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        appPTR->getTopLevelInstance()->getProject()->resetProject();
        NodePtr merge = NatronTest::createNode(PLUGINID_OFX_MERGE);
        ASSERT_TRUE(merge);
        KnobIPtr mix = merge->getKnobByName("mix");
        KnobIPtr operation = merge->getKnobByName("operation");
        ASSERT_TRUE(mix && operation);
        ASSERT_TRUE( mix->isDefaultEnabled(0) && !mix->getDefaultIsSecret() );
        ASSERT_TRUE( operation->isDefaultEnabled(0) && !operation->getDefaultIsSecret() );
        mix->setEnabled(0, false);
        operation->setSecret(true);
        mix.reset();
        operation.reset();
        const std::string name = merge->getScriptName();
        merge.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        mix = knobOf(name, "mix");
        operation = knobOf(name, "operation");
        ASSERT_TRUE(mix && operation);
        EXPECT_FALSE( mix->isEnabled(0) );
        EXPECT_FALSE( mix->getIsSecret() );
        EXPECT_TRUE( operation->getIsSecret() );
        EXPECT_TRUE( operation->isEnabled(0) );
    }
}

// The parameters that a Write's encoder shows for its file (WriteOIIO: the EXR options): while a Python project
// created the Write, the encoder didn't get the action for its file name, and kept the parameters that it shows
// for no file (#2006). The project loader now gives it that action once the script has run (#2433).
TEST(ProjectPythonRoundTrip, WriteShowsTheParametersOfItsFile)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_WRITEOIIO }, "openfx-io") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const char* const exrOptions[] = { "lineOrder", "textureFormat", "viewsSelector" };

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        appPTR->getTopLevelInstance()->getProject()->resetProject();
        AppInstancePtr app = appPTR->getTopLevelInstance();
        CreateNodeArgs args( PLUGINID_NATRON_WRITE, app->getProject() );
        args.addParamDefaultValue<std::string>(kOfxImageEffectFileParamName, dir.toStdString() + "planes.exr");
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
        NodePtr write = app->createNode(args);
        ASSERT_TRUE(write);
        KnobChoicePtr encoderMenu = std::dynamic_pointer_cast<KnobChoice>( write->getKnobByName(kNatronWriteNodeParamEncodingPluginChoice) );
        ASSERT_TRUE(encoderMenu);
        encoderMenu->setValueFromID(PLUGINID_OFX_WRITEOIIO, 0);
        encoderMenu.reset();
        for (const char* option : exrOptions) {
            KnobIPtr knob = write->getKnobByName(option);
            ASSERT_TRUE(knob) << option;
            ASSERT_FALSE( knob->getIsSecret() ) << option;
        }
        const std::string name = write->getScriptName();
        write.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        for (const char* option : exrOptions) {
            KnobIPtr knob = knobOf(name, option);
            ASSERT_TRUE(knob) << option;
            EXPECT_FALSE( knob->getIsSecret() ) << option;
            EXPECT_TRUE( knob->isEnabled(0) ) << option;
        }
    }
}

// The state of the project parameters comes from Natron, not from a plug-in: GPU Rendering is disabled when the
// rendering preference of every GPU API is off, which the .ntp saves by mistake (#2005). A Python project must not
// write it, or a project saved where GPU rendering is off would disable GPU Rendering where it is on (#2006).
TEST(ProjectPythonRoundTrip, ProjectParametersGetNoState)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    project->resetProject();
    KnobIPtr gpuRendering = project->getKnobByName("gpuRendering");
    ASSERT_TRUE(gpuRendering);
    const bool wasEnabled = gpuRendering->isEnabled(0);
    gpuRendering->setEnabled(0, false); // as without GPU rendering

    QString savedPath;
    const bool saved = project->saveProject( dir, QString::fromUtf8("GPU.py"), &savedPath, eProjectFileFormatPython );
    gpuRendering->setEnabled(0, wasEnabled);
    ASSERT_TRUE(saved);
    const QString script = QString::fromUtf8( NatronTest::readFile( dir + QString::fromUtf8("GPU.py") ) );
    ASSERT_FALSE( script.isEmpty() );
    // neither its state nor its value, which only its state made an .ntp save
    EXPECT_FALSE( script.contains( QString::fromUtf8("getProjectParam(\"gpuRendering\")") ) ) << script.toStdString();
}

// The state is written before the expressions and links of the project (exportKnobLinks()): a dimension with an
// expression, the disabled other dimension of the same parameter, and a parameter linked to another node's come
// back as they were (#2006).
TEST(ProjectPythonRoundTrip, StateExpressionsAndLinksAreKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const std::string expression = "frame * 2";

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        appPTR->getTopLevelInstance()->getProject()->resetProject();
        NodePtr leader = NatronTest::createNode(PLUGINID_OFX_TRANSFORM);
        NodePtr follower = NatronTest::createNode(PLUGINID_OFX_TRANSFORM);
        ASSERT_TRUE(leader && follower);
        KnobIPtr translate = leader->getKnobByName("translate");
        KnobIPtr leaderRotate = leader->getKnobByName("rotate");
        KnobIPtr followerRotate = follower->getKnobByName("rotate");
        ASSERT_TRUE(translate && leaderRotate && followerRotate);
        ASSERT_EQ( 2, translate->getDimension() );
        translate->setExpression(0, expression, false, true);
        translate->setEnabled(1, false);
        ASSERT_TRUE( followerRotate->slaveTo(0, leaderRotate, 0) );
        translate.reset();
        leaderRotate.reset();
        followerRotate.reset();
        const std::string leaderName = leader->getScriptName();
        const std::string followerName = follower->getScriptName();
        leader.reset();
        follower.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        translate = knobOf(leaderName, "translate");
        leaderRotate = knobOf(leaderName, "rotate");
        followerRotate = knobOf(followerName, "rotate");
        ASSERT_TRUE(translate && leaderRotate && followerRotate);
        EXPECT_EQ( expression, translate->getExpression(0) );
        EXPECT_TRUE( translate->getExpression(1).empty() );
        EXPECT_FALSE( translate->isEnabled(1) );
        EXPECT_EQ( leaderRotate, followerRotate->getMaster(0).second );
    }
}

// An expression that fails at the frame the project opens on, but is defined at the others: the .ntp load keeps it
// with its function (#2078), and so does a Python project, whose setExpression() refused it, so that the parameter lost
// its expression, and the next save lost it for good.
TEST(ProjectPythonRoundTrip, ExpressionFailingAtLoadFrameIsKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        appPTR->getTopLevelInstance()->getProject()->resetProject();
        NodePtr node = NatronTest::createNode(PLUGINID_OFX_TRANSFORM);
        ASSERT_TRUE(node);
        KnobIPtr rotate = node->getKnobByName("rotate");
        ASSERT_TRUE(rotate);
        const double loadFrame = rotate->getCurrentTime();
        // ZeroDivisionError at the current frame only
        const std::string expression = "1. / (frame - " + std::to_string( (int)loadFrame ) + ")";
        rotate->setExpression(0, expression, false, false);
        ASSERT_EQ( expression, rotate->getExpression(0) );
        rotate.reset();
        const std::string name = node->getScriptName();
        node.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        KnobDoublePtr loaded = std::dynamic_pointer_cast<KnobDouble>( knobOf(name, "rotate") );
        ASSERT_TRUE(loaded);
        ASSERT_EQ( loadFrame, loaded->getCurrentTime() ) << "the expression must fail at the frame the project opens on";
        EXPECT_EQ( expression, loaded->getExpression(0) );
        EXPECT_EQ( 0.5, loaded->getValueAtTime(loadFrame + 2.) ) << "the expression did not evaluate at another frame";
        std::string error;
        EXPECT_TRUE( loaded->isExpressionValid(0, &error) ) << error;
    }
}

// The parameters of a Roto node, which also show the ones of its selected shape: a Python project creates the
// shapes after it has set them, and the selection of a new shape gave the node the shape's centers, 0, and enabled
// or disabled its parameters (#2015). The shapes are now created unselected (#2389), so the node keeps them.
TEST(ProjectPythonRoundTrip, RotoNodeKeepsItsParametersWhenItsShapesAreCreated)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const char* const centerNames[] = { "center", "cloneCenter" };

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        appPTR->getTopLevelInstance()->getProject()->resetProject();
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE(roto);
        RotoContextPtr context = roto->getRotoContext();
        ASSERT_TRUE(context);
        BezierPtr shape = context->makeBezier(10., 10., "Bezier", 0., false);
        ASSERT_TRUE(shape);
        shape->addControlPoint(50., 10., 0.);
        shape->addControlPoint(50., 50., 0.);
        shape->setCurveFinished(true);
        context->clearSelection(RotoItem::eSelectionReasonOther);
        shape.reset();
        context.reset();
        // as the user sets them, with no shape selected
        for (const char* centerName : centerNames) {
            KnobDoublePtr center = std::dynamic_pointer_cast<KnobDouble>( roto->getKnobByName(centerName) );
            ASSERT_TRUE(center) << centerName;
            center->setValues(12., 34., ViewSpec::all(), eValueChangedReasonUserEdited);
        }
        // and a button that the selection of a shape enables
        KnobIPtr resetTransform = roto->getKnobByName("resetTransform");
        ASSERT_TRUE(resetTransform);
        const bool resetTransformEnabled = resetTransform->isEnabled(0);
        resetTransform.reset();
        const std::string name = roto->getScriptName();
        roto.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        resetTransform = knobOf(name, "resetTransform");
        ASSERT_TRUE(resetTransform);
        EXPECT_EQ( resetTransformEnabled, resetTransform->isEnabled(0) );
        resetTransform.reset();
        for (const char* centerName : centerNames) {
            KnobDoublePtr center = std::dynamic_pointer_cast<KnobDouble>( knobOf(name, centerName) );
            ASSERT_TRUE(center) << centerName;
            EXPECT_EQ( 12., center->getValue(0) ) << centerName;
            EXPECT_EQ( 34., center->getValue(1) ) << centerName;
        }
        roto = appPTR->getTopLevelInstance()->getProject()->getNodeByName(name);
        ASSERT_TRUE( roto && roto->getRotoContext() );
        EXPECT_EQ( 1u, roto->getRotoContext()->getCurvesByRenderOrder().size() );
        roto.reset();
    }
}

// The tangents of a control point, as the point keeps them: a point whose tangents are not broken has them realigned
// with the point when they are read (BezierCP::getLeftBezierPointAtTime()), but keeps them as they were set, and so
// does the .ntp. A Python project wrote the realigned ones, which changed the curves of the point in their last
// digits, and their derivatives (#2015).
TEST(ProjectPythonRoundTrip, RotoControlPointsKeepTheirTangents)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    // left, right: not aligned with the point (50, 10)
    const double tangents[2][2] = { { 40.1, 0.3 }, { 60.2, 19.9 } };

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        appPTR->getTopLevelInstance()->getProject()->resetProject();
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE(roto);
        RotoContextPtr context = roto->getRotoContext();
        ASSERT_TRUE(context);
        BezierPtr shape = context->makeBezier(10., 10., "Bezier", 0., false);
        ASSERT_TRUE(shape);
        shape->addControlPoint(50., 10., 0.);
        shape->addControlPoint(50., 50., 0.);
        shape->setCurveFinished(true);
        shape->setPointAtIndex(false, 1, 0., 50., 10., tangents[0][0], tangents[0][1], tangents[1][0], tangents[1][1]);
        context->clearSelection(RotoItem::eSelectionReasonOther);
        {
            const BezierCPPtr point = *std::next( shape->getControlPoints().begin() );
            ASSERT_FALSE( point->getBroken() );
            double lx, ly;
            point->getLeftBezierPointAtTime(false, 0., ViewIdx(0), &lx, &ly, true);
            ASSERT_NE(tangents[0][1], ly); // realigned when read
        }
        shape.reset();
        context.reset();
        const std::string name = roto->getScriptName();
        roto.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        roto = appPTR->getTopLevelInstance()->getProject()->getNodeByName(name);
        ASSERT_TRUE( roto && roto->getRotoContext() );
        const std::list<RotoDrawableItemPtr> items = roto->getRotoContext()->getCurvesByRenderOrder();
        ASSERT_EQ( 1u, items.size() );
        shape = std::dynamic_pointer_cast<Bezier>( items.front() );
        ASSERT_TRUE(shape);
        ASSERT_EQ( 3u, shape->getControlPoints().size() );
        const BezierCPPtr point = *std::next( shape->getControlPoints().begin() );
        EXPECT_FALSE( point->getBroken() );
        double lx, ly, rx, ry;
        point->getLeftBezierPointAtTime(false, 0., ViewIdx(0), &lx, &ly, false);
        point->getRightBezierPointAtTime(false, 0., ViewIdx(0), &rx, &ry, false);
        EXPECT_EQ(tangents[0][0], lx);
        EXPECT_EQ(tangents[0][1], ly);
        EXPECT_EQ(tangents[1][0], rx);
        EXPECT_EQ(tangents[1][1], ry);
        shape.reset();
        roto.reset();
    }
}

// A point whose tangents are broken keeps them as they were set, also when they are read (and rendered), after a
// save and a load: the .ntp lost the broken state (BezierCP::clone(), which Bezier::save() and load() use, did not copy
// it), and a Python project did not write it, so the tangents were realigned with the point (#2414).
TEST(ProjectPythonRoundTrip, RotoBrokenTangentsAreKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    // left, right: not aligned with the point (50, 20)
    const double tangents[2][2] = { { 30., 35. }, { 75., 20. } };

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        appPTR->getTopLevelInstance()->getProject()->resetProject();
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE(roto);
        RotoContextPtr context = roto->getRotoContext();
        ASSERT_TRUE(context);
        BezierPtr shape = context->makeBezier(10., 10., "Bezier", 0., false);
        ASSERT_TRUE(shape);
        shape->addControlPoint(50., 20., 0.);
        shape->addControlPoint(50., 50., 0.);
        shape->setCurveFinished(true);
        shape->setPointAtIndex(false, 1, 0., 50., 20., tangents[0][0], tangents[0][1], tangents[1][0], tangents[1][1]);
        shape->setPointBroken(false, 1, true);
        shape->setPointBroken(true, 1, true);
        shape->setPointOpenSplineWidth(1, 2.5);
        shape->setPointOpenSplineFeather(2, 3.);
        {
            // a copy of the shape (Bezier::clone(), e.g. the undo of a shape's change) keeps the state too
            BezierPtr copy = context->makeBezier(0., 0., "Copy", 0., false);
            ASSERT_TRUE(copy);
            copy->clone( shape.get() );
            ASSERT_EQ( 3, copy->getControlPointsCount() );
            EXPECT_TRUE( copy->isPointBroken(false, 1) );
            EXPECT_TRUE( copy->isPointBroken(true, 1) );
            EXPECT_FALSE( copy->isPointBroken(false, 0) );
            EXPECT_EQ( 2.5, copy->getPointOpenSplineWidth(1) );
            EXPECT_EQ( 3., copy->getPointOpenSplineFeather(2) );
            context->removeItem(copy);
        }
        context->clearSelection(RotoItem::eSelectionReasonOther);
        shape.reset();
        context.reset();
        const std::string name = roto->getScriptName();
        roto.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        roto = appPTR->getTopLevelInstance()->getProject()->getNodeByName(name);
        ASSERT_TRUE( roto && roto->getRotoContext() );
        const std::list<RotoDrawableItemPtr> items = roto->getRotoContext()->getCurvesByRenderOrder();
        ASSERT_EQ( 1u, items.size() );
        shape = std::dynamic_pointer_cast<Bezier>( items.front() );
        ASSERT_TRUE(shape);
        ASSERT_EQ( 3u, shape->getControlPoints().size() );
        EXPECT_TRUE( shape->isPointBroken(false, 1) );
        EXPECT_TRUE( shape->isPointBroken(true, 1) );
        EXPECT_FALSE( shape->isPointBroken(false, 0) );
        EXPECT_FALSE( shape->isPointBroken(true, 2) );
        // the width and feather of the ribbon at the points (BezierCP version 6), the defaults elsewhere
        EXPECT_EQ( 2.5, shape->getPointOpenSplineWidth(1) );
        EXPECT_EQ( 3., shape->getPointOpenSplineFeather(2) );
        EXPECT_EQ( 1., shape->getPointOpenSplineWidth(0) );
        EXPECT_EQ( 0., shape->getPointOpenSplineFeather(0) );
        const BezierCPPtr point = shape->getControlPointAtIndex(1);
        ASSERT_TRUE(point);
        double lx, ly, rx, ry;
        // read as they are rendered: not realigned
        point->getLeftBezierPointAtTime(false, 0., ViewIdx(0), &lx, &ly, true);
        point->getRightBezierPointAtTime(false, 0., ViewIdx(0), &rx, &ry, true);
        EXPECT_EQ(tangents[0][0], lx);
        EXPECT_EQ(tangents[0][1], ly);
        EXPECT_EQ(tangents[1][0], rx);
        EXPECT_EQ(tangents[1][1], ry);
        shape.reset();
        roto.reset();
    }
}

// A control point saved before the broken state was (BezierCP version 4, Natron 2.3.x and earlier) loads with its
// tangents not broken, as before: the state was not kept by the load, so the inference from its static values (which
// are 0 for an animated point, and marked a point on the line between its tangents broken) never applied (#2414).
TEST(ProjectPythonRoundTrip, RotoPointsWithoutBrokenStateLoadUnbroken)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    RotoContextPtr context = roto->getRotoContext();
    ASSERT_TRUE(context);
    BezierPtr shape = context->makeBezier(10., 10., "Bezier", 0., false);
    ASSERT_TRUE(shape);
    shape->addControlPoint(50., 20., 0.);
    shape->addControlPoint(50., 50., 0.);
    shape->setCurveFinished(true);
    context->clearSelection(RotoItem::eSelectionReasonOther);
    shape.reset();
    context.reset();
    const std::string name = roto->getScriptName();
    roto.reset();
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("Old.ntp"), &savedPath, eProjectFileFormatText ) );

    // the file of an older version: the points have no Broken element, and the static values of the first point
    // (unused: the point is animated) are on the line between its tangents, which the inference marked broken
    QString text = QString::fromUtf8( NatronTest::readFile( dir + QString::fromUtf8("Old.ntp") ) );
    const QString cpTag = QString::fromUtf8("<CP class_id=");
    const int cp = text.indexOf(cpTag);
    ASSERT_GE(cp, 0);
    const int tagEnd = text.indexOf(QLatin1Char('>'), cp);
    QString tag = text.mid(cp, tagEnd - cp);
    ASSERT_TRUE( tag.contains( QString::fromUtf8("version=\"6\"") ) ) << tag.toStdString();
    tag.replace( QString::fromUtf8("version=\"6\""), QString::fromUtf8("version=\"4\"") );
    text.replace(cp, tagEnd - cp, tag);
    const QString zero = QString::fromUtf8("0.00000000000000000e+00");
    for (const char * element : { "X", "Right_X" }) {
        const QString value = QString::fromUtf8("<%1>%2</%1>").arg( QString::fromUtf8(element), zero );
        const int at = text.indexOf(value, cp);
        ASSERT_GE(at, 0) << element;
        text.replace( at, value.size(), QString::fromUtf8("<%1>%2</%1>").arg( QString::fromUtf8(element), QString::fromUtf8( (element[0] == 'X') ? "1" : "2" ) ) );
    }
    const int brokenCount = text.count( QString::fromUtf8("<Broken>") );
    ASSERT_GT(brokenCount, 0);
    text.remove( QRegularExpression( QString::fromUtf8("[ \t]*<Broken>[01]</Broken>\r?\n") ) );
    ASSERT_EQ( 0, text.count( QString::fromUtf8("<Broken>") ) );
    text.remove( QRegularExpression( QString::fromUtf8("[ \t]*<OpenSpline(Width|Feather)>[^<]*</OpenSpline(Width|Feather)>\r?\n") ) );
    ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8("Old.ntp"), text.toUtf8() ) );

    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("Old.ntp") ) );
    roto = project->getNodeByName(name);
    ASSERT_TRUE( roto && roto->getRotoContext() );
    const std::list<RotoDrawableItemPtr> items = roto->getRotoContext()->getCurvesByRenderOrder();
    ASSERT_EQ( 1u, items.size() );
    shape = std::dynamic_pointer_cast<Bezier>( items.front() );
    ASSERT_TRUE(shape);
    ASSERT_EQ( 3, shape->getControlPointsCount() );
    for (int i = 0; i < 3; ++i) {
        EXPECT_FALSE( shape->isPointBroken(false, i) ) << i;
        EXPECT_FALSE( shape->isPointBroken(true, i) ) << i;
    }
    shape.reset();
    roto.reset();
}

// A control point saved before the width and feather of the ribbon of an open shape were (BezierCP version 5, Natron
// 2.5) loads with the shape's width and no feather, and keeps the rest of its state (its broken tangents) (#2330).
TEST(ProjectPythonRoundTrip, RotoPointsOfNatron25HaveTheShapeWidth)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    RotoContextPtr context = roto->getRotoContext();
    ASSERT_TRUE(context);
    BezierPtr shape = context->makeBezier(10., 10., "Bezier", 0., true /*open*/);
    ASSERT_TRUE(shape);
    shape->addControlPoint(50., 20., 0.);
    shape->addControlPoint(50., 50., 0.);
    shape->setPointBroken(false, 1, true);
    context->clearSelection(RotoItem::eSelectionReasonOther);
    shape.reset();
    context.reset();
    const std::string name = roto->getScriptName();
    roto.reset();
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("Old.ntp"), &savedPath, eProjectFileFormatText ) );

    // the file of Natron 2.5: version 5 of the points, without the OpenSplineWidth and OpenSplineFeather elements
    QString text = QString::fromUtf8( NatronTest::readFile( dir + QString::fromUtf8("Old.ntp") ) );
    const QString cpTag = QString::fromUtf8("<CP class_id=");
    const int cp = text.indexOf(cpTag);
    ASSERT_GE(cp, 0);
    const int tagEnd = text.indexOf(QLatin1Char('>'), cp);
    QString tag = text.mid(cp, tagEnd - cp);
    ASSERT_TRUE( tag.contains( QString::fromUtf8("version=\"6\"") ) ) << tag.toStdString();
    tag.replace( QString::fromUtf8("version=\"6\""), QString::fromUtf8("version=\"5\"") );
    text.replace(cp, tagEnd - cp, tag);
    ASSERT_GT( text.count( QString::fromUtf8("<OpenSplineWidth>") ), 0 );
    text.remove( QRegularExpression( QString::fromUtf8("[ \t]*<OpenSpline(Width|Feather)>[^<]*</OpenSpline(Width|Feather)>\r?\n") ) );
    ASSERT_EQ( 0, text.count( QString::fromUtf8("<OpenSpline") ) );
    ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8("Old.ntp"), text.toUtf8() ) );

    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("Old.ntp") ) );
    roto = project->getNodeByName(name);
    ASSERT_TRUE( roto && roto->getRotoContext() );
    const std::list<RotoDrawableItemPtr> items = roto->getRotoContext()->getCurvesByRenderOrder();
    ASSERT_EQ( 1u, items.size() );
    shape = std::dynamic_pointer_cast<Bezier>( items.front() );
    ASSERT_TRUE(shape);
    ASSERT_EQ( 3, shape->getControlPointsCount() );
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ( 1., shape->getPointOpenSplineWidth(i) ) << i;
        EXPECT_EQ( 0., shape->getPointOpenSplineFeather(i) ) << i;
        EXPECT_EQ( i == 1, shape->isPointBroken(false, i) ) << i;
    }
    shape.reset();
    roto.reset();
}

// BezierCurve.setPointBroken() and setFeatherPointBroken() break the tangents of a point from Python, which
// setPointAtIndex() can't do: the tangents it sets are realigned with the point unless they are broken (#2414). The
// functions that take the index of a point raise IndexError for an index out of range: they threw a C++ exception
// through the interpreter, or (getControlPointPosition(), addControlPointOnSegment() after the last point of an open
// shape) read a missing point; addControlPointOnSegment(-1) on an open shape added a point on a missing segment.
TEST(PyBezierCurve, SetPointBroken)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    appPTR->getTopLevelInstance()->getProject()->resetProject();
    NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    const std::string script =
        "b = " + appPTR->getTopLevelInstance()->getAppIDString() + "." + roto->getScriptName() + ".getRotoContext().createBezier(10, 10, 0)\n"
        "b.addControlPoint(50, 20)\n"
        "b.addControlPoint(50, 50)\n"
        "b.setCurveFinished(True)\n"
        "b.setPointAtIndex(1, 0, 50, 20, 30, 35, 75, 20)\n"
        "assert not b.isPointBroken(1)\n"
        "assert not b.isFeatherPointBroken(1)\n"
        "p = b.getControlPointPosition(1, 0)\n"
        "assert p[2:4] != (30.0, 35.0), p\n" // realigned
        "b.setPointBroken(1, True)\n"
        "assert b.isPointBroken(1)\n"
        "assert not b.isFeatherPointBroken(1)\n"
        "p = b.getControlPointPosition(1, 0)\n"
        "assert p == (50.0, 20.0, 30.0, 35.0, 75.0, 20.0), p\n"
        "b.setFeatherPointBroken(1, True)\n"
        "assert b.isFeatherPointBroken(1)\n"
        "b.setPointBroken(1, False)\n"
        "assert not b.isPointBroken(1)\n"
        "bad = [lambda: b.setPointBroken(3, True), lambda: b.isPointBroken(-1), lambda: b.setFeatherPointBroken(3, True),\n"
        "       lambda: b.isFeatherPointBroken(3), lambda: b.getControlPointPosition(3, 0), lambda: b.getFeatherPointPosition(-1, 0),\n"
        "       lambda: b.setPointAtIndex(3, 0, 0, 0, 0, 0, 0, 0), lambda: b.setFeatherPointAtIndex(-1, 0, 0, 0, 0, 0, 0, 0),\n"
        "       lambda: b.movePointByIndex(3, 0, 1, 1), lambda: b.moveFeatherByIndex(3, 0, 1, 1),\n"
        "       lambda: b.moveLeftBezierPoint(3, 0, 1, 1), lambda: b.moveRightBezierPoint(-1, 0, 1, 1),\n"
        "       lambda: b.addControlPointOnSegment(-2, 0.5), lambda: b.addControlPointOnSegment(3, 0.5)]\n"
        "for i, f in enumerate(bad):\n"
        "    try:\n"
        "        f()\n"
        "    except IndexError:\n"
        "        continue\n"
        "    raise AssertionError('no IndexError for call %d' % i)\n"
        "assert b.getNumControlPoints() == 3\n"
        // a shape that is not finished has no segment from its last point to the first (its last point, or -1)
        "o = " + appPTR->getTopLevelInstance()->getAppIDString() + "." + roto->getScriptName() + ".getRotoContext().createBezier(0, 0, 0)\n"
        "o.addControlPoint(10, 0)\n"
        "for i in (1, -1):\n"
        "    try:\n"
        "        o.addControlPointOnSegment(i, 0.5)\n"
        "    except IndexError:\n"
        "        continue\n"
        "    raise AssertionError('no IndexError for segment %d of an open shape' % i)\n"
        "assert o.getNumControlPoints() == 2\n"
        "o.addControlPointOnSegment(0, 0.5)\n"
        "assert o.getNumControlPoints() == 3\n"
        // the ribbon of an open shape at a point: its width (a multiplier, 1 by default) and feather (0 by default)
        "assert o.getPointOpenSplineWidth(1) == 1.0 and o.getPointOpenSplineFeather(1) == 0.0\n"
        "o.setPointOpenSplineWidth(1, 2.5)\n"
        "o.setPointOpenSplineFeather(1, 4)\n"
        "assert o.getPointOpenSplineWidth(1) == 2.5 and o.getPointOpenSplineFeather(1) == 4.0\n"
        "assert o.getPointOpenSplineWidth(0) == 1.0\n"
        "for f in (lambda: o.setPointOpenSplineWidth(3, 1), lambda: o.getPointOpenSplineWidth(-1),\n"
        "          lambda: o.setPointOpenSplineFeather(3, 1), lambda: o.getPointOpenSplineFeather(3)):\n"
        "    try:\n"
        "        f()\n"
        "    except IndexError:\n"
        "        continue\n"
        "    raise AssertionError('no IndexError for an open-spline point out of range')\n"
        // negative and non-finite values raise ValueError
        "for f in (lambda: o.setPointOpenSplineWidth(1, -1), lambda: o.setPointOpenSplineFeather(1, float('nan')),\n"
        "          lambda: o.setPointOpenSplineWidth(1, float('inf'))):\n"
        "    try:\n"
        "        f()\n"
        "    except ValueError:\n"
        "        continue\n"
        "    raise AssertionError('no ValueError for a bad open-spline value')\n"
        "assert o.getPointOpenSplineWidth(1) == 2.5 and o.getPointOpenSplineFeather(1) == 4.0\n"
        "del b, o\n";
    std::string err, output;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, &output) ) << err << output;
    roto.reset();
}

// Shapes saved while they are selected keep their own values: those that differed when they were selected together,
// and a part of a color (its green) that a script set on one of them, which stopped following the panel. The project
// writes no link of the shapes to the parameters of the node (#2509).
TEST(ProjectPythonRoundTrip, SelectedRotoShapesKeepTheirValues)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        appPTR->getTopLevelInstance()->getProject()->resetProject();
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE(roto);
        RotoContextPtr context = roto->getRotoContext();
        ASSERT_TRUE(context);
        std::string names[2];
        BezierPtr shapes[2];
        for (int i = 0; i < 2; ++i) {
            shapes[i] = context->makeBezier(10., 10., "Bezier", 0., false);
            ASSERT_TRUE(shapes[i]);
            shapes[i]->addControlPoint(50., 10., 0.);
            shapes[i]->addControlPoint(50., 50., 0.);
            shapes[i]->setCurveFinished(true);
            names[i] = shapes[i]->getScriptName();
        }
        context->clearSelection(RotoItem::eSelectionReasonOther);
        shapes[0]->getOpacityKnob()->setValue(0.3);
        shapes[1]->getOpacityKnob()->setValue(0.7);
        for (const BezierPtr& shape : shapes) {
            context->select(shape, RotoItem::eSelectionReasonOther);
        }
        shapes[0]->getColorKnob()->setValue(0.25, ViewSpec::current(), 1);
        shapes[0].reset();
        shapes[1].reset();
        context.reset();
        const std::string name = roto->getScriptName();
        roto.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        roto = appPTR->getTopLevelInstance()->getProject()->getNodeByName(name);
        ASSERT_TRUE( roto && roto->getRotoContext() );
        context = roto->getRotoContext();
        for (int i = 0; i < 2; ++i) {
            shapes[i] = std::dynamic_pointer_cast<Bezier>( context->getItemByName(names[i]) );
            ASSERT_TRUE(shapes[i]) << names[i];
        }
        const auto check = [&](const char* when) {
            SCOPED_TRACE(when);
            EXPECT_DOUBLE_EQ( 0.3, shapes[0]->getOpacity(0.) );
            EXPECT_DOUBLE_EQ( 0.7, shapes[1]->getOpacity(0.) );
            double color[3];
            shapes[0]->getColor(0., color);
            EXPECT_DOUBLE_EQ(1., color[0]);
            EXPECT_DOUBLE_EQ(0.25, color[1]);
            shapes[1]->getColor(0., color);
            EXPECT_DOUBLE_EQ(1., color[1]);
        };
        check("loaded");
        context->clearSelection(RotoItem::eSelectionReasonOther);
        check("deselected");
        for (const BezierPtr& shape : shapes) {
            for (const KnobIPtr& knob : shape->getKnobs()) {
                for (int d = 0; d < knob->getDimension(); ++d) {
                    EXPECT_FALSE( knob->isSlave(d) ) << shape->getScriptName() << "." << knob->getName() << "[" << d << "]";
                }
            }
        }
        shapes[0].reset();
        shapes[1].reset();
        context.reset();
        roto.reset();
    }
}

// The selection of the shapes, strokes and layers of a Roto or RotoPaint node is kept, in both formats, in its order,
// with the parameters of the selected items following the node's; a layer saved selected alone is loaded alone. A
// Python project selected nothing (Python had no function to select an item), and a .ntp didn't select a stroke again
// (#2455).
TEST(ProjectPythonRoundTrip, RotoSelectionIsKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE, PLUGINID_OFX_CONSTANT }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        appPTR->getTopLevelInstance()->getProject()->resetProject();
        NodePtr paint = NatronTest::createNode(PLUGINID_NATRON_ROTOPAINT);
        ASSERT_TRUE(paint);
        RotoContextPtr context = paint->getRotoContext();
        ASSERT_TRUE(context);
        std::vector<std::string> names;
        for (int i = 0; i < 3; ++i) {
            BezierPtr shape = context->makeBezier(10. * i, 10., "Bezier", 0., false);
            ASSERT_TRUE(shape);
            shape->addControlPoint(50., 10., 0.);
            shape->addControlPoint(50., 50., 0.);
            shape->setCurveFinished(true);
            names.push_back( shape->getScriptName() );
        }
        RotoStrokeItemPtr stroke = context->makeStroke(eRotoStrokeTypeSolid, "Solid", false);
        ASSERT_TRUE(stroke);
        stroke->addStroke( { RotoPoint(10., 10., 1., 0.), RotoPoint(100., 10., 1., 0.1) } );
        stroke->setStrokeFinished();
        names.push_back( stroke->getScriptName() );
        stroke.reset();
        // a layer, selected alone as a script leaves it (its shape, made in it, is not selected)
        RotoLayerPtr layer = context->addLayer();
        ASSERT_TRUE(layer);
        BezierPtr inLayer = context->makeBezier(10., 60., "Bezier", 0., false);
        ASSERT_TRUE(inLayer);
        inLayer->addControlPoint(50., 60., 0.);
        inLayer->addControlPoint(50., 90., 0.);
        inLayer->setCurveFinished(true);
        ASSERT_EQ( layer, inLayer->getParentLayer() );
        names.push_back( layer->getScriptName() );
        names.push_back( inLayer->getScriptName() );
        layer.reset();
        inLayer.reset();
        // the stroke, the third shape, the layer and the first shape, in that order
        const std::vector<std::string> selected = { names[3], names[2], names[4], names[0] };
        context->clearSelection(RotoItem::eSelectionReasonOther);
        for (const std::string& name : selected) {
            context->selectAlone(context->getItemByName(name), RotoItem::eSelectionReasonOther);
        }
        {
            std::vector<std::string> before;
            for (const RotoItemPtr& item : context->getSelectedItems()) {
                before.push_back( item->getScriptName() );
            }
            ASSERT_EQ(selected, before);
        }
        context.reset();
        const std::string name = paint->getScriptName();
        paint.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        paint = appPTR->getTopLevelInstance()->getProject()->getNodeByName(name);
        ASSERT_TRUE( paint && paint->getRotoContext() );
        context = paint->getRotoContext();
        std::vector<std::string> loaded;
        for (const RotoItemPtr& item : context->getSelectedItems()) {
            loaded.push_back( item->getScriptName() );
        }
        EXPECT_EQ(selected, loaded);
        // the first selected shape follows the node's parameters, the shape that was not selected doesn't
        BezierPtr first = std::dynamic_pointer_cast<Bezier>( context->getItemByName(names[2]) );
        BezierPtr other = std::dynamic_pointer_cast<Bezier>( context->getItemByName(names[1]) );
        ASSERT_TRUE(first && other);
        EXPECT_TRUE( first->getOpacityKnob()->isSlave(0) );
        EXPECT_FALSE( other->getOpacityKnob()->isSlave(0) );
        // nor does the shape of the selected layer
        BezierPtr layerShape = std::dynamic_pointer_cast<Bezier>( context->getItemByName(names[5]) );
        ASSERT_TRUE(layerShape);
        EXPECT_FALSE( layerShape->getOpacityKnob()->isSlave(0) );
        first.reset();
        other.reset();
        layerShape.reset();
        context.reset();
        paint.reset();
    }
}

// The expressions of the parameters of Roto shapes (#3156) are saved and loaded, in both formats: one that reads a node
// created after the Roto node (restored once all the nodes exist), a multi-line one on one dimension of a color, one
// that the node's parameter gave to the shape selected when the project was saved, and one of a shape in a deactivated
// layer.
TEST(ProjectPythonRoundTrip, RotoShapeExpressionsAreKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        appPTR->getTopLevelInstance()->getProject()->resetProject();
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        NodePtr other = NatronTest::createNode(PLUGINID_OFX_MERGE);
        ASSERT_TRUE(roto && other);
        KnobDoublePtr otherMix = std::dynamic_pointer_cast<KnobDouble>( other->getKnobByName("mix") );
        ASSERT_TRUE(otherMix);
        otherMix->setValue(0.4);
        RotoContextPtr context = roto->getRotoContext();
        ASSERT_TRUE(context);
        std::string names[2];
        BezierPtr shapes[2];
        for (int i = 0; i < 2; ++i) {
            shapes[i] = context->makeBezier(10., 10., "Bezier", 0., false);
            ASSERT_TRUE(shapes[i]);
            shapes[i]->addControlPoint(50., 10., 0.);
            shapes[i]->addControlPoint(50., 50., 0.);
            shapes[i]->setCurveFinished(true);
            names[i] = shapes[i]->getScriptName();
        }
        context->clearSelection(RotoItem::eSelectionReasonOther);
        RotoLayerPtr layer = context->addLayer();
        ASSERT_TRUE(layer);
        context->select(layer, RotoItem::eSelectionReasonOther);
        BezierPtr hidden = context->makeBezier(10., 10., "Bezier", 0., false);
        ASSERT_TRUE(hidden);
        hidden->addControlPoint(50., 10., 0.);
        hidden->addControlPoint(50., 50., 0.);
        hidden->setCurveFinished(true);
        ASSERT_EQ( layer, hidden->getParentLayer() );
        const std::string hiddenName = hidden->getScriptName();
        context->clearSelection(RotoItem::eSelectionReasonOther);
        hidden->getOpacityKnob()->setExpression(0, "0.45", false, true);
        layer->setGloballyActivated(false, true);
        hidden.reset();
        layer.reset();
        const std::string readsOther = other->getScriptName() + ".mix.get() / 2";
        shapes[0]->getOpacityKnob()->setExpression(0, readsOther, false, true);
        const std::string multiLine = "x = 0.3\nret = x";
        shapes[0]->getColorKnob()->setExpression(1, multiLine, true, true);
        context->select(shapes[1], RotoItem::eSelectionReasonOther);
        KnobIPtr panelOpacity = roto->getKnobByName("opacity");
        ASSERT_TRUE(panelOpacity);
        panelOpacity->setExpression(0, "0.6", false, true);
        ASSERT_EQ( "0.6", shapes[1]->getOpacityKnob()->getExpression(0) );
        shapes[0].reset();
        shapes[1].reset();
        context.reset();
        panelOpacity.reset();
        otherMix.reset();
        const std::string name = roto->getScriptName();
        roto.reset();
        other.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        roto = appPTR->getTopLevelInstance()->getProject()->getNodeByName(name);
        ASSERT_TRUE( roto && roto->getRotoContext() );
        context = roto->getRotoContext();
        for (int i = 0; i < 2; ++i) {
            shapes[i] = std::dynamic_pointer_cast<Bezier>( context->getItemByName(names[i]) );
            ASSERT_TRUE(shapes[i]) << names[i];
        }
        context->clearSelection(RotoItem::eSelectionReasonOther);
        EXPECT_EQ( readsOther, shapes[0]->getOpacityKnob()->getExpression(0) );
        EXPECT_TRUE( shapes[0]->getOpacityKnob()->isExpressionValid(0, NULL) );
        EXPECT_DOUBLE_EQ( 0.2, shapes[0]->getOpacity(0.) );
        EXPECT_EQ( multiLine, shapes[0]->getColorKnob()->getExpression(1) );
        EXPECT_TRUE( shapes[0]->getColorKnob()->isExpressionUsingRetVariable(1) );
        EXPECT_EQ( "", shapes[0]->getColorKnob()->getExpression(0) );
        double color[3];
        shapes[0]->getColor(0., color);
        EXPECT_DOUBLE_EQ(0.3, color[1]);
        EXPECT_EQ( "0.6", shapes[1]->getOpacityKnob()->getExpression(0) );
        EXPECT_DOUBLE_EQ( 0.6, shapes[1]->getOpacity(0.) );
        hidden = std::dynamic_pointer_cast<Bezier>( context->getItemByName(hiddenName) );
        ASSERT_TRUE(hidden) << hiddenName;
        EXPECT_FALSE( hidden->isGloballyActivated() ) << "the deactivated layer";
        EXPECT_EQ( "0.45", hidden->getOpacityKnob()->getExpression(0) ) << "the shape of the deactivated layer";
        EXPECT_DOUBLE_EQ( 0.45, hidden->getOpacity(0.) ) << "the shape of the deactivated layer";
        hidden.reset();
        shapes[0].reset();
        shapes[1].reset();
        context.reset();
        roto.reset();
    }
}

// A clone (Clone Nodes, MasterNode in the .ntp) stays a clone, whose parameters follow its original's, also a
// parameter that the user unlinked from the original stays unlinked, with its own value. A Python project wrote
// the links of the parameters only: the clone was a copy, shown as such, which Declone didn't apply to (#2016).
TEST(ProjectPythonRoundTrip, ClonesAreKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        appPTR->getTopLevelInstance()->getProject()->resetProject();
        NodePtr original = NatronTest::createNode(PLUGINID_OFX_MERGE);
        NodePtr clone = NatronTest::createNode(PLUGINID_OFX_MERGE);
        ASSERT_TRUE(original && clone);
        // as Clone Nodes
        clone->getEffectInstance()->slaveAllKnobs(original->getEffectInstance().get(), false);
        ASSERT_EQ( original, clone->getMasterNode() );
        KnobDoublePtr cloneMix = std::dynamic_pointer_cast<KnobDouble>( clone->getKnobByName("mix") );
        ASSERT_TRUE(cloneMix);
        ASSERT_EQ( original->getKnobByName("mix"), cloneMix->getMaster(0).second );
        // unlinked by the user, with its own value
        cloneMix->unSlave(0, false);
        cloneMix->setValue(0.25);
        cloneMix.reset();
        const std::string originalName = original->getScriptName();
        const std::string cloneName = clone->getScriptName();
        original.reset();
        clone.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
        original = project->getNodeByName(originalName);
        clone = project->getNodeByName(cloneName);
        ASSERT_TRUE(original && clone);
        EXPECT_EQ( original, clone->getMasterNode() );
        cloneMix = std::dynamic_pointer_cast<KnobDouble>( clone->getKnobByName("mix") );
        ASSERT_TRUE(cloneMix);
        EXPECT_FALSE( cloneMix->getMaster(0).second );
        EXPECT_EQ( 0.25, cloneMix->getValue(0) );
        KnobIPtr originalOperation = original->getKnobByName("operation");
        KnobIPtr cloneOperation = clone->getKnobByName("operation");
        ASSERT_TRUE(originalOperation && cloneOperation);
        EXPECT_EQ( originalOperation, cloneOperation->getMaster(0).second );
        cloneMix.reset();
        originalOperation.reset();
        cloneOperation.reset();
        original.reset();
        clone.reset();
    }
}

// Effect.setCloneOf() makes a clone as Clone Nodes, or an ordinary node again as Declone, and getCloneOf() returns
// the original (#2016: a Python project writes clones with it)
TEST(ProjectPythonRoundTrip, SetCloneOf)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE, PLUGINID_OFX_CONSTANT }, "openfx-misc") ) {
        return;
    }
    typedef NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::Effect PyEffect;
    const NatronTest::ProjectResetScope resetProject;
    appPTR->getTopLevelInstance()->getProject()->resetProject();
    NodePtr original = NatronTest::createNode(PLUGINID_OFX_MERGE);
    NodePtr clone = NatronTest::createNode(PLUGINID_OFX_MERGE);
    NodePtr third = NatronTest::createNode(PLUGINID_OFX_MERGE);
    NodePtr other = NatronTest::createNode(PLUGINID_OFX_CONSTANT);
    ASSERT_TRUE(original && clone && third && other);
    PyEffect originalEffect(original), cloneEffect(clone), thirdEffect(third), otherEffect(other);

    EXPECT_FALSE( cloneEffect.setCloneOf(&otherEffect) ); // another plug-in
    EXPECT_FALSE( cloneEffect.setCloneOf(&cloneEffect) );
    EXPECT_FALSE( clone->getMasterNode() );
    ASSERT_TRUE( cloneEffect.setCloneOf(&originalEffect) );
    EXPECT_EQ( original, clone->getMasterNode() );
    KnobIPtr cloneOperation = clone->getKnobByName("operation");
    ASSERT_TRUE(cloneOperation);
    EXPECT_EQ( original->getKnobByName("operation"), cloneOperation->getMaster(0).second );
    EXPECT_FALSE( originalEffect.setCloneOf(&thirdEffect) ); // a node that has clones
    EXPECT_FALSE( thirdEffect.setCloneOf(&cloneEffect) ); // a clone of a clone
    EXPECT_FALSE( original->getMasterNode() );
    EXPECT_FALSE( third->getMasterNode() );
    PyEffect* cloneOf = cloneEffect.getCloneOf();
    ASSERT_TRUE(cloneOf);
    EXPECT_TRUE(*cloneOf == originalEffect);
    delete cloneOf;
    EXPECT_EQ( nullptr, originalEffect.getCloneOf() );

    EXPECT_TRUE( cloneEffect.setCloneOf(NULL) ); // Declone
    EXPECT_FALSE( clone->getMasterNode() );
    EXPECT_FALSE( cloneOperation->getMaster(0).second );
    EXPECT_EQ( nullptr, cloneEffect.getCloneOf() );

    // a user parameter of the original that this node has with other dimensions, or of another type: the links would
    // read dimensions that one of them doesn't have, or values of another type, as Param.slaveTo() refuses
    NodePtr withDouble = NatronTest::createNode(PLUGINID_OFX_MERGE);
    NodePtr withDouble2D = NatronTest::createNode(PLUGINID_OFX_MERGE);
    NodePtr withString = NatronTest::createNode(PLUGINID_OFX_MERGE);
    ASSERT_TRUE(withDouble && withDouble2D && withString);
    PyEffect withDoubleEffect(withDouble), withDouble2DEffect(withDouble2D), withStringEffect(withString);
    delete withDoubleEffect.createDoubleParam( QString::fromUtf8("foo"), QString::fromUtf8("Foo") );
    delete withDouble2DEffect.createDouble2DParam( QString::fromUtf8("foo"), QString::fromUtf8("Foo") );
    delete withStringEffect.createStringParam( QString::fromUtf8("foo"), QString::fromUtf8("Foo") );
    EXPECT_FALSE( withDouble2DEffect.setCloneOf(&withDoubleEffect) );
    EXPECT_FALSE( withDoubleEffect.setCloneOf(&withDouble2DEffect) );
    EXPECT_FALSE( withStringEffect.setCloneOf(&withDoubleEffect) );
    EXPECT_FALSE( withDouble2D->getMasterNode() );
    EXPECT_FALSE( withDouble->getMasterNode() );
    EXPECT_FALSE( withString->getMasterNode() );
}

// The state that a plug-in or Natron gives the parameters of a new node, which differs from the one of a node loaded
// from an .ntp (#2006):
// - the parameters of the selected shapes of a Roto node are disabled without a selection, and the .ntp loader
//   makes it their default (RotoContext::load()): a new node had them enabled by default, so that a Python
//   project's node was saved with their state;
// - ColorLookup shows its Display when its instance is created with hasBackgroundInteract (set by the GUI, saved
//   in the project): a Python project sets it after creating the node, and wrote the Display's state only if it
//   differed from the default, so the Display stayed hidden.
TEST(ProjectPythonRoundTrip, StateThatPlugInsSetIsKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE, "net.sf.openfx.ColorLookupPlugin" }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        appPTR->getTopLevelInstance()->getProject()->resetProject();
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        NodePtr lookup = NatronTest::createNode("net.sf.openfx.ColorLookupPlugin");
        ASSERT_TRUE(roto && lookup);
        RotoContextPtr context = roto->getRotoContext();
        ASSERT_TRUE(context);
        BezierPtr shape = context->makeBezier(10., 10., "Bezier", 0., false);
        ASSERT_TRUE(shape);
        shape->addControlPoint(50., 10., 0.);
        shape->setCurveFinished(true);
        context->clearSelection(RotoItem::eSelectionReasonOther);
        shape.reset();
        context.reset();
        // as loaded from a project saved with a GUI
        KnobBoolPtr hasBackground = std::dynamic_pointer_cast<KnobBool>( lookup->getKnobByName("hasBackgroundInteract") );
        KnobIPtr display = lookup->getKnobByName("backgroundDisplay");
        ASSERT_TRUE(hasBackground && display);
        ASSERT_TRUE( display->getIsSecret() ); // no GUI
        hasBackground->setValue(true);
        display->setSecret(false);
        display->setEnabled(0, true);
        hasBackground.reset();
        display.reset();
        const std::string rotoName = roto->getScriptName();
        const std::string lookupName = lookup->getScriptName();
        roto.reset();
        lookup.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        for (const char* name : { "resetTransform", "resetTransformCenter", "RotoTransformInteractive" }) {
            KnobIPtr knob = knobOf(rotoName, name);
            ASSERT_TRUE(knob) << name;
            EXPECT_FALSE( knob->isEnabled(0) ) << name;
            EXPECT_FALSE( knob->isDefaultEnabled(0) ) << name;
            EXPECT_FALSE( knob->hasModificationsForSerialization() ) << name;
        }
        display = knobOf(lookupName, "backgroundDisplay");
        ASSERT_TRUE(display);
        EXPECT_FALSE( display->getIsSecret() );
        EXPECT_TRUE( display->isEnabled(0) );
        display.reset();
    }
}

// The size of a node whose format is chosen in a menu (Reformat), which Natron sets from the format: it was not
// counted as a change from its default, so that neither an .ntp nor a Python project saved it, and a Python project,
// which sets the format, then the same size, lost it in the project saved again from it (#2017)
TEST(ProjectPythonRoundTrip, FormatSizeIsSaved)
{
    if ( !NatronTest::requirePlugins({ "net.sf.openfx.Reformat" }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        appPTR->getTopLevelInstance()->getProject()->resetProject();
        NodePtr reformat = NatronTest::createNode("net.sf.openfx.Reformat");
        ASSERT_TRUE(reformat);
        KnobChoicePtr format = std::dynamic_pointer_cast<KnobChoice>( reformat->getKnobByName(kNatronParamFormatChoice) );
        KnobIntPtr size = std::dynamic_pointer_cast<KnobInt>( reformat->getKnobByName(kNatronParamFormatSize) );
        ASSERT_TRUE(format && size);
        ASSERT_GT(format->getNumEntries(), 1);
        format->setValue( (format->getValue() == 0) ? 1 : 0 );
        const int width = size->getValue(0);
        const int height = size->getValue(1);
        ASSERT_TRUE( width != size->getDefaultValue(0) || height != size->getDefaultValue(1) );
        ASSERT_TRUE( size->hasModificationsForSerialization() );
        format.reset();
        size.reset();
        const std::string name = reformat->getScriptName();
        reformat.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        size = std::dynamic_pointer_cast<KnobInt>( knobOf(name, kNatronParamFormatSize) );
        ASSERT_TRUE(size);
        EXPECT_EQ( width, size->getValue(0) );
        EXPECT_EQ( height, size->getValue(1) );
        EXPECT_TRUE( size->hasModificationsForSerialization() ); // saved by the .ntp
        size.reset();
    }
}

// The curves of a parametric parameter at their default (ColorCorrect's Tone Ranges) are not a change: a new node
// counted them as one, so that an .ntp saved them, but not a Python project, which set them again (#2017)
TEST(ProjectPythonRoundTrip, DefaultCurvesAreNotChanges)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_COLORCORRECT }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        appPTR->getTopLevelInstance()->getProject()->resetProject();
        NodePtr colorCorrect = NatronTest::createNode(PLUGINID_OFX_COLORCORRECT);
        ASSERT_TRUE(colorCorrect);
        KnobParametricPtr toneRanges = std::dynamic_pointer_cast<KnobParametric>( colorCorrect->getKnobByName("toneRanges") );
        ASSERT_TRUE(toneRanges);
        ASSERT_GT(toneRanges->getParametricCurve(0)->getKeyFramesCount(), 0);
        EXPECT_FALSE( toneRanges->hasModificationsForSerialization() );
        const KeyFrameSet keys = toneRanges->getParametricCurve(0)->getKeyFrames_mt_safe();
        toneRanges.reset();
        const std::string name = colorCorrect->getScriptName();
        colorCorrect.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        toneRanges = std::dynamic_pointer_cast<KnobParametric>( knobOf(name, "toneRanges") );
        ASSERT_TRUE(toneRanges);
        EXPECT_FALSE( toneRanges->hasModificationsForSerialization() );
        EXPECT_TRUE( keys == toneRanges->getParametricCurve(0)->getKeyFrames_mt_safe() );
        toneRanges.reset();
    }
}

// The channel of a connected mask: a Python project chooses it before it connects the mask, when the menu has no
// channel yet, and the channel was replaced with the alpha when the mask was connected (#2017)
TEST(ProjectPythonRoundTrip, MaskChannelIsKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE, PLUGINID_OFX_CONSTANT }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const std::string red = ImagePlaneDesc::getRGBAComponents().getChannelOption(0).id;

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        appPTR->getTopLevelInstance()->getProject()->resetProject();
        NodePtr merge = NatronTest::createNode(PLUGINID_OFX_MERGE);
        NodePtr constant = NatronTest::createNode(PLUGINID_OFX_CONSTANT);
        ASSERT_TRUE(merge && constant);
        int maskInput = -1;
        for (int i = 0; i < merge->getNInputs(); ++i) {
            if (merge->getInputLabel(i) == "Mask") {
                maskInput = i;
            }
        }
        ASSERT_GE(maskInput, 0);
        ASSERT_TRUE( merge->connectInput(constant, maskInput) );
        KnobChoicePtr channel = std::dynamic_pointer_cast<KnobChoice>( merge->getKnobByName("maskChannel_Mask") );
        ASSERT_TRUE(channel);
        channel->setValueFromID(red, 0);
        ASSERT_EQ( red, channel->getActiveEntry().id );
        channel.reset();
        const std::string name = merge->getScriptName();
        merge.reset();
        constant.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        channel = std::dynamic_pointer_cast<KnobChoice>( knobOf(name, "maskChannel_Mask") );
        ASSERT_TRUE(channel);
        EXPECT_EQ( red, channel->getActiveEntry().id );
        EXPECT_TRUE( channel->hasModificationsForSerialization() );
        channel.reset();
    }
}

// The order of the pages of a PyPlug instance, which its PyPlug creates in its own order: the .ntp restores the saved
// order, and a Python project wrote it for every node but PyPlug instances (#2018)
TEST(ProjectPythonRoundTrip, PyPlugPageOrderIsKept)
{
    const char* const pyPlugID = "net.natron.test.BundlePyPlug"; // Tests/data/ofx-bundle-pyplugs
    Plugin* plugin = 0;
    try {
        plugin = appPTR->getPluginBinary(QString::fromUtf8(pyPlugID), -1, -1, false);
    } catch (...) {
    }
    if (!plugin) {
        NatronTest::skip("the PyPlug of the test plug-in bundle (NatronTestPlugin.ofx.bundle) was not loaded");

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        appPTR->getTopLevelInstance()->getProject()->resetProject();
        NodePtr pyPlug = NatronTest::createNode(pyPlugID);
        ASSERT_TRUE(pyPlug);
        std::list<std::string> pages = pyPlug->getPagesOrder();
        ASSERT_GT(pages.size(), 1u);
        pages.reverse();
        pyPlug->setPagesOrder(pages);
        ASSERT_EQ( pages, pyPlug->getPagesOrder() );
        const std::string name = pyPlug->getScriptName();
        pyPlug.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        pyPlug = appPTR->getTopLevelInstance()->getProject()->getNodeByName(name);
        ASSERT_TRUE(pyPlug);
        EXPECT_EQ( pages, pyPlug->getPagesOrder() );
        pyPlug.reset();
    }
}

// A mask set to None is disabled: a Python project sets the enabled state of the mask, then its channel, and the
// channel set to None enabled the disabled mask again, e.g. on a Radial whose size the project changes (Spaceship's
// Radial1.1), which refreshes the menu of the channel before the script sets it (#2006)
TEST(ProjectPythonRoundTrip, MaskSetToNoneStaysDisabled)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_RADIAL }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        appPTR->getTopLevelInstance()->getProject()->resetProject();
        NodePtr radial = NatronTest::createNode(PLUGINID_OFX_RADIAL);
        ASSERT_TRUE(radial);
        KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( radial->getKnobByName("size") );
        KnobChoicePtr channel = std::dynamic_pointer_cast<KnobChoice>( radial->getKnobByName("maskChannel_Mask") );
        KnobIPtr enabled = radial->getKnobByName("enableMask_Mask");
        ASSERT_TRUE(size && channel && enabled);
        size->setValues(1360., 940., ViewSpec::all(), eValueChangedReasonUserEdited);
        channel->setValue(0); // None
        ASSERT_FALSE( enabled->isEnabled(0) );
        size.reset();
        channel.reset();
        enabled.reset();
        const std::string name = radial->getScriptName();
        radial.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        enabled = knobOf(name, "enableMask_Mask");
        ASSERT_TRUE(enabled);
        EXPECT_FALSE( enabled->isEnabled(0) );
        enabled.reset();
    }
}

// A layer menu that nobody set stays at its default when the plug-in sets its options: a menu whose options while its
// inputs are not connected start with "none", then with the layer of the input (the test plug-in's firstLayer, as
// Shuffle's output layer was in openfx-misc before its color plane stayed without inputs). The options of the new node
// kept "none" as the active entry, a missing option once the inputs were connected, which the .ntp and the .py saved
// as a chosen option, unlike the .ntp of a node created with its inputs, as an .ntp loads it: the .ntp → .py → .ntp
// round trip of the Spaceship projects and of the DropShadow PyPlug, which creates its nodes first, had an outputLayer
// (#2729). The same when the menu is read before the inputs are connected, as the GUI shows it when the panel of a new
// node opens: KnobChoice::getActiveEntry() made "none" the active entry. Shuffle's output layer, whose first option
// with its inputs is the Color plane, is checked too when openfx-misc is there (its options without inputs depend on
// the openfx-misc version).
TEST(ProjectPythonRoundTrip, LayerMenuAtItsDefaultIsNotSaved)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginChoiceRestore, kNatronTestPluginGenerator }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    struct Menu
    {
        const char* pluginID;
        const char* inputID;
        const char* knobName;
        std::string withoutInputs; // the first option without the inputs, if known
        std::string withInputs; // the first option with them
    };
    std::vector<Menu> menus = {
        { kNatronTestPluginChoiceRestore, kNatronTestPluginGenerator, "firstLayer", "none", "x" }
    };
    if ( NatronTest::isPluginAvailable(PLUGINID_OFX_SHUFFLE) && NatronTest::isPluginAvailable(PLUGINID_OFX_CONSTANT) ) {
        menus.push_back( { PLUGINID_OFX_SHUFFLE, PLUGINID_OFX_CONSTANT, "outputLayer", std::string(),
                           ImagePlaneDesc::getRGBAComponents().getPlaneOption().id } );
    }

    for (const Menu& m : menus) {
        for (const bool readFirst : { false, true }) {
            for (const auto& f : kFormats) {
                SCOPED_TRACE(f.fileName);
                SCOPED_TRACE(readFirst ? "read before its inputs are connected" : "not read");
                SCOPED_TRACE(m.pluginID);
                appPTR->getTopLevelInstance()->getProject()->resetProject();
                NodePtr node = NatronTest::createNode(m.pluginID);
                NodePtr input = NatronTest::createNode(m.inputID);
                ASSERT_TRUE(node && input);
                KnobChoicePtr layer = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(m.knobName) );
                ASSERT_TRUE(layer);
                if ( !m.withoutInputs.empty() ) {
                    ASSERT_EQ( m.withoutInputs, layer->getEntryID_mt_safe(0) ); // the options without the inputs
                }
                if (readFirst) {
                    EXPECT_EQ( layer->getEntryID_mt_safe(0), layer->getActiveEntry().id );
                }
                for (int i = 0; i < node->getNInputs(); ++i) {
                    ASSERT_TRUE( node->connectInput(input, i) );
                }
                ASSERT_EQ( m.withInputs, layer->getEntryID_mt_safe(0) );
                EXPECT_EQ( std::string(), layer->getPendingOptionID() );
                // (read before the save without getActiveEntry())
                EXPECT_TRUE( layer->isActiveEntryPresentInEntries() );
                layer.reset();
                const std::string name = node->getScriptName();
                node.reset();
                input.reset();

                ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
                layer = std::dynamic_pointer_cast<KnobChoice>( knobOf(name, m.knobName) );
                ASSERT_TRUE(layer);
                EXPECT_EQ( std::string(), layer->getPendingOptionID() );
                EXPECT_FALSE( layer->hasModificationsForSerialization() );
                EXPECT_EQ( m.withInputs, layer->getActiveEntry().id );
                layer.reset();
            }
        }
    }
}

// The characters outside the Basic Multilingual Plane (two UTF-16 units), in a label and in the value of a String
// parameter: a printable one (an emoji) is written as it is, a non-printable one as its code point (\U escape), and
// both come back. Each unit of the pair was written as a \u escape, a lone surrogate in Python, which lost the
// character (#2270).
TEST(ProjectPythonRoundTrip, CharactersOutsideTheBMPAreKept)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    // U+1F600 GRINNING FACE, and U+1D173 MUSICAL SYMBOL BEGIN BEAM (a format character, not printable)
    const std::string emoji("\xF0\x9F\x98\x80");
    const std::string format("\xF0\x9D\x85\xB3");
    const std::string label = "Dot " + emoji;
    const std::string value = "a" + emoji + "b" + format + "c";

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
        project->resetProject();
        NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT);
        ASSERT_TRUE(dot);
        dot->setLabel(label);
        const std::string name = dot->getScriptName();
        std::string err, output;
        ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                         appPTR->getTopLevelInstance()->getAppIDString() + "." + name + ".createStringParam('natronTestText', 'Text').setValue("
                         "'a\\U0001f600b\\U0001d173c')\n", &err, &output) ) << err;
        dot.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        if (f.format == eProjectFileFormatPython) {
            const QByteArray script = NatronTest::readFile( dir + QString::fromUtf8(f.fileName) );
            EXPECT_FALSE( script.contains("\\ud83d") ) << script.constData();
            EXPECT_TRUE( script.contains( emoji.c_str() ) ) << script.constData();
            EXPECT_TRUE( script.contains("\\U0001d173") ) << script.constData();
        }
        dot = project->getNodeByName(name);
        ASSERT_TRUE(dot);
        EXPECT_EQ( label, dot->getLabel_mt_safe() );
        KnobStringPtr text = std::dynamic_pointer_cast<KnobString>( dot->getKnobByName("natronTestText") );
        ASSERT_TRUE(text);
        EXPECT_EQ( value, text->getValue() );
        text.reset();
        dot.reset();
    }
}

namespace {
// A project in the format of Natron 1.0 (as Natron-Tests' Spaceship_Natron.ntp): Dot1, and Viewer1 with the inputs
// that Natron 1 saved by index, Dot1 on its second input
const char kNatron10ViewerProject[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\" ?>\n"
    "<!DOCTYPE boost_serialization>\n"
    "<boost_serialization signature=\"serialization::archive\" version=\"10\">\n"
    "<Background_project>1</Background_project>\n"
    "<Project class_id=\"0\" tracking_level=\"0\" version=\"2\">\n"
    "<NatronVersion>Natron v1.0.0 from git branch workshop commit 9120b0b3da8e92e6b548c2bb17f417f10666d480  for   Windows 64bit</NatronVersion>\n"
    "<NodesCount>2</NodesCount>\n"
    "<item class_id=\"1\" tracking_level=\"0\" version=\"3\">\n"
    "<Plugin_label>Dot1</Plugin_label><Plugin_id>fr.inria.built-in.Dot</Plugin_id>\n"
    "<Plugin_major_version>1</Plugin_major_version><Plugin_minor_version>0</Plugin_minor_version><KnobsCount>0</KnobsCount>\n"
    "<Inputs_map class_id=\"2\" tracking_level=\"0\" version=\"0\"><count>1</count><item_version>0</item_version><item></item></Inputs_map>\n"
    "<KnobsAge>1</KnobsAge><MasterNode></MasterNode><HasRotoContext>0</HasRotoContext><MultiInstanceParent></MultiInstanceParent>\n"
    "</item>\n"
    "<item>\n"
    "<Plugin_label>Viewer1</Plugin_label><Plugin_id>fr.inria.built-in.Viewer</Plugin_id>\n"
    "<Plugin_major_version>1</Plugin_major_version><Plugin_minor_version>0</Plugin_minor_version><KnobsCount>0</KnobsCount>\n"
    "<Inputs_map><count>3</count><item_version>0</item_version><item></item><item>Dot1</item><item></item></Inputs_map>\n"
    "<KnobsAge>1</KnobsAge><MasterNode></MasterNode><HasRotoContext>0</HasRotoContext><MultiInstanceParent></MultiInstanceParent>\n"
    "</item>\n"
    "<ProjectKnobsCount>0</ProjectKnobsCount>\n"
    "<AdditionalFormats class_id=\"3\" tracking_level=\"0\" version=\"0\"><count>0</count><item_version>0</item_version></AdditionalFormats>\n"
    "<Timeline_current_time>1</Timeline_current_time><Timeline_left_bound>1</Timeline_left_bound><Timeline_right_bound>100</Timeline_right_bound>\n"
    "<NodeCounters class_id=\"4\" tracking_level=\"0\" version=\"0\"><count>0</count><item_version>0</item_version></NodeCounters>\n"
    "<CreationDate>1407000000000</CreationDate>\n"
    "</Project>\n"
    "</boost_serialization>\n";

// The inputs of the Viewer named name that the project keeps without creating it, by label; "missing" if it keeps no
// such Viewer, "old inputs" if it keeps inputs by index
std::map<std::string, std::string>
keptViewerInputs(const std::string& name)
{
    const std::list<NodeSerializationPtr> viewers = appPTR->getTopLevelInstance()->getProject()->getViewersWithoutGui();
    for (std::list<NodeSerializationPtr>::const_iterator it = viewers.begin(); it != viewers.end(); ++it) {
        if ( (*it)->getNodeScriptName() == name ) {
            if ( !(*it)->getOldInputs().empty() ) {
                return { { "old inputs", "" } };
            }

            return (*it)->getInputs();
        }
    }

    return { { "missing", "" } };
}
} // anonymous namespace

// NatronRenderer keeps the Viewers of a project without creating them, and writes them back when it saves the
// project: with their connected inputs only, by label, as a Viewer node saves them, so that the .ntp and the .py
// have the same inputs (#2560). A Viewer of Natron 1, whose inputs are saved by index, lost them in the .ntp; one of
// an older 2.x file kept its inputs without a node, and an input whose node the project doesn't have, which the .py
// doesn't write. Group.setViewerWithoutGui() keeps the connected inputs only too.
TEST(ProjectPythonRoundTrip, KeptViewersSaveTheirConnectedInputs)
{
    ASSERT_TRUE( appPTR->isBackground() );
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');

    // files of 2.x: the Viewer of Tests/data/ProjectGuiData.ntp with an input 2 without a node, as Natron-Tests'
    // TestTimeBlur/timeblur.ntp has nine, or with a node that the project doesn't have (with LF line endings: a
    // Windows checkout gives the file CRLF ones, since .gitattributes has "* text=auto")
    const QByteArray gui =
        NatronTest::readFile( QString::fromUtf8(NATRON_TESTS_DATA_DIR "/ProjectGuiData.ntp") ).replace("\r\n", "\n");
    const QByteArray connected = "<count>1</count>\n\t\t\t\t<item_version>0</item_version>\n"
                                 "\t\t\t\t<item class_id=\"4\" tracking_level=\"0\" version=\"0\">\n"
                                 "\t\t\t\t\t<first>1</first>\n\t\t\t\t\t<second>Dot2</second>\n\t\t\t\t</item>\n";
    ASSERT_EQ( 1, gui.count(connected) ) << "the Viewer1 inputs of ProjectGuiData.ntp changed";
    const auto withInput2 = [&gui, &connected](const char* nodeName) {
        return QByteArray(gui).replace( connected, QByteArray(connected).replace("<count>1</count>", "<count>2</count>") +
                                        "\t\t\t\t<item>\n\t\t\t\t\t<first>2</first>\n\t\t\t\t\t<second>" + QByteArray(nodeName) +
                                        "</second>\n\t\t\t\t</item>\n" );
    };

    const struct
    {
        const char* fileName;
        QByteArray contents;
        std::map<std::string, std::string> inputs; // of Viewer1, by label
        const char* pythonLine; // that the .py has for Viewer1
    } projects[] = {
        {   "Natron10.ntp", QByteArray(kNatron10ViewerProject), { { "2", "Dot1" } },
            "group.setViewerWithoutGui(\"Viewer1\", {1: \"Dot1\"}"
        },
        {   "EmptyInput.ntp", withInput2(""), { { "1", "Dot2" } },
            "group.setViewerWithoutGui(\"Viewer1\", {0: \"Dot2\"}"
        },
        {   "MissingInput.ntp", withInput2("Missing"), { { "1", "Dot2" } },
            "group.setViewerWithoutGui(\"Viewer1\", {0: \"Dot2\"}"
        },
    };
    for (const auto& p : projects) {
        SCOPED_TRACE(p.fileName);
        const QString fileName = QString::fromUtf8(p.fileName);
        ASSERT_TRUE( NatronTest::writeFile(dir + fileName, p.contents) );
        ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
        ASSERT_TRUE( project->loadProject(dir, fileName) );
        EXPECT_EQ( p.inputs, keptViewerInputs("Viewer1") );

        // the .py saved from the file has them, and keeps them when it is loaded
        ASSERT_TRUE( saveAndLoad(dir, "Saved.py", eProjectFileFormatPython) );
        const QByteArray script = NatronTest::readFile( dir + QString::fromUtf8("Saved.py") );
        EXPECT_TRUE( script.contains(p.pythonLine) ) << script.constData();
        EXPECT_EQ( p.inputs, keptViewerInputs("Viewer1") );

        // the .ntp saved again from the file has them
        ASSERT_TRUE( project->loadProject(dir, fileName) );
        ASSERT_TRUE( saveAndLoad(dir, "Saved.ntp", eProjectFileFormatText) );
        EXPECT_EQ( p.inputs, keptViewerInputs("Viewer1") );
    }

    // Group.setViewerWithoutGui() with an input without a node
    std::string err, output;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                     "if not " + appPTR->getTopLevelInstance()->getAppIDString() +
                     ".setViewerWithoutGui('Viewer1', {0: 'Dot2', 1: ''}):\n    raise RuntimeError('no Viewer1')\n", &err, &output) ) << err;
    const std::map<std::string, std::string> dot2 = { { "1", "Dot2" } };
    EXPECT_EQ( dot2, keptViewerInputs("Viewer1") );
}

// A Python project runs its code when it is loaded: only a file whose name has the .py extension is run. A .ntp file
// whose content is a Python project fails to load without running, and a save in the Python format to a name without
// the .py extension is refused (#3061).
TEST(ProjectPythonRoundTrip, OnlyPyFilesAreRun)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    ASSERT_TRUE( bool( NatronTest::createNode(PLUGINID_NATRON_DOT) ) );

    QString savedPath;
    for ( const char* name : { "Project.ntp", "Project" } ) {
        SCOPED_TRACE(name);
        EXPECT_FALSE( project->saveProject( dir, QString::fromUtf8(name), &savedPath, eProjectFileFormatPython ) );
        EXPECT_FALSE( QFileInfo::exists( dir + QString::fromUtf8(name) ) );
    }
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("Project.py"), &savedPath, eProjectFileFormatPython ) );
    QByteArray script = NatronTest::readFile( dir + QString::fromUtf8("Project.py") );
    ASSERT_TRUE( Project::isPythonProjectFile( dir + QString::fromUtf8("Project.py") ) );
    // the script writes a file when it runs
    const QString ran = dir + QString::fromUtf8("ran");
    script += QByteArray("\nopen(") + NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::pythonStringLiteral(ran).toUtf8() + QByteArray(", 'w').close()\n");
    ASSERT_TRUE( NatronTest::writeFile(dir + QString::fromUtf8("Script.ntp"), script) );
    ASSERT_TRUE( NatronTest::writeFile(dir + QString::fromUtf8("Script.py"), script) );

    EXPECT_FALSE( project->loadProject( dir, QString::fromUtf8("Script.ntp") ) );
    EXPECT_FALSE( QFileInfo::exists(ran) ) << "the .ntp file was run";
    project->resetProject();
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("Script.py") ) );
    EXPECT_TRUE( QFileInfo::exists(ran) );
    EXPECT_EQ( eProjectFileFormatPython, project->getFileFormat() );
}
