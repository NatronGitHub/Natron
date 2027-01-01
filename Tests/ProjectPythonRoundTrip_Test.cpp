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

#include <iostream>
#include <iterator>
#include <list>
#include <map>
#include <string>
#include <thread>
#include <vector>

#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QRegularExpression>
#include <QtCore/QStringList>
#include <QtCore/QTemporaryDir>

#include <gtest/gtest.h>

#include <ofxImageEffect.h>
#include <ofxNatron.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Bezier.h"
#include "Engine/BezierCP.h"
#include "Engine/CLArgs.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Curve.h"
#include "Engine/EffectInstance.h"
#include "Engine/Image.h"
#include "Engine/ImageKey.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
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

namespace {
// The keys of the cached images of the nodes of the project of the top-level app
struct CacheKeys
{
    std::string cacheID;
    U64 knobsAge;
    U64 hash;
};

// by fully qualified name
std::map<std::string, CacheKeys>
cacheKeysOfNodes()
{
    std::map<std::string, CacheKeys> keys;
    NodesList nodes;
    appPTR->getTopLevelInstance()->getProject()->getNodes_recursive(nodes, true);
    for (const NodePtr& node : nodes) {
        if ( node->isPartOfProject() ) {
            keys[node->getFullyQualifiedName()] = { node->getCacheID(), node->getKnobsAge(), node->getHashValue() };
        }
    }

    return keys;
}

// The key of an image of node with the given hash, as a render makes it
ImageKey
imageKey(const NodePtr& node,
         U64 hash)
{
    return ImageKey(node.get(), hash, false, 0., ViewIdx(0), 1., false, false, false);
}

// Puts an image of node, with its hash, in the node cache, which removes the images of a node by its cache ID and hash
// as the disk and viewer caches do (Node::removeAllImagesFromCacheWithMatchingIDAndDifferentKey()), and keeps them
// when a project closes, as they do
bool
cacheImage(const NodePtr& node)
{
    ImagePtr image;
    const ImageParamsPtr params = Image::makeParams(RectD(0., 0., 16., 16.), 1., 0, false, ImagePlaneDesc::getRGBAComponents(), eImageBitDepthByte,
                                                    eImagePremultiplicationPremultiplied, eImageFieldingOrderNone, eStorageModeRAM);
    if ( appPTR->getImageOrCreate(imageKey( node, node->getHashValue() ), params, &image) || !image ) {
        return false;
    }
    image->allocateMemory();

    return true;
}
} // anonymous namespace

// The keys of the cached images of the nodes, which a .ntp keeps, so that reopening a project reuses the images of its
// disk and viewer caches: the cache ID and the knobs age of each node, and the project creation time, which the node
// hashes include. A Python project kept none: its nodes got a new cache ID (the inner nodes of a Group renamed after
// it was made: Grp.Output1 instead of Group1.Output1), a knobs age of the session and a new hash (#2004). The cached
// images are kept too: the hash changes of the load, while the cache IDs and the ages were set node by node, removed
// those of other nodes and of the nodes downstream.
TEST(ProjectPythonRoundTrip, CacheKeysAreKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_CONSTANT, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    // no trim of the caches, whatever memory the machine has free (MemoryPressureMonitor)
    NatronTest::ScopedMemoryPressure noPressure(eMemoryPressureLevelNormal);
    ASSERT_TRUE( noPressure.isValid() );
    appPTR->waitForCacheThreads();

    for (const auto& f : kFormats) {
        SCOPED_TRACE(f.fileName);
        ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
        project->resetProject();
        NodePtr constant = NatronTest::createNode(PLUGINID_OFX_CONSTANT);
        NodePtr merge = NatronTest::createNode(PLUGINID_OFX_MERGE);
        NodePtr group = NatronTest::createNode(PLUGINID_NATRON_GROUP);
        ASSERT_TRUE(constant && merge && group);
        ASSERT_TRUE( merge->connectInput(constant, 0) );
        group->setScriptName("Grp");
        ASSERT_EQ( "Grp", group->getScriptName() );
        // named Group1, the first name of Grp, whose cache ID it can't have: a Python project makes Grp as Group1 first,
        // which must not keep this one from getting its own ID
        NodePtr group1 = NatronTest::createNode(PLUGINID_NATRON_GROUP);
        ASSERT_TRUE(group1);
        ASSERT_EQ( "Group1", group1->getScriptName() );
        ASSERT_NE( "Group1", group1->getCacheID() );
        group1.reset();
        KnobDoublePtr mix = std::dynamic_pointer_cast<KnobDouble>( merge->getKnobByName("mix") );
        ASSERT_TRUE(mix);
        mix->setValue(0.5); // a knobs age unique to the session
        mix.reset();
        constant.reset();
        merge.reset();
        group.reset();
        const std::map<std::string, CacheKeys> saved = cacheKeysOfNodes();
        ASSERT_EQ( 8u, saved.size() ); // Constant1, Merge1, Grp, Grp.Input1, Grp.Output1, Group1 and its two
        {
            NodesList nodes;
            project->getNodes_recursive(nodes, true);
            for (const NodePtr& node : nodes) {
                ASSERT_TRUE( cacheImage(node) ) << node->getFullyQualifiedName();
            }
        }
        // its first name (after a prefix of the project, if any)
        const std::string& outputCacheID = saved.at("Grp.Output1").cacheID;
        const std::string firstName = "Group1.Output1";
        ASSERT_TRUE( ( outputCacheID.size() >= firstName.size() ) &&
                     (outputCacheID.compare(outputCacheID.size() - firstName.size(), firstName.size(), firstName) == 0) ) << outputCacheID;
        const qint64 creationTime = project->getProjectCreationTime();
        project.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        project = appPTR->getTopLevelInstance()->getProject();
        EXPECT_EQ( creationTime, project->getProjectCreationTime() );
        const std::map<std::string, CacheKeys> loaded = cacheKeysOfNodes();
        ASSERT_EQ( saved.size(), loaded.size() );
        appPTR->waitForCacheThreads(); // the removals that the hash changes queued
        for (const auto& node : saved) {
            SCOPED_TRACE(node.first);
            ASSERT_EQ( 1u, loaded.count(node.first) );
            const CacheKeys& keys = loaded.at(node.first);
            EXPECT_EQ(node.second.cacheID, keys.cacheID);
            EXPECT_EQ(node.second.knobsAge, keys.knobsAge);
            EXPECT_EQ(node.second.hash, keys.hash);
            const NodePtr loadedNode = project->getNodeByFullySpecifiedName(node.first);
            ASSERT_TRUE(loadedNode);
            std::list<ImagePtr> images;
            EXPECT_TRUE( appPTR->getImage(imageKey(loadedNode, node.second.hash), &images) );
            // for the next tests and formats
            loadedNode->removeAllImagesFromCache(true);
        }
        project.reset();
    }
}

// A node whose values are not the ones that the project saved with its cache keys, here edited in the script, gets
// another knobs age, and so another hash: the images of the saved values (in the disk cache) are not the images of its
// values. The nodes upstream keep their keys (#2004).
TEST(ProjectPythonRoundTrip, CacheKeysOfEditedValuesAreNotKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_CONSTANT, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    NodePtr constant = NatronTest::createNode(PLUGINID_OFX_CONSTANT);
    NodePtr merge = NatronTest::createNode(PLUGINID_OFX_MERGE);
    ASSERT_TRUE(constant && merge);
    ASSERT_TRUE( merge->connectInput(constant, 0) );
    KnobDoublePtr mix = std::dynamic_pointer_cast<KnobDouble>( merge->getKnobByName("mix") );
    ASSERT_TRUE(mix);
    mix->setValue(0.5);
    const std::string constantName = constant->getFullyQualifiedName();
    const std::string mergeName = merge->getFullyQualifiedName();
    mix.reset();
    constant.reset();
    merge.reset();
    const std::map<std::string, CacheKeys> saved = cacheKeysOfNodes();
    const QString fileName = QString::fromUtf8("Edited.py");
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, fileName, &savedPath, eProjectFileFormatPython) );

    // the mix of the Merge, edited by hand
    QFile file(dir + fileName);
    ASSERT_TRUE( file.open(QIODevice::ReadOnly) );
    QString script = QString::fromUtf8( file.readAll() );
    file.close();
    const QString line = QString::fromUtf8("param.setValue(0.5, 0)");
    ASSERT_EQ( 1, script.count(line) ) << script.toStdString();
    script.replace( line, QString::fromUtf8("param.setValue(0.25, 0)") );
    ASSERT_TRUE( file.open(QIODevice::WriteOnly | QIODevice::Truncate) );
    ASSERT_EQ( script.toUtf8().size(), file.write( script.toUtf8() ) );
    file.close();

    ASSERT_TRUE( project->loadProject(dir, fileName) );
    const std::map<std::string, CacheKeys> loaded = cacheKeysOfNodes();
    ASSERT_EQ( 1u, loaded.count(constantName) );
    ASSERT_EQ( 1u, loaded.count(mergeName) );
    EXPECT_EQ( saved.at(constantName).knobsAge, loaded.at(constantName).knobsAge );
    EXPECT_EQ( saved.at(constantName).hash, loaded.at(constantName).hash );
    EXPECT_EQ( saved.at(mergeName).cacheID, loaded.at(mergeName).cacheID );
    EXPECT_NE( saved.at(mergeName).knobsAge, loaded.at(mergeName).knobsAge );
    EXPECT_NE( saved.at(mergeName).hash, loaded.at(mergeName).hash );
    mix = std::dynamic_pointer_cast<KnobDouble>( knobOf(mergeName, "mix") );
    ASSERT_TRUE(mix);
    EXPECT_EQ( 0.25, mix->getValue() );
}

namespace {
// Saves the project as fileName in dir, replaces the first from (or all of them) by to in the script, and loads it
::testing::AssertionResult
saveEditAndLoad(const QString& dir,
                const QString& fileName,
                const QString& from,
                const QString& to,
                bool all = false)
{
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    QString savedPath;
    if ( !project->saveProject(dir, fileName, &savedPath, eProjectFileFormatPython) ) {
        return ::testing::AssertionFailure() << "save";
    }
    QFile file(dir + fileName);
    if ( !file.open(QIODevice::ReadOnly) ) {
        return ::testing::AssertionFailure() << "read";
    }
    QString script = QString::fromUtf8( file.readAll() );
    file.close();
    const int at = script.indexOf(from);
    if (at < 0) {
        return ::testing::AssertionFailure() << from.toStdString() << " is not in " << script.toStdString();
    }
    if (all) {
        script.replace(from, to);
    } else {
        script.replace(at, from.size(), to);
    }
    const QByteArray bytes = script.toUtf8();
    if ( !file.open(QIODevice::WriteOnly | QIODevice::Truncate) || (file.write(bytes) != bytes.size()) ) {
        return ::testing::AssertionFailure() << "write";
    }
    file.close();
    if ( !project->loadProject(dir, fileName) ) {
        return ::testing::AssertionFailure() << "load";
    }

    return ::testing::AssertionSuccess();
}
} // anonymous namespace

// A node that reads a value of another node by an expression or a link, which is not downstream of it, and whose
// images depend on that value: when the value is not the saved one (here edited in the script), the node gets another
// knobs age and hash as well, as a value change in a session gives it; and so does a node whose expression is not the
// saved one. The edits keep the values of the node that reads (which the script writes too, and which its digest has):
// only the control's are edited, the first in the script (#2004)
TEST(ProjectPythonRoundTrip, CacheKeysOfNodesReadingEditedValuesAreNotKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const struct
    {
        const char* name;
        bool link; // else an expression
        const char* from; // in the script
        const char* to;
    } kCases[] = {
        { "value read by an expression", false, "param.setValueAtTime(0.5, ", "param.setValueAtTime(0.75, " },
        { "value read by a link", true, "param.setValueAtTime(0.5, ", "param.setValueAtTime(0.75, " },
        { "edited expression", false, "Controls.mix.get()\"", "Controls.mix.getValueAtTime(1)\"" },
    };
    for (const auto& c : kCases) {
        SCOPED_TRACE(c.name);
        ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
        project->resetProject();
        NodePtr controls = NatronTest::createNode(PLUGINID_OFX_MERGE);
        NodePtr reader = NatronTest::createNode(PLUGINID_OFX_MERGE);
        NodePtr other = NatronTest::createNode(PLUGINID_OFX_MERGE);
        ASSERT_TRUE(controls && reader && other);
        controls->setScriptName("Controls");
        KnobDoublePtr controlsMix = std::dynamic_pointer_cast<KnobDouble>( controls->getKnobByName("mix") );
        KnobDoublePtr readerMix = std::dynamic_pointer_cast<KnobDouble>( reader->getKnobByName("mix") );
        ASSERT_TRUE(controlsMix && readerMix);
        controlsMix->setValueAtTime(1, 0.375, ViewSpec::all(), 0);
        controlsMix->setValueAtTime(10, 0.5, ViewSpec::all(), 0);
        if (c.link) {
            ASSERT_TRUE( readerMix->slaveTo(0, controlsMix, 0) );
        } else {
            readerMix->setExpression(0, "Controls.mix.get()", false /*hasRetVariable*/, true /*failIfInvalid*/);
        }
        const std::string readerName = reader->getFullyQualifiedName();
        const std::string otherName = other->getFullyQualifiedName();
        controlsMix.reset();
        readerMix.reset();
        controls.reset();
        reader.reset();
        other.reset();
        const std::map<std::string, CacheKeys> saved = cacheKeysOfNodes();
        project.reset();

        ASSERT_TRUE( saveEditAndLoad( dir, QString::fromUtf8("Reading.py"), QString::fromUtf8(c.from), QString::fromUtf8(c.to) ) );
        const std::map<std::string, CacheKeys> loaded = cacheKeysOfNodes();
        ASSERT_EQ( 1u, loaded.count(readerName) );
        ASSERT_EQ( 1u, loaded.count(otherName) );
        EXPECT_NE( saved.at(readerName).knobsAge, loaded.at(readerName).knobsAge );
        EXPECT_NE( saved.at(readerName).hash, loaded.at(readerName).hash );
        // a node that reads nothing keeps its keys
        EXPECT_EQ( saved.at(otherName).knobsAge, loaded.at(otherName).knobsAge );
        EXPECT_EQ( saved.at(otherName).hash, loaded.at(otherName).hash );
    }
}

// Without an edit, the nodes that read others by expressions and links keep their keys
TEST(ProjectPythonRoundTrip, CacheKeysOfNodesReadingValuesAreKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    NodePtr controls = NatronTest::createNode(PLUGINID_OFX_MERGE);
    NodePtr byExpression = NatronTest::createNode(PLUGINID_OFX_MERGE);
    NodePtr byLink = NatronTest::createNode(PLUGINID_OFX_MERGE);
    ASSERT_TRUE(controls && byExpression && byLink);
    controls->setScriptName("Controls");
    KnobDoublePtr controlsMix = std::dynamic_pointer_cast<KnobDouble>( controls->getKnobByName("mix") );
    ASSERT_TRUE(controlsMix);
    controlsMix->setValueAtTime(1, 0.375, ViewSpec::all(), 0);
    controlsMix->setValueAtTime(10, 0.5, ViewSpec::all(), 0);
    std::dynamic_pointer_cast<KnobDouble>( byExpression->getKnobByName("mix") )->setExpression(0, "Controls.mix.get()", false, true);
    ASSERT_TRUE( byLink->getKnobByName("mix")->slaveTo(0, controlsMix, 0) );
    controlsMix.reset();
    controls.reset();
    byExpression.reset();
    byLink.reset();
    const std::map<std::string, CacheKeys> saved = cacheKeysOfNodes();
    project.reset();

    ASSERT_TRUE( saveEditAndLoad( dir, QString::fromUtf8("Reading.py"), QString::fromUtf8("param.setExpression("), QString::fromUtf8("param.setExpression(") ) );
    const std::map<std::string, CacheKeys> loaded = cacheKeysOfNodes();
    ASSERT_EQ( saved.size(), loaded.size() );
    for (const auto& node : saved) {
        SCOPED_TRACE(node.first);
        ASSERT_EQ( 1u, loaded.count(node.first) );
        EXPECT_EQ( node.second.knobsAge, loaded.at(node.first).knobsAge );
        EXPECT_EQ( node.second.hash, loaded.at(node.first).hash );
    }
}

// A menu of a layer that its plug-in doesn't have yet (the node has no input), restored by its option, which the load
// appends to the menu until the plug-in gives it (Tests/data/LayerHelpers-2.0.ntp, as in ProjectObsoleteParams): saved
// as .py and loaded, the node keeps its knobs age and hash. The index of such a menu is the one that the plug-in gives
// it when the digest is computed, not the same at the save and at the load: the digest had it, and the node got a new
// age (#2004)
TEST(ProjectPythonRoundTrip, CacheKeysOfMenusWithAPendingOption)
{
    const char* const pluginID = "net.natron.test.ChoiceRestore";
    if ( !NatronTestPlugin::isAvailable(pluginID) ) {
        NatronTestPlugin::reportMissing(pluginID);

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString ntpName = QString::fromUtf8("LayerHelpers-2.0.ntp");
    // a copy: the project is not modified by the test
    ASSERT_TRUE( QFile::copy(QString::fromUtf8(NATRON_TESTS_DATA_DIR "/") + ntpName, dir + ntpName) );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    ASSERT_TRUE( project->loadProject(dir, ntpName) );
    {
        const NodePtr node = project->getNodeByName("ChoiceRestore1");
        ASSERT_TRUE(node);
        const KnobChoicePtr kept = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("keptLayers") );
        ASSERT_TRUE(kept);
        // (the case: z, not an option yet)
        ASSERT_EQ( std::string("z"), kept->getActiveEntry().id );
        ASSERT_FALSE( kept->isActiveEntryPresentInEntries() );
    }
    const std::map<std::string, CacheKeys> saved = cacheKeysOfNodes();
    ASSERT_EQ( 1u, saved.count("ChoiceRestore1") );
    project.reset();

    ASSERT_TRUE( saveAndLoad(dir, "LayerHelpers.py", eProjectFileFormatPython) );
    const std::map<std::string, CacheKeys> loaded = cacheKeysOfNodes();
    ASSERT_EQ( saved.size(), loaded.size() );
    for (const auto& node : saved) {
        SCOPED_TRACE(node.first);
        ASSERT_EQ( 1u, loaded.count(node.first) );
        EXPECT_EQ( node.second.knobsAge, loaded.at(node.first).knobsAge );
        EXPECT_EQ( node.second.hash, loaded.at(node.first).hash );
    }
}

// A clone (Clone Nodes) of a .ntp session, saved as .py: its keys are kept. The .py load makes it a clone again with
// Effect.setCloneOf(), which links all its parameters to the original's, the pages included, whose links a .ntp
// doesn't keep: the digest of its links had them, and the clone, its inner nodes and the nodes that read them got new
// ages, and the next .py wrote the links of the pages (#2004)
TEST(ProjectPythonRoundTrip, CacheKeysOfClonesAreKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    {
        NodePtr original = NatronTest::createNode(PLUGINID_OFX_MERGE);
        NodePtr clone = NatronTest::createNode(PLUGINID_OFX_MERGE);
        ASSERT_TRUE(original && clone);
        clone->getEffectInstance()->slaveAllKnobs(original->getEffectInstance().get(), false); // as Clone Nodes
    }
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("Clones.ntp"), &savedPath, eProjectFileFormatText) );
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("Clones.ntp") ) );
    const std::map<std::string, CacheKeys> saved = cacheKeysOfNodes();
    ASSERT_EQ( 2u, saved.size() );
    for (const QString& name : { QString::fromUtf8("Clones1.py"), QString::fromUtf8("Clones2.py") }) {
        SCOPED_TRACE( name.toStdString() );
        ASSERT_TRUE( project->saveProject(dir, name, &savedPath, eProjectFileFormatPython) );
        ASSERT_TRUE( project->loadProject(dir, name) );
        const std::map<std::string, CacheKeys> loaded = cacheKeysOfNodes();
        ASSERT_EQ( saved.size(), loaded.size() );
        for (const auto& node : saved) {
            SCOPED_TRACE(node.first);
            ASSERT_EQ( 1u, loaded.count(node.first) );
            EXPECT_EQ( node.second.knobsAge, loaded.at(node.first).knobsAge );
            EXPECT_EQ( node.second.hash, loaded.at(node.first).hash );
        }
    }
    // no link: those of the clone are those of setCloneOf(), and those of its pages are not written
    for (const QString& name : { QString::fromUtf8("Clones1.py"), QString::fromUtf8("Clones2.py") }) {
        QFile file(dir + name);
        ASSERT_TRUE( file.open(QIODevice::ReadOnly) );
        EXPECT_EQ( 0, QString::fromUtf8( file.readAll() ).count( QString::fromUtf8("slaveTo(") ) ) << name.toStdString();
    }

    // another original, with another value (the script edited): the clone gets the values of the new original, and
    // another age. Its digest has its values (not which node it is a clone of, since its images don't depend on it);
    // the age that it ends with is also the one of its new original, which gives its age to its clones
    // (Node::knobsAgeChanged())
    {
        const NodePtr third = NatronTest::createNode(PLUGINID_OFX_MERGE); // Merge3
        ASSERT_TRUE(third);
        KnobDoublePtr mix = std::dynamic_pointer_cast<KnobDouble>( third->getKnobByName("mix") );
        ASSERT_TRUE(mix);
        mix->setValue(0.25);
    }
    // first unedited, which keeps every key: the new age below comes from the edit
    const std::map<std::string, CacheKeys> beforeThird = cacheKeysOfNodes();
    ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("Clones3a.py"), &savedPath, eProjectFileFormatPython) );
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("Clones3a.py") ) );
    const std::map<std::string, CacheKeys> withThird = cacheKeysOfNodes();
    ASSERT_EQ( 1u, withThird.count("Merge3") );
    for (const auto& node : beforeThird) {
        SCOPED_TRACE(node.first);
        ASSERT_EQ( 1u, withThird.count(node.first) );
        EXPECT_EQ( node.second.knobsAge, withThird.at(node.first).knobsAge );
        EXPECT_EQ( node.second.hash, withThird.at(node.first).hash );
    }
    ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("Clones3.py"), &savedPath, eProjectFileFormatPython) );
    {
        QFile file( dir + QString::fromUtf8("Clones3.py") );
        ASSERT_TRUE( file.open(QIODevice::ReadOnly) );
        QStringList lines = QString::fromUtf8( file.readAll() ).split( QLatin1Char('\n') );
        file.close();
        int cloneLines = 0;
        for (QString& line : lines) {
            if ( line.contains( QString::fromUtf8(".setCloneOf(") ) ) {
                ASSERT_TRUE( line.contains( QString::fromUtf8("Merge1") ) ) << line.toStdString();
                line.replace( QString::fromUtf8("Merge1"), QString::fromUtf8("Merge3") );
                ++cloneLines;
            }
        }
        ASSERT_EQ(1, cloneLines);
        const QByteArray bytes = lines.join( QLatin1Char('\n') ).toUtf8();
        ASSERT_TRUE( file.open(QIODevice::WriteOnly | QIODevice::Truncate) );
        ASSERT_EQ( bytes.size(), file.write(bytes) );
    }
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("Clones3.py") ) );
    const std::map<std::string, CacheKeys> retargeted = cacheKeysOfNodes();
    ASSERT_EQ( 1u, retargeted.count("Merge2") );
    {
        KnobDoublePtr mix = std::dynamic_pointer_cast<KnobDouble>( knobOf("Merge2", "mix") );
        ASSERT_TRUE(mix);
        EXPECT_EQ( 0.25, mix->getValue() );
    }
    EXPECT_NE( withThird.at("Merge2").knobsAge, retargeted.at("Merge2").knobsAge );
    EXPECT_NE( withThird.at("Merge2").hash, retargeted.at("Merge2").hash );
    EXPECT_EQ( withThird.at("Merge1").knobsAge, retargeted.at("Merge1").knobsAge );
    EXPECT_EQ( withThird.at("Merge3").knobsAge, retargeted.at("Merge3").knobsAge );
}

// A clone of a node of another group: the script doesn't make it a clone but writes all its links, and so does its
// digest, as the writer: it keeps its keys (#2004)
TEST(ProjectPythonRoundTrip, CacheKeysOfClonesOfOtherGroupsAreKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    {
        NodePtr group = NatronTest::createNode(PLUGINID_NATRON_GROUP);
        ASSERT_TRUE(group);
        NodeGroupPtr groupCollection = std::dynamic_pointer_cast<NodeGroup>( group->getEffectInstance() );
        ASSERT_TRUE(groupCollection);
        NodePtr original = NatronTest::createNode(PLUGINID_OFX_MERGE, groupCollection);
        NodePtr clone = NatronTest::createNode(PLUGINID_OFX_MERGE);
        ASSERT_TRUE(original && clone);
        clone->getEffectInstance()->slaveAllKnobs(original->getEffectInstance().get(), false); // as Clone Nodes
        ASSERT_EQ( original, clone->getMasterNode() );
    }
    const std::map<std::string, CacheKeys> saved = cacheKeysOfNodes();
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("OtherGroup.py"), &savedPath, eProjectFileFormatPython) );
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("OtherGroup.py") ) );
    const std::map<std::string, CacheKeys> loaded = cacheKeysOfNodes();
    ASSERT_EQ( saved.size(), loaded.size() );
    for (const auto& node : saved) {
        SCOPED_TRACE(node.first);
        ASSERT_EQ( 1u, loaded.count(node.first) );
        EXPECT_EQ( node.second.knobsAge, loaded.at(node.first).knobsAge );
        EXPECT_EQ( node.second.hash, loaded.at(node.first).hash );
    }
}

// A node whose expression reads a project setting (here the frame range), which no node hash includes: when the
// setting is not the saved one (edited in the script), the node gets a new age, as a change of the setting gives it in
// a session; else it keeps its keys. The node's own values don't change (#2004)
TEST(ProjectPythonRoundTrip, CacheKeysOfNodesReadingProjectSettings)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    for (bool edited : { false, true }) {
        SCOPED_TRACE(edited ? "edited" : "not edited");
        ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
        project->resetProject();
        NodePtr reader = NatronTest::createNode(PLUGINID_OFX_MERGE);
        NodePtr other = NatronTest::createNode(PLUGINID_OFX_MERGE);
        ASSERT_TRUE(reader && other);
        KnobDoublePtr mix = std::dynamic_pointer_cast<KnobDouble>( reader->getKnobByName("mix") );
        ASSERT_TRUE(mix);
        // the same value for the two frame ranges
        project->setFrameRange(1, 300); // not the default
        mix->setExpression(0, "0.5 if app.frameRange.getValue(1) > 100 else 0.25", false /*hasRetVariable*/, true /*failIfInvalid*/);
        ASSERT_EQ( 0.5, mix->getValue() );
        ASSERT_FALSE( project->getNodesReadingKnobs().empty() );
        const std::string readerName = reader->getFullyQualifiedName();
        const std::string otherName = other->getFullyQualifiedName();
        mix.reset();
        reader.reset();
        other.reset();
        const std::map<std::string, CacheKeys> saved = cacheKeysOfNodes();
        project.reset();

        ASSERT_TRUE( saveEditAndLoad( dir, QString::fromUtf8("Settings.py"), QString::fromUtf8("param.setValue(300, 1)"),
                                      QString::fromUtf8(edited ? "param.setValue(200, 1)" : "param.setValue(300, 1)"),
                                      true /*all: the script sets the frame range before and after the nodes*/ ) );
        const std::map<std::string, CacheKeys> loaded = cacheKeysOfNodes();
        ASSERT_EQ( 1u, loaded.count(readerName) );
        ASSERT_EQ( 1u, loaded.count(otherName) );
        if (edited) {
            EXPECT_NE( saved.at(readerName).knobsAge, loaded.at(readerName).knobsAge );
            EXPECT_NE( saved.at(readerName).hash, loaded.at(readerName).hash );
        } else {
            EXPECT_EQ( saved.at(readerName).knobsAge, loaded.at(readerName).knobsAge );
            EXPECT_EQ( saved.at(readerName).hash, loaded.at(readerName).hash );
        }
        EXPECT_EQ( saved.at(otherName).knobsAge, loaded.at(otherName).knobsAge );
        EXPECT_EQ( saved.at(otherName).hash, loaded.at(otherName).hash );
    }
}

// The same, with a deactivated node (deleted, which the undo stack keeps) whose expression reads another project
// setting: it is not saved, and the digest of the settings doesn't cover what only it reads, so that the active reader
// keeps its keys (#2004)
TEST(ProjectPythonRoundTrip, CacheKeysOfNodesReadingProjectSettingsWithADeactivatedReader)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    NodePtr reader = NatronTest::createNode(PLUGINID_OFX_MERGE);
    NodePtr deleted = NatronTest::createNode(PLUGINID_OFX_MERGE);
    ASSERT_TRUE(reader && deleted);
    KnobDoublePtr mix = std::dynamic_pointer_cast<KnobDouble>( reader->getKnobByName("mix") );
    KnobDoublePtr deletedMix = std::dynamic_pointer_cast<KnobDouble>( deleted->getKnobByName("mix") );
    ASSERT_TRUE(mix && deletedMix);
    mix->setExpression(0, "0.5 if app.frameRange.getValue(1) > 100 else 0.25", false /*hasRetVariable*/, true /*failIfInvalid*/);
    deletedMix->setExpression(0, "0.5 if app.frameRate.getValue() > 1 else 0.25", false /*hasRetVariable*/, true /*failIfInvalid*/);
    ASSERT_EQ( 0.5, deletedMix->getValue() );
    deleted->deactivate();
    // the listener stays (the undo stack can activate the node again), but it is not a reader
    const KnobIPtr frameRate = project->getKnobByName("frameRate");
    ASSERT_TRUE(frameRate);
    KnobI::ListenerDimsMap listeners;
    frameRate->getListeners(listeners);
    ASSERT_FALSE( listeners.empty() );
    EXPECT_TRUE( Node::getNodesReadingKnobs( KnobsVec(1, frameRate) ).empty() );
    EXPECT_EQ( NodesList(1, reader), project->getNodesReadingKnobs() );
    const std::string readerName = reader->getFullyQualifiedName();
    mix.reset();
    deletedMix.reset();
    reader.reset();
    deleted.reset();
    const std::map<std::string, CacheKeys> saved = cacheKeysOfNodes();
    project.reset();

    ASSERT_TRUE( saveEditAndLoad( dir, QString::fromUtf8("Deactivated.py"), QString::fromUtf8("app.setProjectSettingsDigest("),
                                  QString::fromUtf8("app.setProjectSettingsDigest(") ) );
    const std::map<std::string, CacheKeys> loaded = cacheKeysOfNodes();
    ASSERT_EQ( 1u, loaded.count(readerName) );
    EXPECT_EQ( saved.at(readerName).knobsAge, loaded.at(readerName).knobsAge );
    EXPECT_EQ( saved.at(readerName).hash, loaded.at(readerName).hash );
}

// A Read: its decoder sets values once its file is read, after the script of a Python project (the original frame
// range, the parameters that it adds), which a .ntp load leaves as saved, so that a .py saved from a .ntp gives the
// Read a new age when it is opened. A .py saved from a session of a .py has the values that the decoder sets: it
// keeps the keys of the Read and of the nodes downstream (#2004)
TEST(ProjectPythonRoundTrip, CacheKeysOfReadsAreKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READOIIO, PLUGINID_OFX_MERGE }, "openfx-io, openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    {
        CreateNodeArgs args( PLUGINID_NATRON_READ, project );
        args.addParamDefaultValue<std::string>(kOfxImageEffectFileParamName, NATRON_TESTS_DATA_DIR "/PlaneToColor.exr");
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
        NodePtr read = appPTR->getTopLevelInstance()->createNode(args);
        NodePtr merge = NatronTest::createNode(PLUGINID_OFX_MERGE);
        ASSERT_TRUE(read && merge);
        ASSERT_TRUE( merge->connectInput(read, 0) );
    }
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("Read1.py"), &savedPath, eProjectFileFormatPython) );
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("Read1.py") ) );
    const std::map<std::string, CacheKeys> saved = cacheKeysOfNodes();
    ASSERT_EQ( 2u, saved.size() );
    ASSERT_TRUE( project->saveProject(dir, QString::fromUtf8("Read2.py"), &savedPath, eProjectFileFormatPython) );
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("Read2.py") ) );
    const std::map<std::string, CacheKeys> loaded = cacheKeysOfNodes();
    ASSERT_EQ( saved.size(), loaded.size() );
    for (const auto& node : saved) {
        SCOPED_TRACE(node.first);
        ASSERT_EQ( 1u, loaded.count(node.first) );
        EXPECT_EQ( node.second.cacheID, loaded.at(node.first).cacheID );
        EXPECT_EQ( node.second.knobsAge, loaded.at(node.first).knobsAge );
        EXPECT_EQ( node.second.hash, loaded.at(node.first).hash );
    }
}

namespace {
// A cache ID that no node has and that was not retired (AppManager::reserveCacheID()): base, or base followed by a
// number. Each project that the process creates has a prefix of its own (Project::getCacheIDPrefix()), but a project
// loaded from a file has the prefix that the file saved, which an earlier load of it may have used.
std::string
freeCacheID(const std::string& base)
{
    std::string id = base;
    for (int i = 1; !appPTR->reserveCacheID(id); ++i) {
        id = base + std::to_string(i);
    }
    appPTR->releaseCacheID(id, false);

    return id;
}
} // anonymous namespace

// Effect.setCacheKeys() outside a load, e.g. from a script that runs the createProject() function of a saved project in
// the current one: the node gets the saved cache ID if no node has it, and the age if it has the saved values (#2004)
TEST(ProjectPythonRoundTrip, SetCacheKeysOutsideALoad)
{
    const NatronTest::ProjectResetScope resetProject;
    appPTR->getTopLevelInstance()->getProject()->resetProject();
    NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT);
    NodePtr other = NatronTest::createNode(PLUGINID_NATRON_DOT);
    ASSERT_TRUE(dot && other);
    const U64 digest = dot->getCacheKeysValuesDigest();
    // a free cache ID: the node takes it, and the one it had is given to no other node (its images were removed)
    const std::string oldCacheID = dot->getCacheID();
    const std::string prefix = appPTR->getTopLevelInstance()->getProject()->getCacheIDPrefix();
    const std::string freeID = freeCacheID(prefix + "natronTestSetCacheKeysOutsideALoad");
    dot->setCacheKeys(freeID, 12345, digest);
    EXPECT_EQ( freeID, dot->getCacheID() );
    EXPECT_EQ( 12345u, dot->getKnobsAge() );
    EXPECT_FALSE( appPTR->reserveCacheID(oldCacheID) );
    // the cache ID of another node: the node keeps its own
    dot->setCacheKeys(other->getCacheID(), 777, digest);
    EXPECT_EQ( freeID, dot->getCacheID() );
    EXPECT_NE( dot->getCacheID(), other->getCacheID() );
    EXPECT_EQ( 777u, dot->getKnobsAge() );
    // the digest of other values: the node keeps its age
    const std::string freeID2 = freeCacheID(freeID + "-2");
    dot->setCacheKeys(freeID2, 888, digest + 1);
    EXPECT_EQ( freeID2, dot->getCacheID() );
    EXPECT_EQ( 777u, dot->getKnobsAge() );
    // a free cache ID of another project (another prefix, Project::getCacheIDPrefix()), or of Natron 2.5 (none): the
    // node keeps its own, as in a .ntp load, so that it doesn't remove the images that the other project left in the
    // disk and viewer caches (#2173)
    for ( const std::string& otherProjectCacheID : { std::string("1/natronTestSetCacheKeysOutsideALoad"), std::string("natronTestSetCacheKeysOutsideALoad") } ) {
        SCOPED_TRACE(otherProjectCacheID);
        ASSERT_NE( prefix, otherProjectCacheID.substr( 0, prefix.size() ) );
        dot->setCacheKeys(otherProjectCacheID, 999, digest);
        EXPECT_EQ( freeID2, dot->getCacheID() );
        EXPECT_EQ( 999u, dot->getKnobsAge() );
    }
}

namespace {
// Replaces the text from by to in the file, which has it once at least
bool
editFile(const QString& path,
         const QString& from,
         const QString& to)
{
    QFile file(path);
    if ( !file.open(QIODevice::ReadOnly) ) {
        return false;
    }
    QString text = QString::fromUtf8( file.readAll() );
    file.close();
    if ( !text.contains(from) ) {
        return false;
    }
    text.replace(from, to);
    const QByteArray bytes = text.toUtf8();

    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && (file.write(bytes) == bytes.size());
}
} // anonymous namespace

// A Python project that gives a node the cache ID of another project (another prefix than the one of its creation
// time, Project::getCacheIDPrefix()), e.g. a script copied from another project and edited: the node gets a new one,
// as in a .ntp load, which is the same each time the project is opened (#2173)
TEST(ProjectPythonRoundTrip, CacheIDsOfOtherProjectsAreReplaced)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    ASSERT_TRUE( NatronTest::createNode(PLUGINID_NATRON_DOT) );
    const std::string savedCacheID = project->getNodeByFullySpecifiedName("Dot1")->getCacheID();
    const std::string prefix = project->getCacheIDPrefix();
    // the project that the reset made has a prefix of its own
    ASSERT_EQ( prefix + "Dot1", savedCacheID );
    const QString fileName = QString::fromUtf8("OtherProject.py");
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, fileName, &savedPath, eProjectFileFormatPython) );
    ASSERT_TRUE( editFile( dir + fileName, QString::fromUtf8("\"%1\"").arg( QString::fromUtf8( savedCacheID.c_str() ) ),
                           QString::fromUtf8("\"1/Dot1\"") ) );

    for (int i = 0; i < 2; ++i) {
        SCOPED_TRACE(i);
        ASSERT_TRUE( project->loadProject(dir, fileName) );
        const NodePtr dot = project->getNodeByFullySpecifiedName("Dot1");
        ASSERT_TRUE(dot);
        EXPECT_EQ( prefix, project->getCacheIDPrefix() );
        EXPECT_EQ( savedCacheID, dot->getCacheID() );
    }
}

// A Python project keeps the cache ID tag of the project (App.setProjectCreationTime()), as a .ntp does: the cache ID
// prefix and the node hashes include it (#3312). Without it, the load of the script in another process than the one
// that saved it gave the project the tag of that process: the nodes got new cache IDs and hashes, and didn't find the
// images that they left in the disk caches. The test loads a copy of a .ntp with another tag than the one of this
// process, as the project of another process, and saves it as Python.
TEST(ProjectPythonRoundTrip, CacheIDTagIsKept)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    ASSERT_TRUE( NatronTest::createNode(PLUGINID_NATRON_DOT) );
    const QString ntpName = QString::fromUtf8("OtherProcess.ntp");
    const QString pyName = QString::fromUtf8("OtherProcess.py");
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, ntpName, &savedPath, eProjectFileFormatText) );
    const quint32 processTag = project->getCacheIDTag();
    // another tag, above INT_MAX, which the script gives back as a Python int (App.setProjectCreationTime())
    const quint32 otherTag = (processTag ^ 1u) | 0x80000000u;
    ASSERT_TRUE( editFile( dir + ntpName, QString::fromUtf8("<CacheIDTag>%1</CacheIDTag>").arg(processTag),
                           QString::fromUtf8("<CacheIDTag>%1</CacheIDTag>").arg(otherTag) ) );

    ASSERT_TRUE( project->loadProject(dir, ntpName) );
    ASSERT_EQ( otherTag, project->getCacheIDTag() );
    const qint64 creationTime = project->getProjectCreationTime();
    const std::string prefix = project->getCacheIDPrefix();
    NodePtr dot = project->getNodeByFullySpecifiedName("Dot1");
    ASSERT_TRUE(dot);
    const std::string cacheID = dot->getCacheID();
    ASSERT_EQ( 0u, cacheID.rfind(prefix, 0) ) << cacheID;
    const U64 knobsAge = dot->getKnobsAge();
    const U64 hash = dot->getHashValue();
    dot.reset();
    ASSERT_TRUE( project->saveProject(dir, pyName, &savedPath, eProjectFileFormatPython) );
    const QByteArray script = NatronTest::readFile(dir + pyName);
    EXPECT_TRUE( script.contains( QString::fromUtf8("app.setProjectCreationTime(%1, %2)").arg(creationTime).arg(otherTag).toUtf8() ) ) << script.constData();

    project->resetProject();
    ASSERT_EQ( processTag, project->getCacheIDTag() );
    ASSERT_TRUE( project->loadProject(dir, pyName) );
    EXPECT_EQ( creationTime, project->getProjectCreationTime() );
    EXPECT_EQ( otherTag, project->getCacheIDTag() );
    EXPECT_EQ( prefix, project->getCacheIDPrefix() );
    dot = project->getNodeByFullySpecifiedName("Dot1");
    ASSERT_TRUE(dot);
    EXPECT_EQ( cacheID, dot->getCacheID() );
    EXPECT_EQ( knobsAge, dot->getKnobsAge() );
    EXPECT_EQ( hash, dot->getHashValue() );
}

// A Python project that sets the creation time after it made the nodes (a script written by hand, without
// Effect.setCacheKeys()): the nodes had the cache-ID prefix of the time before, which is another project's, and get one
// with the prefix of the project at the end of the load (#2173)
TEST(ProjectPythonRoundTrip, CacheIDsMadeBeforeTheCreationTimeAreReplaced)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    ASSERT_TRUE( NatronTest::createNode(PLUGINID_NATRON_DOT) );
    const QString fileName = QString::fromUtf8("LateCreationTime.py");
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, fileName, &savedPath, eProjectFileFormatPython) );
    // the time set once the nodes exist, and no cache keys
    const QString loop = QString::fromUtf8("for name, cacheID, knobsAge, valuesDigest in (");
    ASSERT_TRUE( editFile( dir + fileName, loop, QString::fromUtf8("app.setProjectCreationTime(12345)\n    ") + loop ) );
    ASSERT_TRUE( editFile( dir + fileName, QString::fromUtf8("node.setCacheKeys(cacheID, knobsAge, valuesDigest)"), QString::fromUtf8("pass") ) );

    ASSERT_TRUE( project->loadProject(dir, fileName) );
    EXPECT_EQ( 12345, project->getProjectCreationTime() );
    EXPECT_EQ( 0u, project->getCacheIDTag() ); // not given, as in a .ntp of Natron 2.5
    const NodePtr dot = project->getNodeByFullySpecifiedName("Dot1");
    ASSERT_TRUE(dot);
    // prefix + "Dot1", or a number after it when another test of this process used this creation time
    EXPECT_EQ( 0u, dot->getCacheID().rfind(project->getCacheIDPrefix() + "Dot1", 0) ) << dot->getCacheID();
}

// A Roto node with a selected shape keeps its keys: the selection that a Python project writes (Roto.selectItem()) is
// not in the digest of its values (Node::getCacheKeysValuesDigest()), at its save as at its load. The save, inside the
// writing of the script, had it, and the load, outside, didn't: every Roto node with a selection got a new age (#2004).
TEST(ProjectPythonRoundTrip, CacheKeysOfRotoNodesWithASelectionAreKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE, PLUGINID_OFX_CONSTANT }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');

    appPTR->getTopLevelInstance()->getProject()->resetProject();
    NodePtr paint = NatronTest::createNode(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE(paint);
    RotoContextPtr context = paint->getRotoContext();
    ASSERT_TRUE(context);
    std::vector<std::string> names;
    for (int i = 0; i < 2; ++i) {
        BezierPtr shape = context->makeBezier(10. * i, 10., "Bezier", 0., false);
        ASSERT_TRUE(shape);
        shape->addControlPoint(50., 10., 0.);
        shape->addControlPoint(50., 50., 0.);
        shape->setCurveFinished(true);
        names.push_back( shape->getScriptName() );
    }
    context->clearSelection(RotoItem::eSelectionReasonOther);
    context->selectAlone(context->getItemByName(names[1]), RotoItem::eSelectionReasonOther);
    ASSERT_EQ( 1u, context->getSelectedItems().size() );
    context.reset();
    paint.reset();
    const std::map<std::string, CacheKeys> saved = cacheKeysOfNodes();

    ASSERT_TRUE( saveAndLoad(dir, "RotoSelection.py", eProjectFileFormatPython) );
    const std::map<std::string, CacheKeys> loaded = cacheKeysOfNodes();
    ASSERT_EQ( saved.size(), loaded.size() );
    for (const auto& node : saved) {
        SCOPED_TRACE(node.first);
        ASSERT_EQ( 1u, loaded.count(node.first) );
        EXPECT_EQ(node.second.knobsAge, loaded.at(node.first).knobsAge);
        EXPECT_EQ(node.second.hash, loaded.at(node.first).hash);
    }
}

// The same Python project opened twice in one process, in two apps: the nodes of the second can't have the cache IDs that
// the first holds, and get others, so that the two projects share no image (#2004)
TEST(ProjectPythonRoundTrip, CacheKeysOfAProjectOpenedTwice)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT);
    ASSERT_TRUE(dot);
    const QString fileName = QString::fromUtf8("Twice.py");
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, fileName, &savedPath, eProjectFileFormatPython) );
    ASSERT_TRUE( project->loadProject(dir, fileName) );
    dot = project->getNodeByFullySpecifiedName("Dot1");
    ASSERT_TRUE(dot);

    AppInstancePtr app2 = appPTR->newBackgroundInstance(CLArgs(), true);
    ASSERT_TRUE(app2);
    // Quits the second app when the test ends, also when an ASSERT fails: its nodes would keep their cache IDs
    struct QuitOnExit
    {
        AppInstancePtr app;
        ~QuitOnExit() { app->quitNow(); }
    } quitApp2 = { app2 };
    ASSERT_TRUE( app2->getProject()->loadProject(dir, fileName) );
    const NodePtr dot2 = app2->getProject()->getNodeByFullySpecifiedName("Dot1");
    ASSERT_TRUE(dot2);
    EXPECT_NE( dot->getCacheID(), dot2->getCacheID() );
    EXPECT_FALSE( dot2->getCacheID().empty() );
    // the same values: the saved age
    EXPECT_EQ( dot->getKnobsAge(), dot2->getKnobsAge() );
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
        const int maskInput = NatronTest::inputNamed(merge, "Mask");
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

// A Viewer node has no parameters: the GUI drops those that Natron 1 saved for it when it loads the project, and saves
// none. NatronRenderer, which keeps the Viewers of a project without creating them, saved them in the .ntp, which its
// Python script doesn't write (Natron-Tests' Spaceship_Natron.ntp has four, #2730): it drops them too.
TEST(ProjectPythonRoundTrip, KeptViewersHaveNoParameters)
{
    ASSERT_TRUE( appPTR->isBackground() );
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');

    // kNatron10ViewerProject with two parameters on Viewer1, as Natron 1 saved them (a value without a <Default>
    // element), one of them not at its default
    const QByteArray viewer = "<Plugin_label>Viewer1</Plugin_label><Plugin_id>fr.inria.built-in.Viewer</Plugin_id>\n"
                              "<Plugin_major_version>1</Plugin_major_version><Plugin_minor_version>0</Plugin_minor_version>";
    const QByteArray knobs =
        "<KnobsCount>2</KnobsCount>\n"
        "<item class_id=\"3\" tracking_level=\"0\" version=\"4\"><Name>disableNode</Name><Type>Bool</Type><Dimension>1</Dimension><Secret>0</Secret>"
        "<item class_id=\"4\" tracking_level=\"0\" version=\"2\"><Enabled>1</Enabled><HasAnimation>0</HasAnimation><Value>1</Value><HasMaster>0</HasMaster></item></item>\n"
        "<item><Name>forceCaching</Name><Type>Bool</Type><Dimension>1</Dimension><Secret>0</Secret>"
        "<item><Enabled>1</Enabled><HasAnimation>0</HasAnimation><Value>0</Value><HasMaster>0</HasMaster></item></item>\n";
    QByteArray contents(kNatron10ViewerProject);
    ASSERT_EQ( 1, contents.count(viewer + "<KnobsCount>0</KnobsCount>\n") );
    contents.replace(viewer + "<KnobsCount>0</KnobsCount>\n", viewer + knobs);
    // the knob and value classes (3 and 4) come before AdditionalFormats and NodeCounters
    ASSERT_EQ( 1, contents.count("<AdditionalFormats class_id=\"3\"") );
    ASSERT_EQ( 1, contents.count("<NodeCounters class_id=\"4\"") );
    contents.replace("<AdditionalFormats class_id=\"3\"", "<AdditionalFormats class_id=\"5\"");
    contents.replace("<NodeCounters class_id=\"4\"", "<NodeCounters class_id=\"6\"");
    const QString fileName = QString::fromUtf8("Natron10Knobs.ntp");
    ASSERT_TRUE( NatronTest::writeFile(dir + fileName, contents) );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    ASSERT_TRUE( project->loadProject(dir, fileName) );
    const std::map<std::string, std::string> dot1 = { { "2", "Dot1" } };
    EXPECT_EQ( dot1, keptViewerInputs("Viewer1") );

    // the .ntp that NatronRenderer saves has the Viewer with its inputs and without parameters, as the GUI saves it
    ASSERT_TRUE( saveAndLoad(dir, "Saved.ntp", eProjectFileFormatText) );
    const QByteArray saved = NatronTest::readFile( dir + QString::fromUtf8("Saved.ntp") );
    const int at = saved.indexOf("<Plugin_script_name>Viewer1</Plugin_script_name>");
    ASSERT_GE(at, 0) << saved.constData();
    const int knobsCount = saved.indexOf("<KnobsCount>", at);
    ASSERT_GE(knobsCount, 0);
    // its line (a text archive saves an element per line)
    EXPECT_EQ( std::string("<KnobsCount>0</KnobsCount>"),
               saved.mid( knobsCount, saved.indexOf('\n', knobsCount) - knobsCount ).trimmed().toStdString() );
    EXPECT_FALSE( saved.contains("<Name>disableNode</Name>") );
    EXPECT_EQ( dot1, keptViewerInputs("Viewer1") );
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

// A Python project is written through globals of the main thread (exportToPython()): a Python-format save from
// another thread (App.saveProject() in a render callback) raced with the main thread, and aborted on an assertion in a
// build with assertions. It fails, and leaves the file as it was; a .ntp is still saved from any thread.
TEST(ProjectPythonRoundTrip, PythonSaveOutsideTheMainThreadFails)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_CONSTANT }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    project->resetProject();

    ASSERT_TRUE( NatronTest::createNode(PLUGINID_OFX_CONSTANT) );
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("Thread.py"), &savedPath, eProjectFileFormatPython ) );
    const QByteArray saved = NatronTest::readFile( dir + QString::fromUtf8("Thread.py") );
    ASSERT_FALSE( saved.isEmpty() );
    ASSERT_TRUE( NatronTest::createNode(PLUGINID_OFX_CONSTANT) ); // a change that a new save would write

    bool savedAsPython = true;
    bool savedAsNtp = false;
    std::thread saver([&]() {
        QString path;
        savedAsPython = project->saveProject( dir, QString::fromUtf8("Thread.py"), &path, eProjectFileFormatPython );
        savedAsNtp = project->saveProject( dir, QString::fromUtf8("Thread.ntp"), &path, eProjectFileFormatText );
    });
    saver.join();
    EXPECT_FALSE(savedAsPython);
    EXPECT_EQ( saved, NatronTest::readFile( dir + QString::fromUtf8("Thread.py") ) );
    EXPECT_TRUE(savedAsNtp);
    EXPECT_TRUE( QFileInfo::exists( dir + QString::fromUtf8("Thread.ntp") ) );
}

namespace {
// A group "Picked" with a menu "menu" that is an alias of the menu "operation" of its node "Aliased", and that the mix
// of 16 other nodes reads by an expression; they are made before Aliased: their parameters have lower addresses, most
// often, and come before the alias among the parameters that read the menu (KnobI::getListeners()). The menu, or null
// if it failed (with a gtest failure).
KnobIPtr
makePickedMenu()
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    const std::string a = app->getAppIDString();
    const std::string script =
        "g = " + a + ".createNode('" + std::string(PLUGINID_NATRON_GROUP) + "')\n"
        "g.setScriptName('Picked')\n"
        "menu = g.createChoiceParam('menu', 'Menu')\n"
        "g.refreshUserParamsGUI()\n"
        "for i in range(16):\n"
        "    n = " + a + ".createNode('" + std::string(PLUGINID_OFX_MERGE) + "', -1, g)\n"
        "    n.getParam('mix').setExpression('thisGroup.menu.getValue() * 0 + 1', False)\n"
        "aliased = " + a + ".createNode('" + std::string(PLUGINID_OFX_MERGE) + "', -1, g)\n"
        "aliased.setScriptName('Aliased')\n"
        "if not menu.setAsAlias(aliased.getParam('operation')):\n"
        "    raise RuntimeError('setAsAlias() failed')\n";
    std::string error, output;
    const bool ran = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output);
    EXPECT_TRUE(ran) << error << output;
    NodePtr group = app->getProject()->getNodeByName("Picked");
    EXPECT_TRUE(group);
    KnobIPtr menu = (ran && group) ? group->getKnobByName("menu") : KnobIPtr();
    if (!menu) {
        return KnobIPtr();
    }
    KnobI::ListenerDimsMap listeners;
    menu->getListeners(listeners);
    EXPECT_GT(listeners.size(), 1u) << "the expressions don't read the menu";
    NodePtr aliased = app->getProject()->getNodeByFullySpecifiedName("Picked.Aliased");
    EXPECT_TRUE(aliased);
    if ( (listeners.size() <= 1) || !aliased ) {
        return KnobIPtr();
    }
    // with the alias first, a lookup that takes the first parameter would pass too: say so, but the allocator decides
    if ( listeners.begin()->first.lock() == aliased->getKnobByName("operation") ) {
        std::cout << "note: the alias is the first of the parameters that read the menu: this run doesn't check that it "
                  << "is found among the others" << std::endl;
    }

    return menu;
}
} // anonymous namespace

// KnobI::getAliasedKnob() finds the alias of a menu among the parameters that read it, also when expressions come first
// (the Python export, the parameter menu, its Edit dialog and the Manage User Params dialog looked only at the first)
TEST(ProjectPythonRoundTrip, AliasOfAMenuReadByExpressionsIsFound)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();

    KnobIPtr menu = makePickedMenu();
    ASSERT_TRUE(menu);
    NodePtr aliased = project->getNodeByFullySpecifiedName("Picked.Aliased");
    ASSERT_TRUE(aliased);
    EXPECT_EQ( aliased->getKnobByName("operation"), menu->getAliasedKnob() );
    EXPECT_FALSE( aliased->getKnobByName("mix")->getAliasedKnob() ); // read by nothing
    EXPECT_FALSE( aliased->getKnobByName("operation")->getAliasedKnob() ); // the alias itself
}

// A menu of a group that is an alias of a menu of one of its nodes (a picked user parameter, as the Source Layer of
// ZMask), and that expressions read too: the Python export took the first of the parameters that read the menu, in
// the order of their addresses, for its alias. In some sessions that was an expression, and the script had the
// options and the help of the menu, which the alias gives: two saves of the same project differed, and the group got
// new cache keys at each load of its Python project (#2004).
TEST(ProjectPythonRoundTrip, AliasMenuReadByExpressionsIsWrittenWithoutItsOptions)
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

    KnobIPtr menu = makePickedMenu();
    ASSERT_TRUE(menu);

    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("Alias.py"), &savedPath, eProjectFileFormatPython ) );
    const QString saved = QString::fromUtf8( NatronTest::readFile( dir + QString::fromUtf8("Alias.py") ) );
    const QStringList lines = saved.split( QLatin1Char('\n') );
    int created = -1;
    for (int i = 0; i < lines.size(); ++i) {
        if ( lines[i].contains( QString::fromUtf8(".createChoiceParam(\"menu\", \"Menu\")") ) ) {
            created = i;
        }
    }
    ASSERT_GE(created, 0) << saved.toStdString();
    ASSERT_LT( created + 1, lines.size() );
    EXPECT_FALSE( lines[created + 1].trimmed().startsWith( QString::fromUtf8("entries = [") ) )
            << "the options of the alias are written:\n" << saved.toStdString();
    EXPECT_TRUE( saved.contains( QString::fromUtf8("getParam(\"menu\").setAsAlias(param)") ) ) << saved.toStdString();
}

namespace {
// The sublabel and the label of a Merge node
struct MergeText
{
    std::string sublabel;
    std::string label;
};

MergeText
textOf(const NodePtr& merge)
{
    const KnobStringPtr sublabel = merge ? std::dynamic_pointer_cast<KnobString>( merge->getKnobByName(kNatronOfxParamStringSublabelName) ) : KnobStringPtr();
    const KnobStringPtr label = merge ? std::dynamic_pointer_cast<KnobString>( merge->getKnobByName(kUserLabelKnobName) ) : KnobStringPtr();

    if (!sublabel || !label) {
        ADD_FAILURE() << "no Merge node, or no sublabel or label";

        return MergeText();
    }

    return MergeText { sublabel->getValue(), label->getValue() };
}

bool
setOperation(const NodePtr& merge,
             const char* operation)
{
    const KnobChoicePtr menu = merge ? std::dynamic_pointer_cast<KnobChoice>( merge->getKnobByName("operation") ) : KnobChoicePtr();

    if (!menu) {
        return false;
    }
    menu->setValueFromID(operation, 0);

    return menu->getActiveEntry().id == operation;
}

const char* const kMergeFont = "<font size=\"6\" color=\"#000000\" face=\"Droid Sans\">";

std::string
mergeLabel(const char* operation)
{
    return std::string(NATRON_CUSTOM_HTML_TAG_START) + '(' + operation + ')' + NATRON_CUSTOM_HTML_TAG_END;
}
} // anonymous namespace

// The text that a plug-in shows on its node from a parameter, here the operation of a Merge: the plug-in makes it when it
// is created, from the saved values in an .ntp, but from its defaults in a Python project, whose script sets the values
// later. A Merge in "difference" was then labelled "(over)", with the icon of over, and a Merge whose label has a font
// kept "(difference)" when the user set it back to over (#2001).
TEST(ProjectPythonRoundTrip, SublabelIsKept)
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
        ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
        project->resetProject();
        NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP);
        NodeGroupPtr group = groupNode ? std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() ) : NodeGroupPtr();
        ASSERT_TRUE(group);
        NodePtr plain = NatronTest::createNode(PLUGINID_OFX_MERGE);
        NodePtr withFont = NatronTest::createNode(PLUGINID_OFX_MERGE);
        NodePtr inGroup = NatronTest::createNode(PLUGINID_OFX_MERGE, group);
        ASSERT_TRUE(plain && withFont && inGroup);
        ASSERT_EQ( mergeLabel("over"), textOf(plain).label );
        KnobStringPtr fontLabel = std::dynamic_pointer_cast<KnobString>( withFont->getKnobByName(kUserLabelKnobName) );
        ASSERT_TRUE(fontLabel);
        fontLabel->setValue(kMergeFont + mergeLabel("over") + "</font>"); // as Natron 2.0 to 2.3 saved it
        fontLabel.reset();
        const std::string names[] = { plain->getFullyQualifiedName(), withFont->getFullyQualifiedName(), inGroup->getFullyQualifiedName() };
        for (const NodePtr& merge : { plain, withFont, inGroup }) {
            ASSERT_TRUE( setOperation(merge, "difference") );
        }
        ASSERT_EQ( kMergeFont + mergeLabel("difference") + "</font>", textOf(withFont).label );
        groupNode.reset();
        group.reset();
        plain.reset();
        withFont.reset();
        inGroup.reset();
        project.reset();

        ASSERT_TRUE( saveAndLoad(dir, f.fileName, f.format) );
        project = appPTR->getTopLevelInstance()->getProject();
        for (const std::string& name : names) {
            SCOPED_TRACE(name);
            const bool hasFont = (name == names[1]);
            const std::string before = hasFont ? kMergeFont : "";
            const std::string after = hasFont ? "</font>" : "";
            const NodePtr merge = project->getNodeByFullySpecifiedName(name);
            EXPECT_EQ( "difference", textOf(merge).sublabel );
            EXPECT_EQ( before + mergeLabel("difference") + after, textOf(merge).label );
            // and it follows the next change
            ASSERT_TRUE( setOperation(merge, "over") );
            EXPECT_EQ( "over", textOf(merge).sublabel );
            EXPECT_EQ( before + mergeLabel("over") + after, textOf(merge).label );
        }
    }
}

namespace {
// What SublabelOfAPyPlug* needs: a PyPlug made from a Group, by Export as PyPlug
class SublabelPyPlug
{
public:
    explicit SublabelPyPlug(const QTemporaryDir& tmpDir)
        : _dir( tmpDir.path() + QLatin1Char('/') )
        , _env( tmpDir.path() )
    {
        _env.setLoadFromPyFile(true);
        appPTR->getTopLevelInstance()->getProject()->resetProject();
    }

    // Exports groupNode as the PyPlug id, or as another one, id + suffix
    bool install(const NodePtr& groupNode,
                 const std::string& suffix = std::string())
    {
        const std::string pluginID = id + suffix;
        const std::string module = _module + suffix;
        const NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
        QString script;
        group->exportGroupToPython( QString::fromStdString(pluginID), QString::fromStdString(module), QString(), QString(), QString::fromUtf8("Other/Test"), 1, script );

        return NatronTest::writeFile( _dir + QString::fromStdString(module) + QString::fromUtf8(".py"), script.toUtf8() ) &&
               (_env.registerPyPlug(pluginID, module) != nullptr);
    }

    const char* const id = "net.natron.test.SublabelPyPlug";

private:
    const char* const _module = "NatronTestSublabelPyPlug";
    const QString _dir;
    NatronTest::ScopedPyPlugTestEnv _env;
    // destroyed first: the nodes of the PyPlug go before its environment
    const NatronTest::ProjectResetScope _resetProject;
};

// Saves the project as text in dir, with other names for the nodes called names, so that those that the script of a
// PyPlug makes get no saved values, and loads it
bool
saveRenameAndLoad(const QString& dir,
                  const std::vector<std::string>& names)
{
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString file = QString::fromUtf8("PyPlug.ntp");
    QString savedPath;

    if ( !project->saveProject(dir, file, &savedPath, eProjectFileFormatText) ) {
        return false;
    }
    QByteArray saved = NatronTest::readFile(dir + file);
    for (const std::string& name : names) {
        const QByteArray tag = QByteArray("<Plugin_script_name>") + name.c_str();
        EXPECT_EQ( 1, saved.count(tag + "</Plugin_script_name>") ) << name;
        saved.replace(tag + "</Plugin_script_name>", tag + "Other</Plugin_script_name>");
    }

    return NatronTest::writeFile(dir + file, saved) && project->loadProject(dir, file);
}
} // anonymous namespace

// The same for a group exported as a PyPlug: when its node is created; when a project that has it loads and its script
// makes a node that the project didn't save, so that only the script gives that node its text (also a Precomp,
// whose sublabel the project saves); and when the project saved another value than the script's, which here is the
// default of the plug-in.
TEST(ProjectPythonRoundTrip, SublabelOfAPyPlugIsKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    SublabelPyPlug pyPlug(tmpDir);
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    {
        const NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP);
        const NodeGroupPtr group = groupNode ? std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() ) : NodeGroupPtr();
        ASSERT_TRUE(group);
        const NodePtr merge = NatronTest::createNode(PLUGINID_OFX_MERGE, group);
        const NodePtr precomp = NatronTest::createNode(PLUGINID_NATRON_PRECOMP, group);
        ASSERT_TRUE(merge && precomp);
        merge->setScriptName("InPyPlug");
        precomp->setScriptName("Precomp");
        ASSERT_TRUE( setOperation(merge, "difference") );
        // as it does when it loads its project, which it doesn't have here
        const KnobStringPtr sublabel = std::dynamic_pointer_cast<KnobString>( precomp->getKnobByName(kNatronOfxParamStringSublabelName) );
        ASSERT_TRUE( sublabel && sublabel->getIsPersistent() );
        sublabel->setValue("first");
        ASSERT_EQ( mergeLabel("first"), textOf(precomp).label );
        ASSERT_TRUE( pyPlug.install(groupNode) );
    }
    project->resetProject();
    std::string name;
    {
        const NodePtr node = NatronTest::createNode(pyPlug.id);
        ASSERT_TRUE(node);
        name = node->getScriptName();
    }
    const auto inner = [&project, &name](const char* child) {
        return project->getNodeByFullySpecifiedName(name + '.' + child);
    };
    EXPECT_EQ( "difference", textOf( inner("InPyPlug") ).sublabel );
    EXPECT_EQ( mergeLabel("difference"), textOf( inner("InPyPlug") ).label );
    EXPECT_EQ( mergeLabel("first"), textOf( inner("Precomp") ).label );

    ASSERT_TRUE( saveRenameAndLoad( dir, { "InPyPlug", "Precomp" } ) );
    EXPECT_EQ( "difference", textOf( inner("InPyPlug") ).sublabel );
    EXPECT_EQ( mergeLabel("difference"), textOf( inner("InPyPlug") ).label );
    EXPECT_EQ( "first", textOf( inner("Precomp") ).sublabel );
    EXPECT_EQ( mergeLabel("first"), textOf( inner("Precomp") ).label );

    ASSERT_TRUE( setOperation(inner("InPyPlug"), "over") );
    ASSERT_TRUE( saveRenameAndLoad( dir, {} ) );
    EXPECT_EQ( "over", textOf( inner("InPyPlug") ).sublabel );
    EXPECT_EQ( mergeLabel("over"), textOf( inner("InPyPlug") ).label );
    ASSERT_TRUE( setOperation(inner("InPyPlug"), "difference") );
    EXPECT_EQ( mergeLabel("difference"), textOf( inner("InPyPlug") ).label );
}

// The same for a Write, which shows its file. Natron tells it of the file when the script of the PyPlug ends, but not in a
// project load. Also in a PyPlug inside another one: an expression gives a parameter of the Write, so that the function of
// the inner PyPlug leaves the text to its caller.
TEST(ProjectPythonRoundTrip, SublabelOfAWriteInAPyPlug)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_WRITEOIIO }, "openfx-io") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    SublabelPyPlug pyPlug(tmpDir);
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    {
        const NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP);
        const NodeGroupPtr group = groupNode ? std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() ) : NodeGroupPtr();
        ASSERT_TRUE(group);
        CreateNodeArgs args(PLUGINID_NATRON_WRITE, group);
        args.addParamDefaultValue<std::string>(kOfxImageEffectFileParamName, dir.toStdString() + "written.exr");
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
        const NodePtr write = appPTR->getTopLevelInstance()->createNode(args);
        ASSERT_TRUE(write);
        write->setScriptName("InPyPlug");
        const KnobIPtr quality = write->getKnobByName("quality");
        ASSERT_TRUE(quality);
        quality->setExpression(0, "90", false, true);
        ASSERT_TRUE( pyPlug.install(groupNode) );
    }
    project->resetProject();
    std::string name;
    {
        const NodePtr node = NatronTest::createNode(pyPlug.id);
        ASSERT_TRUE(node);
        name = node->getScriptName() + ".InPyPlug";
    }
    EXPECT_EQ( "written.exr", textOf( project->getNodeByFullySpecifiedName(name) ).sublabel );
    EXPECT_EQ( mergeLabel("written.exr"), textOf( project->getNodeByFullySpecifiedName(name) ).label );

    ASSERT_TRUE( saveRenameAndLoad( dir, { "InPyPlug" } ) );
    EXPECT_EQ( "written.exr", textOf( project->getNodeByFullySpecifiedName(name) ).sublabel );
    EXPECT_EQ( mergeLabel("written.exr"), textOf( project->getNodeByFullySpecifiedName(name) ).label );

    const auto setFile = [&](const char* file) {
        const KnobOutputFilePtr knob = std::dynamic_pointer_cast<KnobOutputFile>( project->getNodeByFullySpecifiedName(name)->getKnobByName(kOfxImageEffectFileParamName) );
        ASSERT_TRUE(knob);
        knob->setValue(dir.toStdString() + file);
    };
    setFile("other.exr");
    ASSERT_EQ( mergeLabel("other.exr"), textOf( project->getNodeByFullySpecifiedName(name) ).label );
    ASSERT_TRUE( saveRenameAndLoad( dir, {} ) );
    EXPECT_EQ( "other.exr", textOf( project->getNodeByFullySpecifiedName(name) ).sublabel );
    EXPECT_EQ( mergeLabel("other.exr"), textOf( project->getNodeByFullySpecifiedName(name) ).label );
    setFile("written.exr");
    EXPECT_EQ( mergeLabel("written.exr"), textOf( project->getNodeByFullySpecifiedName(name) ).label );

    project->resetProject();
    {
        const NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP);
        const NodeGroupPtr group = groupNode ? std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() ) : NodeGroupPtr();
        ASSERT_TRUE(group);
        const NodePtr inner = NatronTest::createNode(pyPlug.id, group);
        ASSERT_TRUE(inner);
        inner->setScriptName("Inner");
        ASSERT_TRUE( pyPlug.install(groupNode, "Outer") );
    }
    EXPECT_TRUE( NatronTest::readFile( dir + QString::fromUtf8("NatronTestSublabelPyPlugOuter.py") ).contains("\ndef _natronPyPlug_") );
    project->resetProject();
    {
        const NodePtr node = NatronTest::createNode(pyPlug.id + std::string("Outer"));
        ASSERT_TRUE(node);
        name = node->getScriptName() + ".Inner.InPyPlug";
    }
    ASSERT_TRUE( saveRenameAndLoad( dir, { "InPyPlug" } ) );
    EXPECT_EQ( "written.exr", textOf( project->getNodeByFullySpecifiedName(name) ).sublabel );
    EXPECT_EQ( mergeLabel("written.exr"), textOf( project->getNodeByFullySpecifiedName(name) ).label );
}

// A PyPlug that shows the operation of its Merge as its own parameter, as Fill does: a Python project writes the nodes of
// the PyPlug once, in a function, whatever the operations of its nodes, and each keeps its own text, also inside
// another Group
TEST(ProjectPythonRoundTrip, SublabelOfAPyPlugParameterIsKept)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    SublabelPyPlug pyPlug(tmpDir);
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    {
        const NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP);
        const NodeGroupPtr group = groupNode ? std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() ) : NodeGroupPtr();
        ASSERT_TRUE(group);
        const NodePtr merge = NatronTest::createNode(PLUGINID_OFX_MERGE, group);
        ASSERT_TRUE(merge);
        merge->setScriptName("InPyPlug");
        const std::string script = "g = app." + groupNode->getFullyQualifiedName() + "\n"
                                   "g.userNatron = g.createPageParam('userNatron', 'User')\n"
                                   "p = g.createChoiceParam('operation', 'Operation')\n"
                                   "g.userNatron.addParam(p)\n"
                                   "g.refreshUserParamsGUI()\n"
                                   "p.setAsAlias(g.getNode('InPyPlug').getParam('operation'))\n";
        std::string err;
        ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0) ) << err;
        ASSERT_TRUE( pyPlug.install(groupNode) );
    }
    project->resetProject();
    std::map<std::string, const char*> operations; // by the name of the Merge
    {
        const NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP);
        const NodeGroupPtr group = groupNode ? std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() ) : NodeGroupPtr();
        ASSERT_TRUE(group);
        const NodePtr first = NatronTest::createNode(pyPlug.id);
        const NodePtr second = NatronTest::createNode(pyPlug.id);
        const NodePtr inGroup = NatronTest::createNode(pyPlug.id, group);
        ASSERT_TRUE(first && second && inGroup);
        // (these enable the same parameters of the Merge, which the function also writes)
        operations[first->getFullyQualifiedName()] = "max";
        operations[second->getFullyQualifiedName()] = "multiply";
        operations[inGroup->getFullyQualifiedName()] = "difference";
    }
    for (const auto& o : operations) {
        ASSERT_TRUE( setOperation(project->getNodeByFullySpecifiedName(o.first), o.second) );
        ASSERT_EQ( mergeLabel(o.second), textOf( project->getNodeByFullySpecifiedName(o.first + ".InPyPlug") ).label ) << o.first;
    }

    ASSERT_TRUE( saveAndLoad(dir, "PyPlugs.py", eProjectFileFormatPython) );
    const QByteArray script = NatronTest::readFile( dir + QString::fromUtf8("PyPlugs.py") );
    EXPECT_EQ( 1, script.count("\ndef _natronPyPlug_") ) << script.constData();
    for (const auto& o : operations) {
        const NodePtr merge = project->getNodeByFullySpecifiedName(o.first + ".InPyPlug");
        EXPECT_EQ( o.second, textOf(merge).sublabel ) << o.first;
        EXPECT_EQ( mergeLabel(o.second), textOf(merge).label ) << o.first;
        EXPECT_TRUE( project->getNodeByFullySpecifiedName(o.first)->isPyPlug() ) << o.first;
    }
}
