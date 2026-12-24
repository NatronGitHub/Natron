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

// NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript() with sys.stdout and sys.stderr captured, as in GUI
// sessions (AppManager::initPython()): text that was already in the captured sys.stderr made the next
// script fail, even a valid one (#1436). The success of a script must only depend on its own result,
// text written outside of it must be forwarded to the Script Editor rather than lost, and a nested call
// (a script that calls the Natron API, which runs another script) must not take the output of the
// calling script.
// NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getAttrRecursive() returns a new reference to the attribute and keeps none to the levels
// above it (#2615).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/Project.h"
#include "Engine/PythonObjectRef.h"
#include "Global/PythonUtils.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
class PythonScriptTest
    : public ::testing::Test
{
protected:
    virtual void SetUp() OVERRIDE
    {
        // The Tests are a background session: capture sys.stdout and sys.stderr as in a GUI session.
        runSimple("import sys\n"
                  "class StreamCatcher:\n"
                  "   def __init__(self):\n"
                  "       self.value = ''\n"
                  "   def write(self,txt):\n"
                  "       self.value += txt\n"
                  "   def clear(self):\n"
                  "       self.value = ''\n"
                  "natronTestSavedStdout = sys.stdout\n"
                  "natronTestSavedStderr = sys.stderr\n"
                  "catchOut = StreamCatcher()\n"
                  "catchErr = StreamCatcher()\n"
                  "sys.stdout = catchOut\n"
                  "sys.stderr = catchErr\n");
    }

    virtual void TearDown() OVERRIDE
    {
        runSimple("import sys\n"
                  "sys.stdout = natronTestSavedStdout\n"
                  "sys.stderr = natronTestSavedStderr\n"
                  "del catchOut, catchErr, natronTestSavedStdout, natronTestSavedStderr\n");
    }

    // Runs Python code outside of interpretPythonScript(), like a PySide slot
    static void runSimple(const char* script)
    {
        PythonGILLocker pgl;

        ASSERT_EQ( 0, PyRun_SimpleString(script) );
    }

    // The text in the captured sys.stderr
    static std::string caughtStderr()
    {
        PythonGILLocker pgl;
        std::string ret;
        PyObject* catcher = PyObject_GetAttrString(NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getMainModule(), "catchErr");

        if (catcher) {
            PyObject* value = PyObject_GetAttrString(catcher, "value");
            if (value) {
                ret = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::PyStringToStdString(value);
                Py_DECREF(value);
            }
            Py_DECREF(catcher);
        }
        PyErr_Clear();

        return ret;
    }
};
} // anon namespace

// A traceback left in sys.stderr by code run outside of interpretPythonScript() must not make the next,
// valid, script fail, and it must be forwarded (here, to stdout by AppInstance::appendToScriptEditor()).
TEST_F(PythonScriptTest, StaleStderrIsNotAnError)
{
    runSimple("import sys\n"
              "sys.stderr.write('Traceback (most recent call last):\\nValueError: stale-1436\\n')\n");
    ASSERT_NE( std::string::npos, caughtStderr().find("stale-1436") );

    std::string err, output;
    testing::internal::CaptureStdout();
    bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTest1436 = 1\nprint('out-1436')\n", &err, &output);
    std::string forwarded = testing::internal::GetCapturedStdout();

    EXPECT_TRUE(ok) << err;
    EXPECT_TRUE( err.empty() ) << err;
    EXPECT_EQ(std::string("out-1436\n"), output);
    EXPECT_NE( std::string::npos, forwarded.find("stale-1436") ) << forwarded;
    EXPECT_TRUE( caughtStderr().empty() );

    // and the next script succeeds too
    ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("assert natronTest1436 == 1\n", &err, 0);
    EXPECT_TRUE(ok) << err;
}

// A failing script is still reported, with its traceback, and does not leave anything behind.
TEST_F(PythonScriptTest, ExceptionIsAnError)
{
    std::string err;
    bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("raise ValueError('boom-1436')\n", &err, 0);

    EXPECT_FALSE(ok);
    EXPECT_NE( std::string::npos, err.find("boom-1436") ) << err;
    EXPECT_NE( std::string::npos, err.find("Traceback") ) << err;
    EXPECT_TRUE( caughtStderr().empty() );

    ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("pass\n", &err, 0);
    EXPECT_TRUE(ok) << err;
}

// Text that a successful script writes to sys.stderr (e.g. a warning) does not make it fail, and is
// forwarded instead of being left for the next script.
TEST_F(PythonScriptTest, StderrOfSuccessfulScript)
{
    std::string err;
    testing::internal::CaptureStdout();
    bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\nsys.stderr.write('warning-1436\\n')\n", &err, 0);
    std::string forwarded = testing::internal::GetCapturedStdout();

    EXPECT_TRUE(ok) << err;
    EXPECT_NE( std::string::npos, forwarded.find("warning-1436") ) << forwarded;
    EXPECT_TRUE( caughtStderr().empty() );
}

// When the caller asks for the output, the stderr of a successful script goes with it (the Script Editor
// shows it after the script, with its result).
TEST_F(PythonScriptTest, StderrGoesWithRequestedOutput)
{
    std::string err, output;
    bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\nprint('out-1436')\nsys.stderr.write('warning-1436\\n')\n", &err, &output);

    EXPECT_TRUE(ok) << err;
    EXPECT_EQ(std::string("out-1436\nwarning-1436\n"), output);
    EXPECT_TRUE( caughtStderr().empty() );
}

// Text that cannot be encoded to UTF-8 (a lone surrogate, e.g. print() of a non-UTF-8 file name
// decoded with surrogateescape) must still be taken from the buffer: it used to stay there, and every
// later output was lost.
TEST_F(PythonScriptTest, UnencodableOutput)
{
    runSimple("import sys\n"
              "sys.stdout.write('bad\\udcff-1436\\n')\n");

    std::string err, output;
    testing::internal::CaptureStdout();
    bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("print('bad\\udcfe-1436')\n", &err, &output);
    std::string forwarded = testing::internal::GetCapturedStdout();

    EXPECT_TRUE(ok) << err;
    EXPECT_EQ(std::string("bad\\udcfe-1436\n"), output);
    EXPECT_NE( std::string::npos, forwarded.find("bad\\udcff-1436") ) << forwarded;

    // and the next output is not lost
    ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("print('next-1436')\n", &err, &output);
    EXPECT_TRUE(ok) << err;
    EXPECT_EQ(std::string("next-1436\n"), output);
}

// A caller that does not ask for the error still gets false, and the traceback is not lost.
TEST_F(PythonScriptTest, ExceptionWithoutErrorString)
{
    testing::internal::CaptureStdout();
    bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("raise ValueError('unasked-1436')\n", 0, 0);
    std::string forwarded = testing::internal::GetCapturedStdout();

    EXPECT_FALSE(ok);
    EXPECT_NE( std::string::npos, forwarded.find("unasked-1436") ) << forwarded;
    EXPECT_TRUE( caughtStderr().empty() );
}

// What a failed script printed before raising is not lost: it is forwarded (before the caller shows
// the error), since most callers ignore the output when the script fails.
TEST_F(PythonScriptTest, OutputOfFailedScript)
{
    std::string err, output;

    testing::internal::CaptureStdout();
    bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("print('printed-1436')\nraise ValueError('failed-1436')\n", &err, &output);
    std::string forwarded = testing::internal::GetCapturedStdout();

    EXPECT_FALSE(ok);
    EXPECT_NE( std::string::npos, err.find("failed-1436") ) << err;
    EXPECT_TRUE( output.empty() ) << output;
    EXPECT_NE( std::string::npos, forwarded.find("printed-1436") ) << forwarded;
    EXPECT_TRUE( caughtStderr().empty() );
}

// A script that calls the Natron API, which runs another script through interpretPythonScript()
// (createNode() declares the node variable): the nested script must succeed although the calling script
// already wrote to sys.stderr, and the calling script must get all of its own stderr back.
TEST_F(PythonScriptTest, NestedCall)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    const std::string appID = app->getAppIDString();
    std::string err;
    std::string script =
        "import sys\n"
        "sys.stderr.write('outer-before-1436\\n')\n"
        "natronTestNode1436 = " + appID + ".createNode('fr.inria.built-in.Dot')\n"
        "natronTestNested1436 = getattr(" + appID + ", natronTestNode1436.getScriptName(), None) is not None\n"
        "sys.stderr.write('outer-after-1436\\n')\n"
        "raise RuntimeError('outer-1436')\n";

    testing::internal::CaptureStdout();
    bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0);
    std::string forwarded = testing::internal::GetCapturedStdout();

    EXPECT_FALSE(ok);
    EXPECT_NE( std::string::npos, err.find("outer-before-1436") ) << err;
    EXPECT_NE( std::string::npos, err.find("outer-after-1436") ) << err;
    EXPECT_NE( std::string::npos, err.find("outer-1436") ) << err;
    EXPECT_EQ( std::string::npos, forwarded.find("outer-before-1436") ) << forwarded;
    EXPECT_TRUE( caughtStderr().empty() );

    // the nested script declared the node variable
    ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("assert natronTestNested1436\n"
                                                        "natronTestNode1436.destroy()\n"
                                                        "del natronTestNode1436, natronTestNested1436\n", &err, 0);
    EXPECT_TRUE(ok) << err;
}

// A PyPlug whose getVersion() doesn't return a valid version number (a string, a negative int):
// getGroupInfos() cast PyLong_AsLong() to unsigned int without checking it, and the PyPlug got version
// 4294967295 (or 4294967294...), which takes precedence over every other version of that PyPlug (#1743).
namespace {
unsigned int
readPyPlugVersion(const std::string& moduleName,
                  const char* versionExpr)
{
    QTemporaryDir dir;
    EXPECT_TRUE( dir.isValid() );
    {
        QFile f( dir.path() + QString::fromUtf8("/%1.py").arg( QString::fromUtf8( moduleName.c_str() ) ) );
        EXPECT_TRUE( f.open(QIODevice::WriteOnly) );
        f.write( ( std::string("def getLabel():\n"
                               "    return 'BadVersion'\n"
                               "def getPluginID():\n"
                               "    return 'fr.inria.test.") + moduleName + "'\n"
                   "def getVersion():\n"
                   "    return " + versionExpr + "\n"
                   "def createInstance(app, group):\n"
                   "    pass\n" ).c_str() );
    }
    const std::string dirPath = dir.path().toStdString();
    std::string err;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\nsys.path.insert(0, r'" + dirPath + "')\n", &err, 0) ) << err;

    std::string pluginID, pluginLabel, iconFilePath, grouping, description;
    bool isToolset = false;
    unsigned int version = 0;
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getGroupInfos(dirPath + '/', moduleName, &pluginID, &pluginLabel, &iconFilePath, &grouping,
                                                                           &description, &isToolset, &version) );
    EXPECT_EQ( pluginID, "fr.inria.test." + moduleName );

    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("sys.path.remove(r'" + dirPath + "')\n"
                                                                                   "sys.modules.pop('" + moduleName + "', None)\n"
                                                                                   "del " + moduleName + "\n", &err, 0) ) << err;

    return version;
}
} // anonymous namespace

TEST(PyPlugInfos, InvalidVersion)
{
    EXPECT_EQ( readPyPlugVersion("NatronTestPyPlugStringVersion", "'2'"), 1u );
    EXPECT_EQ( readPyPlugVersion("NatronTestPyPlugNegativeVersion", "-2"), 1u );
    EXPECT_EQ( readPyPlugVersion("NatronTestPyPlugVersion3", "3"), 3u );
}

// The script files (AppInstance::loadPythonScript() for a script without createInstance(), and init.py and
// initGui.py, AppManager::findAndRunScriptFile()) go through runPythonScriptFile(): text that was already
// in the captured sys.stderr, or that a successful script writes there, is not taken for an error of the
// script (#1489).
TEST_F(PythonScriptTest, ScriptFileStderrIsNotAnError)
{
    runSimple("import sys\n"
              "sys.stderr.write('Traceback (most recent call last):\\nValueError: stale-1489\\n')\n");

    std::string err, output;
    testing::internal::CaptureStdout();
    bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::runPythonScriptFile("import sys\n"
                                                                           "sys.stderr.write('warning-1489\\n')\n"
                                                                           "print('out-1489')\n", &err, &output);
    std::string forwarded = testing::internal::GetCapturedStdout();

    EXPECT_TRUE(ok) << err;
    EXPECT_TRUE( err.empty() ) << err;
    EXPECT_NE( std::string::npos, output.find("out-1489") ) << output;
    EXPECT_NE( std::string::npos, output.find("warning-1489") ) << output;
    EXPECT_EQ( std::string::npos, output.find("stale-1489") ) << output;
    EXPECT_NE( std::string::npos, forwarded.find("stale-1489") ) << forwarded;
    EXPECT_TRUE( caughtStderr().empty() );
}

// A failing script file is reported with its traceback, without the whole script.
TEST_F(PythonScriptTest, ScriptFileExceptionIsAnError)
{
    std::string err;
    bool ok = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::runPythonScriptFile("natronTest1489 = 'script-text-1489'\n"
                                                                           "raise ValueError('boom-1489')\n", &err, 0);

    EXPECT_FALSE(ok);
    EXPECT_NE( std::string::npos, err.find("boom-1489") ) << err;
    EXPECT_NE( std::string::npos, err.find("Traceback") ) << err;
    EXPECT_EQ( std::string::npos, err.find("script-text-1489") ) << err;
    EXPECT_TRUE( caughtStderr().empty() );
    runSimple("del natronTest1489\n");
}

// AppInstance::loadPythonScript() with a script without createInstance(): stale text in the captured
// sys.stderr, or a warning written by the script, is not reported as "Failed to load" (the Tests are a
// background session: AppInstance::appendToScriptEditor() writes to stdout).
TEST_F(PythonScriptTest, LoadPythonScriptStderrIsNotAnError)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    QTemporaryDir dir;
    ASSERT_TRUE( dir.isValid() );
    QString path = QDir( dir.path() ).filePath( QString::fromUtf8("natronTest1489Warn.py") );
    {
        QFile f(path);
        ASSERT_TRUE( f.open(QIODevice::WriteOnly | QIODevice::Truncate) );
        f.write("import sys\nsys.stderr.write('warning-1489\\n')\n");
    }
    runSimple("import sys\n"
              "sys.stderr.write('Traceback (most recent call last):\\nValueError: stale-1489\\n')\n");

    testing::internal::CaptureStdout();
    bool ok = app->loadPythonScript( QFileInfo(path) );
    std::string forwarded = testing::internal::GetCapturedStdout();

    EXPECT_TRUE(ok);
    EXPECT_EQ( std::string::npos, forwarded.find("Failed to load") ) << forwarded;
    EXPECT_NE( std::string::npos, forwarded.find("warning-1489") ) << forwarded;
    EXPECT_TRUE( caughtStderr().empty() );

    // the directory that loadPythonScript() added to sys.path
    std::string err;
    const std::string cleanup =
        "import sys\n"
        "while '" + dir.path().toStdString() + "' in sys.path:\n"
        "    sys.path.remove('" + dir.path().toStdString() + "')\n";
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(cleanup, &err, 0) ) << err;
}

// AppInstance::loadPythonScript() with a script without createInstance() that raises: it fails, and the
// message has the exception, not the script (the Tests are a background session: on stderr).
TEST_F(PythonScriptTest, LoadPythonScriptExceptionIsAnError)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    QTemporaryDir dir;
    ASSERT_TRUE( dir.isValid() );
    QString path = QDir( dir.path() ).filePath( QString::fromUtf8("natronTest1489Raise.py") );
    {
        QFile f(path);
        ASSERT_TRUE( f.open(QIODevice::WriteOnly | QIODevice::Truncate) );
        f.write("natronTest1489Text = 'script-text-1489'\nraise ValueError('boom-1489')\n");
    }

    testing::internal::CaptureStderr();
    bool ok = app->loadPythonScript( QFileInfo(path) );
    std::string printed = testing::internal::GetCapturedStderr();

    EXPECT_FALSE(ok);
    EXPECT_NE( std::string::npos, printed.find("Failed to load") ) << printed;
    EXPECT_NE( std::string::npos, printed.find("boom-1489") ) << printed;
    EXPECT_EQ( std::string::npos, printed.find("script-text-1489") ) << printed;
    EXPECT_TRUE( caughtStderr().empty() );

    std::string err;
    const std::string cleanup =
        "import sys, __main__\n"
        "__main__.__dict__.pop('natronTest1489Text', None)\n"
        "while " + std::string("r'") + dir.path().toStdString() + "' in sys.path:\n"
        "    sys.path.remove(r'" + dir.path().toStdString() + "')\n";
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(cleanup, &err, 0) ) << err;
}

// A project whose afterProjectLoad callback names a function that the session doesn't define: the warning says so.
// It said "getFunctionArguments(): interpretPythonScript(import inspect ...) failed!" (#2272).
TEST(PythonCallback, UndefinedCallbackIsNamed)
{
    QTemporaryDir dir;
    ASSERT_TRUE( dir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // also when an ASSERT fails; destroyed before dir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    KnobStringPtr callback = std::dynamic_pointer_cast<KnobString>( project->getKnobByName("afterProjectLoad") );
    ASSERT_TRUE( bool(callback) );
    callback->setValue("natronTestNoSuchCallback");
    callback.reset();
    const QString path = dir.path() + QLatin1Char('/');
    QString savedPath;
    ASSERT_TRUE( project->saveProject( path, QString::fromUtf8("UndefinedCallback.ntp"), &savedPath, eProjectFileFormatText ) );

    testing::internal::CaptureStdout();
    const bool loaded = project->loadProject( path, QString::fromUtf8("UndefinedCallback.ntp") );
    const std::string output = testing::internal::GetCapturedStdout();
    EXPECT_TRUE(loaded) << output;
    EXPECT_NE( std::string::npos, output.find("Failed to get signature of onProjectLoaded callback: the natronTestNoSuchCallback callback is not defined") )
        << output;
}

// The signatures of callbacks checked on two threads at once, as a render thread checks a beforeFrameRender callback
// while the main thread checks the onParamChanged callback of a parameter that the callback set: each check gets the
// arguments of its own function. getFunctionArguments() stored the result of inspect.getfullargspec() in __main__ and
// read it back after the script, so that the other thread's check could overwrite it in between, and a callback was
// rejected with "Wrong signature" (seen in OfxInstanceChangedTest.ValueSetByARenderCallbackInABlockingRender on Windows).
// The short switch interval makes Python switch threads often, between the statements of the scripts.
TEST(PythonCallback, SignaturesCheckedOnTwoThreadsAtOnce)
{
    std::string error;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                     "import sys, __main__\n"
                     "__main__.natronTestSwitchInterval = sys.getswitchinterval()\n"
                     "sys.setswitchinterval(1e-6)\n"
                     "def natronTestThreeArgs(frame, thisNode, app):\n"
                     "    pass\n"
                     "def natronTestFiveArgs(thisParam, thisNode, thisGroup, app, userEdited):\n"
                     "    pass\n",
                     &error, 0) ) << error;
    constexpr int iterations = 500;
    std::atomic<int> wrong(0);
    std::atomic<int> failed(0);
    const auto check = [&wrong, &failed](const std::string & function, const std::vector<std::string> & expected) {
        for (int i = 0; i < iterations; ++i) {
            std::vector<std::string> args;
            std::string checkError;
            try {
                NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getFunctionArguments(function, &checkError, &args, true);
            } catch (const std::exception&) {
                ++failed;
                continue;
            }
            if ( !checkError.empty() ) {
                ++failed;
            } else if (args != expected) {
                ++wrong;
            }
        }
    };
    const std::vector<std::string> threeArgs = { "frame", "thisNode", "app" };
    const std::vector<std::string> fiveArgs = { "thisParam", "thisNode", "thisGroup", "app", "userEdited" };
    std::thread three( check, std::string("natronTestThreeArgs"), threeArgs );
    std::thread five( check, std::string("natronTestFiveArgs"), fiveArgs );
    three.join();
    five.join();
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                     "import sys, __main__\n"
                     "sys.setswitchinterval(__main__.natronTestSwitchInterval)\n"
                     "for name in ('natronTestSwitchInterval', 'natronTestThreeArgs', 'natronTestFiveArgs'):\n"
                     "    __main__.__dict__.pop(name, None)\n",
                     &error, 0) ) << error;
    EXPECT_EQ(0, failed.load()) << "checks that failed, of " << 2 * iterations;
    EXPECT_EQ(0, wrong.load()) << "checks that got the other function's arguments, of " << 2 * iterations;
}

// #2615: getAttrRecursive() kept a reference to every level of the name it looked up, so that the Python attribute of
// a node (app1.Group1, app1.Group1.Dot1) was never freed after the node was deleted, and for a Roto node its
// RotoContext and its shapes with it. It now returns a new reference to the attribute, the caller's, and keeps none to
// the levels above it, for a node in a group, a name that is not defined (it returns the last level that is), and an
// attribute computed on each access (a bound method), which only the returned reference keeps alive.
TEST(PythonAttrRecursive, KeepsNoReference)
{
    NatronTest::ProjectResetScope resetProject; // removes the nodes, also when an ASSERT fails
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, NatronTest::GroupInitialNodes::eNone);
    ASSERT_TRUE( bool(groupNode) );
    NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
    ASSERT_TRUE( bool(group) );
    NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT, group);
    ASSERT_TRUE( bool(dot) );
    const std::string appID = appPTR->getTopLevelInstance()->getAppIDString();
    const std::string groupName = appID + "." + groupNode->getFullyQualifiedName();
    const std::string dotName = appID + "." + dot->getFullyQualifiedName();
    ASSERT_EQ(groupName + "." + dot->getScriptName(), dotName);

    PythonGILLocker pgl;
    PyObject* mainModule = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getMainModule();
    bool defined = false;
    // the objects, and their reference counts before the lookups
    const PythonObjectRef appRef = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getAttrRecursive(appID, mainModule, &defined);
    PyObject* const appObj = appRef.get();
    ASSERT_TRUE(defined);
    const PythonObjectRef groupRef = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getAttrRecursive(groupName, mainModule, &defined);
    PyObject* const groupObj = groupRef.get();
    ASSERT_TRUE(defined);
    const PythonObjectRef dotRef = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getAttrRecursive(dotName, mainModule, &defined);
    PyObject* const dotObj = dotRef.get();
    ASSERT_TRUE(defined);
    const Py_ssize_t appCount = Py_REFCNT(appObj), groupCount = Py_REFCNT(groupObj), dotCount = Py_REFCNT(dotObj);
    {
        // the node in the group: a new reference to it, none to app1 or the group
        const PythonObjectRef found = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getAttrRecursive(dotName, mainModule, &defined);
        EXPECT_TRUE(defined);
        EXPECT_EQ( dotObj, found.get() );
        EXPECT_EQ( dotCount + 1, Py_REFCNT(dotObj) ) << "the reference of the caller";
        EXPECT_EQ( appCount, Py_REFCNT(appObj) );
        EXPECT_EQ( groupCount, Py_REFCNT(groupObj) );
    }
    EXPECT_EQ( dotCount, Py_REFCNT(dotObj) ) << "released with the PythonObjectRef";
    {
        // a name that is not defined: the group, the last level that is
        const PythonObjectRef found = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getAttrRecursive(groupName + ".NoSuchNode2615", mainModule, &defined);
        EXPECT_FALSE(defined);
        EXPECT_EQ( groupObj, found.get() );
        EXPECT_EQ( groupCount + 1, Py_REFCNT(groupObj) );
        EXPECT_EQ( appCount, Py_REFCNT(appObj) );
    }
    EXPECT_EQ( groupCount, Py_REFCNT(groupObj) );
    {
        // a bound method, a new object at each access: the returned reference is its only one
        const PythonObjectRef found = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::getAttrRecursive(dotName + ".getScriptName", mainModule, &defined);
        EXPECT_TRUE(defined);
        ASSERT_TRUE( found.get() );
        EXPECT_TRUE( PyCallable_Check( found.get() ) );
        EXPECT_EQ( 1, Py_REFCNT( found.get() ) );
        EXPECT_EQ( dotCount, Py_REFCNT(dotObj) - 1 ) << "the bound method holds the node";
    }
    EXPECT_EQ( dotCount, Py_REFCNT(dotObj) );
    EXPECT_EQ( groupCount, Py_REFCNT(groupObj) );
    EXPECT_EQ( appCount, Py_REFCNT(appObj) );
}
