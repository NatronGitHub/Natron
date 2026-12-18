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

// OFX 1.5 StrChoice params (kOfxParamTypeStrChoice, "String-Valued Choice Parameters" in ofxParameter.rst),
// #1101: "The host stores the string value rather than the index of the option, and when loading a project,
// finds and selects the option with the corresponding enum." paramGetValue/paramSetValue pass the enum
// (kOfxParamPropChoiceEnum), the menu shows the options (kOfxParamPropChoiceOption) in their
// kOfxParamPropChoiceOrder, the default is the plug-in's enum or the first option, and an enum that the
// plug-in removed gives the default when a project is loaded. They are KnobChoice knobs (ChoiceParam in
// Python), which animate if the plug-in asks for it, with step interpolation; a project saves the enum of each
// keyframe. The test plug-in is Tests/OfxTestPlugin/NatronTestPluginChoice.cpp.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <atomic>
#include <cctype>
#include <cstring>
#include <list>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include <QFileInfo>
#include <QTemporaryDir>

GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_OFF
// clang-format off
GCC_DIAG_OFF(unused-parameter)
GCC_DIAG_OFF(sign-compare)
#include <boost/archive/xml_iarchive.hpp>
#include <boost/archive/xml_oarchive.hpp>
#include <boost/serialization/list.hpp>
#include <boost/serialization/map.hpp>
#include <boost/serialization/string.hpp>
#include <boost/serialization/vector.hpp>
#include <boost/serialization/version.hpp>
GCC_DIAG_ON(sign-compare)
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_ON
GCC_DIAG_ON(unused-parameter)
// clang-format on

#include <ofxNatron.h>
#include <ofxParam.h>
#include <ofxhImageEffect.h>
#include <ofxhParam.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/KnobSerialization.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Project.h"
#include "Engine/PyParameter.h"
#include "Engine/Transform.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

// Tests/OfxTestPlugin/NatronTestPluginChoice.cpp
#define kNatronTestPluginStrChoice "net.natron.test.StrChoice"

NATRON_NAMESPACE_USING

namespace {
NodePtr
createStrChoiceNode(const NodeSerializationPtr& serialization = NodeSerializationPtr())
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( kNatronTestPluginStrChoice, app->getProject() );

    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    if (serialization) {
        args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, serialization);
        args.setProperty<bool>(kCreateNodeArgsPropSilent, true);
    }

    return app->createNode(args);
}

OfxParamHandle
paramHandle(const NodePtr& node,
            const char* name)
{
    OFX::Host::Param::Instance* param = NatronTestPlugin::ofxParam(node, name);

    return param ? param->getHandle() : 0;
}

// the value of a StrChoice param, as the plug-in gets it
::testing::AssertionResult
getEnum(OfxParamHandle param,
        std::string* value)
{
    const char* v = 0;
    OfxStatus stat = NatronTestPlugin::parameterSuite()->paramGetValue(param, &v);

    if (stat != kOfxStatOK) {
        return ::testing::AssertionFailure() << "paramGetValue returned " << stat;
    }
    if (!v) {
        return ::testing::AssertionFailure() << "paramGetValue returned a NULL string";
    }
    *value = v;

    return ::testing::AssertionSuccess();
}

std::string
enumOf(OfxParamHandle param)
{
    std::string value;

    return getEnum(param, &value) ? value : std::string("<error>");
}

// the serialization of the knob name in a loaded node
KnobSerializationPtr
serializedKnob(const NodeSerializationPtr& node,
               const std::string& name)
{
    for (NodeSerialization::KnobValues::const_iterator it = node->getKnobsValues().begin(); it != node->getKnobsValues().end(); ++it) {
        if ( (*it)->getName() == name ) {
            return *it;
        }
    }

    return KnobSerializationPtr();
}

// the number of log entries of the context whose message is message; with an empty context, of all the entries
// whose message contains message
int
logCount(const std::string& context,
         const std::string& message)
{
    std::list<LogEntry> entries;
    appPTR->getErrorLog_mt_safe(&entries);
    const QString m = QString::fromUtf8( message.c_str() );
    int n = 0;
    for (std::list<LogEntry>::const_iterator it = entries.begin(); it != entries.end(); ++it) {
        if ( context.empty() ? it->message.contains(m) :
             ( ( it->context == QString::fromUtf8( context.c_str() ) ) && (it->message == m) ) ) {
            ++n;
        }
    }

    return n;
}

// replace every occurrence of from by to
std::string
replaceAll(std::string s,
           const std::string& from,
           const std::string& to)
{
    for (std::size_t pos = s.find(from); pos != std::string::npos; pos = s.find(from, pos + to.size())) {
        s.replace(pos, from.size(), to);
    }

    return s;
}

class OfxStrChoiceParamTest
    : public testing::Test
{
protected:

    virtual void SetUp() OVERRIDE FINAL
    {
        if ( !NatronTestPlugin::isAvailable(kNatronTestPluginStrChoice) ) {
            return;
        }
        _node = createStrChoiceNode();
        ASSERT_TRUE( bool(_node) );
        _str = paramHandle(_node, "str");
        ASSERT_TRUE(_str != 0);
        _knob = std::dynamic_pointer_cast<KnobChoice>( _node->getKnobByName("str") );
        ASSERT_TRUE( bool(_knob) );
    }

    virtual void TearDown() OVERRIDE FINAL
    {
        _knob.reset();
        destroy(_node);
    }

    static void destroy(NodePtr& node)
    {
        if (node) {
            node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        }
        node.reset();
    }

    // a node created from xml, the saved _node edited by the caller
    NodePtr restore(const std::string& xml)
    {
        return createStrChoiceNode( NatronTest::loadNode(xml) );
    }

    NodePtr _node;
    OfxParamHandle _str = 0;
    KnobChoicePtr _knob;
};
} // anonymous namespace

#define SKIP_IF_NO_PLUGIN() \
    if (!_node) { \
        NatronTestPlugin::reportMissing(kNatronTestPluginStrChoice); \
        return; \
    }

// "To check for availability of this param type, a plugin may check the host property
// kOfxParamHostPropSupportsStrChoice". They animate (kOfxParamHostPropSupportsStrChoiceAnimation), and a Choice
// param of a project loads into a StrChoice param of the same name (kNatronOfxParamHostPropRestoresChoiceAsStrChoice).
TEST(OfxStrChoiceParamHost, Supported)
{
    ASSERT_TRUE(OFX::Host::ImageEffect::gImageEffectHost != NULL);
    const OFX::Host::Property::Set& props = OFX::Host::ImageEffect::gImageEffectHost->getProperties();
    EXPECT_EQ( 1, props.getIntProperty(kOfxParamHostPropSupportsStrChoice) );
    EXPECT_EQ( 1, props.getIntProperty(kOfxParamHostPropSupportsStrChoiceAnimation) );
    EXPECT_EQ( 1, props.getIntProperty(kNatronOfxParamHostPropRestoresChoiceAsStrChoice) );
}

// The plug-in reads kNatronOfxParamHostPropRestoresChoiceAsStrChoice on the host descriptor when it is described: 1
// (HostSupport declares it, 0 by default, and Natron sets it).
TEST_F(OfxStrChoiceParamTest, PluginSeesRestoresChoiceAsStrChoice)
{
    SKIP_IF_NO_PLUGIN();
    EXPECT_GE( NatronTestPlugin::counter("StrChoice.restoresChoiceAsStrChoice.1"), 1 );
    EXPECT_EQ( 0, NatronTestPlugin::counter("StrChoice.restoresChoiceAsStrChoice.0") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("StrChoice.restoresChoiceAsStrChoice.missing") );
}

// paramDefine accepts StrChoice params (it returned kOfxStatErrUnsupported before): menus whose entry IDs are the
// enums and labels the options. "If the host does support animation on them, then they do **not** animate by
// default" (ofxParameter.rst): only strAnimates, which sets kOfxParamPropAnimates = 1, animates.
TEST_F(OfxStrChoiceParamTest, Defined)
{
    SKIP_IF_NO_PLUGIN();
    EXPECT_EQ( 0, NatronTestPlugin::counter("StrChoice.defineFailed") );
    EXPECT_GE( NatronTestPlugin::counter("StrChoice.defined"), 4 );
    const char* const names[] = { "str", "strNoDefault", "strAnimates", "strLong" };
    for (int i = 0; i < 4; ++i) {
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( _node->getKnobByName(names[i]) );
        ASSERT_TRUE( bool(knob) ) << names[i];
        EXPECT_EQ( std::string(names[i]) == "strAnimates", knob->isAnimationEnabled() ) << names[i];
        EXPECT_TRUE( knob->getIsPersistent() ) << names[i];
        EXPECT_FALSE( knob->getIsSecret() ) << names[i];
    }
    const std::vector<ChoiceOption> entries = _knob->getEntries_mt_safe();
    const char* const enums[] = { "red", "green", "blue", "alpha" };
    const char* const options[] = { "Red", "Green", "Blue", "Alpha" };
    ASSERT_EQ( 4u, entries.size() );
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ( std::string(enums[i]), entries[i].id );
        EXPECT_EQ( std::string(options[i]), entries[i].label );
    }
}

// The plug-in's default enum, or "If no default value is set by the plugin, the host should use the first
// defined option (index 0)".
TEST_F(OfxStrChoiceParamTest, Default)
{
    SKIP_IF_NO_PLUGIN();
    EXPECT_EQ( std::string("blue"), enumOf(_str) );
    EXPECT_EQ( 2, _knob->getValue() );
    EXPECT_EQ( 2, _knob->getDefaultValue(0) );
    EXPECT_EQ( std::string("first"), enumOf( paramHandle(_node, "strNoDefault") ) );
}

// paramSetValue takes an enum (kOfxStatErrValue for other strings); the values at a time are the same.
TEST_F(OfxStrChoiceParamTest, SetAndGet)
{
    SKIP_IF_NO_PLUGIN();
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    ASSERT_EQ( kOfxStatOK, suite->paramSetValue(_str, "alpha") );
    EXPECT_EQ( 3, _knob->getValue() );
    EXPECT_EQ( std::string("alpha"), _knob->getActiveEntry().id );
    EXPECT_EQ( std::string("alpha"), enumOf(_str) );

    EXPECT_EQ( kOfxStatErrValue, suite->paramSetValue(_str, "Alpha") ); // an option, not an enum
    EXPECT_EQ( kOfxStatErrValue, suite->paramSetValue(_str, "nope") );
    EXPECT_EQ( kOfxStatErrValue, suite->paramSetValue(_str, (const char*)0) );
    EXPECT_EQ( std::string("alpha"), enumOf(_str) );

    // str doesn't animate (kOfxParamPropAnimates is 0): no keyframe, the value at all times
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(_str, 10., "green") );
    EXPECT_EQ( std::string("green"), enumOf(_str) );
    const char* atTime = 0;
    ASSERT_EQ( kOfxStatOK, suite->paramGetValueAtTime(_str, 20., &atTime) );
    ASSERT_TRUE(atTime != 0);
    EXPECT_EQ( std::string("green"), std::string(atTime) );
    unsigned int nKeys = 1;
    ASSERT_EQ( kOfxStatOK, suite->paramGetNumKeys(_str, &nKeys) );
    EXPECT_EQ(0u, nKeys);
    EXPECT_FALSE( _knob->isAnimated(0) );
}

// The menu shows the options in their kOfxParamPropChoiceOrder (0, 20, 10, 30): Red, Blue, Green, Alpha.
TEST_F(OfxStrChoiceParamTest, DisplayOrder)
{
    SKIP_IF_NO_PLUGIN();
    const int expected[] = { 0, 2, 1, 3 };
    EXPECT_EQ( std::vector<int>(expected, expected + 4), _knob->getDisplayOrder_mt_safe() );
    // without an order, OFX 1.5.1's default 0..n-1 is the natural order: no explicit display order (#1898)
    KnobChoicePtr noOrder = std::dynamic_pointer_cast<KnobChoice>( _node->getKnobByName("strNoDefault") );
    ASSERT_TRUE( bool(noOrder) );
    const int natural[] = { 0, 1 };
    EXPECT_EQ( std::vector<int>(natural, natural + 2), noOrder->getDisplayOrder_mt_safe() );
    EXPECT_TRUE( noOrder->getExplicitDisplayOrder_mt_safe().empty() );
}

// A user change (the menu) gives the plug-in the enum in kOfxActionInstanceChanged.
TEST_F(OfxStrChoiceParamTest, InstanceChanged)
{
    SKIP_IF_NO_PLUGIN();
    const int before = NatronTestPlugin::counter("StrChoice.instanceChanged");
    const int greenBefore = NatronTestPlugin::counter("StrChoice.value.green");
    _knob->onValueChanged(1, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
    EXPECT_EQ( before + 1, NatronTestPlugin::counter("StrChoice.instanceChanged") );
    EXPECT_EQ( greenBefore + 1, NatronTestPlugin::counter("StrChoice.value.green") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("StrChoice.getFailed") );
}

// The project stores the enum (the option string of the KnobChoice), and a project is restored by enum, even if
// the option is at another index (the plug-in reordered its options).
TEST_F(OfxStrChoiceParamTest, ProjectStoresEnum)
{
    SKIP_IF_NO_PLUGIN();
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(_str, "green") );
    NodeSerializationPtr loaded = NatronTest::loadNode( NatronTest::saveNode(_node) );
    KnobSerializationPtr saved = serializedKnob(loaded, "str");
    ASSERT_TRUE( bool(saved) );
    const ChoiceExtraData* data = dynamic_cast<const ChoiceExtraData*>( saved->getExtraData() );
    ASSERT_TRUE(data != 0);
    EXPECT_EQ( std::string("green"), data->_choiceString );
    // the index saved by a version of the plug-in where green was the last option
    KnobChoicePtr savedKnob = std::dynamic_pointer_cast<KnobChoice>( saved->getKnob() );
    ASSERT_TRUE( bool(savedKnob) );
    savedKnob->setValue(3);
    NodePtr restored = createStrChoiceNode(loaded);
    ASSERT_TRUE( bool(restored) );
    EXPECT_EQ( std::string("green"), enumOf( paramHandle(restored, "str") ) );
    destroy(restored);
}

// "If a plugin removes enums in later versions and a project is saved with the removed enum, behavior is
// undefined, but it is recommended that the host use the default value in that case." (An enum that differs by
// letter case only: EnumThatDiffersByCaseRestores.)
TEST_F(OfxStrChoiceParamTest, RemovedEnumGivesDefault)
{
    SKIP_IF_NO_PLUGIN();
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(_str, "green") );
    const std::string xml = NatronTest::saveNode(_node);
    ASSERT_NE( std::string::npos, xml.find(">green<") );
    const char* const removed[] = { "removedInV2", "gren" };
    for (int i = 0; i < 2; ++i) {
        NodePtr restored = restore( replaceAll(xml, ">green<", std::string(">") + removed[i] + "<") );
        ASSERT_TRUE( bool(restored) ) << removed[i];
        EXPECT_EQ( std::string("blue"), enumOf( paramHandle(restored, "str") ) ) << removed[i];
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( restored->getKnobByName("str") );
        ASSERT_TRUE( bool(knob) );
        // no "The value ... no longer exist in the menu" warning: the active entry is the default
        EXPECT_TRUE( knob->isActiveEntryPresentInEntries() ) << removed[i];
        EXPECT_EQ( std::string("blue"), knob->getActiveEntry().id ) << removed[i];
        destroy(restored);
    }
}

// A project saved before its plug-in renamed a param by letter case only (#2935: G'MIC's DepthofField_Type, now
// DepthOfField_Type) restores the param from the saved knob of the old name. A saved knob of the exact name wins; a
// name that differs by case from two saved knobs, or from two params of the node (strCase and StrCase: a project saves
// only strCase if StrCase has its default), restores nothing, nor a saved knob of another type. (Node::loadKnob() is
// tested here, with the params of the StrChoice test plug-in; no filterKnobNameCompat() entry is about them.)
TEST_F(OfxStrChoiceParamTest, KnobNameThatDiffersByCaseRestores)
{
    SKIP_IF_NO_PLUGIN();
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(_str, "green") );
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(paramHandle(_node, "strCase"), "cd") );
    const std::string xml = NatronTest::saveNode(_node);
    ASSERT_NE( std::string::npos, xml.find("<Name>str</Name>") );
    ASSERT_NE( std::string::npos, xml.find("<Name>strCase</Name>") );
    NodePtr restored = restore( replaceAll( replaceAll(xml, "<Name>str</Name>", "<Name>STR</Name>"),
                                            "<Name>strCase</Name>", "<Name>STRCASE</Name>" ) );
    ASSERT_TRUE( bool(restored) );
    EXPECT_EQ( std::string("green"), enumOf( paramHandle(restored, "str") ) );
    EXPECT_EQ( std::string("ef"), enumOf( paramHandle(restored, "strCase") ) );
    EXPECT_EQ( std::string("ef"), enumOf( paramHandle(restored, "StrCase") ) );
    destroy(restored);
    restored = restore(xml);
    ASSERT_TRUE( bool(restored) );
    EXPECT_EQ( std::string("cd"), enumOf( paramHandle(restored, "strCase") ) );
    EXPECT_EQ( std::string("ef"), enumOf( paramHandle(restored, "StrCase") ) );
    destroy(restored);

    // the saved knob str (green) as the given name, with the value alpha if alpha
    const auto saved = [&xml](const std::string& name, bool alpha) {
        const std::string edited = replaceAll( alpha ? replaceAll(xml, ">green<", ">alpha<") : xml, "<Name>str</Name>", "<Name>" + name + "</Name>" );

        return serializedKnob(NatronTest::loadNode(edited), name);
    };
    // the saved Boolean disableNode, as STR
    KnobBoolPtr disable = std::dynamic_pointer_cast<KnobBool>( _node->getKnobByName(kDisableNodeKnobName) );
    ASSERT_TRUE( bool(disable) );
    disable->setValue(true);
    const std::string disabledXml = NatronTest::saveNode(_node);
    disable->setValue(false);
    ASSERT_NE( std::string::npos, disabledXml.find("<Name>" kDisableNodeKnobName "</Name>") );
    const KnobSerializationPtr savedBoolean =
        serializedKnob(NatronTest::loadNode( replaceAll(disabledXml, "<Name>" kDisableNodeKnobName "</Name>", "<Name>STR</Name>") ), "STR");
    struct Case
    {
        const char* name;
        std::list<KnobSerializationPtr> knobs;
        bool loaded;
        const char* restored;
        int warnings; // "Warning: parameter "STR" loaded as "str"." (#2964)
    };
    const Case cases[] = {
        { "case variant", { saved("STR", false) }, true, "green", 1 },
        { "exact name and case variant", { saved("Str", true), saved("str", false) }, true, "green", 0 },
        { "two case variants", { saved("STR", false), saved("Str", true) }, false, "blue", 0 },
        { "case variant of another type", { savedBoolean }, false, "blue", 0 },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        NodePtr node = createStrChoiceNode();
        ASSERT_TRUE( bool(node) );
        for (const KnobSerializationPtr& knob : c.knobs) {
            ASSERT_TRUE( bool(knob) );
        }
        appPTR->clearErrorLog_mt_safe();
        EXPECT_EQ( c.loaded, node->loadKnob(node->getKnobByName("str"), c.knobs, 1, 0) );
        EXPECT_EQ( std::string(c.restored), enumOf( paramHandle(node, "str") ) );
        EXPECT_EQ( c.warnings, logCount(node->getFullyQualifiedName(), "Warning: parameter \"STR\" loaded as \"str\".") );
        EXPECT_EQ( c.warnings, logCount(std::string(), "loaded as") );
        destroy(node);
    }
}

// A project whose param its plug-in renamed by letter case only (#2935) keeps the expression of the param: the
// expressions and links of a knob are restored after the values (Node::storeKnobsLinks()). The log says that the
// saved param was loaded as the new one (#2964), and nothing else about it.
TEST_F(OfxStrChoiceParamTest, KnobNameThatDiffersByCaseKeepsItsExpression)
{
    SKIP_IF_NO_PLUGIN();
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    _knob->setExpression(0, "3", false /*hasRetVariable*/, true /*failIfInvalid*/);
    ASSERT_EQ( std::string("alpha"), enumOf(_str) );
    const std::string nodeName = _node->getScriptName();
    _knob.reset();
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("KnobNameCase.ntp");
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatText ) );
    destroy(_node);
    QByteArray contents = NatronTest::readFile(dir + name);
    ASSERT_EQ( 1, contents.count("<Name>str</Name>") );
    contents.replace( QByteArray("<Name>str</Name>"), QByteArray("<Name>STR</Name>") );
    ASSERT_TRUE( NatronTest::writeFile(dir + name, contents) );

    appPTR->clearErrorLog_mt_safe();
    ASSERT_TRUE( project->loadProject(dir, name) );
    NodePtr loaded = project->getNodeByName(nodeName);
    ASSERT_TRUE( bool(loaded) );
    KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( loaded->getKnobByName("str") );
    ASSERT_TRUE( bool(knob) );
    EXPECT_EQ( std::string("3"), knob->getExpression(0) );
    EXPECT_EQ( std::string("alpha"), enumOf( paramHandle(loaded, "str") ) );
    EXPECT_EQ( 0, logCount( std::string(), "Could not find a parameter" ) );
    EXPECT_EQ( 1, logCount(loaded->getFullyQualifiedName(), "Warning: parameter \"STR\" loaded as \"str\".") );
}

// A Python project that names a param that its plug-in renamed by letter case only (#2964: getParam("DepthofField_Type")
// for G'MIC 4's DepthOfField_Type) sets the param, as a .ntp project loads it (Node::loadKnob()), and the log says that
// the param was loaded as the new one. A name that differs by case from two params of the node (STRCASE: strCase and
// StrCase) finds none, and outside a project or PyPlug script, getParam() finds only the exact name and writes no
// warning.
TEST_F(OfxStrChoiceParamTest, PythonProjectParamNameThatDiffersByCase)
{
    SKIP_IF_NO_PLUGIN();
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(_str, "green") );
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(paramHandle(_node, "strCase"), "cd") );
    const std::string nodeName = _node->getScriptName();
    _knob.reset();
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("ParamNameCase.py");
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatPython ) );
    destroy(_node);
    QByteArray contents = NatronTest::readFile(dir + name);
    ASSERT_EQ( 1, contents.count("getParam(\"str\")") ) << contents.toStdString();
    ASSERT_EQ( 1, contents.count("getParam(\"strCase\")") ) << contents.toStdString();
    contents.replace( QByteArray("getParam(\"str\")"), QByteArray("getParam(\"STR\")") );
    contents.replace( QByteArray("getParam(\"strCase\")"), QByteArray("getParam(\"STRCASE\")") );
    ASSERT_TRUE( NatronTest::writeFile(dir + name, contents) );

    appPTR->clearErrorLog_mt_safe();
    ASSERT_TRUE( project->loadProject(dir, name) );
    NodePtr loaded = project->getNodeByName(nodeName);
    ASSERT_TRUE( bool(loaded) );
    EXPECT_EQ( std::string("green"), enumOf( paramHandle(loaded, "str") ) );
    EXPECT_EQ( std::string("ef"), enumOf( paramHandle(loaded, "strCase") ) );
    EXPECT_EQ( std::string("ef"), enumOf( paramHandle(loaded, "StrCase") ) );
    EXPECT_EQ( 1, logCount(loaded->getFullyQualifiedName(), "Warning: parameter \"STR\" loaded as \"str\".") );
    EXPECT_EQ( 1, logCount(std::string(), "loaded as") );

    const std::string script = "n = " + loaded->getApp()->getAppIDString() + "." + nodeName + "\n"
                               "assert n.getParam('str') is not None\n"
                               "assert n.getParam('STR') is None\n"
                               "del n\n";
    std::string error, output;
    EXPECT_TRUE( ::Natron::Python::interpretPythonScript(script, &error, &output) ) << error << output;
    EXPECT_EQ( 1, logCount(std::string(), "loaded as") );
}

// A script with createInstance(), the form of a PyPlug that Natron 2.5 saved, that names a param that its plug-in
// renamed by letter case only (#2964) sets the param, and the log says that the param was loaded as the new one.
// AppInstance::loadPythonScript() runs it as AppInstance::createNodeFromPythonModule() runs a PyPlug.
TEST_F(OfxStrChoiceParamTest, CreateInstanceScriptParamNameThatDiffersByCase)
{
    SKIP_IF_NO_PLUGIN();
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString path = tmpDir.path() + QString::fromUtf8("/natronTest2964CreateInstance.py");
    const std::string script = "def createInstance(app, group):\n"
                               "    param = app.getNode('" + _node->getScriptName() + "').getParam('STR')\n"
                               "    param.set('green')\n";
    ASSERT_TRUE( NatronTest::writeFile( path, QByteArray( script.c_str() ) ) );

    appPTR->clearErrorLog_mt_safe();
    EXPECT_TRUE( _node->getApp()->loadPythonScript( QFileInfo(path) ) );
    EXPECT_EQ( std::string("green"), enumOf(_str) );
    EXPECT_EQ( 1, logCount(_node->getFullyQualifiedName(), "Warning: parameter \"STR\" loaded as \"str\".") );
    EXPECT_EQ( 1, logCount(std::string(), "loaded as") );

    // what the script left in Python: the directory added to sys.path, the imported module
    const std::string dir = tmpDir.path().toStdString();
    const std::string cleanup = "import sys\n"
                                "while '" + dir + "' in sys.path:\n"
                                "    sys.path.remove('" + dir + "')\n"
                                "sys.modules.pop('natronTest2964CreateInstance', None)\n";
    std::string error, output;
    EXPECT_TRUE( ::Natron::Python::interpretPythonScript(cleanup, &error, &output) ) << error << output;
}

// A project whose enum the plug-in removed gives the default, and a warning, printed and in the log, that names the
// node, the parameter, the saved enum and the default as the menu shows them (the default was used silently, #2072).
TEST_F(OfxStrChoiceParamTest, RemovedEnumWarns)
{
    SKIP_IF_NO_PLUGIN();
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(_str, "green") );
    const std::string xml = NatronTest::saveNode(_node);
    appPTR->clearErrorLog_mt_safe();
    NodePtr restored = restore( replaceAll(xml, ">green<", ">removedInV2<") );
    ASSERT_TRUE( bool(restored) );
    EXPECT_EQ( 1, logCount( restored->getFullyQualifiedName(),
                            "Warning: parameter \"" + _knob->getLabel() + "\" (str): the option \"removedInV2\" does not exist, "
                            "using the default \"Blue\"." ) );
    destroy(restored);
    // an enum that exists: no warning
    appPTR->clearErrorLog_mt_safe();
    restored = restore(xml);
    ASSERT_TRUE( bool(restored) );
    EXPECT_EQ( std::string("green"), enumOf( paramHandle(restored, "str") ) );
    EXPECT_EQ( 0, logCount( std::string(), "does not exist" ) );
    destroy(restored);
}

// A removed enum, and a default that is not one of the options (undefined, as a default outside the enums): the first
// option, with a warning that says so (#2072).
TEST_F(OfxStrChoiceParamTest, RemovedEnumAndInvalidDefaultGivesFirstOption)
{
    SKIP_IF_NO_PLUGIN();
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(_str, "green") );
    NodeSerializationPtr loaded = NatronTest::loadNode( replaceAll(NatronTest::saveNode(_node), ">green<", ">removedInV2<") );
    KnobSerializationPtr saved = serializedKnob(loaded, "str");
    ASSERT_TRUE( bool(saved) );
    KnobChoicePtr savedKnob = std::dynamic_pointer_cast<KnobChoice>( saved->getKnob() );
    ASSERT_TRUE( bool(savedKnob) );
    _knob->setDefaultValueWithoutApplying(99, 0);
    appPTR->clearErrorLog_mt_safe();
    _knob->choiceRestoration(savedKnob.get(), "removedInV2", -1);
    EXPECT_EQ( std::string("red"), enumOf(_str) );
    EXPECT_EQ( 1, logCount( _node->getFullyQualifiedName(),
                            "Warning: parameter \"" + _knob->getLabel() + "\" (str): the option \"removedInV2\" does not exist, "
                            "and neither does the default: using the first option \"Red\"." ) );
}

// The project's default (an option index, saved by a version of the plug-in that may have had other options) is not
// loaded: the default stays the plug-in's.
TEST_F(OfxStrChoiceParamTest, DefaultIsNotLoaded)
{
    SKIP_IF_NO_PLUGIN();
    // a knob that has its default value is not saved
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(_str, "green") );
    NodeSerializationPtr loaded = NatronTest::loadNode( NatronTest::saveNode(_node) );
    KnobSerializationPtr saved = serializedKnob(loaded, "str");
    ASSERT_TRUE( bool(saved) );
    KnobChoicePtr savedKnob = std::dynamic_pointer_cast<KnobChoice>( saved->getKnob() );
    ASSERT_TRUE( bool(savedKnob) );
    savedKnob->setDefaultValueWithoutApplying(0, 0);
    NodePtr restored = createStrChoiceNode(loaded);
    ASSERT_TRUE( bool(restored) );
    KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( restored->getKnobByName("str") );
    ASSERT_TRUE( bool(knob) );
    EXPECT_EQ( 2, knob->getDefaultValue(0) );
    EXPECT_EQ( std::string("green"), enumOf( paramHandle(restored, "str") ) );
    destroy(restored);
}

// ChoiceParam.set() (PyPlugs and Python projects restore choices with it) matches the enum as a project does: exactly,
// else the only enum that differs by letter case only (#2953). A removed or misspelled enum, or one that differs by
// case from two enums, leaves the value unchanged, the default for a new node.
TEST_F(OfxStrChoiceParamTest, PythonSetMatchesEnum)
{
    SKIP_IF_NO_PLUGIN();
    ::Natron::Python::ChoiceParam param(_knob);
    param.set( QString::fromUtf8("alpha") );
    EXPECT_EQ( std::string("alpha"), enumOf(_str) );
    const char* const wrong[] = { "removedInV2", "gren" };
    for (int i = 0; i < 2; ++i) {
        param.set( QString::fromUtf8(wrong[i]) );
        EXPECT_EQ( std::string("alpha"), enumOf(_str) ) << wrong[i];
        EXPECT_TRUE( _knob->isActiveEntryPresentInEntries() ) << wrong[i];
    }
    param.set( QString::fromUtf8("GREEN") );
    EXPECT_EQ( std::string("green"), enumOf(_str) );

    KnobChoicePtr strCaseKnob = std::dynamic_pointer_cast<KnobChoice>( _node->getKnobByName("strCase") );
    ASSERT_TRUE( bool(strCaseKnob) );
    ::Natron::Python::ChoiceParam strCase(strCaseKnob);
    const OfxParamHandle strCaseParam = paramHandle(_node, "strCase");
    strCase.set( QString::fromUtf8("Ab") );
    EXPECT_EQ( std::string("ef"), enumOf(strCaseParam) );
    strCase.set( QString::fromUtf8("AB") );
    EXPECT_EQ( std::string("AB"), enumOf(strCaseParam) );
}

// ChoiceParam.set() with an enum that the param doesn't have prints a warning and writes it in the log, naming the
// value, which doesn't change (it changed nothing silently, #2072; "If not found, nothing happens", ChoiceParam.rst).
TEST_F(OfxStrChoiceParamTest, PythonSetUnknownEnumWarns)
{
    SKIP_IF_NO_PLUGIN();
    ::Natron::Python::ChoiceParam param(_knob);
    param.set( QString::fromUtf8("alpha") );
    appPTR->clearErrorLog_mt_safe();
    param.set( QString::fromUtf8("removedInV2") );
    EXPECT_EQ( 1, logCount( _node->getFullyQualifiedName(),
                            "Warning: parameter \"" + _knob->getLabel() + "\" (str): the option \"removedInV2\" does not exist, "
                            "the value stays \"Alpha\"." ) );
    appPTR->clearErrorLog_mt_safe();
    param.set( QString::fromUtf8("red") );
    EXPECT_EQ( 0, logCount( std::string(), "does not exist" ) );

    // the warning names the value, not the active entry: the plug-in removed the selected enum (alpha), so the
    // value is the default (blue) while the active entry stays alpha (shown as missing in the menu)
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(_str, "alpha") );
    OfxPropertySetHandle props = 0;
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetPropertySet(_str, &props) );
    const char* const options[] = { "Blue", "Red", "Green" };
    const char* const enums[] = { "blue", "red", "green" };
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::propertySuite()->propSetStringN(props, kOfxParamPropChoiceOption, 3, options) );
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::propertySuite()->propSetStringN(props, kOfxParamPropChoiceEnum, 3, enums) );
    ASSERT_EQ( std::string("blue"), enumOf(_str) );
    ASSERT_EQ( std::string("alpha"), _knob->getActiveEntry().id );
    appPTR->clearErrorLog_mt_safe();
    param.set( QString::fromUtf8("typo") );
    EXPECT_EQ( 1, logCount( _node->getFullyQualifiedName(),
                            "Warning: parameter \"" + _knob->getLabel() + "\" (str): the option \"typo\" does not exist, "
                            "the value stays \"Blue\"." ) );
}

// The plug-in removes the selected enum from an instance: the value becomes the default.
TEST_F(OfxStrChoiceParamTest, InstanceRemovesSelectedEnum)
{
    SKIP_IF_NO_PLUGIN();
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(_str, "alpha") );
    OfxPropertySetHandle props = 0;
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetPropertySet(_str, &props) );
    // alpha removed, blue (the default) moved first
    const char* const options[] = { "Blue", "Red", "Green" };
    const char* const enums[] = { "blue", "red", "green" };
    const OfxPropertySuiteV1* propSuite = NatronTestPlugin::propertySuite();
    ASSERT_EQ( kOfxStatOK, propSuite->propSetStringN(props, kOfxParamPropChoiceOption, 3, options) );
    ASSERT_EQ( kOfxStatOK, propSuite->propSetStringN(props, kOfxParamPropChoiceEnum, 3, enums) );
    EXPECT_EQ( std::string("blue"), enumOf(_str) );
    EXPECT_EQ( 0, _knob->getValue() );
    EXPECT_EQ( 0, _knob->getDefaultValue(0) );
    // the order is cut to the options (0, 20, 10): Blue, Green, Red
    const int shrunk[] = { 0, 2, 1 };
    EXPECT_EQ( std::vector<int>(shrunk, shrunk + 3), _knob->getDisplayOrder_mt_safe() );
    // the menu shows that alpha is missing; it is selected again if the plug-in adds it back
    EXPECT_FALSE( _knob->isActiveEntryPresentInEntries() );
    // a project stores the enum of the value, "the string value" (the .ntp and the .py)
    {
        KnobSerialization saved(_knob);
        const ChoiceExtraData* data = dynamic_cast<const ChoiceExtraData*>( saved.getExtraData() );
        ASSERT_TRUE(data != 0);
        EXPECT_EQ( std::string("blue"), data->_choiceString );
        const std::string py = appPTR->getTopLevelInstance()->getProject()->exportToPython().toStdString();
        EXPECT_NE( std::string::npos, py.find("param.set(\"blue\")") ) << py;
        EXPECT_EQ( std::string::npos, py.find("param.set(\"alpha\")") ) << py;
    }
    const char* const backOptions[] = { "Blue", "Red", "Green", "Alpha" };
    const char* const backEnums[] = { "blue", "red", "green", "alpha" };
    ASSERT_EQ( kOfxStatOK, propSuite->propSetStringN(props, kOfxParamPropChoiceOption, 4, backOptions) );
    ASSERT_EQ( kOfxStatOK, propSuite->propSetStringN(props, kOfxParamPropChoiceEnum, 4, backEnums) );
    EXPECT_EQ( std::string("alpha"), enumOf(_str) );
}

// The plug-in rebuilds the options of an instance one at a time, as the Support library's resetOptions() and
// appendOption() do (each append sets the enum, then the option): the selected enum is selected again once it is
// appended, and the default follows its enum.
TEST_F(OfxStrChoiceParamTest, InstanceOptionsRebuiltOneByOne)
{
    SKIP_IF_NO_PLUGIN();
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(_str, "green") );
    OfxPropertySetHandle props = 0;
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetPropertySet(_str, &props) );
    const OfxPropertySuiteV1* propSuite = NatronTestPlugin::propertySuite();
    ASSERT_EQ( kOfxStatOK, propSuite->propReset(props, kOfxParamPropChoiceOption) );
    ASSERT_EQ( kOfxStatOK, propSuite->propReset(props, kOfxParamPropChoiceEnum) );
    const char* const options[] = { "Red", "Green", "Blue", "Alpha" };
    const char* const enums[] = { "red", "green", "blue", "alpha" };
    for (int i = 0; i < 4; ++i) {
        ASSERT_EQ( kOfxStatOK, propSuite->propSetString(props, kOfxParamPropChoiceEnum, i, enums[i]) );
        ASSERT_EQ( kOfxStatOK, propSuite->propSetString(props, kOfxParamPropChoiceOption, i, options[i]) );
    }
    ASSERT_EQ( 4u, _knob->getEntries_mt_safe().size() );
    EXPECT_EQ( std::string("green"), enumOf(_str) );
    EXPECT_EQ( 2, _knob->getDefaultValue(0) );
    EXPECT_TRUE( _knob->isActiveEntryPresentInEntries() );
    // the reset of the options reset the order too: each appended option got its index (the natural order)
    EXPECT_TRUE( _knob->getExplicitDisplayOrder_mt_safe().empty() );
}

// The plug-in changes the options and enums of an instance (here, sorted by name): the value stays the same enum.
TEST_F(OfxStrChoiceParamTest, InstanceOptionsChange)
{
    SKIP_IF_NO_PLUGIN();
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(_str, "green") );
    OfxPropertySetHandle props = 0;
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetPropertySet(_str, &props) );
    const char* const options[] = { "Alpha", "Blue", "Green", "Red" };
    const char* const enums[] = { "alpha", "blue", "green", "red" };
    const OfxPropertySuiteV1* propSuite = NatronTestPlugin::propertySuite();
    ASSERT_EQ( kOfxStatOK, propSuite->propSetStringN(props, kOfxParamPropChoiceOption, 4, options) );
    ASSERT_EQ( kOfxStatOK, propSuite->propSetStringN(props, kOfxParamPropChoiceEnum, 4, enums) );
    const std::vector<ChoiceOption> entries = _knob->getEntries_mt_safe();
    ASSERT_EQ( 4u, entries.size() );
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ( std::string(enums[i]), entries[i].id );
        EXPECT_EQ( std::string(options[i]), entries[i].label );
    }
    EXPECT_EQ( std::string("green"), enumOf(_str) );
    EXPECT_EQ( 2, _knob->getValue() );
    // the default enum (blue) is at another index
    EXPECT_EQ( 1, _knob->getDefaultValue(0) );
}

// paramCopy copies the enum.
TEST_F(OfxStrChoiceParamTest, Copy)
{
    SKIP_IF_NO_PLUGIN();
    NodePtr other = createStrChoiceNode();
    ASSERT_TRUE( bool(other) );
    OfxParamHandle otherStr = paramHandle(other, "str");
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    ASSERT_EQ( kOfxStatOK, suite->paramSetValue(otherStr, "alpha") );
    EXPECT_EQ( kOfxStatOK, suite->paramCopy(_str, otherStr, 0., NULL) );
    EXPECT_EQ( std::string("alpha"), enumOf(_str) );
    // an enum that the destination doesn't have
    EXPECT_NE( kOfxStatOK, suite->paramCopy(_str, paramHandle(_node, "strNoDefault"), 0., NULL) );
    EXPECT_EQ( std::string("alpha"), enumOf(_str) );
    destroy(other);
}

// The Python ChoiceParam API works as for Choice params: the value is the option index, getOption() gives the
// enum, setValue() takes an index or an enum. (The index getters issue a FutureWarning for a StrChoice param, which
// PythonOptionForms checks: ignored here.)
TEST_F(OfxStrChoiceParamTest, PythonChoiceParam)
{
    SKIP_IF_NO_PLUGIN();
    const std::string node = appPTR->getTopLevelInstance()->getAppIDString() + "." + _node->getFullyQualifiedName();
    const std::string script =
        "import warnings\n"
        "with warnings.catch_warnings():\n"
        "    warnings.simplefilter(\"ignore\", FutureWarning)\n"
        "    p = " + node + ".getParam(\"str\")\n"
        "    assert type(p).__name__ == \"ChoiceParam\", type(p)\n"
        "    assert p.getValue() == 2, p.getValue()\n"
        "    assert p.getDefaultValue() == 2, p.getDefaultValue()\n"
        "    assert p.getNumOptions() == 4, p.getNumOptions()\n"
        "    assert p.getOption(2) == \"blue\", p.getOption(2)\n"
        "    assert list(p.getOptions()) == [\"red\", \"green\", \"blue\", \"alpha\"], p.getOptions()\n"
        "    p.setValue(\"alpha\")\n"
        "    assert p.getValue() == 3, p.getValue()\n"
        "    p.setValue(1)\n"
        "    assert p.getValue() == 1, p.getValue()\n";
    std::string error, output;
    EXPECT_TRUE( ::Natron::Python::interpretPythonScript(script, &error, &output) ) << error << output;
    EXPECT_EQ( std::string(), error );
    EXPECT_EQ( std::string("green"), enumOf(_str) );
}

// Two reads of an unchanged value give the same pointer, which still holds the value: each read replaced the stored
// string, so the string of an earlier read dangled (#2183). The enums of strLong are longer than the short-string
// buffer of std::string.
TEST_F(OfxStrChoiceParamTest, UnchangedValueStaysValid)
{
    SKIP_IF_NO_PLUGIN();
    const OfxParamHandle param = paramHandle(_node, "strLong");
    ASSERT_TRUE(param != 0);
    const std::string two = "an.enum.longer.than.the.short.string.buffer.two";
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue( param, two.c_str() ) );
    const char* first = 0;
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValue(param, &first) );
    const char* again = 0;
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValue(param, &again) );
    const char* atTime = 0;
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValueAtTime(param, 1., &atTime) );
    ASSERT_TRUE(first && again && atTime);
    EXPECT_EQ(first, again);
    EXPECT_EQ(first, atTime);
    EXPECT_EQ( two, std::string(again) ); // (first may dangle if the test fails: only again is read)
}

// The string returned to the plug-in is per thread: render threads may read the param at the same time, and the
// string returned to one thread stays valid until that thread's next call on the param, whatever other threads read
// in the meantime (Natron's OfxStrChoiceInstance keeps one value per thread, as HostSupport's
// StrChoiceInstance::getV, which it overrides, does since NatronGitHub/openfx#422).
TEST_F(OfxStrChoiceParamTest, PerThreadData)
{
    SKIP_IF_NO_PLUGIN();
    const OfxParamHandle param = _str;
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(param, "red") );
    // a thread reads the value, then waits while the value changes and another thread reads it
    std::atomic<int> step(0);
    std::string mineLater;
    std::thread mine([&step, &mineLater, param]() {
        const char* value = 0;
        NatronTestPlugin::parameterSuite()->paramGetValue(param, &value);
        step = 1;
        while (step < 2) {
            std::this_thread::yield();
        }
        // still valid: this thread made no other call on the param
        mineLater = value ? value : "<NULL>";
    });
    while (step < 1) {
        std::this_thread::yield();
    }
    // on the main thread, the plug-in's instanceChanged reads the param too (EXPECT: mine must be joined)
    EXPECT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(param, "alpha") );
    std::string theirs;
    std::thread other([&theirs, param]() {
        const char* value = 0;
        NatronTestPlugin::parameterSuite()->paramGetValue(param, &value);
        theirs = value ? value : "<NULL>";
    });
    other.join();
    step = 2;
    mine.join();
    EXPECT_EQ( std::string("alpha"), theirs );
    EXPECT_EQ( std::string("red"), mineLater );
}

namespace {
// the enum of param at time, as the plug-in gets it
std::string
enumAt(OfxParamHandle param,
       double time)
{
    const char* v = 0;
    const OfxStatus stat = NatronTestPlugin::parameterSuite()->paramGetValueAtTime(param, time, &v);

    return ( (stat == kOfxStatOK) && v ) ? std::string(v) : std::string("<error>");
}

// the keyframes a at the frame 1 and c at the frame 5 on strAnimates (enums a, b, c, default b)
::testing::AssertionResult
setKeyframes(OfxParamHandle param)
{
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    if ( (suite->paramSetValueAtTime(param, 1., "a") != kOfxStatOK) || (suite->paramSetValueAtTime(param, 5., "c") != kOfxStatOK) ) {
        return ::testing::AssertionFailure() << "paramSetValueAtTime failed";
    }

    return ::testing::AssertionSuccess();
}

// the enums of param at the frames 0, 1, 3, 5 and 9, separated by spaces
std::string
enumsAtFrames(OfxParamHandle param)
{
    std::string s;
    for (double t : { 0., 1., 3., 5., 9. }) {
        s += (s.empty() ? "" : " ") + enumAt(param, t);
    }

    return s;
}
} // anonymous namespace

// A StrChoice param that animates gets keyframes from paramSetValueAtTime, which takes an enum, and gives the enum of
// the last keyframe before the time (step interpolation, as Choice params); the keyframe functions of the parameter
// suite work on it. ofxParameter.rst, Animation: StrChoice params "may animate, depending on the host", and
// kOfxParamHostPropSupportsStrChoiceAnimation.
TEST_F(OfxStrChoiceParamTest, Keyframes)
{
    SKIP_IF_NO_PLUGIN();
    const OfxParamHandle param = paramHandle(_node, "strAnimates");
    ASSERT_TRUE(param != 0);
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    ASSERT_TRUE( setKeyframes(param) );
    EXPECT_EQ( kOfxStatErrValue, suite->paramSetValueAtTime(param, 3., "Option B") ); // an option, not an enum
    EXPECT_EQ( std::string("a a a c c"), enumsAtFrames(param) );
    unsigned int nKeys = 0;
    ASSERT_EQ( kOfxStatOK, suite->paramGetNumKeys(param, &nKeys) );
    EXPECT_EQ(2u, nKeys);
    double time = 0.;
    ASSERT_EQ( kOfxStatOK, suite->paramGetKeyTime(param, 1, &time) );
    EXPECT_EQ(5., time);
    int index = -2;
    ASSERT_EQ( kOfxStatOK, suite->paramGetKeyIndex(param, 3., -1, &index) );
    EXPECT_EQ(0, index);
    ASSERT_EQ( kOfxStatOK, suite->paramGetKeyIndex(param, 3., 1, &index) );
    EXPECT_EQ(1, index);
    ASSERT_EQ( kOfxStatOK, suite->paramDeleteKey(param, 1.) );
    EXPECT_EQ( kOfxStatErrBadIndex, suite->paramDeleteKey(param, 1.) );
    ASSERT_EQ( kOfxStatOK, suite->paramGetNumKeys(param, &nKeys) );
    EXPECT_EQ(1u, nKeys);
    EXPECT_EQ( std::string("c c c c c"), enumsAtFrames(param) );
    ASSERT_EQ( kOfxStatOK, suite->paramDeleteAllKeys(param) );
    ASSERT_EQ( kOfxStatOK, suite->paramGetNumKeys(param, &nKeys) );
    EXPECT_EQ(0u, nKeys);
}

// The keyframes of a StrChoice param survive a save and a load of the project: the project saves the enum of each
// keyframe next to its option index (ofxParameter.rst, String-Valued Choice Parameters: "The host stores the string
// value rather than the index").
TEST_F(OfxStrChoiceParamTest, KeyframesRoundTrip)
{
    SKIP_IF_NO_PLUGIN();
    ASSERT_TRUE( setKeyframes( paramHandle(_node, "strAnimates") ) );
    NodeSerializationPtr loaded = NatronTest::loadNode( NatronTest::saveNode(_node) );
    KnobSerializationPtr saved = serializedKnob(loaded, "strAnimates");
    ASSERT_TRUE( bool(saved) );
    const ChoiceExtraData* data = dynamic_cast<const ChoiceExtraData*>( saved->getExtraData() );
    ASSERT_TRUE(data != 0);
    ASSERT_EQ( 1u, data->_keyframeChoiceStrings.size() );
    const std::map<double, std::string> expected = { { 1., "a" }, { 5., "c" } };
    EXPECT_EQ(expected, data->_keyframeChoiceStrings[0]);
    appPTR->clearErrorLog_mt_safe();
    NodePtr restored = createStrChoiceNode(loaded);
    ASSERT_TRUE( bool(restored) );
    EXPECT_EQ( std::string("a a a c c"), enumsAtFrames( paramHandle(restored, "strAnimates") ) );
    EXPECT_EQ( 0, logCount( std::string(), "does not exist" ) );
    destroy(restored);
}

// The plug-in changes the options of an instance: the keyframes keep their enums, wherever they are now, and a
// keyframe whose enum the plug-in removed gets the default, as the value does (ofxParameter.rst, String-Valued Choice
// Parameters: "it is recommended that the host use the default value").
TEST_F(OfxStrChoiceParamTest, KeyframesFollowInstanceOptions)
{
    SKIP_IF_NO_PLUGIN();
    const OfxParamHandle param = paramHandle(_node, "strAnimates");
    ASSERT_TRUE( setKeyframes(param) );
    OfxPropertySetHandle props = 0;
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetPropertySet(param, &props) );
    const OfxPropertySuiteV1* propSuite = NatronTestPlugin::propertySuite();
    // reordered
    const char* const options[] = { "Option C", "Option B", "Option A" };
    const char* const enums[] = { "c", "b", "a" };
    ASSERT_EQ( kOfxStatOK, propSuite->propSetStringN(props, kOfxParamPropChoiceOption, 3, options) );
    ASSERT_EQ( kOfxStatOK, propSuite->propSetStringN(props, kOfxParamPropChoiceEnum, 3, enums) );
    EXPECT_EQ( std::string("a a a c c"), enumsAtFrames(param) );
    KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( _node->getKnobByName("strAnimates") );
    ASSERT_TRUE( bool(knob) );
    EXPECT_EQ( 2, knob->getValueAtTime(1.) );
    // c removed
    ASSERT_EQ( kOfxStatOK, propSuite->propSetStringN(props, kOfxParamPropChoiceOption, 2, options + 1) );
    ASSERT_EQ( kOfxStatOK, propSuite->propSetStringN(props, kOfxParamPropChoiceEnum, 2, enums + 1) );
    EXPECT_EQ( std::string("a a a b b"), enumsAtFrames(param) );
}

namespace {
// the options of strAnimates whose enums are the letters of enums ("cb": c, b), appended one at a time after a reset of
// the options, as OFX::StrChoiceParam::resetOptions() and appendOption() do
::testing::AssertionResult
rebuildOptions(OfxParamHandle param,
               const std::string& enums)
{
    OfxPropertySetHandle props = 0;
    const OfxPropertySuiteV1* propSuite = NatronTestPlugin::propertySuite();
    if ( (NatronTestPlugin::parameterSuite()->paramGetPropertySet(param, &props) != kOfxStatOK) ||
         (propSuite->propReset(props, kOfxParamPropChoiceEnum) != kOfxStatOK) ||
         (propSuite->propReset(props, kOfxParamPropChoiceOption) != kOfxStatOK) ) {
        return ::testing::AssertionFailure() << "reset failed";
    }
    for (std::size_t i = 0; i < enums.size(); ++i) {
        const std::string e(1, enums[i]);
        const std::string option = "Option " + std::string( 1, (char)std::toupper(enums[i]) );
        if ( (propSuite->propSetString(props, kOfxParamPropChoiceEnum, (int)i, e.c_str()) != kOfxStatOK) ||
             (propSuite->propSetString(props, kOfxParamPropChoiceOption, (int)i, option.c_str()) != kOfxStatOK) ) {
            return ::testing::AssertionFailure() << "appending " << e << " failed";
        }
    }

    return ::testing::AssertionSuccess();
}

// xml, a node saved by this version, as Natron 2.2 saved it: knob serialization 13
// (KNOB_SERIALIZATION_REMOVE_DEFAULT_VALUES; Natron 2.3 saves 14), without the keyframe IDs of version 16
std::string
asNatron22(std::string xml)
{
    const std::string version = "<item class_id=\"1\" tracking_level=\"0\" version=\"";
    const std::string current = version + std::to_string(KNOB_SERIALIZATION_VERSION) + "\">";
    if (xml.find(current) == std::string::npos) {
        ADD_FAILURE() << "no knob of serialization version " << KNOB_SERIALIZATION_VERSION;
    }
    xml = replaceAll( xml, current, version + "13\">" );
    const std::string start("<KeyframeStrings>"), end("</KeyframeStrings>");
    for (std::size_t pos = xml.find(start); pos != std::string::npos; pos = xml.find(start, pos)) {
        const std::size_t e = xml.find(end, pos);
        if (e == std::string::npos) {
            ADD_FAILURE() << "unterminated " << start;

            return xml;
        }
        xml.erase( pos, e + end.size() - pos );
    }

    return xml;
}
} // anonymous namespace

// The plug-in resets its options and appends them one at a time, without the enum of a keyframe, then with it: the
// keyframe has the default meanwhile, keeps its enum (a project saves it), and gets it back. A keyframe that gets
// another value meanwhile (here from the plug-in) has that value. (OFX::StrChoiceParam::resetOptions() and
// appendOption() set the option properties one at a time; ofxParameter.rst, String-Valued Choice Parameters.)
TEST_F(OfxStrChoiceParamTest, KeyframesFollowOptionsRebuiltOneByOne)
{
    SKIP_IF_NO_PLUGIN();
    const OfxParamHandle param = paramHandle(_node, "strAnimates");
    ASSERT_TRUE( setKeyframes(param) );
    KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( _node->getKnobByName("strAnimates") );
    ASSERT_TRUE( bool(knob) );
    ASSERT_TRUE( rebuildOptions(param, "cb") );
    EXPECT_EQ( std::string("b b b c c"), enumsAtFrames(param) );
    ASSERT_EQ( 1u, knob->getKeyframeOptionIDs().size() );
    const std::map<double, std::string> saved = { { 1., "a" }, { 5., "c" } };
    EXPECT_EQ( saved, knob->getKeyframeOptionIDs()[0] );
    ASSERT_TRUE( rebuildOptions(param, "cba") );
    EXPECT_EQ( std::string("a a a c c"), enumsAtFrames(param) );
    EXPECT_EQ( 2, knob->getKeyFramesCount(ViewIdx(0), 0) );

    // the keyframe at the frame 1 gets c while a is missing: it keeps c
    ASSERT_TRUE( rebuildOptions(param, "cb") );
    EXPECT_EQ( std::string("b b b c c"), enumsAtFrames(param) );
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValueAtTime(param, 1., "c") );
    ASSERT_TRUE( rebuildOptions(param, "abc") );
    EXPECT_EQ( std::string("c c c c c"), enumsAtFrames(param) );
}

// Options rebuilt one at a time where an enum that differs by letter case only from the selected one, or from the
// enum of a keyframe, comes first: the selected enum and the keyframe's are selected again when they are appended,
// not the other one (#2953: the case-insensitive match is for the values restored or set from a string).
TEST_F(OfxStrChoiceParamTest, OptionsRebuiltOneByOneKeepTheExactEnum)
{
    SKIP_IF_NO_PLUGIN();
    const OfxParamHandle strCase = paramHandle(_node, "strCase");
    ASSERT_TRUE(strCase != 0);
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(strCase, "ab") );
    OfxPropertySetHandle props = 0;
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetPropertySet(strCase, &props) );
    const OfxPropertySuiteV1* propSuite = NatronTestPlugin::propertySuite();
    ASSERT_EQ( kOfxStatOK, propSuite->propReset(props, kOfxParamPropChoiceOption) );
    ASSERT_EQ( kOfxStatOK, propSuite->propReset(props, kOfxParamPropChoiceEnum) );
    const char* const enums[] = { "AB", "ab", "cd", "ef" };
    const char* const options[] = { "Upper", "Lower", "EF", "Default" };
    for (int i = 0; i < 4; ++i) {
        ASSERT_EQ( kOfxStatOK, propSuite->propSetString(props, kOfxParamPropChoiceEnum, i, enums[i]) );
        ASSERT_EQ( kOfxStatOK, propSuite->propSetString(props, kOfxParamPropChoiceOption, i, options[i]) );
    }
    EXPECT_EQ( std::string("ab"), enumOf(strCase) );

    // the keyframe c at the frame 5
    const OfxParamHandle param = paramHandle(_node, "strAnimates");
    ASSERT_TRUE( setKeyframes(param) );
    ASSERT_TRUE( rebuildOptions(param, "Cbac") );
    EXPECT_EQ( std::string("a a a c c"), enumsAtFrames(param) );
}

// A keyframe that keeps an enum that the plug-in removed (it has the default meanwhile) keeps it when it is moved,
// transformed in time or copied, and loses it when it is removed, set (even to the default) or transformed to another
// value, or when the animation is removed: a keyframe at its old time doesn't get it. ofxParameter.rst, String-Valued
// Choice Parameters: "The host stores the string value rather than the index".
TEST_F(OfxStrChoiceParamTest, KeyframesOfMissingOptionFollowEdits)
{
    SKIP_IF_NO_PLUGIN();
    const OfxParamHandle param = paramHandle(_node, "strAnimates");
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    ASSERT_TRUE( setKeyframes(param) );
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param, 9., "c") );
    KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( _node->getKnobByName("strAnimates") );
    ASSERT_TRUE( bool(knob) );
    ASSERT_TRUE( rebuildOptions(param, "ab") );
    EXPECT_EQ( std::string("a a a b b"), enumsAtFrames(param) );
    typedef std::map<double, std::string> IDs;
    EXPECT_EQ( IDs({ { 1., "a" }, { 5., "c" }, { 9., "c" } }), knob->getKeyframeOptionIDs()[0] );

    KeyFrame moved;
    ASSERT_TRUE( knob->moveValueAtTime(eCurveChangeReasonInternal, 5., ViewSpec::all(), 0, 2., 0., &moved) );
    EXPECT_EQ( IDs({ { 1., "a" }, { 7., "c" }, { 9., "c" } }), knob->getKeyframeOptionIDs()[0] );
    ASSERT_EQ( kOfxStatOK, suite->paramDeleteKey(param, 9.) );
    // new keyframes on the default at the old times
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param, 9., "b") );
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param, 5., "b") );
    EXPECT_EQ( IDs({ { 1., "a" }, { 5., "b" }, { 7., "c" }, { 9., "b" } }), knob->getKeyframeOptionIDs()[0] );

    // a copy, offset by 10, onto the param of another instance that has the same options
    NodePtr other = createStrChoiceNode();
    ASSERT_TRUE( bool(other) );
    ASSERT_TRUE( rebuildOptions(paramHandle(other, "strAnimates"), "ab") );
    KnobChoicePtr otherKnob = std::dynamic_pointer_cast<KnobChoice>( other->getKnobByName("strAnimates") );
    ASSERT_TRUE( bool(otherKnob) );
    otherKnob->clone(knob.get(), 10., nullptr);
    EXPECT_EQ( IDs({ { 11., "a" }, { 15., "b" }, { 17., "c" }, { 19., "b" } }), otherKnob->getKeyframeOptionIDs()[0] );
    destroy(other);

    ASSERT_TRUE( rebuildOptions(param, "abc") );
    EXPECT_EQ( std::string("a a a b b"), enumsAtFrames(param) );
    EXPECT_EQ( std::string("c"), enumAt(param, 7.) );

    // set to the default while c is missing: it is the default
    ASSERT_TRUE( rebuildOptions(param, "ab") );
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param, 7., "b") );
    EXPECT_EQ( std::string("b"), knob->getKeyframeOptionIDs()[0][7.] );
    ASSERT_TRUE( rebuildOptions(param, "abc") );
    EXPECT_EQ( std::string("b"), enumAt(param, 7.) );

    // transformed (the curve editor, the dope sheet): in time, it keeps its enum; to another value, it has that value
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param, 3., "c") );
    ASSERT_TRUE( rebuildOptions(param, "ab") );
    KeyFrame transformed;
    const Transform::Matrix3x3 later = Transform::matTransformCanonical(1., 0., 1., 1., 0., 0., true, 0., 0., 0.);
    ASSERT_TRUE( knob->transformValueAtTime(eCurveChangeReasonInternal, 3., ViewSpec::all(), 0, later, &transformed) );
    ASSERT_EQ( 4., transformed.getTime() );
    EXPECT_EQ( std::string("c"), knob->getKeyframeOptionIDs()[0][4.] );
    const Transform::Matrix3x3 lower = Transform::matTransformCanonical(0., -1., 1., 1., 0., 0., true, 0., 0., 0.);
    ASSERT_TRUE( knob->transformValueAtTime(eCurveChangeReasonInternal, 4., ViewSpec::all(), 0, lower, &transformed) );
    EXPECT_EQ( std::string("a"), knob->getKeyframeOptionIDs()[0][4.] );

    // the animation is removed: a new keyframe on the default doesn't get c
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param, 4., "b") );
    ASSERT_TRUE( rebuildOptions(param, "abc") );
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param, 4., "c") );
    ASSERT_TRUE( rebuildOptions(param, "ab") );
    EXPECT_EQ( std::string("c"), knob->getKeyframeOptionIDs()[0][4.] );
    knob->removeAnimation(ViewSpec::all(), 0);
    EXPECT_TRUE( knob->getKeyframeOptionIDs().empty() );
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param, 4., "b") );
    ASSERT_TRUE( rebuildOptions(param, "abc") );
    EXPECT_EQ( std::string("b"), enumAt(param, 4.) );
}

// A project saved as Python sets the keyframes of a StrChoice param by enum, also the enum that a keyframe keeps while
// the plug-in removed it: the plug-in that loads it may have its options in another order. An enum that it doesn't
// have gives a keyframe on the default, with a warning, as in an .ntp project.
TEST_F(OfxStrChoiceParamTest, PythonProjectKeepsKeyframeEnums)
{
    SKIP_IF_NO_PLUGIN();
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const OfxParamHandle param = paramHandle(_node, "strAnimates");
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    ASSERT_TRUE( setKeyframes(param) );
    ASSERT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param, 9., "b") );
    // c, b: the keyframe at the frame 1 has the default and keeps a
    ASSERT_TRUE( rebuildOptions(param, "cb") );
    const std::string nodeName = _node->getScriptName();
    _knob.reset();

    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("StrChoiceKeyframes.py");
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatPython ) );
    destroy(_node);
    QByteArray script = NatronTest::readFile(dir + name);
    const QByteArray b("param.setValueAtTime(\"b\", ");
    ASSERT_EQ( 1, script.count( QByteArray("param.setValueAtTime(\"a\", ") ) ) << script.constData();
    ASSERT_EQ( 1, script.count( QByteArray("param.setValueAtTime(\"c\", ") ) ) << script.constData();
    ASSERT_EQ( 1, script.count(b) ) << script.constData();
    // an enum that the plug-in doesn't have
    script.replace( b, QByteArray("param.setValueAtTime(\"z\", ") );
    ASSERT_TRUE( NatronTest::writeFile(dir + name, script) );

    appPTR->clearErrorLog_mt_safe();
    ASSERT_TRUE( project->loadProject(dir, name) );
    NodePtr loaded = project->getNodeByName(nodeName);
    ASSERT_TRUE( bool(loaded) );
    const OfxParamHandle loadedParam = paramHandle(loaded, "strAnimates");
    ASSERT_TRUE(loadedParam != 0);
    // the options of the plug-in: a, b, c
    EXPECT_EQ( std::string("a a a c b"), enumsAtFrames(loadedParam) );
    KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( loaded->getKnobByName("strAnimates") );
    ASSERT_TRUE( bool(knob) );
    const std::map<double, std::string> ids = { { 1., "a" }, { 5., "c" }, { 9., "z" } };
    ASSERT_EQ( 1u, knob->getKeyframeOptionIDs().size() );
    EXPECT_EQ( ids, knob->getKeyframeOptionIDs()[0] );
    EXPECT_EQ( 1, logCount( std::string(), "\"z\" of the keyframe at frame 9 does not exist" ) );
}

// A PyPlug or a project saved as Python by Natron 2.2 or older sets a choice by its option text
// (param.set(<label>)), also where the Choice had an enum: a StrChoice param gets the only option of that text
// (#2849; ofxNatron.h, kNatronOfxParamHostPropRestoresChoiceAsStrChoice), and keeps its value if two options have it,
// with a warning, as for any option that it doesn't have; ChoiceParam.setValueAtTime() with that text sets no keyframe.
TEST_F(OfxStrChoiceParamTest, PythonProjectOfNatron22SetsOptionText)
{
    SKIP_IF_NO_PLUGIN();
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    ASSERT_EQ( kOfxStatOK, suite->paramSetValue(_str, "green") );
    ASSERT_EQ( kOfxStatOK, suite->paramSetValue(paramHandle(_node, "strSameLabels"), "one") );
    ASSERT_EQ( kOfxStatOK, suite->paramSetValue(paramHandle(_node, "strCase"), "cd") );
    const std::string nodeName = _node->getScriptName();
    _knob.reset();

    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("StrChoiceOptionText.py");
    QString savedPath;
    ASSERT_TRUE( project->saveProject( dir, name, &savedPath, eProjectFileFormatPython ) );
    destroy(_node);
    QByteArray script = NatronTest::readFile(dir + name);
    // the option texts, as Natron 2.2 wrote them
    const QByteArray green("param.set(\"green\")"), one("param.set(\"one\")"), cd("param.set(\"cd\")");
    ASSERT_EQ( 1, script.count(green) ) << script.constData();
    ASSERT_EQ( 1, script.count(one) ) << script.constData();
    ASSERT_EQ( 1, script.count(cd) ) << script.constData();
    script.replace( green, QByteArray("param.set(\"Green\")") );
    // the text EF of the option cd, which differs by letter case only from the enum ef of another option (#2953)
    script.replace( cd, QByteArray("param.set(\"EF\")") );
    // and a keyframe on a label that two options have, which is not a removed option either: no keyframe, which
    // would keep the label as its option ID
    const int oneAt = script.indexOf(one);
    const int lineStart = script.lastIndexOf('\n', oneAt) + 1;
    const QByteArray indent = script.mid(lineStart, oneAt - lineStart);
    script.replace( one, QByteArray("param.set(\"Same\")\n") + indent + QByteArray("param.setValueAtTime(\"Same\", 3)") );
    ASSERT_TRUE( NatronTest::writeFile(dir + name, script) );

    appPTR->clearErrorLog_mt_safe();
    ASSERT_TRUE( project->loadProject(dir, name) );
    NodePtr loaded = project->getNodeByName(nodeName);
    ASSERT_TRUE( bool(loaded) );
    EXPECT_EQ( std::string("green"), enumOf( paramHandle(loaded, "str") ) );
    EXPECT_EQ( std::string("other"), enumOf( paramHandle(loaded, "strSameLabels") ) );
    EXPECT_EQ( std::string("cd"), enumOf( paramHandle(loaded, "strCase") ) );
    EXPECT_EQ( 0, logCount( std::string(), "(str): the option" ) );
    EXPECT_EQ( 0, logCount( std::string(), "(strCase): the option" ) );
    EXPECT_EQ( 2, logCount( std::string(), "(strSameLabels): the option \"Same\" does not exist" ) );
    KnobChoicePtr sameLabels = std::dynamic_pointer_cast<KnobChoice>( loaded->getKnobByName("strSameLabels") );
    ASSERT_TRUE( bool(sameLabels) );
    EXPECT_EQ( 0, sameLabels->getKeyFramesCount(ViewIdx(0), 0) );
    EXPECT_TRUE( sameLabels->getKeyframeOptionIDs().empty() );
}

// paramCopy copies the keyframes by enum, offset by dstOffset, and the value by its enum: the params of two instances,
// of which one has its options in another order. The plug-in gets one change. A keyframe that keeps an enum that is
// missing in the other param gets it. A param that doesn't have one of the enums is not changed. ofxParameter.rst,
// String-Valued Choice Parameters: "The host stores the string value rather than the index"; paramCopy (ofxParam.h):
// "To choose all animation in paramFrom set frameRange to [0, 0]".
TEST_F(OfxStrChoiceParamTest, CopyKeyframes)
{
    SKIP_IF_NO_PLUGIN();
    NodePtr other = createStrChoiceNode();
    ASSERT_TRUE( bool(other) );
    const OfxParamHandle from = paramHandle(other, "strAnimates");
    const OfxParamHandle to = paramHandle(_node, "strAnimates");
    ASSERT_TRUE( setKeyframes(from) );
    OfxPropertySetHandle props = 0;
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetPropertySet(to, &props) );
    const char* const options[] = { "Option C", "Option B", "Option A" };
    const char* const enums[] = { "c", "b", "a" };
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::propertySuite()->propSetStringN(props, kOfxParamPropChoiceOption, 3, options) );
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::propertySuite()->propSetStringN(props, kOfxParamPropChoiceEnum, 3, enums) );
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    const int changes = NatronTestPlugin::counter("StrChoice.instanceChanged.strAnimates");
    ASSERT_EQ( kOfxStatOK, suite->paramCopy(to, from, 10., NULL) );
    EXPECT_EQ( changes + 1, NatronTestPlugin::counter("StrChoice.instanceChanged.strAnimates") );
    unsigned int nKeys = 0;
    ASSERT_EQ( kOfxStatOK, suite->paramGetNumKeys(to, &nKeys) );
    EXPECT_EQ(2u, nKeys);
    EXPECT_EQ( std::string("a"), enumAt(to, 11.) );
    EXPECT_EQ( std::string("c"), enumAt(to, 15.) );
    EXPECT_EQ( std::string("a"), enumAt(to, 0.) );
    // the value, under the keyframes: the enum of the other param's value at the current frame (a)
    ASSERT_EQ( kOfxStatOK, suite->paramDeleteAllKeys(to) );
    EXPECT_EQ( std::string("a"), enumOf(to) );
    // a range without keyframes: the value only, by its enum (a, not c, the option at the index of a in from)
    ASSERT_EQ( kOfxStatOK, suite->paramSetValue(to, "b") );
    const OfxRangeD noKeys = { 100., 200. };
    ASSERT_EQ( kOfxStatOK, suite->paramCopy(to, from, 0., &noKeys) );
    ASSERT_EQ( kOfxStatOK, suite->paramGetNumKeys(to, &nKeys) );
    EXPECT_EQ(0u, nKeys);
    EXPECT_EQ( std::string("a"), enumOf(to) );

    // c is missing in from: its keyframe has the default (b) and keeps c, which the copy gets
    ASSERT_TRUE( rebuildOptions(from, "ab") );
    ASSERT_EQ( std::string("b"), enumAt(from, 5.) );
    ASSERT_EQ( kOfxStatOK, suite->paramCopy(to, from, 10., NULL) );
    EXPECT_EQ( std::string("c"), enumAt(to, 15.) );
    // strNoDefault has none of the enums
    const OfxParamHandle noDefault = paramHandle(_node, "strNoDefault");
    EXPECT_EQ( kOfxStatErrValue, suite->paramCopy(noDefault, from, 0., NULL) );
    EXPECT_EQ( std::string("first"), enumOf(noDefault) );
    destroy(other);
}

// A project of Natron 2.5, or of a version of the plug-in whose param was a Choice: a Choice param loads into the
// StrChoice param of the same name. Its value gets the option of its saved ID (ChoiceLabel, the enum or the option
// text of the Choice), exactly; its keyframes, saved as option indices only, get the option at their index (the
// options of a Choice are only appended to: kNatronOfxParamHostPropRestoresChoiceAsStrChoice). An index that is not
// an option gives the default, with a warning in the load log, as an ID that is not an option does (ofxParameter.rst,
// String-Valued Choice Parameters: "it is recommended that the host use the default value in that case").
// Natron 2.2 and older (knob serialization 13) saved the option text even where the Choice had an enum: in such a
// file, an ID that is no enum gets the only option of that text (#2849; ofxNatron.h,
// kNatronOfxParamHostPropRestoresChoiceAsStrChoice), or the default if two options have it (strSameLabels); in a
// newer one, it gets the default.
TEST_F(OfxStrChoiceParamTest, ChoiceRestoresAsStrChoice)
{
    SKIP_IF_NO_PLUGIN();
    ASSERT_TRUE( setKeyframes( paramHandle(_node, "strAnimates") ) );
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(_str, "green") );
    // (a project saves only the params that are not at their default)
    const OfxParamHandle sameLabels = paramHandle(_node, "strSameLabels");
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(sameLabels, "one") );
    const std::string label = std::dynamic_pointer_cast<KnobChoice>( _node->getKnobByName("strAnimates") )->getLabel();
    const std::string strLabel = _knob->getLabel();
    const std::string sameLabelsLabel = std::dynamic_pointer_cast<KnobChoice>( _node->getKnobByName("strSameLabels") )->getLabel();
    const std::string xml = NatronTest::saveNode(_node);
    const std::string old = NatronTest::withoutKeyframeIDs(xml);
    // the value of str saved as its option text, "Green", as Natron 2.2 saved it
    const std::string savedText = replaceAll(old, "<ChoiceLabel>green</ChoiceLabel>", "<ChoiceLabel>Green</ChoiceLabel>");
    ASSERT_NE(old, savedText);
    const std::string savedText22 = asNatron22(savedText);
    ASSERT_NE(savedText, savedText22);
    // strSameLabels saved as "Same", the text of two of its options
    const std::string sameText22 = asNatron22( replaceAll(old, "<ChoiceLabel>one</ChoiceLabel>", "<ChoiceLabel>Same</ChoiceLabel>") );

    struct Case
    {
        const char* name;
        std::string xml;
        int atFrame5; // the saved index of the keyframe at the frame 5
        const char* str; // the value of str
        const char* enums;
        const char* warning; // of strAnimates
        const char* valueParam; // the param whose static value gets the default, with valueWarning
        const char* valueWarning;
    };
    const Case cases[] = {
        { "2.5 project", old, -1, "green", "a a a c c", nullptr, nullptr, nullptr },
        {   "2.5 project, index out of range", old, 7, "green", "a a a b b",
            "the keyframe at frame 5 has the option index 7, which is not an option, using the default \"Option B\".",
            nullptr, nullptr
        },
        {   "unknown ID", replaceAll(xml, "<second>c</second>", "<second>removedInV2</second>"), -1, "green", "a a a b b",
            "the option \"removedInV2\" of the keyframe at frame 5 does not exist, using the default \"Option B\".",
            nullptr, nullptr
        },
        // the saved text is the option text of str: Natron 2.2 saved it
        { "2.2 project", savedText22, -1, "green", "a a a c c", nullptr, nullptr, nullptr },
        // two options have the saved text: neither is selected, strSameLabels gets its default
        {   "2.2 project, text of two options", sameText22, -1, "green", "a a a c c", nullptr, "strSameLabels",
            "the option \"Same\" does not exist, using the default \"Other\"."
        },
        // a newer project saved the enum: the text of an option is not matched (EnumThatDiffersByCaseRestores), but
        // this one differs from its enum by letter case only (#2953)
        { "2.5 project, option text", savedText, -1, "green", "a a a c c", nullptr, nullptr, nullptr },
        // the enum of a keyframe that differs from the plug-in's by letter case only (#2953)
        { "keyframe enum that differs by case", replaceAll(xml, "<second>c</second>", "<second>C</second>"), -1, "green", "a a a c c", nullptr, nullptr, nullptr },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        NodeSerializationPtr loaded = NatronTest::loadNode(c.xml);
        if (c.atFrame5 >= 0) {
            KnobSerializationPtr saved = serializedKnob(loaded, "strAnimates");
            KnobChoicePtr savedKnob = saved ? std::dynamic_pointer_cast<KnobChoice>( saved->getKnob() ) : KnobChoicePtr();
            ASSERT_TRUE( bool(savedKnob) );
            savedKnob->setValueAtTime(5., c.atFrame5, ViewSpec::all(), 0);
        }
        appPTR->clearErrorLog_mt_safe();
        NodePtr restored = createStrChoiceNode(loaded);
        ASSERT_TRUE( bool(restored) );
        EXPECT_EQ( std::string(c.str), enumOf( paramHandle(restored, "str") ) );
        const bool sameGetsDefault = c.valueParam && (std::string(c.valueParam) == "strSameLabels");
        EXPECT_EQ( std::string(sameGetsDefault ? "other" : "one"), enumOf( paramHandle(restored, "strSameLabels") ) );
        EXPECT_EQ( std::string(c.enums), enumsAtFrames( paramHandle(restored, "strAnimates") ) );
        KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( restored->getKnobByName("strAnimates") );
        ASSERT_TRUE( bool(knob) );
        EXPECT_EQ( 2, knob->getKeyFramesCount(ViewIdx(0), 0) );
        if (c.warning) {
            EXPECT_EQ( 1, logCount( restored->getFullyQualifiedName(),
                                    "Warning: parameter \"" + label + "\" (strAnimates): " + c.warning ) );
        }
        EXPECT_EQ( c.warning ? 1 : 0, logCount(std::string(), "keyframe at frame") );
        if (c.valueWarning) {
            const std::string param(c.valueParam);
            EXPECT_EQ( 1, logCount( restored->getFullyQualifiedName(),
                                    "Warning: parameter \"" + (param == "str" ? strLabel : sameLabelsLabel) + "\" (" + param + "): " +
                                    c.valueWarning ) );
        }
        const char* const valueParams[] = { "str", "strSameLabels" };
        for (int i = 0; i < 2; ++i) {
            const std::string param(valueParams[i]);
            const bool warned = c.valueParam && (param == c.valueParam);
            EXPECT_EQ( warned ? 1 : 0, logCount(std::string(), " (" + param + "): the option") ) << param;
        }
        destroy(restored);
    }
}

// A saved enum that the plug-in now has only with another letter case restores that enum (#2953), like the
// case-insensitive match of a Choice param (KnobChoice::choiceMatch()), but only if one enum matches. strCase has the
// enums ab, AB, cd and ef (the default): an exact match wins, and a saved enum that differs by case from two enums
// gives the default, as a removed one. The text of an option (Lower, the option ab), which a newer project doesn't
// save, is not an enum either. A Natron 2.2 project saved the text: the option whose text it is exactly (EF, the
// option cd) wins over an enum that differs from it by case only (ef).
TEST_F(OfxStrChoiceParamTest, EnumThatDiffersByCaseRestores)
{
    SKIP_IF_NO_PLUGIN();
    const OfxParamHandle strCase = paramHandle(_node, "strCase");
    ASSERT_TRUE(strCase != 0);
    ASSERT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(strCase, "cd") );
    const std::string xml = NatronTest::saveNode(_node);
    ASSERT_NE( std::string::npos, xml.find(">cd<") );
    struct Case
    {
        const char* saved;
        bool natron22;
        const char* restored;
    };
    const Case cases[] = {
        { "CD", false, "cd" },
        { "ab", false, "ab" },
        { "AB", false, "AB" },
        { "Ab", false, "ef" },
        { "Lower", false, "ef" },
        { "EF", false, "ef" },
        { "EF", true, "cd" },
        { "Lower", true, "ab" },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE( std::string(c.saved) + (c.natron22 ? ", Natron 2.2" : "") );
        const std::string saved = replaceAll(xml, ">cd<", std::string(">") + c.saved + "<");
        NodePtr restored = restore( c.natron22 ? asNatron22(saved) : saved );
        ASSERT_TRUE( bool(restored) );
        EXPECT_EQ( std::string(c.restored), enumOf( paramHandle(restored, "strCase") ) );
        destroy(restored);
    }
}

// Cascading menus (kNatronOfxParamPropChoiceCascading, a Natron extension) and the tooltips of the options
// (kOfxParamPropChoiceLabelOption) of StrChoice params, as Choice params have them: HostSupport declares both on
// StrChoice params, and the plug-in sets them on strCascading.
TEST_F(OfxStrChoiceParamTest, CascadingAndTooltips)
{
    SKIP_IF_NO_PLUGIN();
    EXPECT_GE( NatronTestPlugin::counter("StrChoice.cascadingSet"), 1 );
    EXPECT_EQ( 0, NatronTestPlugin::counter("StrChoice.cascadingFailed") );
    const char* const tooltips[] = { "A dark red", "A light red", "" };
    NodePtr node = createStrChoiceNode();
    ASSERT_TRUE( bool(node) );
    KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName("strCascading") );
    ASSERT_TRUE( bool(knob) );
    EXPECT_TRUE( knob->isCascading() );
    EXPECT_FALSE( _knob->isCascading() );
    const std::vector<ChoiceOption> entries = knob->getEntries_mt_safe();
    ASSERT_EQ( 3u, entries.size() );
    for (int i = 0; i < 3; ++i) {
        EXPECT_EQ( std::string(tooltips[i]), entries[i].tooltip ) << i;
    }
    EXPECT_EQ( std::string("Red/Light"), entries[1].label );
    EXPECT_EQ( std::string("red.light"), entries[1].id );
    // the tooltip of the menu lists the options that have one
    const std::string hint = knob->getHintToolTipFull();
    EXPECT_NE( std::string::npos, hint.find("A dark red") ) << hint;
    EXPECT_NE( std::string::npos, hint.find("A light red") ) << hint;
    destroy(node);
}

// ChoiceParam.setValue() and setValueAtTime() take an option ID, a label that only one option has, or an index (the
// option at that index now);
// getValueID() and getValueIDAtTime() return the option ID. get(), getValue() and getValueAtTime(), which return the
// index, issue a FutureWarning for a StrChoice param (shown outside __main__ too, #2635); an expression that reads one
// gets the index, without a
// warning. An option that the param doesn't have changes nothing, with a warning in the log.
TEST_F(OfxStrChoiceParamTest, PythonOptionForms)
{
    SKIP_IF_NO_PLUGIN();
    const std::string node = appPTR->getTopLevelInstance()->getAppIDString() + "." + _node->getFullyQualifiedName();
    const std::string script =
        "import warnings\n"
        "n = " + node + "\n"
        "p = n.getParam(\"strAnimates\")\n"
        "with warnings.catch_warnings(record=True) as w:\n"
        "    warnings.simplefilter(\"always\")\n"
        "    p.setValueAtTime(\"a\", 1)\n"
        "    p.setValueAtTime(\"Option C\", 5)\n"
        "    p.setValueAtTime(1, 9)\n"
        "    ids = [p.getValueIDAtTime(t) for t in (0, 1, 3, 5, 9)]\n"
        "    assert ids == [\"a\", \"a\", \"a\", \"c\", \"b\"], ids\n"
        "    p.setValueAtTime(\"nope\", 9)\n"
        "    assert p.getValueIDAtTime(9) == \"b\", p.getValueIDAtTime(9)\n"
        "    q = n.getParam(\"str\")\n"
        "    q.setValue(\"Alpha\")\n"
        "    assert q.getValueID() == \"alpha\", q.getValueID()\n"
        "    q.setValue(\"green\")\n"
        "    assert q.getValueID() == \"green\", q.getValueID()\n"
        "    q.setValue(0)\n"
        "    assert q.getValueID() == \"red\", q.getValueID()\n"
        "    # a label that two options have is not an option, as for set() and the .ntp loader\n"
        "    s = n.getParam(\"strSameLabels\")\n"
        "    s.setValue(\"two\")\n"
        "    s.setValue(\"Same\")\n"
        "    assert s.getValueID() == \"two\", s.getValueID()\n"
        "    s.setValueAtTime(\"Same\", 3)\n"
        "    assert s.getValueIDAtTime(3) == \"two\", s.getValueIDAtTime(3)\n"
        "    s.setValue(\"Other\")\n"
        "    assert s.getValueID() == \"other\", s.getValueID()\n"
        "    # an expression gets the index\n"
        "    i = n.createIntParam(\"strIndex\", \"Index\")\n"
        "    i.setExpression(\"thisNode.strAnimates.getValueAtTime(frame)\", False)\n"
        "    assert i.getValueAtTime(5) == 2, i.getValueAtTime(5)\n"
        "    assert not w, [str(x.message) for x in w]\n"
        "    assert p.getValueAtTime(5) == 2\n"
        "    assert p.getValue() in (0, 1, 2)\n"
        "    assert q.get() == 0\n"
        "    assert len(w) == 3, [str(x.message) for x in w]\n"
        "    assert all(x.category is FutureWarning for x in w), [x.category for x in w]\n"
        "    assert \"getValueID()\" in str(w[0].message), str(w[0].message)\n"
        "# Python's default filters (warnings: Default Warning Filter) show it outside __main__ (a PyPlug, a callback):\n"
        "# they ignore a DeprecationWarning there\n"
        "import types\n"
        "m = types.ModuleType(\"natronTestStrChoiceModule\")\n"
        "m.p = p\n"
        "exec(\"def read():\\n    return p.getValue()\\n\", m.__dict__)\n"
        "with warnings.catch_warnings(record=True) as w:\n"
        "    warnings.resetwarnings()\n"
        "    warnings.filterwarnings(\"default\", category=DeprecationWarning, module=\"__main__\")\n"
        "    warnings.filterwarnings(\"ignore\", category=DeprecationWarning)\n"
        "    m.read()\n"
        "    assert [x.category for x in w] == [FutureWarning], [x.category for x in w]\n"
        "n.removeParam(i)\n";
    appPTR->clearErrorLog_mt_safe();
    std::string error, output;
    EXPECT_TRUE( ::Natron::Python::interpretPythonScript(script, &error, &output) ) << error << output;
    EXPECT_EQ( std::string(), error );
    KnobChoicePtr knob = std::dynamic_pointer_cast<KnobChoice>( _node->getKnobByName("strAnimates") );
    ASSERT_TRUE( bool(knob) );
    EXPECT_EQ( 3, knob->getKeyFramesCount(ViewIdx(0), 0) );
    EXPECT_EQ( 1, logCount( std::string(), "the option \"nope\" does not exist, the value stays" ) );
    EXPECT_EQ( 2, logCount( std::string(), "(strSameLabels): the option \"Same\" does not exist, the value stays" ) );
    KnobChoicePtr sameLabels = std::dynamic_pointer_cast<KnobChoice>( _node->getKnobByName("strSameLabels") );
    ASSERT_TRUE( bool(sameLabels) );
    EXPECT_EQ( 0, sameLabels->getKeyFramesCount(ViewIdx(0), 0) );
}
