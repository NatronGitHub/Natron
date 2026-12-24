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

// The view params of the Nuke OFX extension (nuke/fnOfxExtensions.h): kFnOfxParamTypeViewChooser, a "1D int
// param" whose value is a view, and kFnOfxParamTypeViewPair, a "2D int param" whose values are a pair of views.
// Natron opts in (OfxHost::supportsNukeViewParams()) and makes them menus of the project's views (a KnobChoice of
// one or two dimensions, OfxViewParamInstance): the plug-in reads and sets the view index as an int, the project
// saves the view name and index of each dimension as a choice saves its option, and the menus follow the views of
// the project. The test plug-in is
// Tests/OfxTestPlugin/NatronTestPluginViewParams.cpp.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cstring>
#include <functional>
#include <list>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QTemporaryDir>

#include <ofxParam.h>
#include <ofxhImageEffect.h>
#include <ofxhParam.h>
#include <nuke/fnOfxExtensions.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/EffectInstance.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"

// Tests/OfxTestPlugin/NatronTestPluginViewParams.cpp
#define kNatronTestPluginViewParams "net.natron.test.ViewParams"

NATRON_NAMESPACE_USING

namespace {
class OfxViewParamsTest
    : public testing::Test
{
protected:

    virtual void SetUp() OVERRIDE FINAL
    {
        _app = appPTR->getTopLevelInstance();
        ASSERT_TRUE( _tmpDir.isValid() );
        _viewsList = std::dynamic_pointer_cast<KnobPath>( _app->getProject()->getKnobByName("viewsList") );
        ASSERT_TRUE( bool(_viewsList) );
        _savedViewsList = _viewsList->getValue();
        if ( !NatronTestPlugin::isAvailable(kNatronTestPluginViewParams) ) {
            return;
        }
        setViews({ "Left", "Right" });
        _node = createNode();
        ASSERT_TRUE( bool(_node) );
        // a fatal failure here skips the test: without the view params (a host that refuses them), the tests would
        // use knobs and params that don't exist
        ASSERT_TRUE( _node->getKnobByName("view") && _node->getKnobByName("views") ) << "paramDefine refused the view params";
    }

    virtual void TearDown() OVERRIDE FINAL
    {
        if (_node) {
            _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
        }
        _node.reset();
        if (_projectLoaded) {
            // leave the shared app with an untitled empty project, as the other tests find it, before the temporary
            // directory of the saved project is removed
            _app->getProject()->resetProject();
            _projectLoaded = false;
        }
        // back to the views the other tests expect (a single view)
        _viewsList = std::dynamic_pointer_cast<KnobPath>( _app->getProject()->getKnobByName("viewsList") );
        if (_viewsList) {
            _viewsList->setValue(_savedViewsList);
        }
    }

    NodePtr createNode()
    {
        CreateNodeArgs args( kNatronTestPluginViewParams, _app->getProject() );

        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);

        return _app->createNode(args);
    }

    // the views of the project (Project settings, Views)
    void setViews(const std::list<std::string>& views)
    {
        _viewsList->setValue( _viewsList->encodeToKnobTableFormatSingleCol(views) );
        ASSERT_EQ( (int)views.size(), _app->getProject()->getProjectViewsCount() );
    }

    KnobChoicePtr knob(const char* name) const
    {
        KnobChoicePtr k = std::dynamic_pointer_cast<KnobChoice>( _node->getKnobByName(name) );

        EXPECT_TRUE( bool(k) ) << name;

        return k;
    }

    OfxParamHandle param(const char* name) const
    {
        OFX::Host::Param::Instance* p = NatronTestPlugin::ofxParam(_node, name);

        return p ? p->getHandle() : 0;
    }

    // the value of a view chooser, as the plug-in reads it
    int getView(const char* name) const
    {
        int v = -1;

        EXPECT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValue(param(name), &v) ) << name;

        return v;
    }

    // the values of the view pair "views", as the plug-in reads them
    std::vector<int> getViews() const
    {
        int v1 = -1, v2 = -1;

        EXPECT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValue(param("views"), &v1, &v2) );

        return std::vector<int>{ v1, v2 };
    }

    // the project saved and loaded again; the node is found again by its name. edit, if set, changes the text of
    // the saved file (format: eProjectFileFormatText or eProjectFileFormatPython) before it is loaded.
    void saveAndLoad( const std::function<void(QString&)>& edit = std::function<void(QString&)>(),
                      ProjectFileFormatEnum format = eProjectFileFormatText )
    {
        const std::string name = _node->getScriptName_mt_safe();

        _node.reset();
        const QString dir = _tmpDir.path() + QLatin1Char('/');
        const QString file = QString::fromUtf8( (format == eProjectFileFormatPython) ? "ViewParams.py" : "ViewParams.ntp" );
        QString savedPath;
        ASSERT_TRUE( _app->getProject()->saveProject( dir, file, &savedPath, format ) );
        _projectLoaded = true;
        if (edit) {
            QFile f(dir + file);
            ASSERT_TRUE( f.open(QIODevice::ReadOnly) );
            QString text = QString::fromUtf8( f.readAll() );
            f.close();
            edit(text);
            ASSERT_TRUE( f.open(QIODevice::WriteOnly | QIODevice::Truncate) );
            f.write( text.toUtf8() );
            f.close();
        }
        ASSERT_TRUE( _app->getProject()->loadProject(dir, file) );
        _viewsList = std::dynamic_pointer_cast<KnobPath>( _app->getProject()->getKnobByName("viewsList") );
        _node = _app->getProject()->getNodeByName(name);
        ASSERT_TRUE( bool(_node) );
    }

    // the views as the project saves them (the value of viewsList), XML-escaped (escaped) or not
    std::string encodedViews(const std::list<std::string>& views,
                             bool escaped) const
    {
        const QString encoded = QString::fromUtf8( _viewsList->encodeToKnobTableFormatSingleCol(views).c_str() );

        return ( escaped ? encoded.toHtmlEscaped() : encoded ).toStdString();
    }

    // The views Left, Right, Center, with view = Center and views = (Right, Center)
    void chooseCenter()
    {
        setViews({ "Left", "Right", "Center" });
        knob("view")->setValue(2);
        knob("views")->setValue(1, ViewSpec::all(), 0);
        knob("views")->setValue(2, ViewSpec::all(), 1);
    }

    AppInstancePtr _app;
    QTemporaryDir _tmpDir; // removed with the test fixture
    KnobPathPtr _viewsList;
    std::string _savedViewsList;
    bool _projectLoaded = false;
    NodePtr _node;
};
} // anonymous namespace

#define SKIP_IF_NO_PLUGIN() \
    if (!_node) { \
        NatronTestPlugin::reportMissing(kNatronTestPluginViewParams); \
        return; \
    }

TEST(OfxViewParamsHost, Supported)
{
    ASSERT_TRUE(OFX::Host::ImageEffect::gImageEffectHost != NULL);
    EXPECT_TRUE( OFX::Host::ImageEffect::gImageEffectHost->supportsNukeViewParams() );
}

// paramDefine accepts both types (HostSupport refuses them unless the host opts in), and refuses a type it doesn't
// know with "kOfxStatErrUnknown - if the type is unknown" (ofxParam.h). A view chooser is a KnobChoice of one
// dimension, a view pair one of two, whose options are the views of the project.
TEST_F(OfxViewParamsTest, Defined)
{
    SKIP_IF_NO_PLUGIN();
    // (ASSERT: without the params, the other checks have nothing to check)
    ASSERT_EQ( kOfxStatOK + 1, NatronTestPlugin::counter("ViewParams.chooserStatus") );
    ASSERT_EQ( kOfxStatOK + 1, NatronTestPlugin::counter("ViewParams.pairStatus") );
    EXPECT_EQ( kOfxStatErrUnknown + 1, NatronTestPlugin::counter("ViewParams.unknownStatus") );
    EXPECT_FALSE( _node->getKnobByName("unknown") );
    OFX::Host::Param::Instance* view = NatronTestPlugin::ofxParam(_node, "view");
    OFX::Host::Param::Instance* views = NatronTestPlugin::ofxParam(_node, "views");
    ASSERT_TRUE(view != NULL);
    ASSERT_TRUE(views != NULL);
    EXPECT_EQ( std::string(kFnOfxParamTypeViewChooser), view->getType() );
    EXPECT_EQ( std::string(kFnOfxParamTypeViewPair), views->getType() );

    const char* names[] = { "view", "view1", "view2", "views" };
    for (const char* name : names) {
        KnobChoicePtr k = knob(name);
        ASSERT_TRUE( bool(k) );
        EXPECT_EQ( (std::strcmp(name, "views") == 0) ? 2 : 1, k->getDimension() ) << name;
        EXPECT_EQ( KnobChoice::eOptionRestorationIndex, k->getOptionRestoration() ) << name;
        EXPECT_TRUE( k->isAnimationEnabled() ) << name;
        const std::vector<ChoiceOption> options = k->getEntries_mt_safe();
        ASSERT_EQ( 2u, options.size() ) << name;
        EXPECT_EQ( std::string("Left"), options[0].id );
        EXPECT_EQ( std::string("Right"), options[1].id );
    }
    EXPECT_EQ( std::string("View 2"), knob("view2")->getLabel() );
    // the defaults
    EXPECT_EQ( 0, getView("view") );
    EXPECT_EQ( 1, getView("view2") );
    EXPECT_EQ( (std::vector<int>{ 0, 1 }), getViews() );
}

// The plug-in reads and sets the view index through the int calls of the parameter suite, with and without a
// time, and a change calls its kOfxActionInstanceChanged; keyframes and expressions work as on a choice param.
TEST_F(OfxViewParamsTest, GetAndSetThroughTheParameterSuite)
{
    SKIP_IF_NO_PLUGIN();
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    const int changedView = NatronTestPlugin::counter("ViewParams.changed.view");
    const int changedViews = NatronTestPlugin::counter("ViewParams.changed.views");

    EXPECT_EQ( kOfxStatOK, suite->paramSetValue(param("view"), 1) );
    EXPECT_EQ( 1, knob("view")->getValue() );
    EXPECT_EQ( 1, getView("view") );
    EXPECT_EQ( std::string("Right"), knob("view")->getActiveEntry().id );
    EXPECT_GT( NatronTestPlugin::counter("ViewParams.changed.view"), changedView );

    EXPECT_EQ( kOfxStatOK, suite->paramSetValue(param("views"), 1, 0) );
    EXPECT_EQ( 1, knob("views")->getValue(0) );
    EXPECT_EQ( 0, knob("views")->getValue(1) );
    EXPECT_EQ( (std::vector<int>{ 1, 0 }), getViews() );
    EXPECT_GT( NatronTestPlugin::counter("ViewParams.changed.views"), changedViews );

    // keyframes
    EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param("views"), 10., 0, 1) );
    EXPECT_EQ( kOfxStatOK, suite->paramSetValueAtTime(param("views"), 20., 1, 1) );
    unsigned int nKeys = 0;
    EXPECT_EQ( kOfxStatOK, suite->paramGetNumKeys(param("views"), &nKeys) );
    EXPECT_EQ( 2u, nKeys );
    int v1 = -1, v2 = -1;
    EXPECT_EQ( kOfxStatOK, suite->paramGetValueAtTime(param("views"), 10., &v1, &v2) );
    EXPECT_EQ( 0, v1 );
    EXPECT_EQ( 1, v2 );
    EXPECT_EQ( kOfxStatOK, suite->paramGetValueAtTime(param("views"), 20., &v1, &v2) );
    EXPECT_EQ( 1, v1 );
    EXPECT_EQ( 1, v2 );

    // an expression
    knob("view1")->setExpression(0, "1", false, false);
    EXPECT_EQ( 1, getView("view1") );
}

// An index that is not a view of the project (a default of 1 in a single-view project, or a value the plug-in set)
// is read as the main view, and becomes that view again when the project has it.
TEST_F(OfxViewParamsTest, IndexOutsideTheViewsIsTheMainView)
{
    SKIP_IF_NO_PLUGIN();
    // a node created in a single-view project (a node whose views are removed gets the main view instead,
    // ProjectViewsChange)
    _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    setViews({ "Main" });
    _node = createNode();
    ASSERT_TRUE( bool(_node) );
    EXPECT_EQ( 1, knob("views")->getValue(1) );
    EXPECT_EQ( (std::vector<int>{ 0, 0 }), getViews() );
    EXPECT_EQ( 0, getView("view2") );
    EXPECT_EQ( std::string("Main"), knob("view2")->getActiveEntry().id );
    EXPECT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramSetValue(param("view"), 5) );
    EXPECT_EQ( 0, getView("view") );

    setViews({ "Main", "Right" });
    EXPECT_EQ( (std::vector<int>{ 0, 1 }), getViews() );
    EXPECT_EQ( 1, getView("view2") );
}

// The menus follow the views of the project: a chosen view keeps its new index when other views are added,
// removed or moved, and its index when it is renamed. A chosen view that is removed is replaced by the main view,
// with a warning in the log.
TEST_F(OfxViewParamsTest, ProjectViewsChange)
{
    SKIP_IF_NO_PLUGIN();
    setViews({ "Left", "Right", "Center" });
    ASSERT_EQ( 3, knob("view")->getNumEntries() );
    knob("view")->setValue(2); // Center
    knob("views")->setValue(1, ViewSpec::all(), 0); // (Right, Right)

    // Right is removed: Center moves to index 1, the pair gets the main view
    const std::string warning("(views): the view \"Right\" does not exist, using the main view \"Left\".");
    const std::string warning2("(view2): the view \"Right\" does not exist, using the main view \"Left\".");
    const int warnings = NatronTest::errorLogCount(warning);
    const int warnings2 = NatronTest::errorLogCount(warning2);
    setViews({ "Left", "Center" });
    EXPECT_EQ( 2, knob("view")->getNumEntries() );
    EXPECT_EQ( 1, getView("view") );
    EXPECT_EQ( std::string("Center"), knob("view")->getActiveEntry().id );
    EXPECT_EQ( (std::vector<int>{ 0, 0 }), getViews() );
    // one per dimension
    EXPECT_EQ( warnings + 2, NatronTest::errorLogCount(warning) );
    // a view chooser on its default (1, Right)
    EXPECT_EQ( 0, getView("view2") );
    EXPECT_EQ( warnings2 + 1, NatronTest::errorLogCount(warning2) );

    // renamed: the same index
    setViews({ "Left", "Middle" });
    EXPECT_EQ( 1, getView("view") );
    EXPECT_EQ( std::string("Middle"), knob("view")->getActiveEntry().id );

    // moved: the same view
    setViews({ "Middle", "Left" });
    EXPECT_EQ( 0, getView("view") );
    EXPECT_EQ( std::string("Middle"), knob("view")->getActiveEntry().id );

    // a view added
    setViews({ "Right", "Middle", "Left" });
    EXPECT_EQ( 1, getView("view") );

    // the chosen view removed
    setViews({ "Right", "Left" });
    EXPECT_EQ( 0, getView("view") );

    // and back (the undo of its removal): chosen again
    setViews({ "Right", "Middle", "Left" });
    EXPECT_EQ( 1, getView("view") );
    EXPECT_EQ( std::string("Middle"), knob("view")->getActiveEntry().id );

    // removed, another view chosen meanwhile, and back: the other view stays
    setViews({ "Right", "Left" });
    knob("view")->setValue(1); // Left
    setViews({ "Right", "Middle", "Left" });
    EXPECT_EQ( 2, getView("view") );

    // removed, then another view renamed to its name: not the undo of the removal, the main view stays
    knob("view")->setValue(1); // Middle
    setViews({ "Right", "Left" });
    EXPECT_EQ( 0, getView("view") );
    setViews({ "Right", "Middle" });
    EXPECT_EQ( 0, getView("view") );
    setViews({ "Right", "Middle", "Left" });
    EXPECT_EQ( 0, getView("view") );

    // removed, another view renamed to its name, then both undone: chosen again
    knob("view")->setValue(1); // Middle
    setViews({ "Right", "Left" });
    setViews({ "Right", "Middle" });
    EXPECT_EQ( 0, getView("view") );
    setViews({ "Right", "Left" });
    EXPECT_EQ( 0, getView("view") );
    setViews({ "Right", "Middle", "Left" });
    EXPECT_EQ( 1, getView("view") );
    EXPECT_EQ( std::string("Middle"), knob("view")->getActiveEntry().id );

    // removed, then the view that replaced it removed too, then both undone: chosen again
    setViews({ "Right", "Left" });
    EXPECT_EQ( std::string("Right"), knob("view")->getActiveEntry().id );
    setViews({ "Left" });
    EXPECT_EQ( std::string("Left"), knob("view")->getActiveEntry().id );
    setViews({ "Right", "Left" });
    EXPECT_EQ( std::string("Right"), knob("view")->getActiveEntry().id );
    setViews({ "Right", "Middle", "Left" });
    EXPECT_EQ( 1, getView("view") );
    EXPECT_EQ( std::string("Middle"), knob("view")->getActiveEntry().id );

    // removed, then the view that replaced it renamed, then both undone: chosen again
    setViews({ "Right", "Left" });
    setViews({ "Top", "Left" });
    EXPECT_EQ( std::string("Top"), knob("view")->getActiveEntry().id );
    setViews({ "Right", "Left" });
    EXPECT_EQ( std::string("Right"), knob("view")->getActiveEntry().id );
    setViews({ "Right", "Middle", "Left" });
    EXPECT_EQ( 1, getView("view") );
    EXPECT_EQ( std::string("Middle"), knob("view")->getActiveEntry().id );

    // removed, another view renamed to its name and removed too, then the three edits undone: the undo of the second
    // removal keeps the main view, and the undo of the first one chooses the view again
    setViews({ "Right", "Left" });
    setViews({ "Right", "Middle" });
    setViews({ "Right" });
    EXPECT_EQ( 0, getView("view") );
    setViews({ "Right", "Middle" });
    EXPECT_EQ( 0, getView("view") );
    setViews({ "Right", "Left" });
    EXPECT_EQ( 0, getView("view") );
    setViews({ "Right", "Middle", "Left" });
    EXPECT_EQ( 1, getView("view") );
    EXPECT_EQ( std::string("Middle"), knob("view")->getActiveEntry().id );

    // removed, another view renamed to its name, then the chosen view and the renamed one removed together (one edit),
    // then the three edits undone: the undo of the edit that removed two views takes both back
    setViews({ "Right", "Middle", "Left", "Top" });
    EXPECT_EQ( 1, getView("view") );
    setViews({ "Right", "Left", "Top" });
    setViews({ "Right", "Middle", "Top" });
    EXPECT_EQ( std::string("Right"), knob("view")->getActiveEntry().id );
    setViews({ "Top" });
    EXPECT_EQ( std::string("Top"), knob("view")->getActiveEntry().id );
    setViews({ "Right", "Middle", "Top" });
    EXPECT_EQ( std::string("Right"), knob("view")->getActiveEntry().id );
    setViews({ "Right", "Left", "Top" });
    EXPECT_EQ( std::string("Right"), knob("view")->getActiveEntry().id );
    setViews({ "Right", "Middle", "Left", "Top" });
    EXPECT_EQ( 1, getView("view") );
    EXPECT_EQ( std::string("Middle"), knob("view")->getActiveEntry().id );
}

// The keyframes of an animated view param follow their views when the views change, as a value does: a keyframe on a
// view that moves gets its new index, one on a renamed view keeps its index, one on a removed view gets the main view
// (with the warning of a value), and the undo of the change (the views set back) gives each keyframe its view again,
// also a removed view's. A dimension driven by an expression keeps its index.
TEST_F(OfxViewParamsTest, KeyframesFollowTheirViews)
{
    SKIP_IF_NO_PLUGIN();
    // the value of view at time, as the plug-in reads it
    const auto viewAt = [this](const char* name, double time) {
        int v = -1;
        EXPECT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValueAtTime(param(name), time, &v) ) << name;

        return v;
    };
    // the values of the view pair at time, as the plug-in reads them
    const auto viewsAt = [this](double time) {
        int v1 = -1, v2 = -1;
        EXPECT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValueAtTime(param("views"), time, &v1, &v2) );

        return std::vector<int>{ v1, v2 };
    };
    knob("view")->setValueAtTime(1., 1, ViewSpec::all(), 0); // Right
    knob("view")->setValueAtTime(10., 0, ViewSpec::all(), 0); // Left
    // the second view of the pair animated, the first one static
    knob("views")->setValue(1, ViewSpec::all(), 0); // Right
    knob("views")->setValueAtTime(1., 0, ViewSpec::all(), 1); // Left
    knob("views")->setValueAtTime(10., 1, ViewSpec::all(), 1); // Right
    // view2: 1 (Right) by an expression
    knob("view2")->setExpression(0, "1", false /*hasRetVariable*/, true /*failIfInvalid*/);
    ASSERT_EQ( 1, getView("view2") );

    // moved: the same views
    setViews({ "Right", "Left" });
    EXPECT_EQ( 0, viewAt("view", 1.) );
    EXPECT_EQ( 1, viewAt("view", 10.) );
    EXPECT_EQ( 0, knob("view")->getValueAtTime(1., 0) );
    EXPECT_EQ( 1, knob("view")->getValueAtTime(10., 0) );
    EXPECT_EQ( (std::vector<int>{ 0, 1 }), viewsAt(1.) );
    EXPECT_EQ( (std::vector<int>{ 0, 0 }), viewsAt(10.) );
    EXPECT_EQ( 1, getView("view2") ) << "an expression keeps its index";
    // undone
    setViews({ "Left", "Right" });
    EXPECT_EQ( 1, viewAt("view", 1.) );
    EXPECT_EQ( 0, viewAt("view", 10.) );
    EXPECT_EQ( (std::vector<int>{ 1, 0 }), viewsAt(1.) );
    EXPECT_EQ( (std::vector<int>{ 1, 1 }), viewsAt(10.) );

    // renamed: the same indices
    setViews({ "Left", "Middle" });
    EXPECT_EQ( 1, viewAt("view", 1.) );
    EXPECT_EQ( 0, viewAt("view", 10.) );
    setViews({ "Left", "Right" });

    // a view inserted: the same views
    setViews({ "Left", "Center", "Right" });
    EXPECT_EQ( 2, viewAt("view", 1.) );
    EXPECT_EQ( 0, viewAt("view", 10.) );
    EXPECT_EQ( (std::vector<int>{ 2, 0 }), viewsAt(1.) );
    EXPECT_EQ( (std::vector<int>{ 2, 2 }), viewsAt(10.) );

    // Right removed: its keyframes get the main view, with the warning of a value (once per dimension)
    const std::string warning("(view): the view \"Right\" does not exist, using the main view \"Left\".");
    const int warnings = NatronTest::errorLogCount(warning);
    setViews({ "Left", "Center" });
    EXPECT_EQ( 0, viewAt("view", 1.) );
    EXPECT_EQ( 0, viewAt("view", 10.) );
    EXPECT_EQ( (std::vector<int>{ 0, 0 }), viewsAt(1.) );
    EXPECT_EQ( (std::vector<int>{ 0, 0 }), viewsAt(10.) );
    EXPECT_EQ( warnings + 1, NatronTest::errorLogCount(warning) );
    // undone: each keyframe on its view again, the removed view's included, and the keyframes that were on the main
    // view stay there
    setViews({ "Left", "Center", "Right" });
    EXPECT_EQ( 2, viewAt("view", 1.) );
    EXPECT_EQ( 0, viewAt("view", 10.) );
    EXPECT_EQ( (std::vector<int>{ 2, 0 }), viewsAt(1.) );
    EXPECT_EQ( (std::vector<int>{ 2, 2 }), viewsAt(10.) );
    // and the insertion undone
    setViews({ "Left", "Right" });
    EXPECT_EQ( 1, viewAt("view", 1.) );
    EXPECT_EQ( 0, viewAt("view", 10.) );
    EXPECT_EQ( (std::vector<int>{ 1, 0 }), viewsAt(1.) );
    EXPECT_EQ( (std::vector<int>{ 1, 1 }), viewsAt(10.) );
    EXPECT_EQ( 1, getView("view2") ) << "an expression keeps its index";
    EXPECT_EQ( 2, knob("view")->getKeyFramesCount(ViewIdx(0), 0) ) << "no keyframe added or removed";
}

// A view renamed and moved in one change of the views (Python sets the whole list): the view renamed takes the place
// of its new name, the view moved its new place, for a value and a keyframe alike.
TEST_F(OfxViewParamsTest, RenamedAndMovedViews)
{
    SKIP_IF_NO_PLUGIN();
    knob("view")->setValue(1, ViewSpec::all(), 0); // Right
    knob("views")->setValue(0, ViewSpec::all(), 0); // Left
    knob("views")->setValueAtTime(1., 1, ViewSpec::all(), 1); // Right
    knob("views")->setValueAtTime(10., 0, ViewSpec::all(), 1); // Left
    setViews({ "Right2", "Left" });
    EXPECT_EQ( 0, getView("view") ) << "Right, renamed Right2";
    EXPECT_EQ( std::string("Right2"), knob("view")->getActiveEntry().id );
    EXPECT_EQ( 1, knob("views")->getValue(0) ) << "Left, moved";
    EXPECT_EQ( 0, knob("views")->getValueAtTime(1., 1) ) << "Right, renamed Right2";
    EXPECT_EQ( 1, knob("views")->getValueAtTime(10., 1) ) << "Left, moved";
    setViews({ "Left", "Right" });
    EXPECT_EQ( 1, getView("view") );
    EXPECT_EQ( 0, knob("views")->getValue(0) );
    EXPECT_EQ( 1, knob("views")->getValueAtTime(1., 1) );
    EXPECT_EQ( 0, knob("views")->getValueAtTime(10., 1) );
}

// The keyframes of the "view" menu of a OneView node follow their views, by name, as those of an OpenFX view param do
// (KeyframesFollowTheirViews), the undo of a removal gives a keyframe its view again, and a change of the views adds
// no keyframe at the current time (keyframes at 2 and 10, the current time is 1).
TEST_F(OfxViewParamsTest, OneViewKeyframesFollowTheirViews)
{
    CreateNodeArgs args( PLUGINID_NATRON_ONEVIEW, _app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    const NodePtr oneView = _app->createNode(args);
    ASSERT_TRUE( bool(oneView) );
    const KnobChoicePtr view = std::dynamic_pointer_cast<KnobChoice>( oneView->getKnobByName("view") );
    ASSERT_TRUE( bool(view) );
    setViews({ "Left", "Right" });
    view->setValueAtTime(2., 1, ViewSpec::all(), 0); // Right
    view->setValueAtTime(10., 0, ViewSpec::all(), 0); // Left
    setViews({ "Right", "Left" });
    EXPECT_EQ( 0, view->getValueAtTime(2., 0) );
    EXPECT_EQ( 1, view->getValueAtTime(10., 0) );
    setViews({ "Left", "Center", "Right" });
    EXPECT_EQ( 2, view->getValueAtTime(2., 0) );
    EXPECT_EQ( 0, view->getValueAtTime(10., 0) );
    setViews({ "Left", "Center" }); // Right removed: the main view
    EXPECT_EQ( 0, view->getValueAtTime(2., 0) );
    EXPECT_EQ( 0, view->getValueAtTime(10., 0) );
    setViews({ "Left", "Center", "Right" }); // undone
    EXPECT_EQ( 2, view->getValueAtTime(2., 0) );
    EXPECT_EQ( 0, view->getValueAtTime(10., 0) );
    setViews({ "Left", "Right" });
    EXPECT_EQ( 1, view->getValueAtTime(2., 0) );
    EXPECT_EQ( 0, view->getValueAtTime(10., 0) );
    EXPECT_EQ( 2, view->getKeyFramesCount(ViewIdx(0), 0) ) << "no keyframe added or removed";
    oneView->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// The project saves the view indices as the value of a choice param, and loads them back, every dimension of the
// view pair and its keyframes included.
TEST_F(OfxViewParamsTest, ProjectRoundTrip)
{
    SKIP_IF_NO_PLUGIN();
    knob("view")->setValue(1);
    knob("views")->setValue(1, ViewSpec::all(), 0);
    knob("views")->setValue(0, ViewSpec::all(), 1);
    knob("view1")->setValueAtTime(5., 1, ViewSpec::all(), 0);
    knob("view1")->setValueAtTime(15., 0, ViewSpec::all(), 0);

    saveAndLoad();
    EXPECT_EQ( 2, _app->getProject()->getProjectViewsCount() );
    EXPECT_EQ( 1, getView("view") );
    EXPECT_EQ( std::string("Right"), knob("view")->getActiveEntry().id );
    EXPECT_EQ( (std::vector<int>{ 1, 0 }), getViews() );
    EXPECT_EQ( 1, getView("view2") ); // the default
    int v = -1;
    EXPECT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValueAtTime(param("view1"), 5., &v) );
    EXPECT_EQ( 1, v );
    EXPECT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValueAtTime(param("view1"), 15., &v) );
    EXPECT_EQ( 0, v );
}

// The text of the knob name in a saved .ntp (from its name to the end of its element)
static QString
savedKnob(const QString& text,
          const char* name)
{
    const int begin = text.indexOf( QString::fromUtf8("<Name>%1</Name>").arg( QString::fromUtf8(name) ) );
    if (begin < 0) {
        return QString();
    }
    const int end = text.indexOf(QString::fromUtf8("<UserKnob>"), begin);

    return text.mid(begin, end - begin);
}

// replaces before by after in text, once at least
static void
replaceIn(QString& text,
          const std::string& before,
          const std::string& after)
{
    const QString b = QString::fromUtf8( before.c_str() );

    ASSERT_TRUE( text.contains(b) ) << before;
    text.replace( b, QString::fromUtf8( after.c_str() ) );
}

// The keyframes of a view param are view indices, which the project restores as indices (KnobChoice::restoreIndices()):
// it saves no option ID for them (an empty KeyframeStrings), and they load back. (Before, it saved the view names of
// the keyframes, which nothing read.)
TEST_F(OfxViewParamsTest, KeyframesSaveNoViewNames)
{
    SKIP_IF_NO_PLUGIN();
    knob("view1")->setValueAtTime(5., 1, ViewSpec::all(), 0);
    knob("view1")->setValueAtTime(15., 0, ViewSpec::all(), 0);
    knob("views")->setValueAtTime(5., 1, ViewSpec::all(), 1);
    EXPECT_TRUE( knob("view1")->getKeyframeOptionIDs().empty() );
    EXPECT_TRUE( knob("views")->getKeyframeOptionIDs().empty() );
    saveAndLoad( [](QString& text) {
        const char* const names[] = { "view1", "views" };
        for (const auto& name : names) {
            const QString saved = savedKnob(text, name);
            EXPECT_TRUE( saved.contains( QRegularExpression( QString::fromUtf8("<KeyframeStrings>\\s*<count>0</count>") ) ) ) << saved.toStdString();
            EXPECT_FALSE( saved.contains( QString::fromUtf8("<second>Right</second>") ) ) << saved.toStdString();
        }
    } );
    int v = -1;
    EXPECT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValueAtTime(param("view1"), 5., &v) );
    EXPECT_EQ( 1, v );
    EXPECT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValueAtTime(param("view1"), 15., &v) );
    EXPECT_EQ( 0, v );
    EXPECT_EQ( 1, knob("views")->getValueAtTime(5., 1) );
}

// The project saves the name and the index of the view of each dimension, as a choice saves its option: the view
// chooser as ChoiceLabel, the second menu of the view pair as DimensionChoiceLabels.
TEST_F(OfxViewParamsTest, ProjectSavesViewNames)
{
    SKIP_IF_NO_PLUGIN();
    chooseCenter();
    saveAndLoad( [](QString& text) {
        const QString view = savedKnob(text, "view");
        EXPECT_TRUE( view.contains( QString::fromUtf8("<Value>2</Value>") ) ) << view.toStdString();
        EXPECT_TRUE( view.contains( QString::fromUtf8("<ChoiceLabel>Center</ChoiceLabel>") ) ) << view.toStdString();
        EXPECT_FALSE( view.contains( QString::fromUtf8("DimensionChoiceLabels") ) ) << view.toStdString();
        const QString views = savedKnob(text, "views");
        EXPECT_TRUE( views.contains( QString::fromUtf8("<Value>1</Value>") ) ) << views.toStdString();
        EXPECT_TRUE( views.contains( QString::fromUtf8("<Value>2</Value>") ) ) << views.toStdString();
        EXPECT_TRUE( views.contains( QString::fromUtf8("<ChoiceLabel>Right</ChoiceLabel>") ) ) << views.toStdString();
        EXPECT_TRUE( views.contains( QRegularExpression( QString::fromUtf8("<DimensionChoiceLabels[^>]*>\\s*<count>1</count>\\s*<item_version>0</item_version>\\s*<item>Center</item>\\s*</DimensionChoiceLabels>") ) ) ) << views.toStdString();
    } );
    EXPECT_EQ( 2, getView("view") );
    EXPECT_EQ( (std::vector<int>{ 1, 2 }), getViews() );

    // the binary format too (the archive stays in step after the names of the view pair)
    knob("view1")->setValue(1);
    saveAndLoad(std::function<void(QString&)>(), eProjectFileFormatBinary);
    EXPECT_EQ( eProjectFileFormatBinary, _app->getProject()->getFileFormat() );
    EXPECT_EQ( 2, getView("view") );
    EXPECT_EQ( 1, getView("view1") );
    EXPECT_EQ( (std::vector<int>{ 1, 2 }), getViews() );
}

// A loaded project finds each view by its saved name, as a choice finds its option (KnobChoice::choiceMatch()):
// when the views of the file are in another order, each dimension gets the new index of its view.
TEST_F(OfxViewParamsTest, LoadFindsTheViewsByName)
{
    SKIP_IF_NO_PLUGIN();
    chooseCenter();
    saveAndLoad( [this](QString& text) {
        replaceIn( text, encodedViews({ "Left", "Right", "Center" }, true), encodedViews({ "Center", "Left", "Right" }, true) );
    } );
    ASSERT_EQ( 3, _app->getProject()->getProjectViewsCount() );
    EXPECT_EQ( 0, getView("view") );
    EXPECT_EQ( std::string("Center"), knob("view")->getActiveEntry().id );
    EXPECT_EQ( (std::vector<int>{ 2, 0 }), getViews() );
    // a param on its default is not saved, as a choice on its default: it keeps the default index (as the reference
    // host's SideBySide does)
    EXPECT_EQ( 0, getView("view1") );
    EXPECT_EQ( 1, getView("view2") );
}

// A view that the file's views don't have any more, or an unknown name: the dimension keeps its saved index, as a
// choice whose saved option is gone keeps its saved index; an index that is not a view is read as the main view.
// The name is matched as an option is, case included only if nothing else matches.
TEST_F(OfxViewParamsTest, LoadKeepsTheIndexOfAMissingView)
{
    SKIP_IF_NO_PLUGIN();
    chooseCenter();
    saveAndLoad( [this](QString& text) {
        // Center removed
        replaceIn( text, encodedViews({ "Left", "Right", "Center" }, true), encodedViews({ "Left", "Right" }, true) );
    } );
    ASSERT_EQ( 2, _app->getProject()->getProjectViewsCount() );
    EXPECT_EQ( 2, knob("view")->getValue() );
    EXPECT_EQ( 0, getView("view") );
    EXPECT_EQ( 1, knob("views")->getValue(0) );
    EXPECT_EQ( 2, knob("views")->getValue(1) );
    EXPECT_EQ( (std::vector<int>{ 1, 0 }), getViews() );
    // the saved index is a view again when the project has it
    setViews({ "Left", "Right", "Center" });
    EXPECT_EQ( 2, getView("view") );

    // unknown names; a name in another case
    chooseCenter();
    saveAndLoad( [](QString& text) {
        replaceIn( text, "<ChoiceLabel>Center</ChoiceLabel>", "<ChoiceLabel>NoSuchView</ChoiceLabel>" );
        replaceIn( text, "<item>Center</item>", "<item>NoSuchView</item>" );
        replaceIn( text, "<ChoiceLabel>Right</ChoiceLabel>", "<ChoiceLabel>left</ChoiceLabel>" );
    } );
    EXPECT_EQ( 2, getView("view") );
    EXPECT_EQ( (std::vector<int>{ 0, 2 }), getViews() );

    // an index that is not a view is saved without a name, and kept
    knob("view")->setValue(5);
    saveAndLoad( [](QString& text) {
        EXPECT_TRUE( savedKnob(text, "view").contains( QString::fromUtf8("<ChoiceLabel></ChoiceLabel>") ) );
    } );
    EXPECT_EQ( 5, knob("view")->getValue() );
    EXPECT_EQ( 0, getView("view") );
}

// A node pasted into a project whose views are in another order gets the views of the copied node by name.
TEST_F(OfxViewParamsTest, PasteFindsTheViewsByName)
{
    SKIP_IF_NO_PLUGIN();
    chooseCenter();
    NodeSerializationPtr serialization = std::make_shared<NodeSerialization>(_node);
    _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    _node.reset();
    setViews({ "Right", "Center", "Left" });
    CreateNodeArgs args( serialization->getPluginID(), _app->getProject() );
    args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, serialization);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
    _node = _app->createNode(args);
    ASSERT_TRUE( bool(_node) );
    EXPECT_EQ( 1, getView("view") );
    EXPECT_EQ( (std::vector<int>{ 0, 1 }), getViews() );
}

// A project saved with the indices only (before the view names were saved, as Natron 2.5's choice params, whose
// option strings were not always view names): the indices are kept, whatever the saved option strings.
// Tests/data/ViewParams-2.5.ntp with its views L, R swapped: "view" saved as 1 ("R") stays 1, now "L".
TEST_F(OfxViewParamsTest, LoadIndicesOnlyKeepsTheIndices)
{
    SKIP_IF_NO_PLUGIN();
    _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    _node.reset();
    QFile in( QString::fromUtf8(NATRON_TESTS_DATA_DIR "/ViewParams-2.5.ntp") );
    ASSERT_TRUE( in.open(QIODevice::ReadOnly) );
    QString text = QString::fromUtf8( in.readAll() );
    in.close();
    replaceIn( text, encodedViews({ "L", "R" }, true), encodedViews({ "R", "L" }, true) );
    const QString dir = _tmpDir.path() + QLatin1Char('/');
    QFile out( dir + QString::fromUtf8("ViewParamsSwapped.ntp") );
    ASSERT_TRUE( out.open(QIODevice::WriteOnly) );
    out.write( text.toUtf8() );
    out.close();
    _projectLoaded = true;
    ASSERT_TRUE( _app->getProject()->loadProject( dir, QString::fromUtf8("ViewParamsSwapped.ntp") ) );
    _node = _app->getProject()->getNodeByName("ViewParams1");
    ASSERT_TRUE( bool(_node) );
    EXPECT_EQ( 1, getView("view") );
    EXPECT_EQ( std::string("L"), knob("view")->getActiveEntry().id );
    EXPECT_EQ( 1, getView("view1") );
    EXPECT_EQ( 0, getView("view2") );
}

// A project saved by Natron 2.5.0, when the plug-ins had choice params of the same names instead (openfx-misc's
// OneView 2.0, "view", and SideBySide 1.0, "view1" and "view2"): the saved option index is the view index, whatever
// the label of the saved option. Tests/data/ViewParams-2.5.ntp is written by hand in the format of Natron 2.5.0
// (Tests/data/ProjectFileFormat-2.5.ntp), with the test plug-in for the node and views named L and R: SideBySide's
// options were always Left and Right, OneView's the views of the project.
TEST_F(OfxViewParamsTest, LoadNatron25ChoiceParams)
{
    SKIP_IF_NO_PLUGIN();
    _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    _node.reset();
    const QString dir = _tmpDir.path() + QLatin1Char('/');
    ASSERT_TRUE( QFile::copy( QString::fromUtf8(NATRON_TESTS_DATA_DIR "/ViewParams-2.5.ntp"), dir + QString::fromUtf8("ViewParams-2.5.ntp") ) );
    _projectLoaded = true;
    ASSERT_TRUE( _app->getProject()->loadProject( dir, QString::fromUtf8("ViewParams-2.5.ntp") ) );
    _node = _app->getProject()->getNodeByName("ViewParams1");
    ASSERT_TRUE( bool(_node) );
    ASSERT_EQ( 2, _app->getProject()->getProjectViewsCount() );
    EXPECT_EQ( 1, getView("view") ); // R
    EXPECT_EQ( std::string("R"), knob("view")->getActiveEntry().id );
    EXPECT_EQ( 1, getView("view1") ); // "Right", the second view
    EXPECT_EQ( 0, getView("view2") ); // "Left", the first view
    EXPECT_EQ( std::string("L"), knob("view2")->getActiveEntry().id );
    // not in the project: the default
    EXPECT_EQ( (std::vector<int>{ 0, 1 }), getViews() );
}

// Python: a view param is a ChoiceParam whose functions take the dimension, as those of an IntParam (the second
// menu of a view pair is dimension 1), and set(label) chooses a view by its name.
TEST_F(OfxViewParamsTest, Python)
{
    SKIP_IF_NO_PLUGIN();
    const std::string script =
        "n = " + _app->getAppIDString() + ".getNode('" + _node->getScriptName_mt_safe() + "')\n"
        "views = n.getParam('views')\n"
        "assert views.getNumDimensions() == 2, views.getNumDimensions()\n"
        "assert (views.getValue(0), views.getValue(1)) == (0, 1)\n"
        "assert (views.getDefaultValue(0), views.getDefaultValue(1)) == (0, 1)\n"
        "views.setValue(0, 1)\n"
        "views.setValueAtTime(1, 5, 0)\n"
        "assert (views.getValueAtTime(5, 0), views.getValueAtTime(5, 1)) == (1, 0)\n"
        "view = n.getParam('view')\n"
        "assert view.getOptions() == ['Left', 'Right'], view.getOptions()\n"
        "view.set('Right')\n"
        "assert view.getValue() == 1, view.getValue()\n"
        "views.set('Right', 1)\n"
        "assert views.getValue(1) == 1, views.getValue(1)\n"
        "views.set('Left', 1)\n"
        "del n, views, view\n";
    std::string error, output;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output) ) << error << output;
    EXPECT_EQ( (std::vector<int>{ 1, 0 }), getViews() ); // (a single keyframe: the same value at every time)
    EXPECT_EQ( 1, getView("view") );
    int v1 = -1, v2 = -1;
    EXPECT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValueAtTime(param("views"), 5., &v1, &v2) );
    EXPECT_EQ( 1, v1 );
    EXPECT_EQ( 0, v2 );
}

// A Python project writes the view names and indices, in every dimension of a view pair, and loads them back, by
// name when the views of the file are in another order.
TEST_F(OfxViewParamsTest, PythonProjectFindsTheViewsByName)
{
    SKIP_IF_NO_PLUGIN();
    chooseCenter();
    saveAndLoad( [this](QString& text) {
        EXPECT_TRUE( text.contains( QString::fromUtf8("param.set(\"Center\")") ) ) << text.toStdString();
        EXPECT_TRUE( text.contains( QString::fromUtf8("param.set(\"Center\", 1)") ) ) << text.toStdString();
        replaceIn( text, encodedViews({ "Left", "Right", "Center" }, false), encodedViews({ "Center", "Left", "Right" }, false) );
    }, eProjectFileFormatPython );
    ASSERT_EQ( 3, _app->getProject()->getProjectViewsCount() );
    EXPECT_EQ( 0, getView("view") );
    EXPECT_EQ( (std::vector<int>{ 2, 0 }), getViews() );
}

// A Python project writes the view indices, in every dimension of a view pair, and loads them back.
TEST_F(OfxViewParamsTest, PythonProjectRoundTrip)
{
    SKIP_IF_NO_PLUGIN();
    knob("view")->setValue(1);
    knob("views")->setValue(1, ViewSpec::all(), 0);
    knob("views")->setValue(0, ViewSpec::all(), 1);
    knob("view2")->setValueAtTime(5., 0, ViewSpec::all(), 0);
    knob("view2")->setValueAtTime(15., 1, ViewSpec::all(), 0);
    const std::string name = _node->getScriptName_mt_safe();
    _node.reset();

    const QString dir = _tmpDir.path() + QLatin1Char('/');
    QString savedPath;
    ASSERT_TRUE( _app->getProject()->saveProject( dir, QString::fromUtf8("ViewParams.py"), &savedPath, eProjectFileFormatPython ) );
    _projectLoaded = true;
    ASSERT_TRUE( _app->getProject()->loadProject( dir, QString::fromUtf8("ViewParams.py") ) );
    _node = _app->getProject()->getNodeByName(name);
    ASSERT_TRUE( bool(_node) );
    EXPECT_EQ( 2, _app->getProject()->getProjectViewsCount() );
    EXPECT_EQ( 1, getView("view") );
    EXPECT_EQ( (std::vector<int>{ 1, 0 }), getViews() );
    int v = -1;
    EXPECT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValueAtTime(param("view2"), 5., &v) );
    EXPECT_EQ( 0, v );
    EXPECT_EQ( kOfxStatOK, NatronTestPlugin::parameterSuite()->paramGetValueAtTime(param("view2"), 15., &v) );
    EXPECT_EQ( 1, v );
}

// A project saved with an Int param of the same name (the fallback of a plug-in on hosts without view params,
// openfx-misc's): its value is the view index. Tests/data/ViewParams-2.5.ntp with the three params saved as Int
// params instead of choices.
TEST_F(OfxViewParamsTest, LoadIntFallback)
{
    SKIP_IF_NO_PLUGIN();
    _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    _node.reset();
    QFile in( QString::fromUtf8(NATRON_TESTS_DATA_DIR "/ViewParams-2.5.ntp") );
    ASSERT_TRUE( in.open(QIODevice::ReadOnly) );
    QString text = QString::fromUtf8( in.readAll() );
    in.close();
    text.replace( QString::fromUtf8("<Type>Choice</Type>"), QString::fromUtf8("<Type>Int</Type>") );
    // an Int param has no option string
    text.remove( QRegularExpression( QString::fromUtf8("\\s*<ChoiceLabel>[^<]*</ChoiceLabel>") ) );
    ASSERT_FALSE( text.contains( QString::fromUtf8("Choice") ) );
    // and the Int 2D fallback of the view pair: (1, 0)
    const QString value = QString::fromUtf8(
        "\t\t\t\t<item>\n"
        "\t\t\t\t\t<Enabled>1</Enabled>\n"
        "\t\t\t\t\t<HasAnimation>0</HasAnimation>\n"
        "\t\t\t\t\t<Value>%1</Value>\n"
        "\t\t\t\t\t<Default>%2</Default>\n"
        "\t\t\t\t\t<HasMaster>0</HasMaster>\n"
        "\t\t\t\t\t<Expression></Expression>\n"
        "\t\t\t\t\t<ExprHasRet>0</ExprHasRet>\n"
        "\t\t\t\t</item>\n");
    const QString views = QString::fromUtf8(
        "\t\t\t<item>\n"
        "\t\t\t\t<Name>views</Name>\n"
        "\t\t\t\t<Type>Int</Type>\n"
        "\t\t\t\t<Dimension>2</Dimension>\n"
        "\t\t\t\t<Secret>0</Secret>\n"
        "\t\t\t\t<MasterIsAlias>0</MasterIsAlias>\n") + value.arg(1).arg(0) + value.arg(0).arg(1) + QString::fromUtf8(
        "\t\t\t\t<UserKnob>0</UserKnob>\n"
        "\t\t\t</item>\n");
    const QString inputs = QString::fromUtf8("\t\t\t<Inputs_map class_id");
    ASSERT_TRUE( text.contains(inputs) );
    text.replace( inputs, views + inputs );
    ASSERT_TRUE( text.contains( QString::fromUtf8("<KnobsCount>3</KnobsCount>") ) );
    text.replace( QString::fromUtf8("<KnobsCount>3</KnobsCount>"), QString::fromUtf8("<KnobsCount>4</KnobsCount>") );
    const QString dir = _tmpDir.path() + QLatin1Char('/');
    QFile out( dir + QString::fromUtf8("ViewParamsInt.ntp") );
    ASSERT_TRUE( out.open(QIODevice::WriteOnly) );
    out.write( text.toUtf8() );
    out.close();
    _projectLoaded = true;
    ASSERT_TRUE( _app->getProject()->loadProject( dir, QString::fromUtf8("ViewParamsInt.ntp") ) );
    _node = _app->getProject()->getNodeByName("ViewParams1");
    ASSERT_TRUE( bool(_node) );
    EXPECT_EQ( 1, getView("view") );
    EXPECT_EQ( std::string("R"), knob("view")->getActiveEntry().id );
    EXPECT_EQ( 1, getView("view1") );
    EXPECT_EQ( 0, getView("view2") );
    EXPECT_EQ( std::string("L"), knob("view2")->getActiveEntry().id );
    EXPECT_EQ( (std::vector<int>{ 1, 0 }), getViews() );
}

// A view pair picked or exported to a group (KnobI::createDuplicateOnHolder() with an alias) gets a param of two
// dimensions, one menu each, that holds the values: the views of the project change its values; a Python project
// saves and loads it.
TEST_F(OfxViewParamsTest, AliasOnGroup)
{
    SKIP_IF_NO_PLUGIN();
    _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    _node.reset();
    CreateNodeArgs groupArgs( PLUGINID_NATRON_GROUP, _app->getProject() );
    groupArgs.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    NodePtr group = _app->createNode(groupArgs);
    ASSERT_TRUE( bool(group) );
    NodeCollectionPtr collection = std::dynamic_pointer_cast<NodeCollection>( group->getEffectInstance() );
    ASSERT_TRUE( bool(collection) );
    CreateNodeArgs args( kNatronTestPluginViewParams, collection );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    _node = _app->createNode(args);
    ASSERT_TRUE( bool(_node) );

    KnobChoicePtr copy = std::dynamic_pointer_cast<KnobChoice>(
        knob("views")->createDuplicateOnHolder(group->getEffectInstance().get(), KnobPagePtr(), KnobGroupPtr(), -1,
                                               true /*makeAlias*/, "groupViews", "Views", std::string(),
                                               true /*refreshParams*/, true /*isUserKnob*/) );
    ASSERT_TRUE( bool(copy) );
    EXPECT_EQ( 2, copy->getDimension() );
    EXPECT_EQ( std::static_pointer_cast<KnobI>(copy), knob("views")->getAliasMaster() );
    EXPECT_EQ( 2, copy->getNumEntries() );
    copy->setValue(1, ViewSpec::all(), 0);
    copy->setValue(1, ViewSpec::all(), 1);
    EXPECT_EQ( (std::vector<int>{ 1, 1 }), getViews() );

    // a view added before Right: the group's param keeps Right
    setViews({ "Left", "Center", "Right" });
    EXPECT_EQ( 3, copy->getNumEntries() );
    EXPECT_EQ( (std::vector<int>{ 2, 2 }), getViews() );
    EXPECT_EQ( 2, copy->getValue(1) );
    copy->setValue(1, ViewSpec::all(), 1); // (Right, Center)

    // a Python project (as a PyPlug export) creates the group's param with two dimensions, and the alias again
    const std::string groupName = group->getScriptName_mt_safe();
    const std::string nodeName = _node->getScriptName_mt_safe();
    copy.reset();
    _node.reset();
    collection.reset();
    group.reset();
    const QString dir = _tmpDir.path() + QLatin1Char('/');
    QString savedPath;
    ASSERT_TRUE( _app->getProject()->saveProject( dir, QString::fromUtf8("ViewParamsGroup.py"), &savedPath, eProjectFileFormatPython ) );
    _projectLoaded = true;
    ASSERT_TRUE( _app->getProject()->loadProject( dir, QString::fromUtf8("ViewParamsGroup.py") ) );
    group = _app->getProject()->getNodeByName(groupName);
    ASSERT_TRUE( bool(group) );
    collection = std::dynamic_pointer_cast<NodeCollection>( group->getEffectInstance() );
    ASSERT_TRUE( bool(collection) );
    NodePtr inner = collection->getNodeByName(nodeName);
    ASSERT_TRUE( bool(inner) );
    copy = std::dynamic_pointer_cast<KnobChoice>( group->getKnobByName("groupViews") );
    ASSERT_TRUE( bool(copy) );
    EXPECT_EQ( 2, copy->getDimension() );
    EXPECT_EQ( 2, copy->getValue(0) );
    EXPECT_EQ( 1, copy->getValue(1) );
    _node = inner;
    EXPECT_EQ( std::static_pointer_cast<KnobI>(copy), knob("views")->getAliasMaster() );
    EXPECT_EQ( (std::vector<int>{ 2, 1 }), getViews() );
    // the group's param holds view indices again (the mode is not saved with user knobs): its menus follow a rename
    EXPECT_EQ( KnobChoice::eOptionRestorationIndex, copy->getOptionRestoration() );
    setViews({ "Left", "Center", "Renamed" });
    EXPECT_EQ( std::string("Renamed"), copy->getActiveEntry().id );
    EXPECT_TRUE( copy->isActiveEntryPresentInEntries() );
    EXPECT_EQ( (std::vector<int>{ 2, 1 }), getViews() );

    // the same after a .ntp reload; then a view removed: Renamed moves, the removed Center is the main view
    copy.reset();
    _node.reset();
    collection.reset();
    group.reset();
    inner.reset();
    ASSERT_TRUE( _app->getProject()->saveProject( dir, QString::fromUtf8("ViewParamsGroup.ntp"), &savedPath ) );
    ASSERT_TRUE( _app->getProject()->loadProject( dir, QString::fromUtf8("ViewParamsGroup.ntp") ) );
    group = _app->getProject()->getNodeByName(groupName);
    ASSERT_TRUE( bool(group) );
    collection = std::dynamic_pointer_cast<NodeCollection>( group->getEffectInstance() );
    ASSERT_TRUE( bool(collection) );
    _node = collection->getNodeByName(nodeName);
    ASSERT_TRUE( bool(_node) );
    copy = std::dynamic_pointer_cast<KnobChoice>( group->getKnobByName("groupViews") );
    ASSERT_TRUE( bool(copy) );
    EXPECT_EQ( KnobChoice::eOptionRestorationIndex, copy->getOptionRestoration() );
    EXPECT_EQ( std::static_pointer_cast<KnobI>(copy), knob("views")->getAliasMaster() );
    EXPECT_EQ( (std::vector<int>{ 2, 1 }), getViews() );
    setViews({ "Left", "Renamed" });
    EXPECT_EQ( (std::vector<int>{ 1, 0 }), getViews() );
    EXPECT_EQ( 1, copy->getValue(0) );
    EXPECT_EQ( 0, copy->getValue(1) );
    EXPECT_EQ( std::string("Renamed"), copy->getActiveEntry().id );
    _node.reset(); // destroyed with the project
}

// The group's param that holds the values of an exposed view pair or view chooser finds its views by name too, in
// a .ntp and in a Python project (as a PyPlug): it is loaded with the options saved with it, the views of the file,
// and gets the views of the same names among the project's views when the alias is made again
// (KnobChoice::onKnobAboutToAlias()).
TEST_F(OfxViewParamsTest, AliasOnGroupFindsTheViewsByName)
{
    SKIP_IF_NO_PLUGIN();
    _node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    _node.reset();
    setViews({ "Left", "Right", "Center" });
    CreateNodeArgs groupArgs( PLUGINID_NATRON_GROUP, _app->getProject() );
    groupArgs.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    NodePtr group = _app->createNode(groupArgs);
    ASSERT_TRUE( bool(group) );
    NodeCollectionPtr collection = std::dynamic_pointer_cast<NodeCollection>( group->getEffectInstance() );
    ASSERT_TRUE( bool(collection) );
    CreateNodeArgs args( kNatronTestPluginViewParams, collection );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    _node = _app->createNode(args);
    ASSERT_TRUE( bool(_node) );
    KnobIPtr pair = knob("views")->createDuplicateOnHolder(group->getEffectInstance().get(), KnobPagePtr(), KnobGroupPtr(), -1,
                                                          true /*makeAlias*/, "groupViews", "Views", std::string(),
                                                          true /*refreshParams*/, true /*isUserKnob*/);
    KnobIPtr chooser = knob("view")->createDuplicateOnHolder(group->getEffectInstance().get(), KnobPagePtr(), KnobGroupPtr(), -1,
                                                            true /*makeAlias*/, "groupView", "View", std::string(),
                                                            true /*refreshParams*/, true /*isUserKnob*/);
    ASSERT_TRUE( pair && chooser );
    std::dynamic_pointer_cast<KnobChoice>(pair)->setValue(2, ViewSpec::all(), 0); // (Center, Right)
    std::dynamic_pointer_cast<KnobChoice>(pair)->setValue(1, ViewSpec::all(), 1);
    std::dynamic_pointer_cast<KnobChoice>(chooser)->setValue(2); // Center
    EXPECT_EQ( (std::vector<int>{ 2, 1 }), getViews() );
    EXPECT_EQ( 2, getView("view") );
    const std::string groupName = group->getScriptName_mt_safe();
    const std::string nodeName = _node->getScriptName_mt_safe();
    pair.reset();
    chooser.reset();
    _node.reset();
    collection.reset();
    group.reset();

    const QString dir = _tmpDir.path() + QLatin1Char('/');
    const ProjectFileFormatEnum formats[] = { eProjectFileFormatText, eProjectFileFormatPython };
    for (ProjectFileFormatEnum format : formats) {
        const bool python = (format == eProjectFileFormatPython);
        const QString file = QString::fromUtf8(python ? "ViewParamsGroupByName.py" : "ViewParamsGroupByName.ntp");
        SCOPED_TRACE( file.toStdString() );
        setViews({ "Left", "Right", "Center" });
        QString savedPath;
        ASSERT_TRUE( _app->getProject()->saveProject(dir, file, &savedPath, format) );
        _projectLoaded = true;
        // the views of the file reordered
        QFile f(dir + file);
        ASSERT_TRUE( f.open(QIODevice::ReadOnly) );
        QString text = QString::fromUtf8( f.readAll() );
        f.close();
        replaceIn( text, encodedViews({ "Left", "Right", "Center" }, !python), encodedViews({ "Center", "Left", "Right" }, !python) );
        ASSERT_TRUE( f.open(QIODevice::WriteOnly | QIODevice::Truncate) );
        f.write( text.toUtf8() );
        f.close();
        ASSERT_TRUE( _app->getProject()->loadProject(dir, file) );
        _viewsList = std::dynamic_pointer_cast<KnobPath>( _app->getProject()->getKnobByName("viewsList") );
        ASSERT_EQ( 3, _app->getProject()->getProjectViewsCount() );
        group = _app->getProject()->getNodeByName(groupName);
        ASSERT_TRUE( bool(group) );
        collection = std::dynamic_pointer_cast<NodeCollection>( group->getEffectInstance() );
        ASSERT_TRUE( bool(collection) );
        _node = collection->getNodeByName(nodeName);
        ASSERT_TRUE( bool(_node) );
        KnobChoicePtr groupViews = std::dynamic_pointer_cast<KnobChoice>( group->getKnobByName("groupViews") );
        KnobChoicePtr groupView = std::dynamic_pointer_cast<KnobChoice>( group->getKnobByName("groupView") );
        ASSERT_TRUE( groupViews && groupView );
        EXPECT_EQ( std::static_pointer_cast<KnobI>(groupViews), knob("views")->getAliasMaster() );
        // Center is now 0, Right 2
        EXPECT_EQ( 0, groupViews->getValue(0) );
        EXPECT_EQ( 2, groupViews->getValue(1) );
        EXPECT_EQ( 0, groupView->getValue() );
        EXPECT_EQ( std::string("Center"), groupView->getActiveEntry().id );
        EXPECT_EQ( (std::vector<int>{ 0, 2 }), getViews() );
        EXPECT_EQ( 0, getView("view") );
        // back to the order of the next save
        setViews({ "Left", "Right", "Center" });
        EXPECT_EQ( (std::vector<int>{ 2, 1 }), getViews() );
        groupViews.reset();
        groupView.reset();
        _node.reset();
        collection.reset();
        group.reset();
    }
}

// The same, as a link (no alias): the view pair gets an expression per dimension, which reads the dimension of the
// group's param.
TEST_F(OfxViewParamsTest, LinkOnGroup)
{
    SKIP_IF_NO_PLUGIN();
    CreateNodeArgs groupArgs( PLUGINID_NATRON_GROUP, _app->getProject() );
    groupArgs.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    NodePtr group = _app->createNode(groupArgs);
    ASSERT_TRUE( bool(group) );
    KnobChoicePtr copy = std::dynamic_pointer_cast<KnobChoice>(
        knob("views")->createDuplicateOnHolder(group->getEffectInstance().get(), KnobPagePtr(), KnobGroupPtr(), -1,
                                               false /*makeAlias*/, "linkedViews", "Views", std::string(),
                                               true /*refreshParams*/, true /*isUserKnob*/) );
    ASSERT_TRUE( bool(copy) );
    EXPECT_EQ( 2, copy->getDimension() );
    EXPECT_EQ( 2, copy->getNumEntries() );
    copy->setValue(1, ViewSpec::all(), 0);
    copy->setValue(0, ViewSpec::all(), 1);
    EXPECT_EQ( (std::vector<int>{ 1, 0 }), getViews() );
    // a default that is not a view of the project
    copy->setDefaultValueWithoutApplying(5, 1);

    // a Python project (as a PyPlug export) writes the defaults and the values of both menus, by index
    const std::string groupName = group->getScriptName_mt_safe();
    const std::string nodeName = _node->getScriptName_mt_safe();
    copy.reset();
    group.reset();
    _node.reset();
    const QString dir = _tmpDir.path() + QLatin1Char('/');
    QString savedPath;
    ASSERT_TRUE( _app->getProject()->saveProject( dir, QString::fromUtf8("ViewParamsLink.py"), &savedPath, eProjectFileFormatPython ) );
    _projectLoaded = true;
    ASSERT_TRUE( _app->getProject()->loadProject( dir, QString::fromUtf8("ViewParamsLink.py") ) );
    group = _app->getProject()->getNodeByName(groupName);
    ASSERT_TRUE( bool(group) );
    _node = _app->getProject()->getNodeByName(nodeName);
    ASSERT_TRUE( bool(_node) );
    copy = std::dynamic_pointer_cast<KnobChoice>( group->getKnobByName("linkedViews") );
    ASSERT_TRUE( bool(copy) );
    EXPECT_EQ( 2, copy->getDimension() );
    EXPECT_EQ( 0, copy->getDefaultValue(0) );
    EXPECT_EQ( 5, copy->getDefaultValue(1) );
    EXPECT_EQ( 1, copy->getValue(0) );
    EXPECT_EQ( 0, copy->getValue(1) );
    EXPECT_EQ( (std::vector<int>{ 1, 0 }), getViews() );
    copy.reset();
}
