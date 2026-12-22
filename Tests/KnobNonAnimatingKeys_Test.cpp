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

// Regression tests for #2341: a parameter that doesn't animate (kOfxParamPropAnimates 0, or a user parameter with
// animation disabled) got keyframes from paramSetValueAtTime, from Python's setValueAtTime() and set(value, frame),
// from a copy of an animated param (paramCopy, Param.copy()), from a project saved when it had keyframes, and kept them
// when the animation of a user parameter was turned off. It then followed them, and the user could not delete them (no
// animation menu, not in the curve editor). It now has one value at all times: setValueAtTime sets it, and the other
// paths drop the keyframes and keep the value of the first one, as openfx-io's plug-ins do when they find saved
// keyframes (https://github.com/NatronGitHub/openfx-io/issues/544), in both project formats. The parameters are
// "doubleStatic", "double2DStatic" and "stringStatic" (kOfxParamPropAnimates 0), and "boolFrom" and "choiceFrom" (which
// don't animate by the OpenFX default for these types) of the test plug-in net.natron.test.Params (Tests/OfxTestPlugin).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>

#include <gtest/gtest.h>

#include <ofxCore.h>
#include <ofxParam.h>
#include <ofxhImageEffect.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CLArgs.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/RotoLayer.h"
#include "Engine/Curve.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/Plugin.h"
#include "Engine/Bezier.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoDrawableItem.h"
#include "Engine/Project.h"
#include "Engine/Settings.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace
{
// The number of keyframes of each dimension of knob, as a string ("0 0" for a 2D knob without keyframes)
std::string
keyCounts(const KnobIPtr& knob)
{
    std::string ret;

    for (int i = 0; i < knob->getDimension(); ++i) {
        if (i > 0) {
            ret += ' ';
        }

        ret += std::to_string(knob->getKeyFramesCount(ViewIdx(0), i));
    }

    return ret;
}

// A PyPlug of the tests: label, version 1, its module (moduleName.py in dir, on the Python path) has createInstance()
// with the given body. Registered plug-ins can't be removed: the destructor deactivates it and forgets its module.
struct TestPyPlug
{
    Plugin* plugin = nullptr;
    std::string pathDir, moduleName;

    TestPyPlug() = default;
    TestPyPlug(const TestPyPlug&) = delete;
    TestPyPlug& operator=(const TestPyPlug&) = delete;

    // a destructor must not throw (C.36, C.37)
    ~TestPyPlug()
    {
        if (plugin) {
            plugin->setActivated(false);
        }
        if ( pathDir.empty() ) {
            return;
        }
        std::string err, output;
        if ( !NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\n"
                                                                              "sys.path.remove(r'" + pathDir + "')\n"
                                                                              "sys.modules.pop('" + moduleName + "', None)\n", &err, &output) ) {
            ADD_FAILURE() << err;
        }
    }
};

// Writes and registers the PyPlug pyPlugID; check HasFatalFailure() after it
void
registerTestPyPlug(const QTemporaryDir& tmpDir,
                   const char* pyPlugID,
                   const char* label,
                   const std::string& createInstanceBody,
                   TestPyPlug* pyPlug)
{
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString moduleName = QString::fromUtf8("NatronTest") + QString::fromUtf8(label);
    const std::string script = std::string("from NatronEngine import *\n"
                                           "def getPluginID():\n"
                                           "    return '") + pyPlugID + "'\n"
                               "def getLabel():\n"
                               "    return '" + label + "'\n"
                               "def getVersion():\n"
                               "    return 1\n"
                               "def createInstance(app, group):\n" + createInstanceBody;
    ASSERT_TRUE(NatronTest::writeFile(dir + moduleName + QString::fromUtf8(".py"), QByteArray(script.c_str())));
    const std::string pathDir = tmpDir.path().toStdString();
    std::string err, output;
    ASSERT_TRUE(NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\nsys.path.insert(0, r'" + pathDir + "')\n", &err, &output)) << err;
    pyPlug->pathDir = pathDir;
    pyPlug->moduleName = moduleName.toStdString();
    pyPlug->plugin = appPTR->registerPlugin(dir, QStringList() << QString::fromUtf8("Other") << QString::fromUtf8("Test"),
                                            QString::fromUtf8(pyPlugID), QString::fromUtf8(label), QString(), QStringList(),
                                            false, false, 0, false, 1, 0, false, true); // replaces that of a previous run
    ASSERT_TRUE(pyPlug->plugin);
    pyPlug->plugin->setPythonModule(dir + moduleName);
}
} // anonymous namespace

// paramSetValueAtTime on a param that doesn't animate sets its value and adds no keyframe. OFX 1.5.1 defines no error
// for it (ofxParam.h: kOfxStatOK or kOfxStatErrBadHandle), and kOfxParamPropAnimates "indicate[s] if a parameter is
// able to animate". The 2D param goes through the setters of several dimensions (Knob::setValuesAtTime()).
TEST(KnobNonAnimating, OfxSetValueAtTimeAddsNoKey)
{
    if (!NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams })) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginParams);
    ASSERT_TRUE(node);
    KnobIPtr knob = node->getKnobByName("doubleStatic");
    KnobIPtr knob2D = node->getKnobByName("double2DStatic");
    ASSERT_TRUE(knob && knob2D);
    ASSERT_FALSE(knob->isAnimationEnabled());
    ASSERT_FALSE(knob2D->isAnimationEnabled());
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    OfxParamHandle handle = (OfxParamHandle)NatronTestPlugin::ofxParam(node, "doubleStatic")->getHandle();
    OfxParamHandle handle2D = (OfxParamHandle)NatronTestPlugin::ofxParam(node, "double2DStatic")->getHandle();

    EXPECT_EQ(kOfxStatOK, suite->paramSetValueAtTime(handle, 10., 4.));
    EXPECT_EQ(kOfxStatOK, suite->paramSetValueAtTime(handle2D, 10., 1., 2.));
    unsigned int numKeys = 1;
    EXPECT_EQ(kOfxStatOK, suite->paramGetNumKeys(handle, &numKeys));
    EXPECT_EQ(0u, numKeys);
    EXPECT_EQ("0", keyCounts(knob));
    EXPECT_EQ("0 0", keyCounts(knob2D));
    double v = 0., x = 0., y = 0.;
    EXPECT_EQ(kOfxStatOK, suite->paramGetValue(handle, &v));
    EXPECT_EQ(4., v);
    EXPECT_EQ(kOfxStatOK, suite->paramGetValueAtTime(handle2D, 1., &x, &y));
    EXPECT_EQ(1., x);
    EXPECT_EQ(2., y);
}

// paramCopy from an animated param into a param that doesn't animate copies the value, not the keyframes: the value of
// the first keyframe, as a project load keeps. paramCopy "copies the value of paramFrom to paramTo, including any
// animation it may have" and returns kOfxStatOK or kOfxStatErrBadHandle only (ofxParam.h, OFX 1.5.1 and main).
TEST(KnobNonAnimating, OfxParamCopyAddsNoKey)
{
    if (!NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams })) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginParams);
    ASSERT_TRUE(node);
    KnobIPtr knob = node->getKnobByName("doubleStatic");
    ASSERT_TRUE(knob);
    const OfxParameterSuiteV1* suite = NatronTestPlugin::parameterSuite();
    OfxParamHandle handle = (OfxParamHandle)NatronTestPlugin::ofxParam(node, "doubleStatic")->getHandle();
    OfxParamHandle from = (OfxParamHandle)NatronTestPlugin::ofxParam(node, "doubleFrom")->getHandle();

    ASSERT_EQ(kOfxStatOK, suite->paramSetValueAtTime(from, 1., 1.));
    ASSERT_EQ(kOfxStatOK, suite->paramSetValueAtTime(from, 10., 7.));
    EXPECT_EQ(kOfxStatOK, suite->paramCopy(handle, from, 0., NULL));
    EXPECT_EQ("0", keyCounts(knob));
    double v = 0.;
    EXPECT_EQ(kOfxStatOK, suite->paramGetValueAtTime(handle, 10., &v));
    EXPECT_EQ(1., v);
}

// Python's setValueAtTime(value, time) and set(value, frame) on a param that doesn't animate set its value and add no
// keyframe.
TEST(KnobNonAnimating, PythonSetValueAtTimeAddsNoKey)
{
    if (!NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams })) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE(bool(app));
    const std::string a = app->getAppIDString();
    const std::string script =
        "n = " + a + ".createNode('" kNatronTestPluginParams "')\n"
        "try:\n"
        "    p = n.getParam('doubleStatic')\n"
        "    p2 = n.getParam('double2DStatic')\n"
        "    p.setValueAtTime(3., 10)\n"
        "    p2.set(5., 6., 20)\n"
        "    result = (p.getNumKeys(), p2.getNumKeys(0), p2.getNumKeys(1), p.getValue(), p2.getValue(0), p2.getValue(1))\n"
        "    del p, p2\n"
        "finally:\n"
        "    n.destroy()\n"
        "    del n\n"
        "assert result == (0, 0, 0, 3., 5., 6.), result\n"
        "del result\n";
    std::string error, output;
    EXPECT_TRUE(NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output)) << error << output;
}

// Python's Param.copy() of an animated param into one that doesn't animate, and setAnimationEnabled(False) on a keyed
// user parameter, leave no keyframes and the value of the first one, which a new value then replaces at every frame. (The
// "Animates" checkbox of the GUI's Edit parameter dialog does the same, Gui/AddKnobDialog.cpp, with no headless test.)
TEST(KnobNonAnimating, PythonCopyAndDisableDropKeys)
{
    if (!NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams })) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE(bool(app));
    const std::string a = app->getAppIDString();
    const std::string script =
        "n = " + a + ".createNode('" kNatronTestPluginParams "')\n"
        "g = " + a + ".createNode('fr.inria.built-in.Group')\n"
        "try:\n"
        "    src = n.getParam('doubleFrom')\n"
        "    src.setValueAtTime(1., 1)\n"
        "    src.setValueAtTime(7., 10)\n"
        "    p = n.getParam('doubleStatic')\n"
        "    copied = p.copy(src)\n"
        "    copyResult = (copied, p.getNumKeys(), p.getValueAtTime(1), p.getValueAtTime(10))\n"
        "    u = g.createDoubleParam('natronTestDisable', 'Disable')\n"
        "    u.setValueAtTime(1., 1)\n"
        "    u.setValueAtTime(5., 10)\n"
        "    u.setAnimationEnabled(False)\n"
        "    disableResult = (u.getNumKeys(), u.getValueAtTime(1), u.getValueAtTime(10))\n"
        "    u.setValue(3.)\n"
        "    setResult = (u.getValueAtTime(1), u.getValueAtTime(10))\n"
        "    del src, p, u\n"
        "finally:\n"
        "    n.destroy()\n"
        "    g.destroy()\n"
        "    del n, g\n"
        "result = (copyResult, disableResult, setResult)\n"
        "assert result == ((True, 0, 1., 1.), (0, 1., 1.), (3., 3.)), result\n"
        "del copied, copyResult, disableResult, setResult, result\n";
    std::string error, output;
    EXPECT_TRUE(NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output)) << error << output;
}

// A project saved when a param that doesn't animate had keyframes (e.g. by an older version of the plug-in, in which
// it animated) loads without them, with the value of the first keyframe. A Python project replays the keyframes with
// setValueAtTime(), which keeps them while the script runs; the loader then drops them, keeping the first one by time.
// After the load, a live setValueAtTime() sets the value again (the last call wins). The same for a user parameter whose animation is
// disabled (Node::restoreUserKnobs()), and for a Boolean, a Choice (whose keyframes are option indices, restored after
// KnobChoice::choiceRestoration()) and a String (whose keyframes index its strings). The keyframes are added to the
// curves directly, as a project load did.
TEST(KnobNonAnimating, ProjectLoadDropsKeys)
{
    if (!NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams })) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE(tmpDir.isValid());
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const struct {
        ProjectFileFormatEnum format;
        const char *fileName;
    } formats[] = {
        { eProjectFileFormatText, "Static.ntp" },
        { eProjectFileFormatPython, "Static.py" },
    };

    for (const auto& f : formats) {
        SCOPED_TRACE(f.fileName);
        project->resetProject();
        NodePtr node = NatronTest::createNode(kNatronTestPluginParams);
        NodePtr group = NatronTest::createNode(PLUGINID_NATRON_GROUP);
        ASSERT_TRUE(node && group);
        const std::string nodeName = node->getScriptName();
        const std::string groupName = group->getScriptName();
        {
            const std::string script = "p = " + app->getAppIDString() + ".getNode('" + groupName + "').createDoubleParam('natronTestStatic', 'Static')\n"
                                       "p.setAnimationEnabled(False)\n"
                                       "del p\n";
            std::string error, output;
            ASSERT_TRUE(NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output)) << error << output;
        }
        const KnobIPtr knobs[] = {
            node->getKnobByName("doubleStatic"), node->getKnobByName("double2DStatic"), group->getKnobByName("natronTestStatic")
        };

        for (const KnobIPtr& knob : knobs) {
            KnobDoublePtr isDouble = std::dynamic_pointer_cast<KnobDouble>(knob);
            ASSERT_TRUE(isDouble);
            ASSERT_FALSE(knob->isAnimationEnabled());

            for (int i = 0; i < knob->getDimension(); ++i) {
                // a modified param, which the .ntp saves (as a param that had keys when it animated)
                isDouble->setValue(2., ViewSpec::all(), i);
                ASSERT_TRUE(knob->getCurve(ViewIdx(0), i)->addKeyFrame(KeyFrame(1., 3. + i)));
                ASSERT_TRUE(knob->getCurve(ViewIdx(0), i)->addKeyFrame(KeyFrame(10., 5. + i)));
            }
        }

        ASSERT_EQ("2 2", keyCounts(knobs[1]));
        // static values that differ from the first keyframes: true, "one", "static"; keyframes starting with false,
        // "two", "first"
        KnobBoolPtr boolKnob = std::dynamic_pointer_cast<KnobBool>(node->getKnobByName("boolFrom"));
        KnobChoicePtr choiceKnob = std::dynamic_pointer_cast<KnobChoice>(node->getKnobByName("choiceFrom"));
        KnobStringPtr stringKnob = std::dynamic_pointer_cast<KnobString>(node->getKnobByName("stringStatic"));
        ASSERT_TRUE(boolKnob && choiceKnob && stringKnob);
        ASSERT_FALSE(boolKnob->isAnimationEnabled());
        ASSERT_FALSE(choiceKnob->isAnimationEnabled());
        ASSERT_FALSE(stringKnob->isAnimationEnabled());
        boolKnob->setValue(true);
        ASSERT_TRUE(boolKnob->getCurve(ViewIdx(0), 0)->addKeyFrame(KeyFrame(1., 0.)));
        ASSERT_TRUE(boolKnob->getCurve(ViewIdx(0), 0)->addKeyFrame(KeyFrame(10., 1.)));
        choiceKnob->setValue(1);
        ASSERT_TRUE(choiceKnob->getCurve(ViewIdx(0), 0)->addKeyFrame(KeyFrame(1., 2.)));
        ASSERT_TRUE(choiceKnob->getCurve(ViewIdx(0), 0)->addKeyFrame(KeyFrame(10., 0.)));
        stringKnob->setValue("static");
        for (const auto& key : { std::make_pair(1., "first"), std::make_pair(10., "last") }) {
            double keyValue = 0.;
            stringKnob->stringToKeyFrameValue(key.first, ViewIdx(0), key.second, &keyValue);
            ASSERT_TRUE(stringKnob->getCurve(ViewIdx(0), 0)->addKeyFrame(KeyFrame(key.first, keyValue)));
        }
        ASSERT_EQ("last", stringKnob->getValueAtTime(10., 0, ViewIdx(0)));
        boolKnob.reset();
        choiceKnob.reset();
        stringKnob.reset();
        node.reset();
        group.reset();

        QString savedPath;
        ASSERT_TRUE(project->saveProject(dir, QString::fromUtf8(f.fileName), &savedPath, f.format));
        ASSERT_TRUE(project->loadProject(dir, QString::fromUtf8(f.fileName)));

        node = project->getNodeByName(nodeName);
        group = project->getNodeByName(groupName);
        ASSERT_TRUE(node && group);
        KnobDoublePtr loaded = std::dynamic_pointer_cast<KnobDouble>(node->getKnobByName("doubleStatic"));
        KnobDoublePtr loaded2D = std::dynamic_pointer_cast<KnobDouble>(node->getKnobByName("double2DStatic"));
        KnobDoublePtr loadedUser = std::dynamic_pointer_cast<KnobDouble>(group->getKnobByName("natronTestStatic"));
        ASSERT_TRUE(loaded && loaded2D && loadedUser);
        EXPECT_FALSE(loadedUser->isAnimationEnabled());
        EXPECT_EQ("0", keyCounts(loaded));
        EXPECT_EQ("0 0", keyCounts(loaded2D));
        EXPECT_EQ("0", keyCounts(loadedUser));

        // the value of the first keyframe, at every time
        for (double t : { 1., 10. }) {
            EXPECT_EQ(3., loaded->getValueAtTime(t, 0, ViewIdx(0))) << t;
            EXPECT_EQ(3., loaded2D->getValueAtTime(t, 0, ViewIdx(0))) << t;
            EXPECT_EQ(4., loaded2D->getValueAtTime(t, 1, ViewIdx(0))) << t;
            EXPECT_EQ(3., loadedUser->getValueAtTime(t, 0, ViewIdx(0))) << t;
        }
        const KnobIPtr loadedOthers[] = {
            node->getKnobByName("boolFrom"), node->getKnobByName("choiceFrom"), node->getKnobByName("stringStatic")
        };
        for (const KnobIPtr& knob : loadedOthers) {
            ASSERT_TRUE(knob);
            EXPECT_EQ("0", keyCounts(knob)) << knob->getName();
        }
        KnobBoolPtr loadedBool = std::dynamic_pointer_cast<KnobBool>(loadedOthers[0]);
        KnobChoicePtr loadedChoice = std::dynamic_pointer_cast<KnobChoice>(loadedOthers[1]);
        KnobStringPtr loadedString = std::dynamic_pointer_cast<KnobString>(loadedOthers[2]);
        ASSERT_TRUE(loadedBool && loadedChoice && loadedString);
        for (double t : { 1., 10. }) {
            EXPECT_FALSE(loadedBool->getValueAtTime(t, 0, ViewIdx(0))) << t;
            EXPECT_EQ(2, loadedChoice->getValueAtTime(t, 0, ViewIdx(0))) << t;
            EXPECT_EQ("first", loadedString->getValueAtTime(t, 0, ViewIdx(0))) << t;
        }
        // the load has ended: live calls set the value, the last one wins, and add no keyframe
        loaded->setValueAtTime(1., 11., ViewSpec::all(), 0);
        loaded->setValueAtTime(2., 12., ViewSpec::all(), 0);
        EXPECT_EQ("0", keyCounts(loaded));
        EXPECT_EQ(12., loaded->getValueAtTime(1., 0, ViewIdx(0)));
    }
}

// A Python project keeps the first keyframe by time, as the .ntp of the same project does, whatever the order of the
// setValueAtTime() calls of its script: here a PyPlug's createInstance() would have set 100@1 and 200@10 before the
// project's own 42@1 and 43@10, which replace them (as the .ntp load clones the project's keys over the PyPlug's); and
// on double2DStatic the script sets 50@10 before 41@1, and the first key by time, 41, is kept.
TEST(KnobNonAnimating, PythonLoadKeepsFirstKeyByTime)
{
    if (!NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams })) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE(tmpDir.isValid());
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    project->resetProject();
    NodePtr node = NatronTest::createNode(kNatronTestPluginParams);
    ASSERT_TRUE(node);
    const std::string nodeName = node->getScriptName();
    KnobDoublePtr knob = std::dynamic_pointer_cast<KnobDouble>(node->getKnobByName("doubleStatic"));
    ASSERT_TRUE(knob);
    knob->setValue(2.);
    ASSERT_TRUE(knob->getCurve(ViewIdx(0), 0)->addKeyFrame(KeyFrame(1., 42.)));
    ASSERT_TRUE(knob->getCurve(ViewIdx(0), 0)->addKeyFrame(KeyFrame(10., 43.)));
    KnobDoublePtr knob2D = std::dynamic_pointer_cast<KnobDouble>(node->getKnobByName("double2DStatic"));
    ASSERT_TRUE(knob2D);
    knob2D->setValue(2., ViewSpec::all(), 0);
    ASSERT_TRUE(knob2D->getCurve(ViewIdx(0), 0)->addKeyFrame(KeyFrame(1., 41.)));
    ASSERT_TRUE(knob2D->getCurve(ViewIdx(0), 0)->addKeyFrame(KeyFrame(10., 50.)));
    knob.reset();
    knob2D.reset();
    node.reset();
    QString savedPath;
    ASSERT_TRUE(project->saveProject(dir, QString::fromUtf8("Order.ntp"), &savedPath, eProjectFileFormatText));
    ASSERT_TRUE(project->saveProject(dir, QString::fromUtf8("Order.py"), &savedPath, eProjectFileFormatPython));
    {
        const QString path = dir + QString::fromUtf8("Order.py");
        QString script = QString::fromUtf8(NatronTest::readFile(path));
        const int key = script.indexOf(QString::fromUtf8("param.setValueAtTime(42"));
        ASSERT_GE(key, 0) << script.toStdString();
        const int lineStart = script.lastIndexOf(QLatin1Char('\n'), key) + 1;
        const QString indent = script.mid(lineStart, key - lineStart);
        script.insert(key, QString::fromUtf8("param.setValueAtTime(100, 1, 0)\n") + indent +
                      QString::fromUtf8("param.setValueAtTime(200, 10, 0)\n") + indent);
        // the line of 50@10 before the one of 41@1
        const int first = script.indexOf(QString::fromUtf8("param.setValueAtTime(41"));
        const int second = script.indexOf(QString::fromUtf8("param.setValueAtTime(50"));
        ASSERT_TRUE(first >= 0 && second > first) << script.toStdString();
        const QString firstLine = script.mid( first, script.indexOf(QLatin1Char('\n'), first) - first );
        const QString secondLine = script.mid( second, script.indexOf(QLatin1Char('\n'), second) - second );
        script.replace(second, secondLine.size(), firstLine);
        script.replace(first, firstLine.size(), secondLine);
        ASSERT_TRUE(NatronTest::writeFile(path, script.toUtf8()));
    }

    for (const char* fileName : { "Order.ntp", "Order.py" }) {
        SCOPED_TRACE(fileName);
        ASSERT_TRUE(project->loadProject(dir, QString::fromUtf8(fileName)));
        node = project->getNodeByName(nodeName);
        ASSERT_TRUE(node);
        KnobDoublePtr loaded = std::dynamic_pointer_cast<KnobDouble>(node->getKnobByName("doubleStatic"));
        ASSERT_TRUE(loaded);
        EXPECT_EQ("0", keyCounts(loaded));
        EXPECT_EQ(42., loaded->getValueAtTime(10., 0, ViewIdx(0)));
        KnobDoublePtr loaded2D = std::dynamic_pointer_cast<KnobDouble>(node->getKnobByName("double2DStatic"));
        ASSERT_TRUE(loaded2D);
        EXPECT_EQ("0 0", keyCounts(loaded2D));
        EXPECT_EQ(41., loaded2D->getValueAtTime(10., 0, ViewIdx(0)));
        loaded2D.reset();
        loaded.reset();
        node.reset();
    }
}

// A PyPlug created outside a project load (from the menu or a script) whose createInstance() replays keyframes on
// params that don't animate keeps the first one by time, as when a project creates it, also on a node outside it.
TEST(KnobNonAnimating, PyPlugKeepsFirstKey)
{
    if (!NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams })) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE(tmpDir.isValid());
    const char* const pyPlugID = "net.natron.test.NonAnimatingKeysPyPlug";
    TestPyPlug testPyPlug;
    registerTestPyPlug(tmpDir, pyPlugID, "NonAnimatingKeysPyPlug",
                       "    n = app.createNode('" kNatronTestPluginParams "', -1, group)\n"
                       "    n.setScriptName('params')\n"
                       "    p = n.getParam('doubleStatic')\n"
                       "    p.setValueAtTime(42., 1)\n"
                       "    p.setValueAtTime(43., 10)\n"
                       "    u = group.createDoubleParam('natronTestPyPlugStatic', 'Static')\n"
                       "    u.setAnimationEnabled(False)\n"
                       "    u.setValueAtTime(7., 1)\n"
                       "    u.setValueAtTime(8., 10)\n"
                       "    o = app.getNode('natronTestOutside')\n"
                       "    if o is not None:\n"
                       "        o.getParam('doubleStatic').setValueAtTime(11., 1)\n"
                       "        o.getParam('doubleStatic').setValueAtTime(12., 10)\n", &testPyPlug);
    ASSERT_FALSE( HasFatalFailure() );
    std::string err, output;
    {
        NatronTest::NodeScope scope;
        const NodePtr outside = scope.add(NatronTest::createNode(kNatronTestPluginParams));
        ASSERT_TRUE(outside);
        outside->setScriptName("natronTestOutside");
        const NodePtr pyPlug = scope.add(NatronTest::createNode(pyPlugID));
        ASSERT_TRUE(pyPlug);
        NodeGroup* group = pyPlug->isEffectGroup();
        ASSERT_TRUE(group);
        const NodePtr params = group->getNodeByName("params");
        ASSERT_TRUE(params);
        KnobDoublePtr inner = std::dynamic_pointer_cast<KnobDouble>(params->getKnobByName("doubleStatic"));
        KnobDoublePtr user = std::dynamic_pointer_cast<KnobDouble>(pyPlug->getKnobByName("natronTestPyPlugStatic"));
        ASSERT_TRUE(inner && user);
        EXPECT_EQ("0", keyCounts(inner));
        EXPECT_EQ("0", keyCounts(user));
        EXPECT_EQ(42., inner->getValueAtTime(10., 0, ViewIdx(0)));
        EXPECT_EQ(7., user->getValueAtTime(10., 0, ViewIdx(0)));
        KnobDoublePtr outsideKnob = std::dynamic_pointer_cast<KnobDouble>(outside->getKnobByName("doubleStatic"));
        ASSERT_TRUE(outsideKnob);
        EXPECT_EQ("0", keyCounts(outsideKnob));
        EXPECT_EQ(11., outsideKnob->getValueAtTime(10., 0, ViewIdx(0)));
    }
    // The same PyPlug created by the afterProjectLoad callback of an .ntp load, after the load's own drop: it drops the
    // keyframes on the outside node too
    {
        QTemporaryDir projectDir;
        ASSERT_TRUE(projectDir.isValid());
        const NatronTest::ProjectResetScope resetProject; // destroyed before projectDir
        ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
        project->resetProject();
        NodePtr outside = NatronTest::createNode(kNatronTestPluginParams);
        ASSERT_TRUE(outside);
        outside->setScriptName("natronTestOutside");
        outside.reset();
        ASSERT_TRUE(NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(std::string("def natronTestAfterLoadCreatesPyPlug(app):\n"
                                                                                                 "    app.createNode('") + pyPlugID + "')\n", &err, &output)) << err;
        KnobStringPtr callback = std::dynamic_pointer_cast<KnobString>(project->getKnobByName("afterProjectLoad"));
        ASSERT_TRUE(callback);
        callback->setValue("natronTestAfterLoadCreatesPyPlug");
        callback.reset();
        const QString projectPath = projectDir.path() + QLatin1Char('/');
        QString savedPath;
        ASSERT_TRUE(project->saveProject(projectPath, QString::fromUtf8("AfterLoad.ntp"), &savedPath, eProjectFileFormatText));
        ASSERT_TRUE(project->loadProject(projectPath, QString::fromUtf8("AfterLoad.ntp")));
        outside = project->getNodeByName("natronTestOutside");
        ASSERT_TRUE(outside);
        KnobDoublePtr outsideKnob = std::dynamic_pointer_cast<KnobDouble>(outside->getKnobByName("doubleStatic"));
        ASSERT_TRUE(outsideKnob);
        EXPECT_EQ("0", keyCounts(outsideKnob));
        EXPECT_EQ(11., outsideKnob->getValueAtTime(10., 0, ViewIdx(0)));
        outsideKnob.reset();
        outside.reset();
        EXPECT_TRUE(NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("del natronTestAfterLoadCreatesPyPlug\n", &err, &output)) << err;
    }
}

// A .py project whose script fails after it set keyframes on a param that doesn't animate: the nodes it created stay
// in the project (with the load's error), without the keyframes, with the first one's value.
TEST(KnobNonAnimating, FailedPythonLoadDropsKeys)
{
    if (!NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams })) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE(tmpDir.isValid());
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    project->resetProject();
    NodePtr node = NatronTest::createNode(kNatronTestPluginParams);
    ASSERT_TRUE(node);
    const std::string nodeName = node->getScriptName();
    node.reset();
    QString savedPath;
    ASSERT_TRUE(project->saveProject(dir, QString::fromUtf8("Fails.py"), &savedPath, eProjectFileFormatPython));
    {
        const QString path = dir + QString::fromUtf8("Fails.py");
        QByteArray script = NatronTest::readFile(path);
        ASSERT_FALSE(script.isEmpty());
        script += "\np = app.getNode('" + QByteArray(nodeName.c_str()) + "').getParam('doubleStatic')\n"
                  "p.setValueAtTime(5., 1)\n"
                  "p.setValueAtTime(9., 10)\n"
                  "del p\n"
                  "raise RuntimeError('natronTestStop')\n";
        ASSERT_TRUE(NatronTest::writeFile(path, script));
    }
    EXPECT_FALSE(project->loadProject(dir, QString::fromUtf8("Fails.py")));
    node = project->getNodeByName(nodeName);
    ASSERT_TRUE(node);
    KnobDoublePtr loaded = std::dynamic_pointer_cast<KnobDouble>(node->getKnobByName("doubleStatic"));
    ASSERT_TRUE(loaded);
    EXPECT_EQ("0", keyCounts(loaded));
    EXPECT_EQ(5., loaded->getValueAtTime(10., 0, ViewIdx(0)));
}

// An .ntp load that fails after a PyPlug of the file set keyframes on a param that doesn't animate of another node (here,
// a link to a param that a node of the file doesn't have, which fails at the end of the load; a link to a node that the
// file doesn't have only warns, #2450): the nodes loaded so far stay, as after FailedPythonLoadDropsKeys, without the
// keyframes, with the first one's value (#2379).
TEST(KnobNonAnimating, FailedNtpLoadDropsKeys)
{
    if (!NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams })) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE(tmpDir.isValid());
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const char* const pyPlugID = "net.natron.test.NonAnimatingKeysLoadPyPlug";
    TestPyPlug testPyPlug;
    registerTestPyPlug(tmpDir, pyPlugID, "NonAnimatingKeysLoadPyPlug",
                       "    o = app.getNode('natronTestOutside')\n"
                       "    if o is not None:\n"
                       "        o.getParam('doubleStatic').setValueAtTime(11., 1)\n"
                       "        o.getParam('doubleStatic').setValueAtTime(12., 10)\n", &testPyPlug);
    ASSERT_FALSE( HasFatalFailure() );
    // a project load creates the PyPlug from its script (running createInstance()) only with this preference,
    // restored when the test ends
    KnobBoolPtr loadFromPyFile = std::dynamic_pointer_cast<KnobBool>(appPTR->getCurrentSettings()->getKnobByName("loadFromPyFile"));
    ASSERT_TRUE(loadFromPyFile);
    struct RestorePreference
    {
        KnobBoolPtr knob;
        bool value;
        ~RestorePreference() { knob->setValue(value); }
    } restorePreference{ loadFromPyFile, loadFromPyFile->getValue() };
    loadFromPyFile->setValue(true);

    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    // the outside node first: the load creates the nodes in this order
    NodePtr outside = NatronTest::createNode(kNatronTestPluginParams);
    ASSERT_TRUE(outside);
    outside->setScriptName("natronTestOutside");
    NodePtr master = NatronTest::createNode(kNatronTestPluginParams);
    ASSERT_TRUE(master);
    master->setScriptName("natronTestMaster");
    NodePtr linked = NatronTest::createNode(kNatronTestPluginParams);
    ASSERT_TRUE(linked);
    ASSERT_TRUE( linked->getKnobByName("boolFrom")->slaveTo( 0, master->getKnobByName("boolFrom"), 0 ) );
    ASSERT_TRUE(NatronTest::createNode(pyPlugID));
    // createInstance() set the keyframes, which were dropped
    ASSERT_EQ("0", keyCounts(outside->getKnobByName("doubleStatic")));
    outside.reset();
    master.reset();
    linked.reset();
    QString savedPath;
    ASSERT_TRUE(project->saveProject(dir, QString::fromUtf8("FailsAtTheEnd.ntp"), &savedPath, eProjectFileFormatText));
    {
        // the link names a param that natronTestMaster doesn't have
        const QString path = dir + QString::fromUtf8("FailsAtTheEnd.ntp");
        QByteArray contents = NatronTest::readFile(path);
        ASSERT_EQ(1, contents.count("<MasterNodeName>natronTestMaster</MasterNodeName>")) << contents.constData();
        ASSERT_EQ(1, contents.count("<MasterKnobName>boolFrom</MasterKnobName>")) << contents.constData();
        contents.replace("<MasterKnobName>boolFrom</MasterKnobName>", "<MasterKnobName>natronTestGone</MasterKnobName>");
        ASSERT_TRUE(NatronTest::writeFile(path, contents));
    }
    EXPECT_FALSE(project->loadProject(dir, QString::fromUtf8("FailsAtTheEnd.ntp")));
    outside = project->getNodeByName("natronTestOutside");
    ASSERT_TRUE(outside);
    KnobDoublePtr loaded = std::dynamic_pointer_cast<KnobDouble>(outside->getKnobByName("doubleStatic"));
    ASSERT_TRUE(loaded);
    EXPECT_EQ("0", keyCounts(loaded));
    EXPECT_EQ(11., loaded->getValueAtTime(10., 0, ViewIdx(0)));
}

// Unlinking a param that doesn't animate from an animated master with a copy of its state (the GUI's Unlink, Declone,
// the deletion of the master's node) copies the value, not the keyframes: the first one's.
TEST(KnobNonAnimating, UnlinkWithCopyDropsKeys)
{
    if (!NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams })) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginParams);
    ASSERT_TRUE(node);
    KnobDoublePtr knob = std::dynamic_pointer_cast<KnobDouble>(node->getKnobByName("doubleStatic"));
    KnobDoublePtr master = std::dynamic_pointer_cast<KnobDouble>(node->getKnobByName("doubleFrom"));
    ASSERT_TRUE(knob && master);
    ASSERT_TRUE(master->isAnimationEnabled());
    master->setValueAtTime(1., 1., ViewSpec::all(), 0);
    master->setValueAtTime(10., 7., ViewSpec::all(), 0);
    ASSERT_TRUE(knob->slaveTo(0, master, 0));
    knob->unSlave(0, true);
    EXPECT_FALSE(knob->isSlave(0));
    EXPECT_EQ("0", keyCounts(knob));
    EXPECT_EQ(1., knob->getValueAtTime(10., 0, ViewIdx(0)));
}

// A linked param that doesn't animate keeps no keyframes of its own under the link: linking copies the master's state
// (KnobHelper::slaveToInternal()), whose keyframes are dropped, and a load drops the param's saved ones, in a .ntp
// before the links are restored, in a .py after its script restored them. After an Unlink without copy, the param has
// no keyframes and its own value, the first key's of the master it was linked to (1), in both formats.
TEST(KnobNonAnimating, LinkedParamLoadDropsOwnKeys)
{
    if (!NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParams })) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE(tmpDir.isValid());
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    project->resetProject();
    NodePtr node = NatronTest::createNode(kNatronTestPluginParams);
    ASSERT_TRUE(node);
    const std::string nodeName = node->getScriptName();
    {
        KnobDoublePtr knob = std::dynamic_pointer_cast<KnobDouble>(node->getKnobByName("doubleStatic"));
        KnobDoublePtr master = std::dynamic_pointer_cast<KnobDouble>(node->getKnobByName("doubleFrom"));
        ASSERT_TRUE(knob && master);
        knob->setValue(2.);
        master->setValueAtTime(1., 1., ViewSpec::all(), 0);
        master->setValueAtTime(10., 7., ViewSpec::all(), 0);
        ASSERT_TRUE(knob->slaveTo(0, master, 0));
        EXPECT_EQ(0, knob->getCurve(ViewIdx(0), 0, true /*byPassMaster*/)->getKeyFramesCount());
        // keyframes of its own under the link, as a project saved by an older Natron has them
        ASSERT_TRUE(knob->getCurve(ViewIdx(0), 0, true)->addKeyFrame(KeyFrame(1., 3.)));
        ASSERT_TRUE(knob->getCurve(ViewIdx(0), 0, true)->addKeyFrame(KeyFrame(10., 5.)));
    }
    node.reset();
    QString savedPath;
    ASSERT_TRUE(project->saveProject(dir, QString::fromUtf8("Linked.ntp"), &savedPath, eProjectFileFormatText));
    ASSERT_TRUE(project->saveProject(dir, QString::fromUtf8("Linked.py"), &savedPath, eProjectFileFormatPython));

    for (const char* fileName : { "Linked.ntp", "Linked.py" }) {
        SCOPED_TRACE(fileName);
        ASSERT_TRUE(project->loadProject(dir, QString::fromUtf8(fileName)));
        node = project->getNodeByName(nodeName);
        ASSERT_TRUE(node);
        KnobDoublePtr loaded = std::dynamic_pointer_cast<KnobDouble>(node->getKnobByName("doubleStatic"));
        ASSERT_TRUE(loaded);
        ASSERT_TRUE(loaded->isSlave(0));
        // the link shows the master's keyframes and values
        EXPECT_EQ(7., loaded->getValueAtTime(10., 0, ViewIdx(0)));
        loaded->unSlave(0, false);
        EXPECT_EQ("0", keyCounts(loaded));
        EXPECT_EQ(1., loaded->getValueAtTime(10., 0, ViewIdx(0)));
        loaded.reset();
        node.reset();
    }
}

namespace {
// The pressureOpacity knob of the item called itemName in the Roto node, in any layer, activated or not
KnobBoolPtr
rotoItemKnob(const NodePtr& roto,
             const std::string& itemName)
{
    const RotoContextPtr context = roto ? roto->getRotoContext() : RotoContextPtr();
    const RotoItemPtr item = context ? context->getItemByName(itemName) : RotoItemPtr();
    const RotoDrawableItemPtr drawable = std::dynamic_pointer_cast<RotoDrawableItem>(item);
    if (drawable) {
        for (const KnobIPtr& k : drawable->getKnobs()) {
            if (k->getName() == "pressureOpacity") {
                return std::dynamic_pointer_cast<KnobBool>(k);
            }
        }
    }

    return KnobBoolPtr();
}

// A finished Bezier in the Roto node's selected layer, not selected: the knobs of a selected item are linked to the
// Roto node's (RotoContext::select()), which would show the node's keyframes and values
BezierPtr
makeShape(const NodePtr& roto)
{
    BezierPtr shape = roto->getRotoContext()->makeBezier(10., 10., "Bezier", 0., false);
    if (shape) {
        shape->addControlPoint(50., 10., 0.);
        shape->addControlPoint(50., 50., 0.);
        shape->setCurveFinished(true);
        roto->getRotoContext()->deselect(RotoItemPtr(shape), RotoItem::eSelectionReasonOther);
    }

    return shape;
}

// Keyframes true@1 and false@10 on a brush option whose static value, false, differs from the default (true) and from
// the first keyframe, as a script could set them before #2341
void
keyBrushOption(const KnobBoolPtr& knob)
{
    knob->setValue(false);
    ASSERT_TRUE(knob->getCurve(ViewIdx(0), 0)->addKeyFrame(KeyFrame(1., 1.)));
    ASSERT_TRUE(knob->getCurve(ViewIdx(0), 0)->addKeyFrame(KeyFrame(10., 0.)));
}
} // anonymous namespace

// The brush options of a Roto item (pressureOpacity...) don't animate and have no holder. A project saved when a script
// had keyed one loads without its keyframes, with the first one's value, in both formats: the .ntp through
// RotoDrawableItem::load(), the .py because such a knob sees the window of the loading project too. Also for an item
// in a deactivated layer, which RotoContext::getCurvesByRenderOrder() doesn't list.
TEST(KnobNonAnimating, RotoItemKnobLoadDropsKeys)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE(tmpDir.isValid());
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const struct {
        ProjectFileFormatEnum format;
        const char *fileName;
    } formats[] = {
        { eProjectFileFormatText, "Roto.ntp" },
        { eProjectFileFormatPython, "Roto.py" },
    };

    for (const auto& f : formats) {
        SCOPED_TRACE(f.fileName);
        project->resetProject();
        NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
        ASSERT_TRUE(roto);
        const std::string name = roto->getScriptName();
        RotoContextPtr context = roto->getRotoContext();
        BezierPtr shape = makeShape(roto);
        ASSERT_TRUE(shape);
        // a second shape, in a layer that is not activated
        context->clearSelection(RotoItem::eSelectionReasonOther);
        RotoLayerPtr layer = context->addLayer();
        ASSERT_TRUE(layer);
        context->select(layer, RotoItem::eSelectionReasonOther);
        BezierPtr hidden = makeShape(roto);
        ASSERT_TRUE(hidden);
        ASSERT_EQ(layer, hidden->getParentLayer());
        layer->setGloballyActivated(false, true);
        context->clearSelection(RotoItem::eSelectionReasonOther);
        const std::string itemNames[] = { shape->getScriptName(), hidden->getScriptName() };
        shape.reset();
        hidden.reset();
        layer.reset();
        context.reset();
        for (const std::string& itemName : itemNames) {
            KnobBoolPtr knob = rotoItemKnob(roto, itemName);
            ASSERT_TRUE(knob) << itemName;
            ASSERT_FALSE(knob->isAnimationEnabled());
            keyBrushOption(knob);
        }
        roto.reset();

        QString savedPath;
        ASSERT_TRUE(project->saveProject(dir, QString::fromUtf8(f.fileName), &savedPath, f.format));
        ASSERT_TRUE(project->loadProject(dir, QString::fromUtf8(f.fileName)));
        roto = project->getNodeByName(name);
        for (const std::string& itemName : itemNames) {
            KnobBoolPtr knob = rotoItemKnob(roto, itemName);
            ASSERT_TRUE(knob) << itemName;
            EXPECT_EQ("0", keyCounts(knob)) << itemName;
            EXPECT_TRUE(knob->getValueAtTime(10., 0, ViewIdx(0))) << itemName;
        }
        // the second shape's layer is still deactivated, so that the row covers that case
        const RotoItemPtr hiddenItem = roto->getRotoContext()->getItemByName(itemNames[1]);
        ASSERT_TRUE(hiddenItem && hiddenItem->getParentLayer());
        EXPECT_FALSE(hiddenItem->getParentLayer()->isGloballyActivated());
        roto.reset();
    }
}

// A copy of a Roto item (RotoDrawableItem::clone(): paste, duplicate) doesn't get the keyframes of the original's brush
// options: the first one's value.
TEST(KnobNonAnimating, RotoItemCloneDropsKeys)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr roto = nodes.create(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    BezierPtr shape = makeShape(roto);
    BezierPtr copy = makeShape(roto);
    ASSERT_TRUE(shape && copy);
    KnobBoolPtr original = rotoItemKnob(roto, shape->getScriptName());
    ASSERT_TRUE(original);
    keyBrushOption(original);
    copy->clone(shape.get());
    KnobBoolPtr copied = rotoItemKnob(roto, copy->getScriptName());
    ASSERT_TRUE(copied);
    EXPECT_EQ("0", keyCounts(copied));
    EXPECT_TRUE(copied->getValueAtTime(10., 0, ViewIdx(0)));
}

// A .py project's script can set the brush option of a Roto item of another app's project (through its app variable):
// such a knob has no holder, so it keeps its keyframes during any project's script, and they are dropped when the last
// script ends, in every app's project. Also for a selected shape, whose knobs are linked to the Roto node's
// (RotoContext::select()): the keyframes are on the node's knob.
TEST(KnobNonAnimating, OtherAppRotoItemKnobDropsKeys)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE(tmpDir.isValid());
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString dir = tmpDir.path() + QLatin1Char('/');
    project->resetProject();
    AppInstancePtr app2 = appPTR->newBackgroundInstance(CLArgs(), true);
    ASSERT_TRUE(app2);
    struct QuitOnExit
    {
        AppInstancePtr app;
        ~QuitOnExit() { app->quitNow(); }
    } quitApp2 = { app2 };
    NodePtr roto;
    {
        CreateNodeArgs args(PLUGINID_NATRON_ROTO, app2->getProject());
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        roto = app2->createNode(args);
    }
    ASSERT_TRUE(roto);
    BezierPtr shape = makeShape(roto);
    BezierPtr selected = makeShape(roto);
    ASSERT_TRUE(shape && selected);
    roto->getRotoContext()->select(RotoItemPtr(selected), RotoItem::eSelectionReasonOther);
    const std::string itemNames[] = { shape->getScriptName(), selected->getScriptName() };
    shape.reset();
    selected.reset();

    QString savedPath;
    ASSERT_TRUE(project->saveProject(dir, QString::fromUtf8("Other.py"), &savedPath, eProjectFileFormatPython));
    {
        const QString path = dir + QString::fromUtf8("Other.py");
        QByteArray script = NatronTest::readFile(path);
        ASSERT_FALSE(script.isEmpty());
        for (const std::string& itemName : itemNames) {
            script += "\np = " + QByteArray(app2->getAppIDString().c_str()) + ".getNode('" + QByteArray(roto->getScriptName().c_str()) +
                      "').getRotoContext().getItemByName('" + QByteArray(itemName.c_str()) + "').getParam('pressureOpacity')\n"
                      "p.setValueAtTime(True, 1)\n"
                      "p.setValueAtTime(False, 10)\n"
                      "del p\n";
        }
        ASSERT_TRUE(NatronTest::writeFile(path, script));
    }
    ASSERT_TRUE(project->loadProject(dir, QString::fromUtf8("Other.py")));
    for (const std::string& itemName : itemNames) {
        KnobBoolPtr knob = rotoItemKnob(roto, itemName);
        ASSERT_TRUE(knob) << itemName;
        EXPECT_EQ("0", keyCounts(knob)) << itemName;
        EXPECT_TRUE(knob->getValueAtTime(10., 0, ViewIdx(0))) << itemName;
    }
    roto->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}
