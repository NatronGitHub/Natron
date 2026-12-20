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

// The thisApp variable of the parameter expressions: the application instance that evaluates the expression, so that
// an expression that reaches a node outside its scope (thisApp.Blur1.size) does not depend on the instance name, as
// app1.Blur1.size does (#2332). The second instance of these tests is the one a Precomp node loads its project in.
// Also: the expression that Ctrl+Shift+drag writes (KnobI::getLinkExpression()), and the links between the
// parameters of two instances, which are refused.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <string>
#include <utility>

#include <gtest/gtest.h>

#include <QtCore/QString>
#include <QtCore/QTemporaryDir>

#include "Global/PythonUtils.h"

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/PrecompNode.h"
#include "Engine/Project.h"
#include "Engine/Settings.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
KnobDoublePtr
doubleKnob(const NodePtr& node,
           const std::string& name)
{
    return node ? std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName(name) ) : KnobDoublePtr();
}

NodeGroupPtr
asGroup(const NodePtr& node)
{
    return node ? std::dynamic_pointer_cast<NodeGroup>( node->getEffectInstance() ) : NodeGroupPtr();
}

// whether the expression of the first dimension of knob reads dependency
bool
dependsOn(const KnobIPtr& knob,
          const KnobIPtr& dependency)
{
    std::list<std::pair<KnobIWPtr, int> > deps;
    if ( !knob->getExpressionDependencies(0, deps) ) {
        return false;
    }
    for (std::list<std::pair<KnobIWPtr, int> >::const_iterator it = deps.begin(); it != deps.end(); ++it) {
        if (it->first.lock() == dependency) {
            return true;
        }
    }

    return false;
}

// Runs script in __main__, and returns the value of its natronTestResult variable, which it removes
std::string
pythonResult(const std::string& script)
{
    std::string err;

    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0) ) << err;
    std::string result;
    {
        PythonGILLocker pgl;
        PyObject* ret = PyObject_GetAttrString(NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getMainModule(), "natronTestResult"); // new ref
        const char* str = ( ret && PyUnicode_Check(ret) ) ? PyUnicode_AsUTF8(ret) : 0;
        if (str) {
            result = str;
        }
        Py_XDECREF(ret);
        PyErr_Clear();
    }
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del natronTestResult\n", &err, 0) ) << err;

    return result;
}

// A holder of parameters with an application instance that is neither a node nor the project, as a Python panel
class PanelHolder
    : public KnobHolder
{
public:
    explicit PanelHolder(const AppInstancePtr& app)
        : KnobHolder(app)
    {
    }

    virtual void initializeKnobs() OVERRIDE FINAL {}
};

// The project of app1: a top-level node A, and a node B in a Group, outside the scope of A
class ExpressionThisAppTest
    : public ::testing::Test
{
protected:
    virtual void SetUp() OVERRIDE
    {
        _app = appPTR->getTopLevelInstance();
        ASSERT_TRUE( bool(_app) );
        ASSERT_TRUE( _tmpDir.isValid() );
        if ( !NatronTestPlugin::isAvailable(kNatronTestPluginParams) ) {
            return;
        }
        _app->getProject()->resetProject();
        _a = NatronTest::createNode(kNatronTestPluginParams);
        _group = NatronTest::createNode(PLUGINID_NATRON_GROUP, NodeCollectionPtr(), NatronTest::GroupInitialNodes::eNone);
        ASSERT_TRUE( _a && _group && asGroup(_group) );
        _b = NatronTest::createNode( kNatronTestPluginParams, asGroup(_group) );
        ASSERT_TRUE( bool(_b) );
        _aFrom = doubleKnob(_a, "doubleFrom");
        _bTo = doubleKnob(_b, "doubleTo");
        ASSERT_TRUE( _aFrom && _bTo );
    }

    virtual void TearDown() OVERRIDE
    {
        _aFrom.reset();
        _bTo.reset();
        _a.reset();
        _b.reset();
        _group.reset();
        // leave the shared app with an untitled empty project, as the other tests find it, before the temporary
        // directory of the saved project is removed
        _app->getProject()->resetProject();
    }

    bool skipped()
    {
        if (!_a) {
            NatronTestPlugin::reportMissing(kNatronTestPluginParams);

            return true;
        }

        return false;
    }

    // Saves the project in sub.ntp, then makes a new project in app1 with a node of the same name as A, and a Precomp
    // node that loads sub.ntp in a second instance
    void loadInSecondInstance(PrecompNodePtr* precomp)
    {
        const QString dir = _tmpDir.path() + QLatin1Char('/');
        QString savedPath;

        ASSERT_TRUE( _app->getProject()->saveProject( dir, QString::fromUtf8("sub.ntp"), &savedPath ) );
        const std::string aName = _a->getScriptName_mt_safe();
        _aFrom.reset();
        _bTo.reset();
        _a.reset();
        _b.reset();
        _group.reset();
        _app->getProject()->resetProject();

        _a = NatronTest::createNode(kNatronTestPluginParams);
        ASSERT_TRUE( bool(_a) );
        ASSERT_EQ( aName, _a->getScriptName_mt_safe() );
        _aFrom = doubleKnob(_a, "doubleFrom");
        ASSERT_TRUE( bool(_aFrom) );
        _aFrom->setValue(100.);

        NodePtr precompNode = NatronTest::createNode(PLUGINID_NATRON_PRECOMP);
        ASSERT_TRUE( bool(precompNode) );
        KnobFilePtr file = std::dynamic_pointer_cast<KnobFile>( precompNode->getKnobByName("projectFilename") );
        ASSERT_TRUE( bool(file) );
        file->setValue( (dir + QString::fromUtf8("sub.ntp")).toStdString() );
        *precomp = std::dynamic_pointer_cast<PrecompNode>( precompNode->getEffectInstance() );
        ASSERT_TRUE( *precomp && (*precomp)->getPrecompApp() );
        ASSERT_NE( (*precomp)->getPrecompApp().get(), _app.get() );
    }

    AppInstancePtr _app;
    QTemporaryDir _tmpDir;
    NodePtr _a, _group, _b;
    KnobDoublePtr _aFrom, _bTo;
};
} // anonymous namespace

// thisApp is the instance that evaluates the expression: it reaches a node outside the scope, and the expression reads
// it again when it changes (the dependency is registered). app1. still works.
TEST_F(ExpressionThisAppTest, ReachesANodeOutsideTheScope)
{
    if ( skipped() ) {
        return;
    }
    const std::string aName = _a->getScriptName_mt_safe();
    std::string error;

    _aFrom->setValue(3.);
    _bTo->setExpression(0, "thisApp." + aName + ".doubleFrom.get() * 2", false /*hasRetVariable*/, false /*failIfInvalid*/);
    EXPECT_TRUE( _bTo->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 6., _bTo->getValueAtTime(1.) );
    EXPECT_TRUE( dependsOn(_bTo, _aFrom) );
    _aFrom->setValue(4.);
    EXPECT_EQ( 8., _bTo->getValueAtTime(1.) );

    // the same object as the instance's own variable, and as app
    const std::string appID = _app->getAppIDString();
    _bTo->setExpression(0, "ret = 1 if (thisApp is " + appID + " and thisApp is app) else 0", true /*hasRetVariable*/, false /*failIfInvalid*/);
    EXPECT_TRUE( _bTo->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 1., _bTo->getValueAtTime(1.) );

    // the expressions that name the instance keep working
    _bTo->setExpression(0, "app1." + aName + ".doubleFrom.get() + 1", false /*hasRetVariable*/, false /*failIfInvalid*/);
    EXPECT_TRUE( _bTo->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 5., _bTo->getValueAtTime(1.) );
    EXPECT_TRUE( dependsOn(_bTo, _aFrom) );

    _bTo->clearExpression(0, true);
}

// In a second instance, thisApp is that instance: the expression reads its own A, not the A of app1, which app1.
// would read
TEST_F(ExpressionThisAppTest, IsTheInstanceOfTheExpression)
{
    if ( skipped() ) {
        return;
    }
    const std::string aName = _a->getScriptName_mt_safe();
    const std::string bPath = _group->getScriptName_mt_safe() + "." + _b->getScriptName_mt_safe();
    _aFrom->setValue(5.);
    _bTo->setExpression(0, "thisApp." + aName + ".doubleFrom.get() * 2", false /*hasRetVariable*/, false /*failIfInvalid*/);

    PrecompNodePtr precomp;
    loadInSecondInstance(&precomp);
    if ( HasFatalFailure() ) {
        return;
    }
    AppInstancePtr app2 = precomp->getPrecompApp();
    NodePtr a2 = app2->getProject()->getNodeByFullySpecifiedName(aName);
    NodePtr b2 = app2->getProject()->getNodeByFullySpecifiedName(bPath);
    ASSERT_TRUE(a2 && b2);
    KnobDoublePtr a2From = doubleKnob(a2, "doubleFrom");
    KnobDoublePtr b2To = doubleKnob(b2, "doubleTo");
    ASSERT_TRUE(a2From && b2To);
    std::string error;
    EXPECT_TRUE( b2To->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 10., b2To->getValueAtTime(1.) ); // 200 would be app1's A
    EXPECT_TRUE( dependsOn(b2To, a2From) );
    EXPECT_FALSE( dependsOn(b2To, _aFrom) );
    a2From->setValue(6.);
    EXPECT_EQ( 12., b2To->getValueAtTime(1.) );
}

// What Ctrl+Shift+drag writes on the target: the shortest name of the source node that the scope of the target
// resolves, else thisApp and its path from the project. Each expression is valid on its target.
TEST_F(ExpressionThisAppTest, LinkExpression)
{
    if ( skipped() ) {
        return;
    }
    NodeGroupPtr group = asGroup(_group);
    NodePtr sibling = NatronTest::createNode(kNatronTestPluginParams, group);
    NodePtr subGroup = NatronTest::createNode(PLUGINID_NATRON_GROUP, group, NatronTest::GroupInitialNodes::eNone);
    ASSERT_TRUE( sibling && asGroup(subGroup) );
    NodePtr inSubGroup = NatronTest::createNode( kNatronTestPluginParams, asGroup(subGroup) );
    ASSERT_TRUE( bool(inSubGroup) );
    KnobDoublePtr groupParam = AppManager::createKnob<KnobDouble>(_group->getEffectInstance().get(), std::string("gain"), 1);
    groupParam->setName("gain");
    // a user parameter named with a Python keyword, as Natron 2.5 allowed: its attribute is read with getattr()
    KnobDoublePtr keywordParam = AppManager::createKnob<KnobDouble>(_group->getEffectInstance().get(), std::string("if"), 1);
    keywordParam->setName("if");
    _group->declarePythonFields();
    KnobDoublePtr bFrom = doubleKnob(_b, "doubleFrom");
    KnobDoublePtr bD2 = doubleKnob(_b, "double2DTo");
    ASSERT_TRUE(bFrom && bD2);
    const std::string a = _a->getScriptName_mt_safe();
    const std::string s = sibling->getScriptName_mt_safe();
    const std::string g = subGroup->getScriptName_mt_safe();
    const std::string n = inSubGroup->getScriptName_mt_safe();

    struct Case
    {
        KnobIPtr source;
        int sourceDimension;
        KnobIPtr target;
        int targetDimension;
        std::string expression;
    };
    const Case cases[] = {
        // a node outside the scope of the target: the only one that names the instance
        { _aFrom, 0, _bTo, 0, "thisApp." + a + ".doubleFrom.getValue() * curve(frame,0)" },
        { bFrom, 0, _bTo, 0, "thisNode.doubleFrom.getValue() * curve(frame,0)" },
        { groupParam, 0, _bTo, 0, "thisGroup.gain.getValue() * curve(frame,0)" },
        { keywordParam, 0, _bTo, 0, "getattr(thisGroup, \"if\").getValue() * curve(frame,0)" },
        { doubleKnob(sibling, "doubleFrom"), 0, _bTo, 0, s + ".doubleFrom.getValue() * curve(frame,0)" },
        { doubleKnob(inSubGroup, "doubleFrom"), 0, _bTo, 0, g + "." + n + ".doubleFrom.getValue() * curve(frame,0)" },
        // all the dimensions, and one dimension of a 2D source
        { doubleKnob(_a, "double2DFrom"), -1, bD2, -1, "thisApp." + a + ".double2DFrom.getValue(dimension) * curve(frame,dimension)" },
        { doubleKnob(_a, "double2DFrom"), 1, _bTo, 0, "thisApp." + a + ".double2DFrom.getValue(1) * curve(frame,0)" },
        // a parameter of the project settings: no node, no scope
        { _aFrom, 0, _app->getProject()->getKnobByName("frameRate"), 0, "thisApp." + a + ".doubleFrom.getValue() * curve(frame,0)" },
    };
    for (const Case& c : cases) {
        ASSERT_TRUE(c.source && c.target);
        EXPECT_EQ( c.expression, KnobI::getLinkExpression(c.source, c.sourceDimension, c.target, c.targetDimension) );
        const int dim = c.targetDimension == -1 ? 0 : c.targetDimension;
        std::string error;
        c.target->setExpression(dim, c.expression, false /*hasRetVariable*/, false /*failIfInvalid*/);
        EXPECT_TRUE( c.target->isExpressionValid(dim, &error) ) << c.expression << ": " << error;
        c.target->clearExpression(dim, true);
    }
}

// An expression on a parameter of the project settings has the same variables as those on the parameters of the nodes,
// but thisNode: thisParam, curve(), random()... It used to have none of them, so that the expression that Ctrl+Shift+drag
// writes there ("... * curve(frame,0)") was invalid. Renaming the node that it names updates it.
TEST_F(ExpressionThisAppTest, ProjectSettingsExpression)
{
    if ( skipped() ) {
        return;
    }
    KnobDoublePtr frameRate = std::dynamic_pointer_cast<KnobDouble>( _app->getProject()->getKnobByName("frameRate") );
    ASSERT_TRUE( bool(frameRate) );
    const double rate = frameRate->getValue();
    _aFrom->setValue(2.);
    std::string error;

    frameRate->setExpression(0, KnobI::getLinkExpression(_aFrom, 0, frameRate, 0), false /*hasRetVariable*/, false /*failIfInvalid*/);
    EXPECT_TRUE( frameRate->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 2. * rate, frameRate->getValueAtTime(1.) );

    // renaming the node updates the expression, as on the parameters of the nodes
    ASSERT_NO_THROW( _a->setScriptName("RenamedSource") );
    EXPECT_EQ( std::string("thisApp.RenamedSource.doubleFrom.getValue() * curve(frame,0)"), frameRate->getExpression(0) );
    EXPECT_TRUE( frameRate->isExpressionValid(0, &error) ) << error;
    _aFrom->setValue(3.);
    EXPECT_EQ( 3. * rate, frameRate->getValueAtTime(1.) );

    frameRate->setExpression(0, "ret = 1 if thisParam.getScriptName() == 'frameRate' and 0 <= random() < 1 else 0", true /*hasRetVariable*/, false /*failIfInvalid*/);
    EXPECT_TRUE( frameRate->isExpressionValid(0, &error) ) << error;
    EXPECT_EQ( 1., frameRate->getValueAtTime(1.) );

    frameRate->clearExpression(0, true);
    EXPECT_EQ( rate, frameRate->getValue() );
}

// A preference (a parameter of a holder without an application instance) cannot have an expression: setting one used to
// crash, on the null instance. Ctrl+Shift+drag writes no expression on it, nor on a parameter of another holder than a
// node or the project settings, whose expressions have no curve().
TEST_F(ExpressionThisAppTest, NoExpressionOnAPreference)
{
    if ( skipped() ) {
        return;
    }
    KnobIPtr preference = appPTR->getCurrentSettings()->getKnobByName("autoSaveDelay");
    ASSERT_TRUE( bool(preference) );
    std::string error;

    EXPECT_THROW( preference->setExpression(0, "1", false /*hasRetVariable*/, true /*failIfInvalid*/), std::exception );
    EXPECT_TRUE( preference->getExpression(0).empty() );
    preference->setExpression(0, "1", false /*hasRetVariable*/, false /*failIfInvalid*/);
    EXPECT_FALSE( preference->isExpressionValid(0, &error) );
    EXPECT_EQ( std::string("This parameter cannot have an expression"), error );
    preference->clearExpression(0, true);
    EXPECT_TRUE( preference->getExpression(0).empty() );

    EXPECT_EQ( std::string(), KnobI::getLinkExpression(_aFrom, 0, preference, 0) );
    // a holder with an application instance, but neither a node nor the project, as a Python panel
    PanelHolder panel(_app);
    KnobDoublePtr panelParam = AppManager::createKnob<KnobDouble>(&panel, std::string("value"), 1);
    EXPECT_EQ( std::string(), KnobI::getLinkExpression(_aFrom, 0, panelParam, 0) );
}

// A link between the parameters of two instances is refused: Param.slaveTo() and Param.setAsAlias() raise, the
// C++ links (Paste Link) fail, and Ctrl+Shift+drag gets no expression.
TEST_F(ExpressionThisAppTest, NoLinkBetweenInstances)
{
    if ( skipped() ) {
        return;
    }
    const std::string aName = _a->getScriptName_mt_safe();
    PrecompNodePtr precomp;
    loadInSecondInstance(&precomp);
    if ( HasFatalFailure() ) {
        return;
    }
    AppInstancePtr app2 = precomp->getPrecompApp();
    NodePtr a2 = app2->getProject()->getNodeByFullySpecifiedName(aName);
    ASSERT_TRUE( bool(a2) );
    KnobDoublePtr a2From = doubleKnob(a2, "doubleFrom");
    KnobDoublePtr a2To = doubleKnob(a2, "doubleTo");
    ASSERT_TRUE(a2From && a2To);

    EXPECT_FALSE( a2To->slaveTo(0, _aFrom, 0) );
    EXPECT_FALSE( a2To->isSlave(0) );
    EXPECT_FALSE( _aFrom->setKnobAsAliasOfThis(a2From, true) );
    EXPECT_FALSE( _aFrom->isSlave(0) );
    EXPECT_EQ( std::string(), KnobI::getLinkExpression(_aFrom, 0, a2To, 0) );

    const std::string p1 = _app->getAppIDString() + "." + aName;
    const std::string p2 = app2->getAppIDString() + "." + aName;
    const std::string calls[] = { p2 + ".doubleTo.slaveTo(" + p1 + ".doubleFrom, 0, 0)", p1 + ".doubleFrom.setAsAlias(" + p2 + ".doubleFrom)" };
    for (const std::string& call : calls) {
        const std::string script = "try:\n"
                                   "    natronTestResult = 'returned %r' % (" + call + ",)\n"
                                   "except ValueError:\n"
                                   "    natronTestResult = 'ValueError'\n";
        EXPECT_EQ( std::string("ValueError"), pythonResult(script) ) << call;
    }
    EXPECT_FALSE( a2To->isSlave(0) );
    EXPECT_FALSE( _aFrom->isSlave(0) );

    // nor a clone of a node of another instance (Effect.setCloneOf()), whose parameters could not follow the original's
    EXPECT_EQ( std::string("returned False"), pythonResult("natronTestResult = 'returned %r' % (" + p2 + ".setCloneOf(" + p1 + "),)\n") );
    EXPECT_FALSE( bool( a2->getMasterNode() ) );
    EXPECT_FALSE( a2To->isSlave(0) );

    // nor between a preference (an application-global parameter, of a holder without an application instance) and a
    // parameter of a project
    KnobIPtr preference = appPTR->getCurrentSettings()->getKnobByName("autoSaveDelay");
    KnobIPtr frameRange = _app->getProject()->getKnobByName("frameRange");
    ASSERT_TRUE(preference && frameRange);
    EXPECT_TRUE( KnobI::areOfDifferentApps( preference.get(), frameRange.get() ) );
    EXPECT_FALSE( KnobI::areOfDifferentApps( preference.get(), preference.get() ) );
    EXPECT_FALSE( preference->slaveTo(0, frameRange, 0) );
    EXPECT_FALSE( preference->isSlave(0) );
    const std::string toPreference = "import NatronEngine\n"
                                     "try:\n"
                                     "    natronTestResult = 'returned %r' % (NatronEngine.natron.getSettings().getParam('autoSaveDelay')"
                                     ".slaveTo(" + _app->getAppIDString() + ".getProjectParam('frameRange'), 0, 0),)\n"
                                     "except ValueError as e:\n"
                                     "    natronTestResult = str(e)\n";
    EXPECT_EQ( std::string("Cannot link parameters of different projects: this parameter is in the preferences, the other one in app1"),
               pythonResult(toPreference) );
    EXPECT_FALSE( preference->isSlave(0) );

    // within an instance, links still work
    EXPECT_EQ( std::string("returned True"), pythonResult("natronTestResult = 'returned %r' % (" + p2 + ".doubleTo.slaveTo(" + p2 + ".doubleFrom, 0, 0),)\n") );
    EXPECT_TRUE( a2To->isSlave(0) );
    a2To->unSlave(0, false);
}
