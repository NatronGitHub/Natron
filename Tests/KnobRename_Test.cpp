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

// KnobHelper::setName() of a parameter whose node has its Python attribute (app1.Group1): a name that the user types
// in the parameter dialog (throwExceptions) is refused if the node has another attribute of that name, a node of the
// group or a method of Effect, also when the parameter was created with that name as its label; the check never ran,
// since it looked for app1Group1 (#2615). Node::getPythonAttribute(), which the dialog also checks before it deletes the
// edited parameter, tells these attributes from the parameter's own. Renaming a parameter to its own name is accepted,
// a rename moves its Python attribute, and the names that projects and scripts give (no exceptions) are kept as in
// Natron 2.5, without the attribute; deleting such a parameter leaves the node's attribute of that name. A project of
// Natron 2.5 with such a parameter keeps it, and the expressions that read it work, as do its own (which Natron 2.5
// refused).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <stdexcept>
#include <string>
#include <utility>

#include <gtest/gtest.h>

#include <QFile>
#include <QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Bezier.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/Project.h"
#include "Engine/RotoContext.h"
#include "Engine/TrackMarker.h"
#include "Engine/TrackerContext.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// the value of a Python condition, after the script setup, read from __main__ (a script's output is not captured here)
bool
pythonIsTrue(const std::string& setup,
             const std::string& condition)
{
    std::string err;
    const bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                        "import NatronEngine\n" + setup + "natronTestResult2615 = bool(" + condition + ")\n", &err, 0);
    EXPECT_TRUE(ok) << err;
    PythonGILLocker pgl;
    PyObject* result = PyObject_GetAttrString(NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getMainModule(), "natronTestResult2615");
    if (!result) {
        PyErr_Clear();

        return false;
    }
    const bool value = (result == Py_True);
    Py_DECREF(result);

    return value;
}

class KnobRenameTest
    : public ::testing::Test
{
protected:
    virtual void SetUp() OVERRIDE
    {
        ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
        _groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, NatronTest::GroupInitialNodes::eNone);
        ASSERT_TRUE( bool(_groupNode) );
        NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( _groupNode->getEffectInstance() );
        ASSERT_TRUE( bool(group) );
        _dot = NatronTest::createNode(PLUGINID_NATRON_DOT, group);
        ASSERT_TRUE( bool(_dot) );
        // a user parameter with its Python attribute (app1.Group1.myParam2615)
        _knob = _groupNode->getEffectInstance()->createIntKnob("myParam2615", "My Param", 1, true);
        ASSERT_TRUE( bool(_knob) );
        ASSERT_EQ( std::string("myParam2615"), _knob->getName() );
        _groupNode->declarePythonFields(); // as the parameter dialog and Effect.createIntParam() do
        ASSERT_TRUE( paramAttribute("myParam2615") );
    }

    // the value of a Python condition on the attribute app1.Group1.<name>, read from __main__ (a script's output is not
    // captured here)
    bool attributeIs(const std::string& name,
                     const std::string& condition) const
    {
        const std::string node = appPTR->getTopLevelInstance()->getAppIDString() + "." + _groupNode->getFullyQualifiedName();

        return pythonIsTrue("_p = getattr(" + node + ", '" + name + "', None)\n", condition);
    }

    // app1.Group1.<name> is a parameter whose script name is name
    bool paramAttribute(const std::string& name) const
    {
        return attributeIs(name, "isinstance(_p, NatronEngine.Param) and _p.getScriptName() == '" + name + "'");
    }

    // app1.Group1.<name> is a node (an Effect)
    bool nodeAttribute(const std::string& name) const
    {
        return attributeIs(name, "isinstance(_p, NatronEngine.Effect)");
    }

    NatronTest::ProjectResetScope _projectReset; // removes the nodes, also when an ASSERT fails
    NodePtr _groupNode, _dot;
    KnobIntPtr _knob;
};
} // anonymous namespace

// the name of a node of the group, given by the user: refused, the parameter keeps its name and its attribute
TEST_F(KnobRenameTest, NodeOfTheGroupIsRefused)
{
    ASSERT_EQ( std::string("Dot1"), _dot->getScriptName() );
    EXPECT_THROW( _knob->setName("Dot1", true), std::runtime_error );
    EXPECT_EQ( std::string("myParam2615"), _knob->getName() );
    EXPECT_TRUE( paramAttribute("myParam2615") );
}

// the name of a method of Effect, given by the user: refused
TEST_F(KnobRenameTest, MethodOfEffectIsRefused)
{
    EXPECT_THROW( _knob->setName("getParam", true), std::runtime_error );
    EXPECT_EQ( std::string("myParam2615"), _knob->getName() );
    EXPECT_TRUE( paramAttribute("myParam2615") );
}

// its own name, whose attribute is its own: accepted (the dialog of a parameter whose other properties change)
TEST_F(KnobRenameTest, OwnNameIsAccepted)
{
    EXPECT_NO_THROW( _knob->setName("myParam2615", true) );
    EXPECT_EQ( std::string("myParam2615"), _knob->getName() );
    EXPECT_TRUE( paramAttribute("myParam2615") );
}

// another name: the parameter and its attribute are renamed
TEST_F(KnobRenameTest, RenameMovesTheAttribute)
{
    EXPECT_NO_THROW( _knob->setName("renamed2615", true) );
    EXPECT_EQ( std::string("renamed2615"), _knob->getName() );
    EXPECT_TRUE( paramAttribute("renamed2615") );
    EXPECT_FALSE( paramAttribute("myParam2615") );
}

// the expressions of a renamed parameter, in each of its dimensions, are compiled again with its new name: they read
// thisParam under its old name, which was gone
TEST_F(KnobRenameTest, RenamedParameterKeepsItsExpressions)
{
    KnobDoublePtr knob = _groupNode->getEffectInstance()->createDoubleKnob("expr2615", "Expr", 2, true);
    ASSERT_TRUE( bool(knob) );
    _groupNode->declarePythonFields();
    ASSERT_TRUE( paramAttribute("expr2615") );
    knob->setValue(100., ViewSpec::all(), 0);
    knob->setValue(200., ViewSpec::all(), 1);
    std::string error;
    EXPECT_NO_THROW( knob->setExpression(0, "frame + 1 + thisParam.getDefaultValue(0)", false, true /*failIfInvalid*/) );
    EXPECT_NO_THROW( knob->setExpression(1, "frame + 2 + thisParam.getDefaultValue(1)", false, true /*failIfInvalid*/) );
    EXPECT_EQ( 4., knob->getValueAtTime(3., 0) );
    EXPECT_EQ( 5., knob->getValueAtTime(3., 1) );
    EXPECT_NO_THROW( knob->setName("renamedExpr2615", true) );
    ASSERT_EQ( std::string("renamedExpr2615"), knob->getName() );
    EXPECT_TRUE( paramAttribute("renamedExpr2615") );
    for (int d = 0; d < 2; ++d) {
        EXPECT_TRUE( knob->isExpressionValid(d, &error) ) << d << ": " << error;
    }
    EXPECT_EQ( 5., knob->getValueAtTime(4., 0) ) << "the expression of dimension 0 read the parameter under its old name";
    EXPECT_EQ( 6., knob->getValueAtTime(4., 1) ) << "the expression of dimension 1 read the parameter under its old name";
    EXPECT_EQ( std::string("frame + 1 + thisParam.getDefaultValue(0)"), knob->getExpression(0) );
    knob->clearExpression(0, true);
    knob->clearExpression(1, true);
    _groupNode->getEffectInstance()->deleteKnob(knob.get(), false);
}

// a name given by a project or a script (no exceptions) is kept, as in Natron 2.5: the attribute stays the node's, the
// parameter has none (its old one goes), and deleting the parameter leaves the node's attribute
TEST_F(KnobRenameTest, ScriptNameIsKept)
{
    EXPECT_NO_THROW( _knob->setName("Dot1") );
    EXPECT_EQ( std::string("Dot1"), _knob->getName() );
    EXPECT_TRUE( nodeAttribute("Dot1") );
    EXPECT_FALSE( paramAttribute("myParam2615") ) << "the old attribute of the parameter stayed";
    _groupNode->getEffectInstance()->deleteKnob(_knob.get(), false);
    _knob.reset();
    EXPECT_TRUE( nodeAttribute("Dot1") ) << "deleting the parameter deleted the node's attribute";
}

// the expression of a parameter named after a node of its group works, and its function (expression0) goes onto no
// other object: not onto the node of that name, the attribute app1.Group1.Dot1, which stays the node's (a parameter
// with an attribute of its own gets it: ExpressionFrame_Test.cpp)
TEST_F(KnobRenameTest, ExpressionOfAParameterNamedAfterANodeLeavesTheNode)
{
    EXPECT_NO_THROW( _knob->setName("Dot1") );
    ASSERT_EQ( std::string("Dot1"), _knob->getName() );
    std::string error;
    EXPECT_NO_THROW( _knob->setExpression(0, "frame * 2 + thisParam.getDefaultValue(0) * 0", false, true /*failIfInvalid*/) );
    EXPECT_TRUE( _knob->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 6, _knob->getValueAtTime(3.) );
    EXPECT_TRUE( nodeAttribute("Dot1") );
    EXPECT_FALSE( attributeIs("Dot1", "hasattr(_p, 'expression0')") ) << "the function of the expression went onto the node Dot1";
    _knob->clearExpression(0, true);
}

// the onParamChanged callback of the node gets the parameter that changed as its thisParam, also a parameter named
// after a node of its group (Dot1) or a method of Effect (getParam), which has no attribute of its own: it got the
// node's attribute of that name, the node Dot1 or the method
TEST_F(KnobRenameTest, ParamChangedCallbackGetsTheParameter)
{
    EXPECT_NO_THROW( _knob->setName("Dot1") );
    ASSERT_EQ( std::string("Dot1"), _knob->getName() );
    KnobIntPtr method = AppManager::createKnob<KnobInt>(_groupNode->getEffectInstance().get(), std::string("Get"), 1, false);
    ASSERT_TRUE( bool(method) );
    method->setAsUserKnob(true);
    EXPECT_NO_THROW( method->setName("getParam", false /*throwExceptions: the name is kept*/) );
    ASSERT_EQ( std::string("getParam"), method->getName() );
    const std::string node = appPTR->getTopLevelInstance()->getAppIDString() + "." + _groupNode->getFullyQualifiedName();
    std::string error;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                     "natronTest2615Changed = []\n"
                     "def natronTest2615OnParam(thisParam, thisNode, thisGroup, app, userEdited):\n"
                     "    natronTest2615Changed.append(thisParam.getScriptName() if isinstance(thisParam, NatronEngine.Param) else repr(thisParam))\n"
                     "import NatronEngine\n" +
                     node + ".getParam('onParamChanged').setValue('natronTest2615OnParam')\n", &error, 0) ) << error;
    _knob->setValue(5, ViewSpec::all(), 0);
    method->setValue(7, ViewSpec::all(), 0);
    EXPECT_TRUE( pythonIsTrue("", "'Dot1' in natronTest2615Changed") ) << "the callback did not get the parameter Dot1";
    EXPECT_TRUE( pythonIsTrue("", "'getParam' in natronTest2615Changed") ) << "the callback did not get the parameter getParam";
    EXPECT_TRUE( pythonIsTrue("", "not any( c.startswith('<') for c in natronTest2615Changed )") )
            << "the callback got another object as thisParam";
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                     node + ".getParam('onParamChanged').setValue('')\n"
                     "del natronTest2615Changed, natronTest2615OnParam\n", &error, 0) ) << error;
    _groupNode->getEffectInstance()->deleteKnob(method.get(), false);
}

// the onParamChanged callback of the node gets, for a parameter with its own attribute, that attribute itself, so that
// the callbacks of Natron 2.5 can find which parameter changed with thisParam == thisNode.<name> (callbacks.rst): Param
// has no __eq__, and getParam() makes a new object at each call
TEST_F(KnobRenameTest, ParamChangedCallbackGetsTheAttributeOfTheParameter)
{
    const std::string node = appPTR->getTopLevelInstance()->getAppIDString() + "." + _groupNode->getFullyQualifiedName();
    std::string error;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                     "natronTest2615Same = []\n"
                     "def natronTest2615OnParam(thisParam, thisNode, thisGroup, app, userEdited):\n"
                     "    if isinstance(thisParam, NatronEngine.Param) and thisParam.getScriptName() == 'myParam2615':\n"
                     "        natronTest2615Same.append( (thisParam == thisNode.myParam2615, thisParam is thisNode.myParam2615) )\n"
                     "import NatronEngine\n" +
                     node + ".getParam('onParamChanged').setValue('natronTest2615OnParam')\n", &error, 0) ) << error;
    _knob->setValue(5, ViewSpec::all(), 0);
    EXPECT_TRUE( pythonIsTrue("", "len(natronTest2615Same) == 1") ) << "the callback did not get the parameter";
    EXPECT_TRUE( pythonIsTrue("", "natronTest2615Same[0][0]") ) << "thisParam == thisNode.myParam2615 is False";
    EXPECT_TRUE( pythonIsTrue("", "natronTest2615Same[0][1]") ) << "thisParam is thisNode.myParam2615 is False";
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                     node + ".getParam('onParamChanged').setValue('')\n"
                     "del natronTest2615Same, natronTest2615OnParam\n", &error, 0) ) << error;
}

// the same for the thisParam of an expression: the attribute of the parameter, as in Natron 2.5
TEST_F(KnobRenameTest, ExpressionThisParamIsTheAttributeOfTheParameter)
{
    std::string error;
    EXPECT_NO_THROW( _knob->setExpression(0, "2 if thisParam == thisNode.myParam2615 else 3", false, true /*failIfInvalid*/) );
    EXPECT_TRUE( _knob->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 2, _knob->getValueAtTime(3.) ) << "thisParam == thisNode.myParam2615 is False";
    EXPECT_NO_THROW( _knob->setExpression(0, "2 if thisParam is thisNode.myParam2615 else 3", false, true /*failIfInvalid*/) );
    EXPECT_TRUE( _knob->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 2, _knob->getValueAtTime(4.) ) << "thisParam is thisNode.myParam2615 is False";
    _knob->clearExpression(0, true);
}

// a parameter created with a label that is another attribute (as the parameter dialog does, before it gives the name
// that the user typed): that name, the same as its first one, is refused too
TEST_F(KnobRenameTest, LabelNamedAfterAnotherAttributeIsRefused)
{
    const char* const names[] = { "getParam", "Dot1" };
    for (const char * name : names) {
        SCOPED_TRACE(name);
        KnobIntPtr knob = AppManager::createKnob<KnobInt>(_groupNode->getEffectInstance().get(), std::string(name), 1, false);
        ASSERT_TRUE( bool(knob) );
        knob->setAsUserKnob(true);
        EXPECT_THROW( knob->setName(name, true), std::runtime_error );
        _groupNode->getEffectInstance()->deleteKnob(knob.get(), false);
        EXPECT_TRUE( (std::string(name) != "Dot1") || nodeAttribute("Dot1") );
    }
}

// what the parameter dialog checks before it deletes the edited parameter: the attributes that are not the parameter
// of that name are refused, the parameter's own and free names are not
TEST_F(KnobRenameTest, PythonAttributesOfTheNode)
{
    EXPECT_EQ( Node::ePythonAttributeParam, _groupNode->getPythonAttribute("myParam2615", "myParam2615") );
    EXPECT_EQ( Node::ePythonAttributeOther, _groupNode->getPythonAttribute("myParam2615", "other2615") );
    EXPECT_EQ( Node::ePythonAttributeOther, _groupNode->getPythonAttribute("getParam", "getParam") );
    EXPECT_EQ( Node::ePythonAttributeOther, _groupNode->getPythonAttribute("Dot1", "Dot1") );
    EXPECT_EQ( Node::ePythonAttributeNone, _groupNode->getPythonAttribute("free2615", "free2615") );
}

// Tests/data/ParamNamedAfterMethod-2.5.ntp, saved by Natron 2.5.0 (Tests/data/ParamNamedAfterMethod-2.5.py): the user
// parameter getParam of Group1, named after a method of Effect, keeps its name, its value and the expression of Dot1
// that reads it; Python reaches it with getParam("getParam"), and getParam stays the method. Its own expressions work:
// they were installed as an attribute of its Python attribute, which it does not have, and always failed, in Natron 2.5
// too (Natron 2.5 did not save the one that the script gives it). The parameter dialog, which deletes and creates
// again a parameter that it edits, keeps its name (KnobHelper::setName() without exceptions) when it is unchanged; the
// expression of Dot1 is invalid while the parameter is deleted, and works again once it is set again.
TEST(KnobRenameProject, Natron25ParamNamedAfterAMethod)
{
    const AppInstancePtr app = appPTR->getTopLevelInstance();
    const ProjectPtr project = app->getProject();
    NatronTest::ProjectResetScope projectReset;
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("ParamNamedAfterMethod-2.5.ntp");
    ASSERT_TRUE( QFile::copy(QString::fromUtf8(NATRON_TESTS_DATA_DIR "/") + name, dir + name) );
    ASSERT_TRUE( project->loadProject(dir, name) );
    const NodePtr group = project->getNodeByName("Group1");
    const NodePtr dot = project->getNodeByName("Dot1");
    ASSERT_TRUE(group && dot);
    KnobDoublePtr param = std::dynamic_pointer_cast<KnobDouble>( group->getKnobByName("getParam") );
    const KnobDoublePtr reader = std::dynamic_pointer_cast<KnobDouble>( dot->getKnobByName("reader") );
    ASSERT_TRUE(param && reader);
    EXPECT_EQ( 3., param->getValue(0) );
    EXPECT_EQ( 4., reader->getValue() ) << "the expression of Dot1 that reads getParam";
    const std::string node = app->getAppIDString() + ".Group1";
    EXPECT_TRUE( pythonIsTrue("", "callable(" + node + ".getParam)") );
    EXPECT_TRUE( pythonIsTrue("", node + ".getParam('getParam').getValue(0) == 3") );

    // an expression of its own, with thisParam
    EXPECT_NO_THROW( param->setExpression(1, "thisParam.getValue(0) * 2", false, true /*failIfInvalid*/) );
    EXPECT_EQ( std::string("thisParam.getValue(0) * 2"), param->getExpression(1) );
    EXPECT_EQ( 6., param->getValue(1) );
    param->setValue(5., ViewSpec::all(), 0);
    EXPECT_EQ( 10., param->getValue(1) );
    EXPECT_EQ( 6., reader->getValue() );

    // the parameter dialog edits it under the same name: it deletes it and creates it again, named after its label first
    const EffectInstancePtr effect = group->getEffectInstance();
    effect->deleteKnob(param.get(), false);
    param.reset();
    EXPECT_TRUE( pythonIsTrue("", "callable(" + node + ".getParam)") ) << "deleting the parameter deleted the method";
    // the expression of Dot1 is invalid, and no longer depends on the deleted parameter: it found it again and depended
    // on it once it was gone, and setting it again below failed an assertion (clearExpression())
    EXPECT_FALSE( reader->isExpressionValid(0, nullptr) ) << "the expression of Dot1 reads a deleted parameter";
    std::list<std::pair<KnobIWPtr, int> > dependencies;
    EXPECT_TRUE( reader->getExpressionDependencies(0, dependencies) );
    EXPECT_TRUE( dependencies.empty() ) << "the expression of Dot1 depends on the deleted parameter";
    param = AppManager::createKnob<KnobDouble>(effect.get(), std::string("Get"), 2, false);
    ASSERT_TRUE( bool(param) );
    param->setAsUserKnob(true);
    EXPECT_NO_THROW( param->setName("getParam", false /*throwExceptions: the name is kept*/) );
    EXPECT_EQ( std::string("getParam"), param->getName() );
    param->setValue(7., ViewSpec::all(), 0);
    // the dialog sets the expressions that read it again
    reader->setExpression(0, reader->getExpression(0), false, true /*failIfInvalid*/);
    EXPECT_EQ( 8., reader->getValue() );
    EXPECT_TRUE( pythonIsTrue("", "callable(" + node + ".getParam)") );
    EXPECT_TRUE( pythonIsTrue("", node + ".getParam('getParam').getValue(0) == 7") );
}

// A parameter of Group1 and one of a node outside the group read a parameter of Dot1 by an expression. Dot1 deleted
// and its deletion undone (deactivate(), activate()): the expressions work again. Dot1 destroyed for good through
// Python: no expression depends on its parameter any longer. Node::deactivate() keeps the dependencies, for undo, and
// those of the parameter of Group1 outlived the parameter, which failed the assertion of clearExpression() when its
// expression was set again.
TEST_F(KnobRenameTest, DestroyedNodeLeavesNoDependency)
{
    KnobDoublePtr source = _dot->getEffectInstance()->createDoubleKnob("source2615", "Source", 1, true);
    ASSERT_TRUE( bool(source) );
    source->setValue(2., ViewSpec::all(), 0);
    const KnobDoublePtr inGroup = _groupNode->getEffectInstance()->createDoubleKnob("inGroup2615", "In Group", 1, true);
    const NodePtr outsideNode = NatronTest::createNode( PLUGINID_NATRON_DOT, appPTR->getTopLevelInstance()->getProject() );
    ASSERT_TRUE( inGroup && outsideNode );
    const KnobDoublePtr outside = outsideNode->getEffectInstance()->createDoubleKnob("outside2615", "Outside", 1, true);
    ASSERT_TRUE( bool(outside) );
    EXPECT_NO_THROW( inGroup->setExpression(0, "thisNode.Dot1.source2615.get() + 1", false, true /*failIfInvalid*/) );
    EXPECT_NO_THROW( outside->setExpression(0, "Group1.Dot1.source2615.get() + 2", false, true /*failIfInvalid*/) );
    EXPECT_EQ( 3., inGroup->getValue() );
    EXPECT_EQ( 4., outside->getValue() );

    // deleted, then the deletion undone
    _dot->deactivate(std::list<NodePtr>(), true /*disconnectAll*/, false /*reconnect*/, true /*hideGui*/, false /*triggerRender*/);
    EXPECT_FALSE( outside->isExpressionValid(0, nullptr) );
    _dot->activate(std::list<NodePtr>(), true /*restoreAll*/, false /*triggerRender*/);
    EXPECT_TRUE( outside->isExpressionValid(0, nullptr) ) << "undoing the deletion of Dot1";
    source->setValue(3., ViewSpec::all(), 0);
    EXPECT_EQ( 4., inGroup->getValue() );
    EXPECT_EQ( 5., outside->getValue() );

    // destroyed for good
    source.reset();
    std::string err;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                     appPTR->getTopLevelInstance()->getAppIDString() + ".Group1.Dot1.destroy()\n", &err, 0) ) << err;
    _dot.reset();
    for (const KnobDoublePtr& reader : { inGroup, outside }) {
        std::list<std::pair<KnobIWPtr, int> > dependencies;
        reader->getExpressionDependencies(0, dependencies);
        for (const std::pair<KnobIWPtr, int>& dependency : dependencies) {
            EXPECT_TRUE( bool( dependency.first.lock() ) ) << reader->getName() << " depends on a parameter of the destroyed node";
        }
    }
    // as a project load that deletes the node makes them: the parameter of Group1 kept its expression valid
    EXPECT_FALSE( inGroup->isExpressionValid(0, nullptr) ) << "the parameter of Group1 reads a destroyed node";
    EXPECT_FALSE( outside->isExpressionValid(0, nullptr) );
    appPTR->getTopLevelInstance()->recheckInvalidExpressions();
    EXPECT_NO_THROW( inGroup->setExpression(0, "7", false, true /*failIfInvalid*/) );
    EXPECT_NO_THROW( outside->setExpression(0, "8", false, true /*failIfInvalid*/) );
    EXPECT_EQ( 7., inGroup->getValue() );
    EXPECT_EQ( 8., outside->getValue() );
}

// A dimension of a parameter of Dot1 both linked to a parameter of Group1 and with an expression that reads it: deleting
// the parameter of Group1 leaves no dependency of the expression on it (unSlave() removed the listener of that
// dimension before its expression's dependency was removed)
TEST_F(KnobRenameTest, DeletedParameterLinkedAndReadLeavesNoDependency)
{
    const KnobIntPtr reader = _dot->getEffectInstance()->createIntKnob("linked2615", "Linked", 1, true);
    ASSERT_TRUE( bool(reader) );
    EXPECT_NO_THROW( reader->setExpression(0, "thisGroup.myParam2615.get()", false, true /*failIfInvalid*/) );
    ASSERT_TRUE( reader->slaveTo(0, _knob, 0) );
    std::list<std::pair<KnobIWPtr, int> > dependencies;
    ASSERT_TRUE( reader->getExpressionDependencies(0, dependencies) );
    ASSERT_FALSE( dependencies.empty() );
    _groupNode->getEffectInstance()->deleteKnob(_knob.get(), false);
    _knob.reset();
    EXPECT_TRUE( reader->getExpressionDependencies(0, dependencies) );
    EXPECT_TRUE( dependencies.empty() ) << "the expression depends on the deleted parameter";
}

// A script deletes a parameter that an expression reads and creates it again under its name: the expression reads
// the new parameter, as in Natron 2.5. Deleting the parameter now leaves the expression invalid
// (KnobHelper::deleteKnob()), and it stayed invalid until something else checked the invalid expressions again.
TEST_F(KnobRenameTest, ParameterCreatedAgainByAScriptIsReadAgain)
{
    const std::string group = appPTR->getTopLevelInstance()->getAppIDString() + ".Group1";
    std::string err;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                     "g = " + group + "\n"
                     "p = g.createDoubleParam('again2615', 'Again')\n"
                     "p.setValue(2.)\n"
                     "r = g.Dot1.createDoubleParam('reader2615', 'Reader')\n"
                     "r.setExpression('thisGroup.again2615.get() + 1', False, 0)\n"
                     "g.removeParam(p)\n"
                     "p = g.createDoubleParam('again2615', 'Again')\n"
                     "p.setValue(5.)\n"
                     "del g, p, r\n", &err, 0) ) << err;
    const KnobIPtr reader = _dot->getKnobByName("reader2615");
    ASSERT_TRUE( bool(reader) );
    EXPECT_EQ( std::string("thisGroup.again2615.get() + 1"), reader->getExpression(0) );
    std::string error;
    EXPECT_TRUE( reader->isExpressionValid(0, &error) ) << error;
    const KnobDoublePtr readerDouble = std::dynamic_pointer_cast<KnobDouble>(reader);
    ASSERT_TRUE( bool(readerDouble) );
    EXPECT_EQ( 6., readerDouble->getValue() ) << "the expression reads the parameter created again";
}

// deleting a parameter deletes only its own attribute: not that of another parameter whose script name is its Python
// name (KnobI::getPythonName(), that of an OpenFX parameter)
TEST_F(KnobRenameTest, DeletingAParameterLeavesTheAttributeOfAnother)
{
    KnobIntPtr alias = _groupNode->getEffectInstance()->createIntKnob("other2615", "Other", 1, true);
    ASSERT_TRUE( bool(alias) );
    alias->setPythonName("myParam2615");
    _groupNode->getEffectInstance()->deleteKnob(alias.get(), false);
    EXPECT_TRUE( paramAttribute("myParam2615") ) << "deleting the parameter deleted the attribute of another parameter";
}


// The dependencies of an expression that reads a parameter of a Roto item (Python's ItemBase.getParam(), a parameter
// without a holder): set and cleared again (Node::onKnobSlaved() asserted that the parameter had a holder), then the
// item removed for good: the expression no longer depends on its parameter, which is freed with it.
TEST(KnobRenameRoto, ExpressionReadingARotoItemParameter)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    NatronTest::ProjectResetScope projectReset;
    const NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
    const NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( roto && dot && roto->getRotoContext() );
    BezierPtr shape = roto->getRotoContext()->makeBezier(10., 10., "Bezier", 0., false);
    ASSERT_TRUE( bool(shape) );
    shape->addControlPoint(50., 10., 0.);
    shape->addControlPoint(50., 50., 0.);
    shape->setCurveFinished(true);
    roto->getRotoContext()->deselect(RotoItemPtr(shape), RotoItem::eSelectionReasonOther);
    KnobIWPtr opacity;
    for (const KnobIPtr& k : shape->getKnobs()) {
        if (k->getName() == "opacity") {
            opacity = k;
        }
    }
    ASSERT_FALSE( opacity.expired() );
    const KnobDoublePtr reader = dot->getEffectInstance()->createDoubleKnob("roto2615", "Roto", 1, true);
    ASSERT_TRUE( bool(reader) );
    const std::string expression = roto->getScriptName() + ".getRotoContext().getItemByName(\"" + shape->getScriptName() +
                                   "\").getParam(\"opacity\").getValue() * 2";
    EXPECT_NO_THROW( reader->setExpression(0, expression, false, true /*failIfInvalid*/) );
    EXPECT_EQ( 2., reader->getValue() );
    std::list<std::pair<KnobIWPtr, int> > dependencies;
    ASSERT_TRUE( reader->getExpressionDependencies(0, dependencies) );
    ASSERT_EQ( 1u, dependencies.size() );
    EXPECT_EQ( opacity.lock(), dependencies.front().first.lock() );
    reader->clearExpression(0, true);
    EXPECT_NO_THROW( reader->setExpression(0, expression, false, true /*failIfInvalid*/) );

    roto->getRotoContext()->removeItem(shape);
    shape.reset();
    EXPECT_TRUE( opacity.expired() ) << "the removed item is not freed: the test does not reach its destruction";
    EXPECT_TRUE( reader->getExpressionDependencies(0, dependencies) );
    EXPECT_TRUE( dependencies.empty() ) << "the expression depends on a parameter of the freed item";
    EXPECT_NO_THROW( reader->setExpression(0, "3", false, true /*failIfInvalid*/) );
    EXPECT_EQ( 3., reader->getValue() );
}

// The same for a parameter of a track of a Tracker node (Python's Track.getParam()), the track removed for good
TEST(KnobRenameTracker, ExpressionReadingATrackParameter)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN }, "openfx-misc") ) {
        return;
    }
    NatronTest::ProjectResetScope projectReset;
    const NodePtr tracker = NatronTest::createNode(PLUGINID_NATRON_TRACKER);
    const NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( tracker && dot && tracker->getTrackerContext() );
    TrackMarkerPtr track = tracker->getTrackerContext()->createMarker();
    ASSERT_TRUE( bool(track) );
    const KnobIWPtr center = track->getKnobByName(kTrackerParamCenter);
    ASSERT_FALSE( center.expired() );
    const KnobDoublePtr reader = dot->getEffectInstance()->createDoubleKnob("track2615", "Track", 1, true);
    ASSERT_TRUE( bool(reader) );
    const std::string expression = tracker->getScriptName() + ".getTrackerContext().getTrackByName(\"" +
                                   track->getScriptName_mt_safe() + "\").getParam(\"" kTrackerParamCenter "\").getValue(0) + 1";
    EXPECT_NO_THROW( reader->setExpression(0, expression, false, true /*failIfInvalid*/) );
    std::list<std::pair<KnobIWPtr, int> > dependencies;
    ASSERT_TRUE( reader->getExpressionDependencies(0, dependencies) );
    ASSERT_EQ( 1u, dependencies.size() );
    EXPECT_EQ( center.lock(), dependencies.front().first.lock() );
    reader->clearExpression(0, true);
    EXPECT_NO_THROW( reader->setExpression(0, expression, false, true /*failIfInvalid*/) );

    tracker->getTrackerContext()->removeMarker(track);
    track.reset();
    EXPECT_TRUE( center.expired() ) << "the removed track is not freed: the test does not reach its destruction";
    EXPECT_TRUE( reader->getExpressionDependencies(0, dependencies) );
    EXPECT_TRUE( dependencies.empty() ) << "the expression depends on a parameter of the freed track";
    EXPECT_NO_THROW( reader->setExpression(0, "3", false, true /*failIfInvalid*/) );
    EXPECT_EQ( 3., reader->getValue() );
}
