/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2026 The Natron developers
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
// Also: the expression that Ctrl+Shift+drag writes (KnobI::getLinkExpression()).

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
// resolves, else thisApp and its path from the project. Each expression on a parameter of a node is valid on it.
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
        bool ofANode; // the target is a parameter of a node
    };
    const Case cases[] = {
        // a node outside the scope of the target: the only one that names the instance
        { _aFrom, 0, _bTo, 0, "thisApp." + a + ".doubleFrom.getValue() * curve(frame,0)", true },
        { bFrom, 0, _bTo, 0, "thisNode.doubleFrom.getValue() * curve(frame,0)", true },
        { groupParam, 0, _bTo, 0, "thisGroup.gain.getValue() * curve(frame,0)", true },
        { doubleKnob(sibling, "doubleFrom"), 0, _bTo, 0, s + ".doubleFrom.getValue() * curve(frame,0)", true },
        { doubleKnob(inSubGroup, "doubleFrom"), 0, _bTo, 0, g + "." + n + ".doubleFrom.getValue() * curve(frame,0)", true },
        // all the dimensions, and one dimension of a 2D source
        { doubleKnob(_a, "double2DFrom"), -1, bD2, -1, "thisApp." + a + ".double2DFrom.getValue(dimension) * curve(frame,dimension)", true },
        { doubleKnob(_a, "double2DFrom"), 1, _bTo, 0, "thisApp." + a + ".double2DFrom.getValue(1) * curve(frame,0)", true },
        // a parameter of the project settings: no node, no scope
        { _aFrom, 0, _app->getProject()->getKnobByName("frameRate"), 0, "thisApp." + a + ".doubleFrom.getValue() * curve(frame,0)", false },
    };
    for (const Case& c : cases) {
        ASSERT_TRUE(c.source && c.target);
        EXPECT_EQ( c.expression, KnobI::getLinkExpression(c.source, c.sourceDimension, c.target, c.targetDimension) );
        if (!c.ofANode) {
            continue; // the expressions of the project settings have no curve()
        }
        const int dim = c.targetDimension == -1 ? 0 : c.targetDimension;
        std::string error;
        c.target->setExpression(dim, c.expression, false /*hasRetVariable*/, false /*failIfInvalid*/);
        EXPECT_TRUE( c.target->isExpressionValid(dim, &error) ) << c.expression << ": " << error;
        c.target->clearExpression(dim, true);
    }
}
