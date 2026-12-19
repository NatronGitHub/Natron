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

// The default of a spatial double parameter given in normalised coordinates (kOfxParamPropDefaultCoordinateSystem
// kOfxParamCoordinatesNormalised, ofxParam.h) is converted to canonical coordinates by the host: a size or position in
// X is a fraction of the project's width, one in Y a fraction of its height. The parameters are those of the test
// plug-in net.natron.test.Params (Tests/OfxTestPlugin), on a project that is wider than it is high.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>

#include <gtest/gtest.h>

#include <QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/Format.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
class OfxParamNormalisedDefaultTest
    : public ::testing::Test
{
protected:
    ProjectPtr _project;
    Format _savedFormat;
    NodePtr _node;

    virtual void SetUp() OVERRIDE
    {
        if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
            return;
        }
        AppInstancePtr app = appPTR->getTopLevelInstance();
        _project = app->getProject();
        _project->getProjectDefaultFormat(&_savedFormat);
        setFormat( Format(0, 0, 1920, 1080, "NormalisedDefault", 1.) );
        CreateNodeArgs args( kNatronTestPluginParams, _project );
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        _node = app->createNode(args);
    }

    virtual void TearDown() OVERRIDE
    {
        if (_node) {
            _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
            _node.reset();
        }
        if (_project) {
            setFormat(_savedFormat);
        }
    }

    // setOrAddProjectFormat() only changes the format while it may be auto-set
    void setFormat(const Format& f)
    {
        _project->setAutoSetProjectFormatEnabled(true);
        _project->setOrAddProjectFormat(f);
    }

    bool skipped()
    {
        if (!_node) {
            NatronTestPlugin::reportMissing(kNatronTestPluginParams);

            return true;
        }

        return false;
    }

    KnobDoublePtr knob(const std::string& name) const
    {
        return std::dynamic_pointer_cast<KnobDouble>( _node->getKnobByName(name) );
    }
};

// #3037: the normalised default of a 1D size or position in Y is scaled by the height (it was scaled by the width,
// as in Natron 2.5.0); those in X, and the 2D ones, keep their axes
TEST_F(OfxParamNormalisedDefaultTest, DefaultIsScaledByTheAxisOfItsType)
{
    if ( skipped() ) {
        return;
    }
    Format f;
    _project->getProjectDefaultFormat(&f);
    ASSERT_EQ(1920, f.width());
    ASSERT_EQ(1080, f.height());
    const struct
    {
        const char* name;
        int dimension;
        double expected;
    }
    cases[] = {
        { "sizeXNormalisedDefault", 0, 0.25 * 1920 },
        { "sizeYNormalisedDefault", 0, 0.4 * 1080 },
        { "positionXNormalisedDefault", 0, 0.5 * 1920 },
        { "positionYNormalisedDefault", 0, 0.5 * 1080 },
        { "sizeXYNormalisedDefault", 0, 0.25 * 1920 },
        { "sizeXYNormalisedDefault", 1, 0.4 * 1080 },
    };
    for (const auto& c : cases) {
        KnobDoublePtr k = knob(c.name);
        ASSERT_TRUE( bool(k) ) << c.name;
        EXPECT_DOUBLE_EQ( c.expected, k->getValue(c.dimension) ) << c.name << " dimension " << c.dimension << " at creation";
        k->setValue(1., ViewSpec::all(), c.dimension);
        k->resetToDefaultValue(c.dimension);
        EXPECT_DOUBLE_EQ( c.expected, k->getValue(c.dimension) ) << c.name << " dimension " << c.dimension << " after a reset";
        EXPECT_FALSE( k->hasModifications(c.dimension) ) << c.name << " dimension " << c.dimension << " is at its default";
    }
}

// #3037: a project saved by Natron 2.5, which saved no value left at its default, keeps the value that 2.5 gave to the
// normalised default of a 1D size in Y (scaled by the width of the project's format), also after Natron 2.6 saves it
// again; the other parameters keep their defaults. The project's format (2048x1024) is neither the format of the
// project open before the load (1000x500) nor the default one.
TEST_F(OfxParamNormalisedDefaultTest, ProjectOfNatron25KeepsItsValue)
{
    if ( skipped() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("NormalisedDefault25.ntp");
    // the node of the project, made in the project's format: its values are the defaults
    _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    _node.reset();
    setFormat( Format(0, 0, 2048, 1024, "NormalisedDefault25", 1.) );
    {
        CreateNodeArgs args( kNatronTestPluginParams, _project );
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        _node = _project->getApp()->createNode(args);
    }
    ASSERT_TRUE( bool(_node) );
    ASSERT_FALSE( knob("sizeYNormalisedDefault")->hasModifications(0) );
    const std::string nodeName = _node->getScriptName_mt_safe();
    QString savedPath;
    ASSERT_TRUE( _project->saveProject(dir, name, &savedPath, eProjectFileFormatText) );
    // the project as Natron 2.5 saved it: only its version differs here
    QByteArray contents = NatronTest::readFile(dir + name);
    const QByteArray minor = QByteArray("<VersionMinor>") + QByteArray::number(NATRON_VERSION_MINOR) + "</VersionMinor>";
    const int at = contents.indexOf(minor);
    ASSERT_GE(at, 0) << contents.constData();
    contents.replace( at, minor.size(), QByteArray("<VersionMinor>5</VersionMinor>") );
    ASSERT_TRUE( NatronTest::writeFile(dir + name, contents) );

    for (int pass = 0; pass < 2; ++pass) {
        // another project is open, in another format; the load destroys its nodes
        _node.reset();
        _project->resetProject();
        setFormat( Format(0, 0, 1000, 500, "NormalisedDefaultOther", 1.) );
        ASSERT_TRUE( _project->loadProject(dir, name) ) << "pass " << pass;
        _node = _project->getNodeByName(nodeName);
        ASSERT_TRUE( bool(_node) ) << "pass " << pass;
        Format f;
        _project->getProjectDefaultFormat(&f);
        ASSERT_EQ(2048, f.width()) << "pass " << pass;
        ASSERT_EQ(1024, f.height()) << "pass " << pass;
        KnobDoublePtr sizeY = knob("sizeYNormalisedDefault");
        ASSERT_TRUE( bool(sizeY) );
        EXPECT_DOUBLE_EQ( 0.4 * 2048, sizeY->getValue() ) << "pass " << pass << ": the value of Natron 2.5";
        EXPECT_TRUE( sizeY->hasModifications(0) ) << "pass " << pass << ": it is not the default";
        EXPECT_DOUBLE_EQ( 0.25 * 2048, knob("sizeXNormalisedDefault")->getValue() ) << "pass " << pass;
        EXPECT_DOUBLE_EQ( 0.4 * 1024, knob("sizeXYNormalisedDefault")->getValue(1) ) << "pass " << pass;
        if (pass == 0) {
            // saved again by this version
            ASSERT_TRUE( _project->saveProject(dir, name, &savedPath, eProjectFileFormatText) );
        }
    }
    {
        KnobDoublePtr sizeY = knob("sizeYNormalisedDefault");
        sizeY->resetToDefaultValue(0);
        EXPECT_DOUBLE_EQ( 0.4 * 1024, sizeY->getValue() ) << "the default of this version";
    }
    // the next tests start from an untitled project (the node goes with it)
    _node.reset();
    _project->resetProject();
}

// A copy of these parameters on a group ("Create alias on group", "Pick...", KnobI::createDuplicateOnHolder()) resets to
// the same value as the parameter: it gets the normalisation of the default values (setDefaultValuesAreNormalized())
// and their axes (setDefaultValueAxis(): Y for a 1D size in Y), which a project saves with the user knob, in .ntp and
// .py files. Before, the copy had neither: its reset gave the normalised default (0.4) as a value in pixels.
TEST_F(OfxParamNormalisedDefaultTest, CopyOnAGroupResetsToTheDefaultOfTheParam)
{
    if ( skipped() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const struct
    {
        const char* name;
        int dimension;
        double expected;
    }
    cases[] = {
        { "sizeYNormalisedDefault", 0, 0.4 * 1080 },
        { "sizeXYNormalisedDefault", 0, 0.25 * 1920 },
        { "sizeXYNormalisedDefault", 1, 0.4 * 1080 },
    };
    std::string groupName;
    {
        NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, _project, NatronTest::GroupInitialNodes::eNone);
        ASSERT_TRUE( bool(groupNode) );
        groupName = groupNode->getScriptName_mt_safe();
        NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
        ASSERT_TRUE( bool(group) );
        for (const char * name : { "sizeYNormalisedDefault", "sizeXYNormalisedDefault" }) {
            const std::string copyName = std::string(name) + "Copy";
            ASSERT_TRUE( knob(name)->createDuplicateOnHolder(group.get(), KnobPagePtr(), KnobGroupPtr(), -1, false /*makeAlias*/,
                                                             copyName, copyName, std::string(), true /*refreshParams*/, true /*isUserKnob*/) ) << name;
        }
        for (const auto& c : cases) {
            KnobDoublePtr copy = std::dynamic_pointer_cast<KnobDouble>( groupNode->getKnobByName(std::string(c.name) + "Copy") );
            ASSERT_TRUE( bool(copy) ) << c.name;
            copy->setValue(1., ViewSpec::all(), c.dimension);
            copy->resetToDefaultValue(c.dimension);
            EXPECT_DOUBLE_EQ( c.expected, copy->getValue(c.dimension) ) << c.name << " dimension " << c.dimension;
            copy->setValue(1., ViewSpec::all(), c.dimension); // (saved, not the default)
        }
    }
    {
        // a copy that is not a user knob (the Tracker's Transform and CornerPin knobs) keeps defaults that are not
        // normalised, as before (on the node of the fixture, which no project saves)
        KnobDoublePtr internalCopy = std::dynamic_pointer_cast<KnobDouble>(
                                         knob("sizeYNormalisedDefault")->createDuplicateOnHolder(_node->getEffectInstance().get(), KnobPagePtr(),
                                                                                                 KnobGroupPtr(), -1, false /*makeAlias*/,
                                                                                                 "internalCopy", "internalCopy", std::string(),
                                                                                                 true /*refreshParams*/, false /*isUserKnob*/) );
        ASSERT_TRUE( bool(internalCopy) );
        EXPECT_FALSE( internalCopy->getDefaultValuesAreNormalized() );
        EXPECT_EQ( eValueIsNormalizedX, internalCopy->getDefaultValueAxis(0) );
    }
    // the node of the fixture goes with the project that the loads replace
    _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    _node.reset();
    for (ProjectFileFormatEnum format : { eProjectFileFormatText, eProjectFileFormatPython }) {
        const bool python = (format == eProjectFileFormatPython);
        SCOPED_TRACE(python ? "py" : "ntp");
        const QString name = QString::fromUtf8(python ? "NormalisedDefaultCopy.py" : "NormalisedDefaultCopy.ntp");
        QString savedPath;
        ASSERT_TRUE( _project->saveProject(dir, name, &savedPath, format) );
        ASSERT_TRUE( _project->loadProject(dir, name) );
        NodePtr groupNode = _project->getNodeByName(groupName);
        ASSERT_TRUE( bool(groupNode) );
        for (const auto& c : cases) {
            KnobDoublePtr copy = std::dynamic_pointer_cast<KnobDouble>( groupNode->getKnobByName(std::string(c.name) + "Copy") );
            ASSERT_TRUE( bool(copy) ) << c.name;
            EXPECT_DOUBLE_EQ( 1., copy->getValue(c.dimension) ) << c.name << " dimension " << c.dimension << ": the saved value";
            copy->resetToDefaultValue(c.dimension);
            EXPECT_DOUBLE_EQ( c.expected, copy->getValue(c.dimension) ) << c.name << " dimension " << c.dimension << " after a reset";
            copy->setValue(1., ViewSpec::all(), c.dimension);
        }
    }
    // the next tests start from an untitled project
    _project->resetProject();
}
} // anonymous namespace
