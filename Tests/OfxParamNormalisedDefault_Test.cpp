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

#include <cstring>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <QDir>
#include <QFileInfo>
#include <QTemporaryDir>

GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_OFF
// clang-format off
GCC_DIAG_OFF(unused-parameter)
GCC_DIAG_OFF(sign-compare)
#include <boost/archive/xml_iarchive.hpp>
#include <boost/archive/xml_oarchive.hpp>
GCC_DIAG_ON(sign-compare)
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_ON
GCC_DIAG_ON(unused-parameter)
// clang-format on

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/Format.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Plugin.h"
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
        // a copy that is not a user knob (the Tracker's Transform and CornerPin knobs) has them too (#3160; on the node
        // of the fixture, which no project saves)
        KnobDoublePtr internalCopy = std::dynamic_pointer_cast<KnobDouble>(
                                         knob("sizeYNormalisedDefault")->createDuplicateOnHolder(_node->getEffectInstance().get(), KnobPagePtr(),
                                                                                                 KnobGroupPtr(), -1, false /*makeAlias*/,
                                                                                                 "internalCopy", "internalCopy", std::string(),
                                                                                                 true /*refreshParams*/, false /*isUserKnob*/) );
        ASSERT_TRUE( bool(internalCopy) );
        EXPECT_TRUE( internalCopy->getDefaultValuesAreNormalized() );
        EXPECT_EQ( eValueIsNormalizedY, internalCopy->getDefaultValueAxis(0) );
        internalCopy->setValue(1., ViewSpec::all(), 0);
        internalCopy->resetToDefaultValue(0);
        EXPECT_DOUBLE_EQ( 0.4 * 1080, internalCopy->getValue() );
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

// #3160: a value left at the normalised default of the project's format is a change once the format changes, which
// the project saves: before, its state was not computed again, so the next load gave the param the default of the
// new format
TEST_F(OfxParamNormalisedDefaultTest, FormatChangeKeepsTheValueOfADefault)
{
    if ( skipped() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("NormalisedDefaultFormatChange.ntp");
    const std::string nodeName = _node->getScriptName_mt_safe();
    ASSERT_FALSE( knob("sizeXNormalisedDefault")->hasModifications(0) );
    setFormat( Format(0, 0, 1000, 500, "NormalisedDefaultFormatChange", 1.) );
    EXPECT_DOUBLE_EQ( 0.25 * 1920, knob("sizeXNormalisedDefault")->getValue() );
    EXPECT_TRUE( knob("sizeXNormalisedDefault")->hasModifications(0) ) << "the default is now 0.25 * 1000";
    EXPECT_TRUE( knob("positionYNormalisedDefault")->hasModifications(0) );
    QString savedPath;
    ASSERT_TRUE( _project->saveProject(dir, name, &savedPath, eProjectFileFormatText) );
    _node.reset();
    _project->resetProject();
    ASSERT_TRUE( _project->loadProject(dir, name) );
    _node = _project->getNodeByName(nodeName);
    ASSERT_TRUE( bool(_node) );
    EXPECT_DOUBLE_EQ( 0.25 * 1920, knob("sizeXNormalisedDefault")->getValue() );
    EXPECT_DOUBLE_EQ( 0.5 * 1080, knob("positionYNormalisedDefault")->getValue() );
    _node.reset();
    _project->resetProject();
}

// #3160: the Tracker's copies of the Transform center and of the CornerPin From and To points reset to the value of the
// plug-ins' params (their normalised defaults in pixels), with and without an input; a project, saved as a .ntp and a
// .py file, keeps the points at their defaults and those that were changed. Before, the copies had no normalised
// defaults: the center was reset to (0.5, 0.5) pixels, a corner to (0, 0), (1, 0), (1, 1) or (0, 1) pixels.
TEST_F(OfxParamNormalisedDefaultTest, TrackerTransformResetsToTheDefaultOfThePlugins)
{
    // the Tracker node creates internal Transform and CornerPin nodes
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN, PLUGINID_OFX_CONSTANT }, "openfx-misc") ) {
        return;
    }
    if (_node) {
        _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        _node.reset();
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const struct
    {
        const char* name;
        double expected[2];
    }
    cases[] = {
        { "center", { 960, 540 } },
        { "from1", { 0, 0 } },
        { "from2", { 1920, 0 } },
        { "from3", { 1920, 1080 } },
        { "from4", { 0, 1080 } },
        { "to2", { 1920, 0 } },
        { "to3", { 1920, 1080 } },
        { "to4", { 0, 1080 } },
    };
    for (int withInput = 0; withInput < 2; ++withInput) {
        SCOPED_TRACE(withInput ? "with an input" : "without an input");
        _project->resetProject();
        setFormat( Format(0, 0, 1920, 1080, "NormalisedDefault", 1.) );
        NodePtr tracker = NatronTest::createNode(PLUGINID_NATRON_TRACKER);
        ASSERT_TRUE( bool(tracker) );
        const std::string trackerName = tracker->getScriptName_mt_safe();
        if (withInput) {
            NodePtr constant = NatronTest::createNode(PLUGINID_OFX_CONSTANT);
            ASSERT_TRUE( bool(constant) );
            ASSERT_TRUE( tracker->connectInput(constant, 0) );
        }
        for (const auto& c : cases) {
            KnobDoublePtr k = std::dynamic_pointer_cast<KnobDouble>( tracker->getKnobByName(c.name) );
            ASSERT_TRUE( bool(k) ) << c.name;
            for (int i = 0; i < 2; ++i) {
                EXPECT_DOUBLE_EQ( c.expected[i], k->getValue(i) ) << c.name << " dimension " << i << " at creation";
                k->setValue(123., ViewSpec::all(), i);
                k->resetToDefaultValue(i);
                EXPECT_DOUBLE_EQ( c.expected[i], k->getValue(i) ) << c.name << " dimension " << i << " after a reset";
                EXPECT_FALSE( k->hasModifications(i) ) << c.name << " dimension " << i;
            }
        }
        // a changed point
        KnobDoublePtr to3 = std::dynamic_pointer_cast<KnobDouble>( tracker->getKnobByName("to3") );
        to3->setValue(100., ViewSpec::all(), 0);
        to3->setValue(200., ViewSpec::all(), 1);
        for (ProjectFileFormatEnum format : { eProjectFileFormatText, eProjectFileFormatPython }) {
            const bool python = (format == eProjectFileFormatPython);
            SCOPED_TRACE(python ? "py" : "ntp");
            const QString name = QString::fromUtf8(python ? "TrackerDefaults.py" : "TrackerDefaults.ntp");
            QString savedPath;
            ASSERT_TRUE( _project->saveProject(dir, name, &savedPath, format) );
            ASSERT_TRUE( _project->loadProject(dir, name) );
            tracker = _project->getNodeByName(trackerName);
            ASSERT_TRUE( bool(tracker) );
            for (const auto& c : cases) {
                KnobDoublePtr k = std::dynamic_pointer_cast<KnobDouble>( tracker->getKnobByName(c.name) );
                ASSERT_TRUE( bool(k) ) << c.name;
                const bool changed = (std::string(c.name) == "to3");
                for (int i = 0; i < 2; ++i) {
                    EXPECT_DOUBLE_EQ( changed ? (i ? 200. : 100.) : c.expected[i], k->getValue(i) ) << c.name << " dimension " << i << " after the load";
                }
            }
            KnobDoublePtr center = std::dynamic_pointer_cast<KnobDouble>( tracker->getKnobByName("center") );
            center->setValue(123., ViewSpec::all(), 0);
            center->resetToDefaultValue(0);
            EXPECT_DOUBLE_EQ( 960., center->getValue(0) ) << "a reset after the load";
        }
    }
    _project->resetProject();
}

// #3160: a project saved by Natron 2.5, whose Tracker reset of a point gave it its normalised default in pixels (a value
// that 2.5 didn't save, as it was its default), keeps that value, also after Natron 2.6 saves it again; the values that
// it saved replace it
TEST_F(OfxParamNormalisedDefaultTest, TrackerTransformOfANatron25ProjectKeepsItsValue)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    if (_node) {
        _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        _node.reset();
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("TrackerDefaults25.ntp");
    std::string trackerName;
    {
        NodePtr tracker = NatronTest::createNode(PLUGINID_NATRON_TRACKER);
        ASSERT_TRUE( bool(tracker) );
        trackerName = tracker->getScriptName_mt_safe();
        KnobDoublePtr to3 = std::dynamic_pointer_cast<KnobDouble>( tracker->getKnobByName("to3") );
        ASSERT_TRUE( bool(to3) );
        to3->setValue(100., ViewSpec::all(), 0);
    }
    QString savedPath;
    ASSERT_TRUE( _project->saveProject(dir, name, &savedPath, eProjectFileFormatText) );
    QByteArray contents = NatronTest::readFile(dir + name);
    // the header alone says Natron 2.5 (the node keeps this Natron's archive): this tests the header clause of
    // Node::loadKnobs()
    ASSERT_TRUE( NatronTest::markHeaderSavedByNatron25(&contents) );
    ASSERT_TRUE( NatronTest::writeFile(dir + name, contents) );
    for (int pass = 0; pass < 2; ++pass) {
        _project->resetProject();
        ASSERT_TRUE( _project->loadProject(dir, name) ) << "pass " << pass;
        NodePtr tracker = _project->getNodeByName(trackerName);
        ASSERT_TRUE( bool(tracker) ) << "pass " << pass;
        KnobDoublePtr from3 = std::dynamic_pointer_cast<KnobDouble>( tracker->getKnobByName("from3") );
        KnobDoublePtr to3 = std::dynamic_pointer_cast<KnobDouble>( tracker->getKnobByName("to3") );
        KnobDoublePtr center = std::dynamic_pointer_cast<KnobDouble>( tracker->getKnobByName("center") );
        ASSERT_TRUE(from3 && to3 && center);
        EXPECT_DOUBLE_EQ( 1., from3->getValue(0) ) << "pass " << pass << ": the value of a reset in Natron 2.5";
        EXPECT_DOUBLE_EQ( 1., from3->getValue(1) ) << "pass " << pass;
        EXPECT_TRUE( from3->hasModifications(0) ) << "pass " << pass;
        // (the center, hidden, is saved whatever its value, by Natron 2.5 too: hasModificationsForSerialization())
        EXPECT_DOUBLE_EQ( 0.5 * 1920, center->getValue(0) ) << "pass " << pass << ": the saved value";
        EXPECT_DOUBLE_EQ( 100., to3->getValue(0) ) << "pass " << pass << ": the saved value";
        EXPECT_DOUBLE_EQ( 1080., to3->getValue(1) ) << "pass " << pass << ": saved with the changed dimension";
        if (pass == 0) {
            ASSERT_TRUE( _project->saveProject(dir, name, &savedPath, eProjectFileFormatText) );
        }
    }
    _project->resetProject();
}
} // anonymous namespace

namespace {
// The points of a Tracker and their values in pixels, on a 1920x1080 format
struct TrackerPoint
{
    const char* name;
    double value[2];
};

// node's points, which must have those values (what: the case, for the failures)
void
expectPoints(const NodePtr& node,
             const std::vector<TrackerPoint>& points,
             const std::string& what)
{
    for (const TrackerPoint& p : points) {
        KnobDoublePtr k = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName(p.name) );
        ASSERT_TRUE( bool(k) ) << what << ": " << p.name;
        for (int i = 0; i < 2; ++i) {
            EXPECT_DOUBLE_EQ( p.value[i], k->getValue(i) ) << what << ": " << p.name << " dimension " << i;
        }
    }
}

// xml without the saved knob name of the first node that has it, with the count of that node's knobs, as if it had its
// default value
std::string
withoutKnob(std::string xml,
            const std::string& name)
{
    const std::size_t at = xml.find("<Name>" + name + "</Name>");
    const std::size_t start = (at == std::string::npos) ? at : xml.rfind("<item>", at);
    const std::size_t countAt = (start == std::string::npos) ? start : xml.rfind("<KnobsCount>", start);
    if (countAt == std::string::npos) {
        ADD_FAILURE() << "no saved " << name;

        return xml;
    }
    // the end of the item, which has an item for each dimension
    std::size_t end = start + 1;
    for (int depth = 1; depth > 0; ) {
        const std::size_t open = xml.find("<item>", end);
        const std::size_t close = xml.find("</item>", end);
        if (close == std::string::npos) {
            ADD_FAILURE() << "no end of " << name;

            return xml;
        }
        if ( (open != std::string::npos) && (open < close) ) {
            ++depth;
            end = open + 1;
        } else {
            --depth;
            end = close + std::strlen("</item>");
        }
    }
    xml.erase(start, end - start);
    const std::size_t countStart = countAt + std::strlen("<KnobsCount>");
    const std::size_t countEnd = xml.find("</KnobsCount>", countStart);
    const int count = std::stoi( xml.substr(countStart, countEnd - countStart) );
    xml.replace( countStart, countEnd - countStart, std::to_string(count - 1) );

    return xml;
}

// xml, a node that saveNode() saved, as Natron 2.5 saved it: the node serialization version of Natron 2.5 (15), without
// the elements that later versions added (the converted PyPlug's ID and labels; SubGraphEditable is only saved for a
// PyPlug). The knobs keep the serialization of this version, which loads them as before.
std::string
asNodeOfNatron25(std::string xml)
{
    const std::size_t node = xml.find("<Node class_id=");
    const std::size_t version = (node == std::string::npos) ? node : xml.find("version=\"", node);
    if ( (version == std::string::npos) || ( xml.find('>', node) < version ) ) {
        ADD_FAILURE() << "no node version";

        return xml;
    }
    const std::size_t start = version + std::strlen("version=\"");
    xml.replace( start, xml.find('"', start) - start, std::to_string(NODE_SERIALIZATION_INTRODUCES_TRACKER_CONTEXT) );
    for (const char * name : {
             "ConvertedPyPlugID", "ConvertedPyPlugVersion", "ConvertedPyPlugLabel", "ConvertedPyPlugGrouping",
             "ConvertedPyPlugDescription", "ConvertedPyPlugIconFilePath"
         }) {
        const std::string open = std::string("<") + name + ">", close = std::string("</") + name + ">";
        const std::size_t at = xml.find(open);
        const std::size_t end = (at == std::string::npos) ? at : xml.find(close, at);
        if (end == std::string::npos) {
            ADD_FAILURE() << "no " << name;

            return xml;
        }
        xml.erase( at, end + close.size() - at );
    }

    return xml;
}

// A PyPlug of the tests (moduleName.py in dir, on the Python path, removed with the scope) whose createInstance() is
// body; registered plug-ins can't be removed: the scope deactivates it
struct PyPlugScope
{
    Plugin* plugin = nullptr;
    std::string pathDir, moduleName;

    PyPlugScope(const QTemporaryDir& tmpDir,
                const std::string& pyPlugID,
                const std::string& header,
                const std::string& body)
    {
        const QString dir = tmpDir.path() + QLatin1Char('/');
        const QString module = QString::fromStdString( "NatronTest" + pyPlugID.substr(pyPlugID.rfind('.') + 1) );
        const std::string script = header + "from NatronEngine import *\n"
                                            "def getPluginID():\n"
                                            "    return '" + pyPlugID + "'\n"
                                            "def getLabel():\n"
                                            "    return '" + module.toStdString() + "'\n"
                                            "def getVersion():\n"
                                            "    return 1\n"
                                            "def createInstance(app, group):\n" + body;
        if ( !NatronTest::writeFile( dir + module + QString::fromUtf8(".py"), QByteArray( script.c_str() ) ) ) {
            ADD_FAILURE() << "cannot write the module";

            return;
        }
        std::string err, output;
        pathDir = tmpDir.path().toStdString();
        moduleName = module.toStdString();
        // importlib.invalidate_caches(): the module may be written in the same clock tick as the previous import from
        // this directory (the import system caches its listing)
        EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import importlib\nimportlib.invalidate_caches()\n"
                                                                                      "import sys\nsys.path.insert(0, r'" + pathDir + "')\n"
                                                                                      // imported, as AppManager::loadPythonGroups() does
                                                                                      "import " + moduleName + "\n", &err, &output) ) << err;
        plugin = appPTR->registerPlugin( dir, QStringList() << QString::fromUtf8("Other") << QString::fromUtf8("Test"),
                                         QString::fromStdString(pyPlugID), module, QString(), QStringList(),
                                         false, false, 0, false, 1, 0, false );
        if (plugin) {
            plugin->setPythonModule(dir + module);
        }
    }

    PyPlugScope(const PyPlugScope&) = delete;
    PyPlugScope& operator=(const PyPlugScope&) = delete;

    // a destructor must not throw (C.36, C.37)
    ~PyPlugScope()
    {
        if (plugin) {
            plugin->setActivated(false);
        }
        std::string err, output;
        if ( !pathDir.empty() &&
             !NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\n"
                                                                               "sys.path.remove(r'" + pathDir + "')\n"
                                                                               "sys.modules.pop('" + moduleName + "', None)\n", &err, &output) ) {
            ADD_FAILURE() << err;
        }
    }
};
} // anonymous namespace

// #3160: Tests/data/Callbacks-2.5.ntp, a project that the Natron 2.5.0 release saved, with a Tracker whose points it
// set to the format (1920x1080) and the center, which it saved (the center, hidden, whatever its value), but not the
// points at their 2.5 defaults (from1 and to1, at 0): it loads with those values (a guard). Without from3, as Natron 2.5
// saved a point that a reset gave its normalised default in pixels (1, 1), from3 keeps that value, also when the
// project is of Natron 2.6 (VersionMinor 6) and only its nodes were saved by Natron 2.5, as in a copy of Natron 2.5
// (the clipboard) pasted into Natron 2.6, which has no project version.
TEST_F(OfxParamNormalisedDefaultTest, TrackerOfANatron25FileKeepsItsValues)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    if (_node) {
        _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        _node.reset();
    }
    const QByteArray real = NatronTest::readFile( QString::fromUtf8(NATRON_TESTS_DATA_DIR "/Callbacks-2.5.ntp") );
    ASSERT_FALSE( real.isEmpty() );
    const std::string withoutFrom3 = withoutKnob(real.toStdString(), "from3");
    std::string nodesOf25 = withoutFrom3;
    const std::string minor25("<VersionMinor>5</VersionMinor>");
    ASSERT_NE( std::string::npos, nodesOf25.find(minor25) );
    nodesOf25.replace( nodesOf25.find(minor25), minor25.size(), "<VersionMinor>6</VersionMinor>" );
    const std::vector<TrackerPoint> saved = {
        { "center", { 960, 540 } },
        { "from1", { 0, 0 } }, { "from2", { 1920, 0 } }, { "from4", { 0, 1080 } },
        { "to1", { 0, 0 } }, { "to2", { 1920, 0 } }, { "to3", { 1920, 1080 } }, { "to4", { 0, 1080 } },
    };
    const struct
    {
        const char* name;
        std::string contents;
        double from3[2];
    }
    cases[] = {
        { "the file of Natron 2.5.0", real.toStdString(), { 1920, 1080 } },
        { "without from3", withoutFrom3, { 1, 1 } },
        { "without from3, nodes of Natron 2.5 in a project of Natron 2.6", nodesOf25, { 1, 1 } },
    };
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("Callbacks-2.5.ntp");
    for (const auto& c : cases) {
        SCOPED_TRACE(c.name);
        ASSERT_TRUE( NatronTest::writeFile( dir + name, QByteArray( c.contents.c_str(), (int)c.contents.size() ) ) );
        _project->resetProject();
        ASSERT_TRUE( _project->loadProject(dir, name) );
        NodePtr tracker = _project->getNodeByName("Tracker1");
        ASSERT_TRUE( bool(tracker) );
        expectPoints(tracker, saved, c.name);
        expectPoints(tracker, { { "from3", { c.from3[0], c.from3[1] } } }, c.name);
    }
    _project->resetProject();
}

// #3160: a PyPlug that the exporter of Natron 2.5 wrote (version 10) sets only the values that differed from their 2.5
// defaults, dimension by dimension (exportKnobValues()): a Tracker point that it doesn't set has the value of Natron 2.5
// (its normalised default in pixels, 1 for from3), and the dimension of to3 that it doesn't set too. A PyPlug of Natron
// 2.6 (version 11) and one written by hand give them their defaults. The same holds for the PyPlug given to
// NatronRenderer as its script (AppInstance::loadPythonScript(), which calls createInstance(app, app): the Tracker is
// in the project, #3102).
TEST_F(OfxParamNormalisedDefaultTest, TrackerOfANatron25PyPlugKeepsItsValues)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    if (_node) {
        _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        _node.reset();
    }
    _project->resetProject();
    setFormat( Format(0, 0, 1920, 1080, "NormalisedDefault", 1.) );
    const std::string body = std::string("    lastNode = app.createNode('") + PLUGINID_NATRON_TRACKER + "', 1, group)\n"
                                         "    lastNode.setScriptName('Tracker1')\n"
                                         "    param = lastNode.getParam('center')\n"
                                         "    param.setValue(960, 0)\n"
                                         "    param.setValue(540, 1)\n"
                                         "    param = lastNode.getParam('to3')\n"
                                         "    param.setValue(100, 0)\n";
    const std::string exported("# -*- coding: utf-8 -*-\n# DO NOT EDIT THIS FILE\n# Natron PyPlug\n"
                               "# This file was automatically generated by Natron PyPlug exporter version ");
    const struct
    {
        const char* id;
        std::string header;
        double from3[2];
        double to3[2];
    }
    cases[] = {
        { "net.natron.test.TrackerPyPlug25", exported + "10.\n", { 1, 1 }, { 100, 1 } },
        { "net.natron.test.TrackerPyPlug26", exported + "11.\n", { 1920, 1080 }, { 100, 1080 } },
        { "net.natron.test.TrackerPyPlugByHand", std::string(), { 1920, 1080 }, { 100, 1080 } },
    };
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    for (const auto& c : cases) {
        SCOPED_TRACE(c.id);
        PyPlugScope pyPlug(tmpDir, c.id, c.header, body);
        ASSERT_TRUE(pyPlug.plugin);
        NatronTest::NodeScope nodes;
        NodePtr pyPlugNode = nodes.add( NatronTest::createNode(c.id) );
        ASSERT_TRUE( bool(pyPlugNode) );
        NodeGroup* group = pyPlugNode->isEffectGroup();
        ASSERT_TRUE(group);
        NodePtr tracker = group->getNodeByName("Tracker1");
        ASSERT_TRUE( bool(tracker) );
        expectPoints(tracker, {
            { "center", { 960, 540 } }, { "from1", { 0, 0 } }, { "from2", { c.from3[0], 0 } },
            { "from3", { c.from3[0], c.from3[1] } }, { "to3", { c.to3[0], c.to3[1] } },
        }, c.id);

        // the same script given to NatronRenderer, from a directory of its own (loadPythonScript() adds it to
        // sys.path, and registers the module under the name of the file)
        const std::string scriptModule = "NatronTestScript" + std::string(c.id).substr(std::string(c.id).rfind('.') + 1);
        const QString scriptDir = tmpDir.path() + QString::fromUtf8("/script");
        ASSERT_TRUE( QDir().mkpath(scriptDir) );
        const QString scriptPath = scriptDir + QLatin1Char('/') + QString::fromStdString(scriptModule) + QString::fromUtf8(".py");
        const std::string script = c.header + "from NatronEngine import *\ndef createInstance(app, group):\n" + body;
        ASSERT_TRUE( NatronTest::writeFile( scriptPath, QByteArray( script.c_str() ) ) );
        EXPECT_TRUE( _project->getApp()->loadPythonScript( QFileInfo(scriptPath) ) );
        NodePtr scriptTracker = _project->getNodeByName("Tracker1");
        EXPECT_TRUE( bool(scriptTracker) );
        if (scriptTracker) {
            expectPoints(scriptTracker, {
                { "center", { 960, 540 } }, { "from1", { 0, 0 } }, { "from2", { c.from3[0], 0 } },
                { "from3", { c.from3[0], c.from3[1] } }, { "to3", { c.to3[0], c.to3[1] } },
            }, std::string(c.id) + " given as the script");
            scriptTracker->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        }
        // what loadPythonScript() left: the directory in sys.path, the module in sys.modules and in __main__
        const std::string dirLiteral = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::pythonStringLiteral(scriptDir).toStdString();
        std::string err, output;
        EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\n"
                                                                                      "while " + dirLiteral + " in sys.path:\n"
                                                                                      "    sys.path.remove(" + dirLiteral + ")\n"
                                                                                      "sys.modules.pop('" + scriptModule + "', None)\n"
                                                                                      "globals().pop('" + scriptModule + "', None)\n",
                                                                                      &err, &output) ) << err;
    }
    _project->resetProject();
}

// #3160: a node preset of Natron 2.5 (.nps, node serialization version 15) loaded onto a Tracker leaves the points that
// it doesn't have as they are, as Natron 2.5 left a knob that a preset didn't have (a preset load doesn't reset them,
// Node::loadPreset()): a moved point stays where it is, and the point of a new Tracker keeps the Tracker's value; the
// preset's points replace theirs. Before, a 2.5 preset gave the points that it didn't have the 2.5 value (1, 1).
TEST_F(OfxParamNormalisedDefaultTest, TrackerPresetOfNatron25KeepsThePointsThatItDoesNotHave)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    if (_node) {
        _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        _node.reset();
    }
    NatronTest::NodeScope nodes;
    NodePtr source = nodes.create(PLUGINID_NATRON_TRACKER);
    ASSERT_TRUE( bool(source) );
    KnobDoublePtr sourceTo3 = std::dynamic_pointer_cast<KnobDouble>( source->getKnobByName("to3") );
    ASSERT_TRUE( bool(sourceTo3) );
    sourceTo3->setValue(100., ViewSpec::all(), 0);
    sourceTo3->setValue(200., ViewSpec::all(), 1);
    // (from3 is at its default: the preset doesn't have it)
    const NodeSerializationPtr preset = NatronTest::loadNode( asNodeOfNatron25( NatronTest::saveNode(source) ) );
    ASSERT_TRUE( bool(preset) );
    ASSERT_FALSE( preset->isSavedByNatron26OrLater() );

    NodePtr moved = nodes.create(PLUGINID_NATRON_TRACKER);
    NodePtr fresh = nodes.create(PLUGINID_NATRON_TRACKER);
    ASSERT_TRUE(moved && fresh);
    KnobDoublePtr movedFrom3 = std::dynamic_pointer_cast<KnobDouble>( moved->getKnobByName("from3") );
    ASSERT_TRUE( bool(movedFrom3) );
    movedFrom3->setValue(10., ViewSpec::all(), 0);
    movedFrom3->setValue(20., ViewSpec::all(), 1);
    moved->loadPreset(*preset);
    expectPoints(moved, { { "from3", { 10, 20 } }, { "to3", { 100, 200 } }, { "center", { 960, 540 } } }, "a moved point");
    fresh->loadPreset(*preset);
    expectPoints(fresh, { { "from3", { 1920, 1080 } }, { "to3", { 100, 200 } }, { "center", { 960, 540 } } }, "a new Tracker");
}

// #3160: a project of Natron 2.5 that saved the inner nodes of a PyPlug loads them over the nodes that the PyPlug's
// script made (loadSavedValuesOverScript()), and a value that it didn't save stays the script's, as in Natron 2.5: the
// script (a PyPlug of Natron 2.6, or written by hand) sets from3, which the project doesn't have. Before, from3 got the
// 2.5 value (1, 1) over the script's.
TEST_F(OfxParamNormalisedDefaultTest, TrackerInAPyPlugOfANatron25ProjectKeepsTheScriptsValue)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    if (_node) {
        _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        _node.reset();
    }
    _project->resetProject();
    setFormat( Format(0, 0, 1920, 1080, "NormalisedDefault", 1.) );
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const std::string body = std::string("    lastNode = app.createNode('") + PLUGINID_NATRON_TRACKER + "', 1, group)\n"
                                         "    lastNode.setScriptName('Tracker1')\n"
                                         "    param = lastNode.getParam('from3')\n"
                                         "    param.setValue(500, 0)\n"
                                         "    param.setValue(600, 1)\n";
    PyPlugScope pyPlug(tmpDir, "net.natron.test.TrackerPyPlugInner", std::string(), body);
    ASSERT_TRUE(pyPlug.plugin);
    std::string pyPlugName;
    {
        NodePtr pyPlugNode = NatronTest::createNode("net.natron.test.TrackerPyPlugInner");
        ASSERT_TRUE( bool(pyPlugNode) );
        pyPlugName = pyPlugNode->getScriptName_mt_safe();
    }
    const QString name = QString::fromUtf8("TrackerPyPlug25.ntp");
    QString savedPath;
    ASSERT_TRUE( _project->saveProject(dir, name, &savedPath, eProjectFileFormatText) );
    std::string contents = NatronTest::readFile(dir + name).toStdString();
    ASSERT_NE( std::string::npos, contents.find("<Name>from3</Name>") ) << "the project saves the inner Tracker";
    contents = withoutKnob(contents, "from3");
    // a project of Natron 2.5: its header and its nodes' archive, which has no PyPlug's whole Group, so that the
    // PyPlug's script makes the inner nodes (isMadeByInstalledScript())
    QByteArray contents25( contents.c_str(), (int)contents.size() );
    ASSERT_TRUE( NatronTest::markSavedByNatron25(&contents25) );
    ASSERT_TRUE( NatronTest::writeFile(dir + name, contents25) );
    _project->resetProject();
    ASSERT_TRUE( _project->loadProject(dir, name) );
    NodePtr pyPlugNode = _project->getNodeByName(pyPlugName);
    ASSERT_TRUE( bool(pyPlugNode) );
    NodeGroup* group = pyPlugNode->isEffectGroup();
    ASSERT_TRUE(group);
    NodePtr tracker = group->getNodeByName("Tracker1");
    ASSERT_TRUE( bool(tracker) );
    expectPoints(tracker, { { "from3", { 500, 600 } } }, "the script's value");
    _project->resetProject();
}
