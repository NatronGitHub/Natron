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

#ifndef NATRON_TESTS_TESTUTILS_H
#define NATRON_TESTS_TESTUTILS_H

// Helpers shared by the tests (Tests/*_Test.cpp): skipping a test, the plug-ins it needs, the nodes
// it creates and the project it changes, reading and writing files, OpenGL rendering, a deadlock watchdog,
// a joining thread and the death-test style. The helpers for the OFX test plug-ins are in OfxTestPlugin.h.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <regex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include <QByteArray>
#include <QtGlobal> // qputenv(), qunsetenv(), qInstallMessageHandler()
#include <QDir>
#include <QFile>
#include <QObject>
#include <QString>
#include <QStringList>

#include <gtest/gtest.h>

// RUNNING_ON_VALGRIND, where valgrind's header was there at build time (the Linux SDK, whose packages run the tests
// under valgrind)
#if defined(__has_include)
#if __has_include(<valgrind/valgrind.h>)
#include <valgrind/valgrind.h>
#endif
#endif

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Curve.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobGuiI.h"
#include "Engine/KnobTypes.h"
#include "Engine/LibraryBinary.h"
#include "Engine/LogEntry.h"
#include "Engine/MemoryPressure.h"
#include "Engine/Node.h"
#include "Engine/OverlaySupport.h"
#include "Engine/GPUContextPool.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/Settings.h"
#include "Engine/ViewerInstance.h"

namespace NatronTest {
// Whether the tests run under valgrind, which runs one thread at a time, for whole time slices: there, a race test
// whose thread loops without blocking while another one must progress gives it the turn, or the other one barely runs
// (false where valgrind's header was not there at build time). A short sleep always gives it; a yield may not, unless
// valgrind runs with its fair scheduler (--fair-sched=yes, as the package script does: tools/jenkins/common.sh).
inline bool
runningOnValgrind()
{
#ifdef RUNNING_ON_VALGRIND

    return RUNNING_ON_VALGRIND != 0;
#else

    return false;
#endif
}

// The name of the current test, "Suite.Name" (empty outside a test, e.g. in an environment set-up)
inline std::string
currentTestName()
{
    const testing::TestInfo* info = testing::UnitTest::GetInstance()->current_test_info();

    return info ? std::string( info->test_suite_name() ) + '.' + info->name() : std::string();
}

// For the scope of the object, death tests run in a new process ("threadsafe"), not in a fork() of this one, which
// has threads (on Windows, the only style)
class ThreadsafeDeathTests
{
public:
    ThreadsafeDeathTests()
        : _style( GTEST_FLAG_GET(death_test_style) )
    {
        GTEST_FLAG_SET(death_test_style, "threadsafe");
    }

    ~ThreadsafeDeathTests()
    {
        GTEST_FLAG_SET(death_test_style, _style);
    }

    ThreadsafeDeathTests(const ThreadsafeDeathTests&) = delete;
    ThreadsafeDeathTests& operator=(const ThreadsafeDeathTests&) = delete;
    ThreadsafeDeathTests(ThreadsafeDeathTests&&) = delete;
    ThreadsafeDeathTests& operator=(ThreadsafeDeathTests&&) = delete;

private:
    const std::string _style;
};

// Says that the current test did not run, and why: google-test reports it as skipped ("[  SKIPPED ]",
// with the reason), not as passed, unless it also failed. GTEST_SKIP() returns only from this function,
// so the caller must return too, as must every helper that calls it (they return false, or true for
// skipped()), up to the test: the code after a skip would still run, and its failures would count.
// From a fixture's SetUp(), the test body does not run.
inline void
skip(const std::string& reason)
{
    GTEST_SKIP() << reason;
}

// Says that a part of the current test did not run, and why; the rest of the test runs.
inline void
skipPart(const std::string& reason)
{
    std::cerr << "[  PARTIAL  ] " << currentTestName() << ": part not run: " << reason << std::endl;
}

// The budget of the tests that check that an operation stays linear in the size of the graph (#2215), in one place:
// the cost of the operation is measured on a graph of some size, and on one kGrowthSizeRatio times larger. The cost
// may grow twice as fast as the size: kGrowthSizeRatio times if linear, kGrowthSizeRatio^2 times if quadratic. Most
// of these tests count (render args set up, RoD requests, names read...): a count, unlike a time, can't make the test
// fail on a loaded machine. The one that times (OperationCost.ReadingAParameterIsLinear) compares times in
// microseconds, which a loaded machine can still change: it runs only in TestsPerf, alone.
constexpr int kGrowthSizeRatio = 10;

inline testing::AssertionResult
growsLinearly(unsigned long long smallCount,
              unsigned long long largeCount)
{
    const unsigned long long budget = 2ULL * kGrowthSizeRatio * smallCount;

    if (smallCount == 0) {
        return testing::AssertionFailure() << "nothing was counted on the small graph";
    }
    if (largeCount > budget) {
        return testing::AssertionFailure() << "the count went from " << smallCount << " to " << largeCount
               << " for a graph " << kGrowthSizeRatio << " times larger (budget: " << budget
               << ")";
    }

    return testing::AssertionSuccess();
}

// why the host doesn't offer the plug-in for new nodes; empty if it does
inline std::string
notOfferedReason(const NATRON_NAMESPACE::Plugin& plugin)
{
    std::string reason;

    plugin.isOffered(&reason);

    return reason;
}

// true if the host loaded a plug-in with that ID (any version)
inline bool
isPluginAvailable(const std::string& pluginID)
{
    try {
        NATRON_NAMESPACE::Plugin* p = NATRON_NAMESPACE::appPTR->getPluginBinary(QString::fromUtf8( pluginID.c_str() ), -1, -1, false);

        // offered too: a plug-in that can't render on this host is registered, but makes no new node
        // (Plugin::isOffered())
        return p && p->getLibraryBinary() && p->isOffered();
    } catch (...) {
        return false;
    }
}

// false, and the test is skipped, if one of the plug-ins was not loaded: the skip message names each one that is
// missing. bundle says where they come from, e.g. "openfx-misc".
[[nodiscard]] inline bool
requirePlugins(const std::vector<const char*>& pluginIDs,
               const char* bundle)
{
    std::string missing;
    int missingCount = 0;

    for (const char * id : pluginIDs) {
        if ( !isPluginAvailable(id) ) {
            missing += (missingCount ? ", " : "") + std::string(id);
            ++missingCount;
        }
    }
    if (missingCount) {
        skip( std::string(missingCount == 1 ? "plug-in " : "plug-ins ") + missing + " not found (needs " + bundle +
              " in OFX_PLUGIN_PATH)" );

        return false;
    }

    return true;
}

[[nodiscard]] inline bool
requirePlugins(std::initializer_list<const char*> pluginIDs,
               const char* bundle)
{
    return requirePlugins(std::vector<const char*>(pluginIDs), bundle);
}

// The plug-ins that a Tracker node needs: it creates internal Transform and CornerPin nodes, of openfx-misc
constexpr const char* kTrackerPluginIDs[] = { PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_CORNERPIN };

// true if the host loaded the plug-ins that a Tracker node needs (kTrackerPluginIDs)
inline bool
areTrackerPluginsAvailable()
{
    for (const char * id : kTrackerPluginIDs) {
        if ( !isPluginAvailable(id) ) {
            return false;
        }
    }

    return true;
}

// requirePlugins() for a test that makes a Tracker node: false, and the test is skipped, if one of the plug-ins it
// needs (kTrackerPluginIDs) or of otherPluginIDs (from openfx-misc too) was not loaded
[[nodiscard]] inline bool
requireTrackerPlugins(std::initializer_list<const char*> otherPluginIDs = {})
{
    std::vector<const char*> pluginIDs( std::begin(kTrackerPluginIDs), std::end(kTrackerPluginIDs) );

    pluginIDs.insert( pluginIDs.end(), otherPluginIDs.begin(), otherPluginIDs.end() );

    return requirePlugins(pluginIDs, "openfx-misc");
}

// false, and the test is skipped, if the session has no OpenColorIO configuration: OCIO was not set when the tests
// started, and the preference names no configuration that Natron finds (none in a build tree, whose bundled
// configurations are only installed). Not the OCIO variable now: Natron sets it to the configuration of the projects,
// which may be the small configuration of other tests. The OpenColorIO plug-ins keep the configuration of their first
// description in the process, so a test that picks one of their colorspaces needs this one.
[[nodiscard]] inline bool
requireOcioConfig()
{
    const NATRON_NAMESPACE::SettingsPtr settings = NATRON_NAMESPACE::appPTR->getCurrentSettings();
    QString error;

    if ( settings->getOcioEnvAtStartup().isEmpty() &&
         settings->resolveOcioConfig(settings->getOcioConfigForNewProjects(), 0, &error).isEmpty() ) {
        skip("needs an OCIO configuration (set OCIO)");

        return false;
    }

    return true;
}

// Whether a new Group node gets its Input and Output nodes, as in the GUI
enum class GroupInitialNodes
{
    eCreate,
    eNone
};

// Creates a node in group (by default, the project of the top-level app): without undo/redo command,
// without connecting it and without opening its settings panel.
inline NATRON_NAMESPACE::NodePtr
createNode(const std::string& pluginID,
           NATRON_NAMESPACE::NodeCollectionPtr group = NATRON_NAMESPACE::NodeCollectionPtr(),
           GroupInitialNodes initialNodes = GroupInitialNodes::eCreate)
{
    NATRON_NAMESPACE::AppInstancePtr app = NATRON_NAMESPACE::appPTR->getTopLevelInstance();

    if (!group) {
        group = app->getProject();
    }
    NATRON_NAMESPACE::CreateNodeArgs args(pluginID, group);
    args.setProperty<bool>(kCreateNodeArgsPropNodeGroupDisableCreateInitialNodes, initialNodes == GroupInitialNodes::eNone);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);

    return app->createNode(args);
}

// The input of node whose label is label; -1, and the test fails, if none. Node::connectInput() and
// replaceInput() require a valid input (asserted): check the result first.
inline int
inputNamed(const NATRON_NAMESPACE::NodePtr& node,
           const std::string& label)
{
    for (int i = 0; i < node->getNInputs(); ++i) {
        if (node->getInputLabel(i) == label) {
            return i;
        }
    }
    ADD_FAILURE() << node->getScriptName_mt_safe() << " (" << node->getPluginID() << ") has no input " << label;

    return -1;
}

// The Viewer plug-in is not registered in background mode (AppManager::loadBuiltinNodePlugins()): the tests register
// it, for internal use only, and create the Viewer out of the project (in the project, AppInstance::createNode() keeps
// the Viewers of background mode without a node).
inline NATRON_NAMESPACE::NodePtr
createHeadlessViewer(const NATRON_NAMESPACE::AppInstancePtr& app)
{
    static NATRON_NAMESPACE::Plugin* plugin = 0;

    if (!plugin) {
        try {
            plugin = NATRON_NAMESPACE::appPTR->getPluginBinary(QString::fromUtf8(PLUGINID_NATRON_VIEWER), -1, -1, false);
        } catch (const std::exception &) {
        }
    }

    if (!plugin) {
        std::map<std::string, void (*)()> functions;
        functions.insert(std::make_pair("BuildEffect", (void (*)()) & NATRON_NAMESPACE::ViewerInstance::BuildEffect));
        plugin = NATRON_NAMESPACE::appPTR->registerPlugin(QString(), QStringList() << QString::fromUtf8("Other") << QString::fromUtf8("Test"),
                                                          QString::fromUtf8(PLUGINID_NATRON_VIEWER), QString::fromUtf8("TestViewer"),
                                                          QString(), QStringList(), false, false, new NATRON_NAMESPACE::LibraryBinary(functions), false,
                                                          NATRON_NAMESPACE::ViewerInstance::kMajorVersion, NATRON_NAMESPACE::ViewerInstance::kMinorVersion, false);
        plugin->setForInternalUseOnly(true);
    }

    NATRON_NAMESPACE::CreateNodeArgs args(PLUGINID_NATRON_VIEWER, app->getProject());
    args.setProperty<bool>(kCreateNodeArgsPropOutOfProject, true);
    args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);

    return app->createNode(args);
}

// The nodes of a test, destroyed when it ends (in the reverse order), also when an ASSERT fails, so that
// they don't stay in the project that the next tests use.
class NodeScope
{
public:
    NodeScope() = default;
    NodeScope(const NodeScope&) = delete;
    NodeScope& operator=(const NodeScope&) = delete;

    // a destructor must not throw (C.36, C.37): a failure, whatever its type, is reported as a test failure
    ~NodeScope()
    {
        for (std::vector<NATRON_NAMESPACE::NodePtr>::reverse_iterator it = _nodes.rbegin(); it != _nodes.rend(); ++it) {
            try {
                (*it)->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
            } catch (const std::exception& e) {
                ADD_FAILURE() << "destroying node " << (*it)->getScriptName_mt_safe() << ": " << e.what();
            } catch (...) {
                ADD_FAILURE() << "destroying node " << (*it)->getScriptName_mt_safe() << ": unknown exception";
            }
        }
    }

    // createNode(), and the node is destroyed with the scope
    NATRON_NAMESPACE::NodePtr create(const std::string& pluginID,
                                     const NATRON_NAMESPACE::NodeCollectionPtr& group = NATRON_NAMESPACE::NodeCollectionPtr())
    {
        return add( createNode(pluginID, group) );
    }

    // node (if not null) is destroyed with the scope
    NATRON_NAMESPACE::NodePtr add(const NATRON_NAMESPACE::NodePtr& node)
    {
        if (node) {
            _nodes.push_back(node);
        }

        return node;
    }

private:
    std::vector<NATRON_NAMESPACE::NodePtr> _nodes;
};

// Resets the project of the top-level app when the test ends, also when an ASSERT fails, so that the next
// tests get an untitled empty project (e.g. not one in a removed directory).
struct ProjectResetScope
{
    ProjectResetScope() = default;
    ProjectResetScope(const ProjectResetScope&) = delete;
    ProjectResetScope& operator=(const ProjectResetScope&) = delete;

    // a destructor must not throw (C.36, C.37): a failure, whatever its type, is reported as a test failure
    ~ProjectResetScope()
    {
        try {
            NATRON_NAMESPACE::appPTR->getTopLevelInstance()->getProject()->resetProject();
        } catch (const std::exception& e) {
            ADD_FAILURE() << "resetting the project: " << e.what();
        } catch (...) {
            ADD_FAILURE() << "resetting the project: unknown exception";
        }
    }
};

// Starts from an empty project (other tests may have left nodes in it) with a 16x16 format, so that renders are
// quick, and resets the project when the test ends, also when an ASSERT fails. A generator's RoD is the project
// format: with the default HD format, each render of a chain of 5000 filters took minutes (DeepGraphRender_Test).
class SmallProjectScope
{
public:
    // formatName names the project format, e.g. the test suite
    explicit SmallProjectScope(const char* formatName)
        : project( NATRON_NAMESPACE::appPTR->getTopLevelInstance()->getProject() )
    {
        project->reset(false, true);
        // setOrAddProjectFormat() only changes the format if it may be auto-set, a user setting
        project->setAutoSetProjectFormatEnabled(true);
        project->setOrAddProjectFormat( NATRON_NAMESPACE::Format(0, 0, 16, 16, formatName, 1.) );
    }

    SmallProjectScope(const SmallProjectScope&) = delete;
    SmallProjectScope& operator=(const SmallProjectScope&) = delete;

    // a destructor must not throw (C.36, C.37): a failure, whatever its type, is reported as a test failure
    ~SmallProjectScope()
    {
        try {
            project->reset(false, true);
        } catch (const std::exception& e) {
            ADD_FAILURE() << "resetting the project: " << e.what();
        } catch (...) {
            ADD_FAILURE() << "resetting the project: unknown exception";
        }
    }

    const NATRON_NAMESPACE::ProjectPtr project;
};

// The environment of a test's PyPlugs, which are in pyPlugDir, restored when the scope ends, also when an ASSERT fails:
// the preference "loadFromPyFile", NATRON_PLUGIN_PATH (pyPlugDir meanwhile), pyPlugDir on the Python path (and no
// bytecode written meanwhile: sys.dont_write_bytecode), and the
// modules of the PyPlugs (moduleName and those of registerPyPlug()), which are unloaded. The plug-ins that
// registerPyPlug() registered are deactivated: there is no way to unregister a plug-in. Their nodes must be gone first
// (e.g. a ProjectResetScope declared after this scope).
class ScopedPyPlugTestEnv
{
public:
    explicit ScopedPyPlugTestEnv(const QString& pyPlugDir,
                                 const QString& moduleName = QString())
        : _pyPlugDir( pyPlugDir.toStdString() )
        , _loadFromPyFile( std::dynamic_pointer_cast<NATRON_NAMESPACE::KnobBool>( NATRON_NAMESPACE::appPTR->getCurrentSettings()->getKnobByName("loadFromPyFile") ) )
        , _oldLoadFromPyFile( _loadFromPyFile ? _loadFromPyFile->getValue() : true )
        , _oldPluginPath( qgetenv(NATRON_PLUGIN_PATH_ENV_VAR) )
        , _hadPluginPath( qEnvironmentVariableIsSet(NATRON_PLUGIN_PATH_ENV_VAR) )
    {
        if ( !moduleName.isEmpty() ) {
            _moduleNames.push_back( moduleName.toStdString() );
        }
        std::string err, output;
        // no bytecode: a test that rewrites a PyPlug with another version, of the same size in the same second, would
        // import the bytecode of the previous one (CI writes bytecode)
        _sysPathSet = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys\nsys.path.insert(0, r'" + _pyPlugDir + "')\n"
                                                                                       "sys.__dict__.setdefault('_natronTestDontWriteBytecode', []).append(sys.dont_write_bytecode)\n"
                                                                                       "sys.dont_write_bytecode = True\n", &err, &output);
        qputenv( NATRON_PLUGIN_PATH_ENV_VAR, pyPlugDir.toUtf8() );
    }

    ScopedPyPlugTestEnv(const ScopedPyPlugTestEnv&) = delete;
    ScopedPyPlugTestEnv& operator=(const ScopedPyPlugTestEnv&) = delete;

    // a destructor must not throw (C.36, C.37): a failure, whatever its type, is reported as a test failure
    ~ScopedPyPlugTestEnv()
    {
        try {
            for (NATRON_NAMESPACE::Plugin * plugin : _plugins) {
                plugin->setActivated(false);
            }
            if (_hadPluginPath) {
                qputenv(NATRON_PLUGIN_PATH_ENV_VAR, _oldPluginPath);
            } else {
                qunsetenv(NATRON_PLUGIN_PATH_ENV_VAR);
            }
            if (_loadFromPyFile) {
                _loadFromPyFile->setValue(_oldLoadFromPyFile);
            }
            std::string script = "import sys\n";
            if (_sysPathSet) {
                script += "if r'" + _pyPlugDir + "' in sys.path:\n    sys.path.remove(r'" + _pyPlugDir + "')\n"
                          "sys.dont_write_bytecode = sys._natronTestDontWriteBytecode.pop()\n";
            }
            for (const std::string& moduleName : _moduleNames) {
                script += "sys.modules.pop('" + moduleName + "', None)\n";
            }
            std::string err, output;
            if ( !NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, &output) ) {
                ADD_FAILURE() << "restoring the Python path and modules: " << err;
            }
        } catch (const std::exception& e) {
            ADD_FAILURE() << "restoring the PyPlug environment: " << e.what();
        } catch (...) {
            ADD_FAILURE() << "restoring the PyPlug environment: unknown exception";
        }
    }

    bool isValid() const
    {
        return _sysPathSet && bool(_loadFromPyFile);
    }

    void setLoadFromPyFile(bool value)
    {
        _loadFromPyFile->setValue(value);
    }

    // Registers the PyPlug <pyPlugDir>/<moduleName>.py as the plug-in pluginID, a toolset if toolset (then imported, as
    // the PyPlug scan imports the toolsets at startup; a PyPlug is imported when its node is created), with the major
    // version that its getVersion() returns. It replaces a plug-in registered before with the same ID and version (that
    // of a previous test, deactivated). Null on failure.
    NATRON_NAMESPACE::Plugin* registerPyPlug(const std::string& pluginID,
                                             const std::string& moduleName,
                                             bool toolset = false,
                                             int version = 1)
    {
        // The import system caches the directory listing, which a file written in the same clock tick as the previous
        // import from this directory may not be in (#2431)
        std::string err;
        if ( !NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import importlib\nimportlib.invalidate_caches()\n", &err, 0) ) {
            ADD_FAILURE() << "importlib.invalidate_caches(): " << err;

            return nullptr;
        }
        const QString dir = QString::fromUtf8( _pyPlugDir.c_str() ) + QLatin1Char('/');
        const QString module = QString::fromUtf8( moduleName.c_str() );
        NATRON_NAMESPACE::Plugin* plugin = NATRON_NAMESPACE::appPTR->registerPlugin( dir, QStringList() << QString::fromUtf8("Other") << QString::fromUtf8("Test"),
                                                                                     QString::fromUtf8( pluginID.c_str() ), module, QString(), QStringList(),
                                                                                     false, false, 0, false, version, 0, false, true );
        if (!plugin) {
            ADD_FAILURE() << "could not register " << pluginID;

            return nullptr;
        }
        plugin->setPythonModule(dir + module);
        plugin->setToolsetScript(toolset);
        _plugins.push_back(plugin);
        _moduleNames.push_back(moduleName);
        if ( toolset && !NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import " + moduleName + "\n", &err, 0) ) {
            ADD_FAILURE() << "import " << moduleName << ": " << err;

            return nullptr;
        }

        return plugin;
    }

private:
    const std::string _pyPlugDir;
    const NATRON_NAMESPACE::KnobBoolPtr _loadFromPyFile;
    const bool _oldLoadFromPyFile;
    const QByteArray _oldPluginPath;
    const bool _hadPluginPath;
    bool _sysPathSet = false;
    std::vector<std::string> _moduleNames;
    std::vector<NATRON_NAMESPACE::Plugin*> _plugins;
};

// The contents of the file, or a null QByteArray if it can't be read
inline QByteArray
readFile(const QString& path)
{
    QFile file(path);

    if ( !file.open(QIODevice::ReadOnly) ) {
        return QByteArray();
    }

    return file.readAll();
}

// Writes contents to the file, replacing it; false if it could not be written completely
[[nodiscard]] inline bool
writeFile(const QString& path,
          const QByteArray& contents)
{
    QFile file(path);

    return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && (file.write(contents) == contents.size());
}

// Makes the header of a project file saved as text by this Natron say that Natron 2.5 saved it
// (Project::isLoadingProjectOlderThan26()), and only the header: false if the saved Natron version is not found once
[[nodiscard]] inline bool
markHeaderSavedByNatron25(QByteArray* contents)
{
    const QByteArray thisMinor = "<VersionMinor>" + QByteArray::number(NATRON_VERSION_MINOR) + "</VersionMinor>";

    if ( (NATRON_VERSION_MAJOR != 2) || (contents->count(thisMinor) != 1) ) {
        return false;
    }
    contents->replace( thisMinor, QByteArray("<VersionMinor>5</VersionMinor>") );

    return true;
}

// Makes the contents of a project file saved as text by this Natron those of a project saved by Natron 2.5: its header
// (markHeaderSavedByNatron25()), and its nodes, whose archive has the version of Natron 2.5, 15, without the fields of
// the later versions (NodeSerialization::isSavedByNatron26OrLater() is false). False if the saved Natron version is not
// found once, or if there is no node.
[[nodiscard]] inline bool
markSavedByNatron25(QByteArray* contents)
{
    std::string text = contents->toStdString();
    // the first node of the archive has the version of the class
    const std::regex nodeClass("(<item class_id=\"[0-9]+\" tracking_level=\"0\" version=\")[0-9]+(\">\\s*<Plugin_label>)");
    if ( !std::regex_search(text, nodeClass) ) {
        return false;
    }
    text = std::regex_replace(text, nodeClass, "$0115$02", std::regex_constants::format_first_only);
    text = std::regex_replace( text, std::regex("<(ConvertedPyPlug[A-Za-z]*|SubGraphEditable)>[^<]*</\\1>|<(ConvertedPyPlug[A-Za-z]*|SubGraphEditable)/>"),
                               std::string() );
    *contents = QByteArray( text.c_str(), (int)text.size() );

    return markHeaderSavedByNatron25(contents);
}

// The number of entries of the error log (AppManager::getErrorLog_mt_safe()) whose message contains text
inline int
errorLogCount(const std::string& text)
{
    std::list<NATRON_NAMESPACE::LogEntry> entries;
    NATRON_NAMESPACE::appPTR->getErrorLog_mt_safe(&entries);
    const QString t = QString::fromUtf8( text.c_str() );
    int n = 0;
    for (const NATRON_NAMESPACE::LogEntry& e : entries) {
        if ( e.message.contains(t) ) {
            ++n;
        }
    }

    return n;
}

// saveNode() and loadNode() exist only in the tests that include Engine/NodeSerialization.h,
// <boost/archive/xml_iarchive.hpp> and <boost/archive/xml_oarchive.hpp> before this file (or before OfxTestPlugin.h,
// which includes it): elsewhere, NatronTest::saveNode is undeclared.
#if defined(NODESERIALIZATION_H) && defined(BOOST_ARCHIVE_XML_IARCHIVE_HPP) && defined(BOOST_ARCHIVE_XML_OARCHIVE_HPP)
// The node saved as in a project (XML)
inline std::string
saveNode(const NATRON_NAMESPACE::NodePtr& node)
{
    std::stringstream ss;
    {
        NATRON_NAMESPACE::NodeSerialization s(node);
        boost::archive::xml_oarchive oArchive(ss);
        oArchive << boost::serialization::make_nvp("Node", s);
    }

    return ss.str();
}

// The node that saveNode() saved in xml
inline NATRON_NAMESPACE::NodeSerializationPtr
loadNode(const std::string& xml)
{
    std::stringstream ss(xml);
    NATRON_NAMESPACE::NodeSerializationPtr loaded = std::make_shared<NATRON_NAMESPACE::NodeSerialization>();
    {
        boost::archive::xml_iarchive iArchive(ss);
        iArchive >> boost::serialization::make_nvp("Node", *loaded);
    }

    return loaded;
}
#endif

#ifdef KNOB_SERIALIZATION_VERSION
// (for the tests that include Engine/KnobSerialization.h first)
// xml (a saved node or project) as if it had no option IDs of its keyframes: the keyframe strings ("KeyframeStrings")
// of the Choice params are empty, which loads them by their indices, as the files of Natron 2.5 (KnobSerialization 14)
// load (KnobChoice::restoreKeyframeOptions()). The files of Natron 2.5 have no such element, and save the strings of the
// String params in another one ("StringsAnimation", with class information): the tests of the older readers load files
// that Natron 2.5 saved (Tests/data/StringAnimation-2.5.ntp).
inline std::string
withoutKeyframeIDs(std::string xml)
{
    const std::string start("<KeyframeStrings>"), end("</KeyframeStrings>"), choiceType("<Type>Choice</Type>");
    const std::string empty("<count>0</count><item_version>0</item_version>");
    int choices = 0;
    for (std::size_t pos = xml.find(start); pos != std::string::npos; pos = xml.find(start, pos + 1)) {
        // the type of the param, before its values
        const std::size_t type = xml.rfind("<Type>", pos);
        if ( (type == std::string::npos) || (xml.compare(type, choiceType.size(), choiceType) != 0) ) {
            continue;
        }
        const std::size_t e = xml.find(end, pos);
        if (e == std::string::npos) {
            ADD_FAILURE() << "unterminated " << start;

            return xml;
        }
        xml.replace( pos + start.size(), e - pos - start.size(), empty );
        ++choices;
    }
    if (choices == 0) {
        ADD_FAILURE() << "no Choice param";
    }

    return xml;
}
#endif // KNOB_SERIALIZATION_VERSION

// false, and the test is skipped, if OpenGL rendering can't be enabled: no OpenGL renderer that can render. The
// software renderers (e.g. Mesa's llvmpipe on the Linux CI) are refused unless NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER=1
// (OpenGLRenderers::softwareAllowed(), #2083): then Settings::isOpenGLRenderingEnabled() is
// always false.
[[nodiscard]] inline bool
requireOpenGLRendering()
{
    if ( !NATRON_NAMESPACE::appPTR->hasOpenGLForRequirements(NATRON_NAMESPACE::eOpenGLRequirementsTypeRendering) ||
         NATRON_NAMESPACE::appPTR->getOpenGLRenderers().empty() ) {
        skip("no OpenGL renderer can be used for OpenGL rendering");

        return false;
    }

    return true;
}

// false, and the test is skipped, if OpenCL rendering can't be used: no OpenCL device that can render. The CPU devices
// (e.g. PoCL on the Linux CI) are refused unless NATRON_OPENCL_ALLOW_CPU_DEVICE=1 is set before the tests start.
[[nodiscard]] inline bool
requireOpenCLRendering()
{
    const NATRON_NAMESPACE::GPUApiBackend* backend = NATRON_NAMESPACE::appPTR->getGPUBackend(NATRON_NAMESPACE::GPUApi::OpenCL);
    if (!backend) {
        skip("this build has no OpenCL rendering");

        return false;
    }
    if ( !backend->hasUsableDevice() ) {
        skip( backend->devices().empty() ? "no OpenCL device" :
              "no OpenCL GPU (NATRON_OPENCL_ALLOW_CPU_DEVICE=1 allows the CPU devices)" );

        return false;
    }

    return true;
}

// The GPU API order list with api above the CPU (at its default place among those that are), or without it: not used, also
// by a plug-in that can't render on the CPU
inline std::string
withGPUApi(const std::string& list,
           NATRON_NAMESPACE::GPUApi api,
           bool allow)
{
    namespace List = NATRON_NAMESPACE::GPUApiList;
    std::vector<std::string> ret;
    for ( const QString& e : QString::fromStdString( list.empty() ? List::defaultList() : list ).split( QLatin1Char(',') ) ) {
        ret.push_back( e.trimmed().toStdString() );
    }
    const auto found = std::find( ret.begin(), ret.end(), NATRON_NAMESPACE::gpuApiName(api) );
    if ( allow && ( found < std::find(ret.begin(), ret.end(), List::kCPU) ) ) {
        return list;
    }
    if ( found != ret.end() ) {
        ret.erase(found);
    }
    if (!allow) {
        return List::join(ret);
    }
    // before the first entry above the CPU that comes after api by default, or the CPU
    const auto place = std::find_if(ret.begin(), ret.end(), [api](const std::string & e) {
        for (NATRON_NAMESPACE::GPUApi other : NATRON_NAMESPACE::gpuApis()) {
            if ( e == NATRON_NAMESPACE::gpuApiName(other) ) {
                return other > api;
            }
        }

        return e == List::kCPU;
    });
    ret.insert( place, NATRON_NAMESPACE::gpuApiName(api) );

    return List::join(ret);
}

// The lines of NATRON_GPU_RENDER_LOG=1 (logGPURender(), logGPURenderFailed()) for the lifetime of the object
struct ScopedGPURenderLog
{
    ScopedGPURenderLog() { NATRON_NAMESPACE::setGPURenderLogForTests(true); }

    ~ScopedGPURenderLog() { NATRON_NAMESPACE::setGPURenderLogForTests(false); }

    ScopedGPURenderLog(const ScopedGPURenderLog&) = delete;
    ScopedGPURenderLog& operator=(const ScopedGPURenderLog&) = delete;
};

// Allows or refuses a GPU API (OpenGL by default) for the lifetime of the object, in Preferences > GPU Rendering: above
// the CPU in the GPU API order, or not in it, with GPU Rendering enabled. The tests run in the background, where GPU Rendering
// is off by default: then the first object refuses the other APIs.
// Changing GPU Rendering deletes the OpenFX plug-in load cache (Settings::onKnobValueChanged() calls
// AppManager::clearPluginsLoadedCache()). The cache files are saved first and written back afterwards:
// the TestsOfxCache test (Tests/CMakeLists.txt) runs on the cache written by the full Tests run.
class ScopedGPURendering
{
public:
    explicit ScopedGPURendering(NATRON_NAMESPACE::Settings::EnableOpenGLEnum value = NATRON_NAMESPACE::Settings::eEnableOpenGLEnabled,
                                NATRON_NAMESPACE::GPUApi api = NATRON_NAMESPACE::GPUApi::OpenGL)
        : _rendering( dynamic_cast<NATRON_NAMESPACE::KnobChoice*>( NATRON_NAMESPACE::appPTR->getCurrentSettings()->getKnobByName("enableGPURendering").get() ) )
        , _order( dynamic_cast<NATRON_NAMESPACE::KnobString*>( NATRON_NAMESPACE::appPTR->getCurrentSettings()->getKnobByName(kGPUApiOrderKnobName).get() ) )
        , _savedRendering(0)
        , _ofxCacheFiles()
    {
        if (!_rendering || !_order) {
            ADD_FAILURE() << "no GPU preferences";

            return;
        }
        const QDir dir( ofxCacheDirPath() );
        const QStringList files = dir.entryList(QDir::Files);
        for (int i = 0; i < files.size(); ++i) {
            QFile f( dir.absoluteFilePath(files[i]) );
            if ( f.open(QIODevice::ReadOnly) ) {
                _ofxCacheFiles[files[i]] = f.readAll();
            }
        }
        _savedRendering = _rendering->getValue();
        _savedOrder = _order->getValue();
        const bool off = (_savedRendering != (int)NATRON_NAMESPACE::Settings::eEnableOpenGLEnabled);
        _order->setValue( withGPUApi( off ? NATRON_NAMESPACE::GPUApiList::kCPU : _savedOrder, api,
                                                                 value == NATRON_NAMESPACE::Settings::eEnableOpenGLEnabled ) );
        _rendering->setValue( (int)NATRON_NAMESPACE::Settings::eEnableOpenGLEnabled );
    }

    ScopedGPURendering(const ScopedGPURendering&) = delete;
    ScopedGPURendering& operator=(const ScopedGPURendering&) = delete;

    ~ScopedGPURendering()
    {
        if (!_rendering || !_order) {
            return;
        }
        try {
            _rendering->setValue(_savedRendering);
            _order->setValue(_savedOrder);
        } catch (const std::exception& e) {
            ADD_FAILURE() << "restoring the GPU rendering preference: " << e.what();
        }
        if ( _ofxCacheFiles.empty() ) {
            return;
        }
        const QDir dir( ofxCacheDirPath() );
        dir.mkpath( QString::fromUtf8(".") );
        for (std::map<QString, QByteArray>::const_iterator it = _ofxCacheFiles.begin(); it != _ofxCacheFiles.end(); ++it) {
            QFile f( dir.absoluteFilePath(it->first) );
            if ( f.open(QIODevice::WriteOnly | QIODevice::Truncate) ) {
                f.write(it->second);
            }
        }
    }

    bool isEnabled() const
    {
        return NATRON_NAMESPACE::appPTR->getCurrentSettings()->isOpenGLRenderingEnabled();
    }

private:
    static QString ofxCacheDirPath()
    {
        return NATRON_NAMESPACE::appPTR->getDiskCacheLocation() + QString::fromUtf8("/OFXLoadCache");
    }

    NATRON_NAMESPACE::KnobChoice* _rendering;
    NATRON_NAMESPACE::KnobString* _order;
    int _savedRendering;
    std::string _savedOrder;
    std::map<QString, QByteArray> _ofxCacheFiles;
};

typedef ScopedGPURendering ScopedOpenGLRendering;

// Puts api above the CPU in the GPU API order of a node, or removes it, starting from the one that applies to it. False if the
// node has no such parameter.
[[nodiscard]] inline bool
allowGPUApi(const NATRON_NAMESPACE::NodePtr& node,
            NATRON_NAMESPACE::GPUApi api,
            bool allow)
{
    NATRON_NAMESPACE::KnobStringPtr order = std::dynamic_pointer_cast<NATRON_NAMESPACE::KnobString>( node->getKnobByName(kGPUApiOrderKnobName) );
    if (!order) {
        return false;
    }
    order->setValue( withGPUApi(node->getGPUApiOrderList(), api, allow) );

    return true;
}

// The same for a plug-in, in the Preferences, for the lifetime of the object
class ScopedPluginGPUApi
{
public:
    ScopedPluginGPUApi(const std::string& pluginID,
                       NATRON_NAMESPACE::GPUApi api,
                       bool allow)
        : _pluginID(pluginID)
        , _saved( NATRON_NAMESPACE::appPTR->getCurrentSettings()->getPluginGPUApiOrder(pluginID) )
    {
        const NATRON_NAMESPACE::SettingsPtr settings = NATRON_NAMESPACE::appPTR->getCurrentSettings();
        settings->setPluginGPUApiOrder( pluginID, withGPUApi(_saved.empty() ? settings->getGPUApiOrder() : _saved, api, allow) );
    }

    ScopedPluginGPUApi(const ScopedPluginGPUApi&) = delete;
    ScopedPluginGPUApi& operator=(const ScopedPluginGPUApi&) = delete;

    ~ScopedPluginGPUApi()
    {
        NATRON_NAMESPACE::appPTR->getCurrentSettings()->setPluginGPUApiOrder(_pluginID, _saved);
    }

private:
    std::string _pluginID;
    std::string _saved;
};

// Makes the memory pressure monitor of the node cache (MemoryPressureMonitor) see the given level for the lifetime of the
// object, instead of the system's: it trims the cache when the system is short of memory. A test that depends on what
// the cache keeps sees no pressure, so that it does not depend on how much memory the machine has free.
class ScopedMemoryPressure
{
public:
    explicit ScopedMemoryPressure(NATRON_NAMESPACE::MemoryPressureLevelEnum level)
        : _previous( NATRON_NAMESPACE::appPTR->setMemoryPressureSource( std::make_unique<Source>(level) ) )
    {
    }

    ScopedMemoryPressure(const ScopedMemoryPressure&) = delete;
    ScopedMemoryPressure& operator=(const ScopedMemoryPressure&) = delete;

    ~ScopedMemoryPressure()
    {
        if (_previous) {
            NATRON_NAMESPACE::appPTR->setMemoryPressureSource( std::move(_previous) );
        }
    }

    // false if the node cache has no monitor (the caches are not created)
    bool isValid() const
    {
        return bool(_previous);
    }

private:
    class Source
        : public NATRON_NAMESPACE::MemoryPressureSource
    {
    public:
        explicit Source(NATRON_NAMESPACE::MemoryPressureLevelEnum level)
            : _level(level)
        {
        }

        virtual NATRON_NAMESPACE::MemoryPressureLevelEnum currentLevel() OVERRIDE FINAL
        {
            return _level;
        }

        virtual const char* name() const OVERRIDE FINAL
        {
            return "test";
        }

    private:
        const NATRON_NAMESPACE::MemoryPressureLevelEnum _level;
    };

    std::unique_ptr<NATRON_NAMESPACE::MemoryPressureSource> _previous;
};

// sets an environment variable for the lifetime of the object (nullptr: unset)
class ScopedEnv
{
public:
    ScopedEnv(const char* name,
              const char* value)
        : _name(name)
    {
        const char* old = std::getenv(name);
        _had = (old != nullptr);
        if (old) {
            _old = old;
        }
        set(value);
    }

    ~ScopedEnv()
    {
        set( _had ? _old.c_str() : nullptr );
    }

    ScopedEnv(const ScopedEnv&) = delete;
    ScopedEnv& operator=(const ScopedEnv&) = delete;

private:
    void set(const char* value)
    {
        if (value) {
            qputenv( _name.c_str(), QByteArray(value) );
        } else {
            qunsetenv( _name.c_str() );
        }
    }

    std::string _name, _old;
    bool _had = false;
};

// Swaps the buffer of a stream (std::cout, std::cerr) for a string's while it lives, also when an ASSERT returns early
// (R.1: a resource handle)
class CaptureStream
{
public:
    explicit CaptureStream(std::ostream& stream)
        : _stream(stream)
        , _old( stream.rdbuf( _captured.rdbuf() ) )
    {
    }

    ~CaptureStream()
    {
        _stream.rdbuf(_old);
    }

    CaptureStream(const CaptureStream&) = delete;
    CaptureStream& operator=(const CaptureStream&) = delete;

    std::string text() const
    {
        return _captured.str();
    }

private:
    std::ostringstream _captured; // (before _old, which it initializes)
    std::ostream& _stream;
    std::streambuf* _old;
};

// If the threads deadlock, nothing else can report it: abort after a while.
// Stops (and joins its thread) when destroyed, also when the test exits early. The 60 s are 600 sleeps of 100 ms, not
// wall-clock time: where this thread gets few turns (under valgrind, which runs one thread at a time), it fires later.
class Watchdog
{
    std::atomic<bool> _done;
    std::thread _thread;

public:
    explicit Watchdog(const std::string& testName)
        : _done(false)
    {
        _thread = std::thread([this, testName]() {
            for (int i = 0; i < 600 && !_done; ++i) {
                std::this_thread::sleep_for( std::chrono::milliseconds(100) );
            }
            if (!_done) {
                std::cerr << testName << ": deadlock? (total time of 60 s exceeded)" << std::endl;
                std::abort();
            }
        });
    }

    ~Watchdog()
    {
        _done = true;
        if ( _thread.joinable() ) {
            _thread.join();
        }
    }
};

// Joins its thread when destroyed, also when the test exits early (CP.25).
class JoiningThread
{
    std::thread _thread;

public:
    explicit JoiningThread(const std::function<void()>& f)
        : _thread(f)
    {
    }

    ~JoiningThread()
    {
        if ( _thread.joinable() ) {
            _thread.join();
        }
    }

    JoiningThread(const JoiningThread&) = delete;
    JoiningThread& operator=(const JoiningThread&) = delete;
};
// Disconnects a signal connection at the end of the scope, also when an ASSERT returns early
// (R.1: a resource handle). disconnect() disconnects it earlier.
class ConnectionGuard
{
public:
    explicit ConnectionGuard(const QMetaObject::Connection& connection)
        : _connection(connection)
    {
    }

    ConnectionGuard(const ConnectionGuard&) = delete;
    ConnectionGuard& operator=(const ConnectionGuard&) = delete;

    ~ConnectionGuard()
    {
        disconnect();
    }

    void disconnect()
    {
        QObject::disconnect(_connection);
    }

private:
    QMetaObject::Connection _connection;
};

// The GUI of a knob, for its GUI curves only (KnobGui keeps a copy of each internal curve, which the main thread edits
// during a render): attached by knob->setKnobGuiPointer(), it makes the edits of the keys during a render go to its
// curves, as in the Natron application, which the internal curves get when the render ends
class CurvesOnlyKnobGui
    : public NATRON_NAMESPACE::KnobGuiI
{
public:
    explicit CurvesOnlyKnobGui(const NATRON_NAMESPACE::KnobIPtr& knob)
    {
        for (int i = 0; i < knob->getDimension(); ++i) {
            _curves.push_back( std::make_shared<NATRON_NAMESPACE::Curve>( *knob->getCurve(NATRON_NAMESPACE::ViewIdx(0), i) ) );
        }
    }

    virtual NATRON_NAMESPACE::CurvePtr getCurve(NATRON_NAMESPACE::ViewSpec /*view*/, int dimension) const OVERRIDE FINAL { return _curves[dimension]; }
    virtual void swapOpenGLBuffers() OVERRIDE FINAL {}
    virtual void redraw() OVERRIDE FINAL {}
    virtual void getViewportSize(double &width, double &height) const OVERRIDE FINAL { width = height = 1.; }
    virtual void getPixelScale(double & xScale, double & yScale) const OVERRIDE FINAL { xScale = yScale = 1.; }
#ifdef OFX_EXTENSIONS_NATRON
    virtual double getScreenPixelRatio() const OVERRIDE FINAL { return 1.; }
#endif
    virtual void getBackgroundColour(double &r, double &g, double &b) const OVERRIDE FINAL { r = g = b = 0.; }
    virtual bool isGuiFrozenForPlayback() const OVERRIDE FINAL { return false; }
    virtual void saveOpenGLContext() OVERRIDE FINAL {}
    virtual void restoreOpenGLContext() OVERRIDE FINAL {}
    virtual bool getAllDimensionsVisible() const OVERRIDE FINAL { return true; }
    virtual NATRON_NAMESPACE::RectD getViewportRect() const OVERRIDE FINAL { return NATRON_NAMESPACE::RectD(); }
    virtual void getCursorPosition(double& x, double& y) const OVERRIDE FINAL { x = y = 0.; }
    virtual void toWidgetCoordinates(double* /*x*/, double* /*y*/) const OVERRIDE FINAL {}
    virtual void toCanonicalCoordinates(double* /*x*/, double* /*y*/) const OVERRIDE FINAL {}
    virtual int getWidgetFontHeight() const OVERRIDE FINAL { return 10; }
    virtual int getStringWidthForCurrentFont(const std::string& string) const OVERRIDE FINAL { return (int)string.size() * 10; }

protected:
    virtual void setKnobGuiPointer() OVERRIDE FINAL {}

private:
    std::vector<NATRON_NAMESPACE::CurvePtr> _curves;
};

// The viewport of the tests' overlay interacts (OverlaySupport): it draws nothing, and gives what
// an interact queries. A test sets its public fields: the viewport size in widget pixels, the
// visible rectangle in canonical coordinates (default: (0, 0) to the size), the pixel scale
// (canonical units per screen pixel: 2 when the viewer is zoomed out to 50%), the screen pixel
// ratio, and the viewer it belongs to (none by default). redraws counts the redraws that the
// interacts asked for. Its font is 10 pixels high, every string 10 pixels wide, and it draws no
// text: a test that checks the text derives from it.
class MockViewport
    : public NATRON_NAMESPACE::OverlaySupport
{
public:
    explicit MockViewport(double w = 1000.,
                          double h = 1000.)
        : width(w)
        , height(h)
        , rect(0., 0., w, h)
    {
    }

    virtual void swapOpenGLBuffers() OVERRIDE {}

    virtual void redraw() OVERRIDE
    {
        ++redraws;
    }

    virtual void getViewportSize(double &w,
                                 double &h) const OVERRIDE
    {
        w = width;
        h = height;
    }

    virtual void getPixelScale(double & xScale,
                               double & yScale) const OVERRIDE
    {
        xScale = yScale = pixelScale;
    }

#ifdef OFX_EXTENSIONS_NATRON
    virtual double getScreenPixelRatio() const OVERRIDE
    {
        return screenPixelRatio;
    }

#endif

    virtual void getBackgroundColour(double &r,
                                     double &g,
                                     double &b) const OVERRIDE
    {
        r = g = b = 0.;
    }

    virtual void saveOpenGLContext() OVERRIDE {}

    virtual void restoreOpenGLContext() OVERRIDE {}

    virtual NATRON_NAMESPACE::RectD getViewportRect() const OVERRIDE
    {
        return rect;
    }

    virtual void getCursorPosition(double& x,
                                   double& y) const OVERRIDE
    {
        x = y = 0.;
    }

    virtual NATRON_NAMESPACE::ViewerInstance* getInternalViewerNode() const OVERRIDE
    {
        return viewer;
    }

    virtual void toWidgetCoordinates(double * /*x*/,
                                     double * /*y*/) const OVERRIDE {}

    virtual void toCanonicalCoordinates(double * /*x*/,
                                        double * /*y*/) const OVERRIDE {}

    virtual int getWidgetFontHeight() const OVERRIDE
    {
        return 10;
    }

    virtual int getStringWidthForCurrentFont(const std::string& /*string*/) const OVERRIDE
    {
        return 10;
    }

    double width, height;
    NATRON_NAMESPACE::RectD rect;
    double pixelScale = 1.;
    double screenPixelRatio = 1.;
    NATRON_NAMESPACE::ViewerInstance* viewer = nullptr;
    int redraws = 0;
};

// Records the Qt messages (qDebug(), qWarning()...) printed on any thread while it exists, and prints them as
// before. The threads that may print must have finished before it is destroyed.
class QtMessageRecorder
{
public:
    QtMessageRecorder()
    {
        s_instance = this;
        _previous = qInstallMessageHandler(&QtMessageRecorder::handler);
    }

    ~QtMessageRecorder()
    {
        qInstallMessageHandler(_previous);
        s_instance = nullptr;
    }

    QtMessageRecorder(const QtMessageRecorder&) = delete;
    QtMessageRecorder& operator=(const QtMessageRecorder&) = delete;

    std::vector<std::string> messages() const
    {
        std::lock_guard<std::mutex> l(_mutex);

        return _messages;
    }

private:
    static void handler(QtMsgType type,
                        const QMessageLogContext& context,
                        const QString& message)
    {
        QtMessageRecorder* recorder = s_instance;

        if (!recorder) {
            return;
        }
        {
            std::lock_guard<std::mutex> l(recorder->_mutex);
            recorder->_messages.push_back( message.toStdString() );
        }
        if (recorder->_previous) {
            recorder->_previous(type, context, message);
        } else {
            std::fprintf( stderr, "%s\n", message.toLocal8Bit().constData() );
        }
    }

    static inline std::atomic<QtMessageRecorder*> s_instance{nullptr};
    QtMessageHandler _previous = nullptr;
    mutable std::mutex _mutex; // guards _messages
    std::vector<std::string> _messages;
};
} // namespace NatronTest

#endif // NATRON_TESTS_TESTUTILS_H
