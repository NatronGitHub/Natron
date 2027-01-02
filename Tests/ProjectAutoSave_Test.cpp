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

// Regression test for #1258: clearing the caches must not delete the auto-saves (the crash-recovery
// files of the unsaved projects).
// Regression test for #825: a user save during a background auto-save must not be dropped.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <future>
#include <iostream>
#include <map>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <ofxImageEffect.h> // kOfxImageEffectFileParamName

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Curve.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/Settings.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

// the test decoder of OfxInstanceChangedLock_Test.cpp, which has the ID of a bundled reader and reads .natrontestlock
// files (Tests/OfxTestPlugin)
#define kSaveAsReader "net.sf.openfx.BlackmagicRAW"

NATRON_NAMESPACE_USING

namespace {
// Creates an auto-save file of an untitled project in the auto-saves directory, and removes it when destroyed.
class FakeAutoSave
{
    QString _path;

public:
    FakeAutoSave()
    {
        QString dirPath = Project::autoSavesDir();
        QDir().mkpath(dirPath);
        // Same name pattern as Project::saveProjectInternal(): <name>.ntp.autosave.<time hash>
        _path = dirPath + QLatin1Char('/') +
                QString::fromUtf8("NatronTest1258-%1." NATRON_PROJECT_FILE_EXT ".autosave.1").arg( QCoreApplication::applicationPid() );
        QFile f(_path);
        if ( f.open(QIODevice::WriteOnly) ) {
            f.write("<Natron project>");
        }
    }

    ~FakeAutoSave()
    {
        QFile::remove(_path);
    }

    const QString& path() const
    {
        return _path;
    }
};
} // anonymous namespace

TEST(ProjectAutoSave, ClearAllCachesKeepsAutoSaves)
{
    FakeAutoSave autoSave;
    ASSERT_TRUE( QFile::exists( autoSave.path() ) );

    appPTR->clearAllCaches();

    EXPECT_TRUE( QFile::exists( autoSave.path() ) );
}

TEST(ProjectAutoSave, WipeDiskCacheKeepsAutoSaves)
{
    // Called by the "Wipe Disk Cache" preference, and at startup with --clear-cache or after a cache version change
    FakeAutoSave autoSave;
    ASSERT_TRUE( QFile::exists( autoSave.path() ) );

    appPTR->wipeAndCreateDiskCacheStructure();

    EXPECT_TRUE( QFile::exists( autoSave.path() ) );
}

namespace {
// Runs a background auto-save of the top-level project in another thread, as
// Project::onAutoSaveTimerTriggered() does, and makes it last ~1.5 s with a
// beforeProjectSave Python callback that sleeps when called for an auto-save.
// autoSaveCode and saveCode are Python lines (indented by 8 spaces) run by the callback
// for the auto-save (before the sleep) and for the other saves.
class SlowAutoSave
{
    ProjectPtr _project;
    KnobStringPtr _callbackKnob;
    std::string _oldCallback;
    QString _marker;
    bool _ok;
    std::thread _thread;

public:
    SlowAutoSave(const QString& dir,
                 const QString& name,
                 const std::string& autoSaveCode = std::string(),
                 const std::string& saveCode = std::string())
        : _project( appPTR->getTopLevelInstance()->getProject() )
        , _marker( dir + QString::fromUtf8("autosave-started") )
        , _ok(false)
    {
        std::string script =
            "import os, time\n"
            "def natronTest825BeforeSave(filename, app, autoSave):\n"
            "    if autoSave:\n"
            "        open(\"" + _marker.toStdString() + "\", \"w\").close()\n"
            + autoSaveCode +
            "        time.sleep(1.5)\n"
            "    else:\n"
            "        pass\n"
            + saveCode +
            "    return filename\n";
        std::string error, output;
        EXPECT_TRUE( ::Natron::Python::interpretPythonScript(script, &error, &output) ) << error << output;
        _callbackKnob = std::dynamic_pointer_cast<KnobString>( _project->getKnobByName("beforeProjectSave") );
        EXPECT_TRUE( bool(_callbackKnob) );
        if (_callbackKnob) {
            _oldCallback = _callbackKnob->getValue();
            _callbackKnob->setValue("natronTest825BeforeSave");
        }
        _thread = std::thread([this, dir, name]() {
            _ok = _project->saveProject_imp(dir, name, true /*autoSave*/, true /*updateProjectProperties*/);
        });
        // wait until the auto-save is running
        QElapsedTimer timer;
        timer.start();
        while ( !QFile::exists(_marker) && timer.elapsed() < 10000 ) {
            QThread::msleep(10);
        }
        EXPECT_TRUE( QFile::exists(_marker) ) << "the auto-save did not start";
    }

    ~SlowAutoSave()
    {
        join();
        if (_callbackKnob) {
            _callbackKnob->setValue(_oldCallback);
        }
        _project->removeLastAutosave();
    }

    bool join()
    {
        if ( _thread.joinable() ) {
            _thread.join();
        }

        return _ok;
    }
};

// Runs f in another thread and waits at most timeoutS seconds for it. A hang is a test failure,
// but the test binary can't go on with a thread stuck in a save: exit.
template<typename F>
bool
runWithTimeout(F f,
               int timeoutS)
{
    std::packaged_task<bool()> task(f);
    std::future<bool> result = task.get_future();
    std::thread thread( std::move(task) );
    if (result.wait_for( std::chrono::seconds(timeoutS) ) != std::future_status::ready) {
        ADD_FAILURE() << "the save did not finish after " << timeoutS << " s: the project stayed marked as being saved";
        std::cerr << std::flush;
        std::fflush(stdout);
        std::_Exit(1);
    }
    thread.join();

    return result.get();
}

// Exits the test binary if not destroyed within timeoutS seconds, for a save on the main thread that would hang (what:
// what did not finish; progress, if set: what was done, printed then, which tells a slow run from a hang).
class Watchdog
{
    std::mutex _mutex;
    std::condition_variable _cond;
    bool _done;
    std::thread _thread;

public:
    explicit Watchdog(int timeoutS,
                      std::string what = "the save (the project stayed marked as being saved)",
                      std::function<std::string()> progress = {})
        : _done(false)
    {
        _thread = std::thread([this, timeoutS, what = std::move(what), progress = std::move(progress)]() {
            std::unique_lock<std::mutex> l(_mutex);
            if ( !_cond.wait_for(l, std::chrono::seconds(timeoutS), [this]() { return _done; }) ) {
                std::cerr << "FAILURE: " << what << " did not finish after " << timeoutS << " s";
                if (progress) {
                    std::cerr << " (" << progress() << ")";
                }
                std::cerr << std::endl;
                std::fflush(stdout);
                std::_Exit(1);
            }
        });
    }

    ~Watchdog()
    {
        {
            std::lock_guard<std::mutex> l(_mutex);
            _done = true;
        }
        _cond.notify_all();
        _thread.join();
    }
};
} // anonymous namespace

// Ctrl+S (Gui::saveProject() -> Project::saveProject()) while the auto-save is running
// returned at once without saving and without any error (#825). It must wait for the auto-save and save.
TEST(ProjectAutoSave, SaveDuringAutoSave)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("SaveDuringAutoSave.ntp");
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    {
        SlowAutoSave autoSave(dir, name);
        QString savedPath;
        EXPECT_TRUE( project->saveProject(dir, name, &savedPath) );
        EXPECT_EQ(dir + name, savedPath);
        EXPECT_TRUE( QFile::exists(dir + name) ) << "the save was dropped";
        EXPECT_TRUE( autoSave.join() );
    }
    // the save after the auto-save made it obsolete: it was removed
    EXPECT_FALSE( QFile::exists(dir + name + QString::fromUtf8(".binautosave")) );
    EXPECT_FALSE( QFile::exists(dir + name + QString::fromUtf8(".autosave")) );
    project->resetProject();
}

// Same from Python (app.saveProjectAs()), where the thread that waits holds the Python GIL, which
// the auto-save needs to run the beforeProjectSave callback: the wait must not deadlock.
TEST(ProjectAutoSave, PythonSaveDuringAutoSave)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("PythonSaveDuringAutoSave.ntp");
    AppInstancePtr app = appPTR->getTopLevelInstance();
    {
        SlowAutoSave autoSave(dir, name);
        std::string script = "assert " + app->getAppIDString() + ".saveProjectAs(\"" + (dir + name).toStdString() + "\")\n";
        std::string error, output;
        EXPECT_TRUE( ::Natron::Python::interpretPythonScript(script, &error, &output) ) << error << output;
        EXPECT_TRUE( QFile::exists(dir + name) ) << "the save was dropped";
        EXPECT_TRUE( autoSave.join() );
    }
    app->getProject()->resetProject();
}

// The beforeProjectSave callback of the auto-save calls app.saveProjectAs() in the auto-save
// thread: that nested save fails (the project is being saved), without showing a dialog from that
// thread, which would wait for the main thread while it waits for this auto-save (deadlock).
// A save during that auto-save still waits and saves, from the main thread (which processes
// events while waiting) or from another thread.
static void
testNestedSaveInAutoSaveCallback(bool mainThread)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("NestedSave.ntp");
    const QString nested = dir + QString::fromUtf8("Nested.ntp");
    const QString nestedResult = dir + QString::fromUtf8("nested-result");
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    // the nodes that earlier tests left (the save from another thread fixes their file paths: tested below)
    project->resetProject();
    appPTR->clearErrorLog_mt_safe();
    {
        SlowAutoSave autoSave(dir, name,
                              "        with open(\"" + nestedResult.toStdString() + "\", \"w\") as f:\n"
                              "            f.write(str(app.saveProjectAs(\"" + nested.toStdString() + "\")))\n");
        if (mainThread) {
            Watchdog watchdog(30);
            EXPECT_TRUE( project->saveProject(dir, name, 0) );
        } else {
            EXPECT_TRUE( runWithTimeout([&]() { return project->saveProject(dir, name, 0); }, 30) );
        }
        EXPECT_TRUE( QFile::exists(dir + name) ) << "the save was dropped";
        EXPECT_TRUE( autoSave.join() );
    }
    QFile f(nestedResult);
    ASSERT_TRUE( f.open(QIODevice::ReadOnly) );
    EXPECT_EQ( QByteArray("False"), f.readAll() );
    EXPECT_FALSE( QFile::exists(nested) );
    EXPECT_LT( 0, NatronTest::errorLogCount("being saved") );
    project->resetProject();
}

TEST(ProjectAutoSave, NestedSaveInAutoSaveCallback)
{
    testNestedSaveInAutoSaveCallback(false);
}

TEST(ProjectAutoSave, NestedSaveInAutoSaveCallbackMainThread)
{
    testNestedSaveInAutoSaveCallback(true);
}

// A save from another thread to another folder makes the file paths relative to the project's folder ([Project]) follow
// it, as on the main thread ("Auto fix relative file-paths", on by default): the parameters of the nodes were read
// without their lock, and debug builds aborted (Node::getKnobs() is for the main thread, #3084)
TEST(ProjectAutoSave, SaveFromAnotherThreadFixesRelativePaths)
{
    const NatronTest::ProjectResetScope resetProject;
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dirA = tmpDir.path() + QString::fromUtf8("/a/");
    const QString dirB = tmpDir.path() + QString::fromUtf8("/b/");
    ASSERT_TRUE( QDir().mkpath(dirA) && QDir().mkpath(dirB) );
    ASSERT_TRUE( appPTR->getCurrentSettings()->isAutoFixRelativeFilePathEnabled() );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    // a node with a file parameter, which needs no plug-in
    NodePtr group = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, NatronTest::GroupInitialNodes::eNone);
    ASSERT_TRUE(group);
    KnobFilePtr file = AppManager::createKnob<KnobFile>( group->getEffectInstance().get(), std::string("file") );
    ASSERT_TRUE(file);
    ASSERT_TRUE( project->saveProject( dirA, QString::fromUtf8("a.ntp"), 0 ) );
    file->setValue("[Project]/image.png");

    EXPECT_TRUE( runWithTimeout([&]() { return project->saveProject( dirB, QString::fromUtf8("b.ntp"), 0 ); }, 30) );
    const std::string expected("[Project]/../a/image.png");
    EXPECT_EQ( expected, file->getValue() );
    // and the saved project has it (the paths are fixed before the project is written)
    QFile saved( dirB + QString::fromUtf8("b.ntp") );
    ASSERT_TRUE( saved.open(QIODevice::ReadOnly) );
    EXPECT_TRUE( saved.readAll().contains( expected.c_str() ) ) << "b.ntp doesn't have " << expected;
    // the handlers of the value changes, which the save posted to the main thread, run now, not in the next test
    QCoreApplication::processEvents();
}

// A project edited while another thread writes it is modified once it is saved: the edit is not in the file. It was
// saved as far as Natron knew, and closed without asking. Without an edit, it is saved, although that save, in another
// folder, changed [Project] (ProjectPrivate::changesCount).
TEST(ProjectAutoSave, EditDuringASaveFromAnotherThreadIsKept)
{
    const NatronTest::ProjectResetScope resetProject;
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const KnobBoolPtr lockRange = std::dynamic_pointer_cast<KnobBool>( project->getKnobByName("lockRange") );
    ASSERT_TRUE(lockRange);
    for (const bool edit : { false, true }) {
        SCOPED_TRACE(edit ? "with an edit" : "without an edit");
        const QString dir = tmpDir.path() + QString::fromUtf8(edit ? "/edit/" : "/none/");
        ASSERT_TRUE( QDir().mkpath(dir) );
        lockRange->setValue(false);
        // the edit is made while the save is about to replace the project file, which is written
        std::promise<void> written, edited;
        std::future<void> editedFuture = edited.get_future();
        Project::setSaveCommitHookForTesting([&]() {
            written.set_value();
            editedFuture.wait();

            return true;
        });
        std::future<bool> saved = std::async(std::launch::async, [&]() {
            return project->saveProject( dir, QString::fromUtf8("a.ntp"), 0 );
        });
        const bool held = written.get_future().wait_for( std::chrono::seconds(60) ) == std::future_status::ready;
        if (edit) {
            lockRange->setValue(true);
        }
        edited.set_value();
        EXPECT_TRUE( saved.get() );
        Project::setSaveCommitHookForTesting( std::function<bool()>() );
        ASSERT_TRUE(held) << "the save didn't get to the project file";
        // the handlers of the changes that the save made
        QCoreApplication::processEvents();
        EXPECT_EQ( !edit, project->isSaveUpToDate() );
    }
    // the next save has the edit
    EXPECT_TRUE( project->saveProject( tmpDir.path() + QString::fromUtf8("/edit/"), QString::fromUtf8("a.ntp"), 0 ) );
    EXPECT_TRUE( project->isSaveUpToDate() );
}

// A Save As to another folder rebases each file path relative to the project's folder ([Project]) once, also the file
// of a Read node, whose decoder's knobs are the Read node's, and also between folders at other depths: the path of
// the Read node was rebased twice, and named another file ([Project]/../a/a/b/... for [Project]/../a/b/...)
TEST(ProjectAutoSave, SaveAsElsewhereRebasesFilePathsOnce)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kSaveAsReader }) ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dirA = tmpDir.path() + QString::fromUtf8("/a/b/");
    const QString dirB = tmpDir.path() + QString::fromUtf8("/c/");
    ASSERT_TRUE( QDir().mkpath(dirA) && QDir().mkpath(dirB) );
    ASSERT_TRUE( appPTR->getCurrentSettings()->isAutoFixRelativeFilePathEnabled() );
    const AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    project->resetProject();
    ASSERT_TRUE( project->saveProject( dirA, QString::fromUtf8("a.ntp"), 0 ) );
    NodePtr group = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, NatronTest::GroupInitialNodes::eNone);
    ASSERT_TRUE(group);
    KnobFilePtr file = AppManager::createKnob<KnobFile>( group->getEffectInstance().get(), std::string("file") );
    ASSERT_TRUE(file);
    file->setValue("[Project]/missing/image.png");
    // a Read node of a file that is not there (a sequence whose files are elsewhere)
    CreateNodeArgs args( kSaveAsReader, project );
    args.addParamDefaultValue<std::string>( kOfxImageEffectFileParamName, std::string("[Project]/missing/x.natrontestlock") );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
    const NodePtr read = app->createNode(args);
    ASSERT_TRUE(read);
    ASSERT_EQ( PLUGINID_NATRON_READ, read->getPluginID() );
    const KnobFilePtr readFile = std::dynamic_pointer_cast<KnobFile>( read->getKnobByName(kOfxImageEffectFileParamName) );
    ASSERT_TRUE(readFile);
    ASSERT_EQ( "[Project]/missing/x.natrontestlock", readFile->getValue() );

    ASSERT_TRUE( project->saveProject( dirB, QString::fromUtf8("b.ntp"), 0 ) );
    EXPECT_EQ( "[Project]/../a/b/missing/image.png", file->getValue() );
    EXPECT_EQ( "[Project]/../a/b/missing/x.natrontestlock", readFile->getValue() );
    QFile saved( dirB + QString::fromUtf8("b.ntp") );
    ASSERT_TRUE( saved.open(QIODevice::ReadOnly) );
    EXPECT_TRUE( saved.readAll().contains("[Project]/../a/b/missing/x.natrontestlock") ) << "b.ntp doesn't have the rebased path";
    QCoreApplication::processEvents();
}

// A save from the main thread waiting for the auto-save processes events: if one of them resets
// (or closes) the project, the save must not write the new, empty project over the file.
TEST(ProjectAutoSave, ResetDuringWaitingSave)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("ResetDuringWaitingSave.ntp");
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    {
        SlowAutoSave autoSave(dir, name);
        bool resetRan = false;
        QTimer::singleShot( 300, [&]() { resetRan = true; project->resetProject(); } );
        {
            Watchdog watchdog(30);
            EXPECT_FALSE( project->saveProject(dir, name, 0) );
        }
        EXPECT_TRUE(resetRan);
        EXPECT_FALSE( QFile::exists(dir + name) ) << "the reset project was saved";
        autoSave.join();
    }
    project->resetProject();
}

// An auto-save that fails with an exception must not leave the project marked as being saved:
// the save waiting for it, and the later ones, must run (they would hang forever).
// The beforeProjectSave callback makes the auto-save fail: it returns a path in a missing directory.
TEST(ProjectAutoSave, SaveAfterFailedAutoSave)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("SaveAfterFailedAutoSave.ntp");
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    {
        SlowAutoSave autoSave(dir, name,
                              "        filename = \"" + (dir + QString::fromUtf8("missing/dir/autosave.ntp")).toStdString() + "\"\n");
        EXPECT_TRUE( runWithTimeout([&]() { return project->saveProject(dir, name, 0); }, 60) );
        EXPECT_FALSE( autoSave.join() ) << "the auto-save should have failed";
        EXPECT_TRUE( QFile::exists(dir + name) ) << "the save was dropped";
    }
    // and a later save
    EXPECT_TRUE( runWithTimeout([&]() { return project->saveProject(dir, name, 0); }, 30) );
    project->resetProject();
}

// The beforeProjectSave callback of auto-saves, on another thread, while the main thread reads the infos of a PyPlug
// (getGroupInfos(), as when a PyPlug node is created): both ran their script in __main__, stored the result in its ret
// variable, read it back after the script and deleted it with another script. Python switches threads between the
// statements of a script, so that each could read the other's ret (the auto-save then saved to a file named
// "(not a string)" in the current directory, from a ret of True), or find it deleted (the other's "del ret" then failed
// an assert, or getGroupInfos() called PyObject_IsTrue(NULL) in a release build). Each now reads its own result. The
// short switch interval makes Python switch threads often. Where threads run one at a time (valgrind), the loop of
// lookups ran for whole time slices that the auto-saver could hardly get between: about 17 s per auto-save, more than
// 20 minutes for the 100. There, the main thread sleeps 1 ms after a lookup during which no auto-save ended: a yield
// can leave it the turn (on the GitHub runner, 100 auto-saves were not done after 10 minutes), a sleep can't. A hang
// still fails, after 10 minutes.
TEST(ProjectAutoSave, CallbackDuringPyPlugInfos)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("CallbackDuringPyPlugInfos.ntp");
    const std::string moduleName = "NatronTestPyPlugDuringAutoSave";
    {
        QFile f( dir + QString::fromUtf8( (moduleName + ".py").c_str() ) );
        ASSERT_TRUE( f.open(QIODevice::WriteOnly) );
        f.write( "def getLabel():\n"
                 "    return 'DuringAutoSave'\n"
                 "def getPluginID():\n"
                 "    return 'fr.inria.test.DuringAutoSave'\n"
                 "def getVersion():\n"
                 "    return 3\n"
                 "def getGrouping():\n"
                 "    return 'Test/DuringAutoSave'\n"
                 "def getIconPath():\n"
                 "    return 'DuringAutoSave.png'\n"
                 "def getPluginDescription():\n"
                 "    return 'read during auto-saves'\n"
                 "def createInstance(app, group):\n"
                 "    pass\n" );
    }
    {
        QFile icon( dir + QString::fromUtf8("DuringAutoSave.png") );
        ASSERT_TRUE( icon.open(QIODevice::WriteOnly) );
    }
    const std::string iconPath = QFileInfo( dir + QString::fromUtf8("DuringAutoSave.png") ).canonicalFilePath().toStdString();
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    KnobStringPtr callbackKnob = std::dynamic_pointer_cast<KnobString>( project->getKnobByName("beforeProjectSave") );
    ASSERT_TRUE( bool(callbackKnob) );
    const std::string oldCallback = callbackKnob->getValue();
    std::string error, output;
    ASSERT_TRUE( ::Natron::Python::interpretPythonScript(
                     "import sys, __main__\n"
                     "sys.path.insert(0, r'" + tmpDir.path().toStdString() + "')\n"
                     "__main__.natronTestSwitchInterval = sys.getswitchinterval()\n"
                     "sys.setswitchinterval(1e-6)\n"
                     "def natronTestQuickBeforeSave(filename, app, autoSave):\n"
                     "    return filename\n",
                     &error, &output) ) << error << output;
    callbackKnob->setValue("natronTestQuickBeforeSave");

    constexpr int autoSaves = 100;
    std::atomic<bool> saving(true);
    std::atomic<int> saves(0);
    std::atomic<int> failedSaves(0);
    Watchdog watchdog(600, "the auto-saves and the PyPlug lookups", [&saves]() {
        return std::to_string( saves.load() ) + " of the " + std::to_string(autoSaves) + " auto-saves done";
    });
    std::thread autoSaver([&]() {
        for (int i = 0; i < autoSaves; ++i) {
            if ( !project->saveProject_imp(dir, name, true /*autoSave*/, true /*updateProjectProperties*/) ) {
                ++failedSaves;
            }
            ++saves;
        }
        saving = false;
    });
    int lookups = 0;
    int wrongInfos = 0;
    const bool waitForAutoSaver = NatronTest::runningOnValgrind();
    int savesSeen = 0;
    while ( saving || (lookups < autoSaves) ) {
        if (waitForAutoSaver) {
            const int savesNow = saves;
            if (savesNow == savesSeen) {
                std::this_thread::sleep_for( std::chrono::milliseconds(1) );
            }
            savesSeen = savesNow;
        }
        std::string pluginID, pluginLabel, iconFilePath, grouping, description;
        bool isToolset = false;
        unsigned int version = 0;
        const bool isPyPlug = ::Natron::Python::getGroupInfos(dir.toStdString(), moduleName, &pluginID, &pluginLabel, &iconFilePath,
                                                              &grouping, &description, &isToolset, &version);
        if ( !isPyPlug || (pluginID != "fr.inria.test.DuringAutoSave") || (pluginLabel != "DuringAutoSave") || (version != 3) ||
             (grouping != "Test/DuringAutoSave") || (iconFilePath != iconPath) || (description != "read during auto-saves") || isToolset ) {
            ++wrongInfos;
        }
        ++lookups;
    }
    autoSaver.join();

    callbackKnob->setValue(oldCallback);
    EXPECT_TRUE( ::Natron::Python::interpretPythonScript(
                     "import sys, __main__\n"
                     "sys.setswitchinterval(__main__.natronTestSwitchInterval)\n"
                     "sys.path.remove(r'" + tmpDir.path().toStdString() + "')\n"
                     "sys.modules.pop('" + moduleName + "', None)\n"
                     "for name in ('natronTestSwitchInterval', 'natronTestQuickBeforeSave', '" + moduleName + "'):\n"
                     "    __main__.__dict__.pop(name, None)\n",
                     &error, &output) ) << error << output;
    project->removeLastAutosave();
    project->resetProject();
    EXPECT_EQ(0, failedSaves.load()) << "auto-saves that failed, of " << autoSaves;
    EXPECT_EQ(0, wrongInfos) << "wrong PyPlug infos, of " << lookups;
}

// A beforeProjectSave callback that returns no file name (None, here from a callback without a return statement): the
// project was saved to a file named "(not a string)" in the current directory, the text that PyStringToStdString()
// gives for a non-string, and the save succeeded. It is saved under its own name, and the Script Editor says why.
TEST(ProjectAutoSave, CallbackReturningNoFileName)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("CallbackReturningNoFileName.ntp");
    const QString junk = QDir::current().filePath( QString::fromUtf8("(not a string)") );
    ASSERT_FALSE( QFile::exists(junk) ) << junk.toStdString() << " exists before the test";
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    KnobStringPtr callbackKnob = std::dynamic_pointer_cast<KnobString>( project->getKnobByName("beforeProjectSave") );
    ASSERT_TRUE( bool(callbackKnob) );
    const std::string oldCallback = callbackKnob->getValue();
    std::string error, output;
    ASSERT_TRUE( ::Natron::Python::interpretPythonScript(
                     "def natronTestBeforeSaveWithoutReturn(filename, app, autoSave):\n"
                     "    pass\n",
                     &error, &output) ) << error << output;
    callbackKnob->setValue("natronTestBeforeSaveWithoutReturn");

    QString savedPath;
    testing::internal::CaptureStdout();
    const bool saved = project->saveProject(dir, name, &savedPath);
    const std::string scriptEditor = testing::internal::GetCapturedStdout();

    callbackKnob->setValue(oldCallback);
    EXPECT_TRUE( ::Natron::Python::interpretPythonScript("del natronTestBeforeSaveWithoutReturn\n", &error, &output) ) << error << output;
    const bool junkSaved = QFile::exists(junk);
    if (junkSaved) {
        QFile::remove(junk); // what the test saved there
    }
    project->resetProject();

    EXPECT_TRUE(saved);
    EXPECT_EQ( (dir + name).toStdString(), savedPath.toStdString() );
    EXPECT_TRUE( QFile::exists(dir + name) ) << "the project was not saved under its own name";
    EXPECT_FALSE(junkSaved) << "the project was saved to " << junk.toStdString();
    EXPECT_NE( std::string::npos, scriptEditor.find("The onProjectSave callback returned NoneType, not a file name") ) << scriptEditor;
}

// Saving a copy of the project (app.saveTempProject(), AppInstance::saveTemp()) deleted the project's
// last auto-save, although the project's unsaved changes are only in that auto-save (#1751).
// (The auto-save timer, which a copy no longer stops, never starts in the Tests binary: not tested.)
TEST(ProjectAutoSave, SaveCopyKeepsAutoSave)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("SaveCopyKeepsAutoSave.ntp");
    const QString copyPath = dir + QString::fromUtf8("SaveCopyKeepsAutoSave-copy.ntp");
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();

    // an auto-save, as onAutoSaveTimerTriggered() runs it
    ASSERT_TRUE( project->saveProject_imp(dir, name, true /*autoSave*/, true /*updateProjectProperties*/) );
    const QString autoSavePath = project->getLastAutoSaveFilePath();
    ASSERT_FALSE( autoSavePath.isEmpty() );
    ASSERT_TRUE( QFile::exists(autoSavePath) );

    EXPECT_TRUE( app->saveTemp( copyPath.toStdString() ) );
    EXPECT_TRUE( QFile::exists(copyPath) );
    EXPECT_TRUE( QFile::exists(autoSavePath) ) << "saving a copy removed the project's auto-save";
    EXPECT_EQ( project->getLastAutoSaveFilePath(), autoSavePath );

    project->removeLastAutosave();
    EXPECT_FALSE( QFile::exists(autoSavePath) );
    project->resetProject();
}

// Restoring the auto-save of a project that was never saved, as at startup after a crash, set [Project] to the
// folder of the auto-save (the auto-saves folder), where [Project]/... paths were then read and written (#1900).
// The restored project is still untitled: [Project] stays unset, and such paths are refused (#1539).
TEST(ProjectAutoSave, UntitledAutoSaveKeepsProjectPathUnset)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("UntitledAutoSave.ntp");
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    ASSERT_FALSE( project->hasProjectBeenSavedByUser() );
    const std::string projectFile = std::string("[" NATRON_PROJECT_ENV_VAR_NAME "]/image.png");
    ASSERT_TRUE( project->usesUnsetProjectPath(projectFile) );

    // the auto-save of the untitled project, in dir rather than in the user's auto-saves folder
    ASSERT_TRUE( project->saveProject_imp(dir, name, true /*autoSave*/, false /*updateProjectProperties*/) );
    const QString autoSaveName = name + QString::fromUtf8(".binautosave");
    ASSERT_TRUE( QFile::exists(dir + autoSaveName) );

    ASSERT_TRUE( project->loadProject(dir, autoSaveName, true /*isUntitledAutosave*/, false /*attemptToLoadAutosave*/) );
    EXPECT_FALSE( project->hasProjectBeenSavedByUser() );
    EXPECT_TRUE( project->getProjectPath().isEmpty() ) << project->getProjectPath().toStdString();
    std::map<std::string, std::string> env;
    project->getEnvironmentVariables(env);
    EXPECT_TRUE( env[NATRON_PROJECT_ENV_VAR_NAME].empty() ) << env[NATRON_PROJECT_ENV_VAR_NAME];
    EXPECT_TRUE( project->usesUnsetProjectPath(projectFile) );

    project->resetProject();
}

// #1744: the auto-save of an untitled project that fails to restore, as at startup after a crash, was offered again at
// every start (GuiAppInstance::findAndTryLoadUntitledAutoSave()): it is renamed <name>.failed, which is kept (the user
// can rename it back) but no longer recognised as an auto-save
TEST(ProjectAutoSave, FailedUntitledAutoSaveIsSetAside)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    // the name of the auto-save of an untitled project (Project::saveProjectInternal()), with a time hash
    const QString autoSaveName = QString::fromUtf8("Untitled." NATRON_PROJECT_FILE_EXT ".binautosave.1744");
    ASSERT_NE( -1, Project::findAutoSaveSuffix(autoSaveName) );
    {
        QFile f(dir + autoSaveName);
        ASSERT_TRUE( f.open(QIODevice::WriteOnly) );
        f.write("not a project");
    }
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    const bool loaded = project->loadProject(dir, autoSaveName, true /*isUntitledAutosave*/, false /*attemptToLoadAutosave*/);
    const std::string output = testing::internal::GetCapturedStdout() + testing::internal::GetCapturedStderr();
    EXPECT_FALSE(loaded) << output;
    const QString setAside = autoSaveName + QString::fromUtf8(".failed");
    EXPECT_FALSE( QFile::exists(dir + autoSaveName) ) << "the auto-save that failed is offered again";
    EXPECT_TRUE( QFile::exists(dir + setAside) ) << "the auto-save is kept, renamed";
    EXPECT_EQ( -1, Project::findAutoSaveSuffix(setAside) ) << "it is no longer an auto-save";
    EXPECT_NE( std::string::npos, output.find(".failed") ) << "the user is told where it is: " << output;

    // a second failure keeps the first one
    {
        QFile f(dir + autoSaveName);
        ASSERT_TRUE( f.open(QIODevice::WriteOnly) );
        f.write("not a project either");
    }
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    EXPECT_FALSE( project->loadProject(dir, autoSaveName, true /*isUntitledAutosave*/, false /*attemptToLoadAutosave*/) );
    (void)testing::internal::GetCapturedStdout();
    (void)testing::internal::GetCapturedStderr();
    EXPECT_TRUE( QFile::exists(dir + setAside) );
    EXPECT_TRUE( QFile::exists(dir + setAside + QString::fromUtf8("2")) );
    project->resetProject();

    // answering No to the question about the auto-saves (Project::clearAutoSavesDir(), here on dir) removes the
    // auto-saves and the temporary files that QSaveFile leaves next to them, not the set-aside ones
    const QStringList removed = QStringList() << autoSaveName << ( autoSaveName + QString::fromUtf8(".Ab12Cd") )
                                << QString::fromUtf8("Other." NATRON_PROJECT_FILE_EXT ".autosave.5");
    const QStringList kept = QStringList() << setAside << ( setAside + QString::fromUtf8("2") )
                             << QString::fromUtf8("RENDER_SAVE." NATRON_PROJECT_FILE_EXT)
                             << QString::fromUtf8("notes.txt");
    Q_FOREACH (const QString& f, removed + kept) {
        QFile file(dir + f);
        ASSERT_TRUE( file.exists() || file.open(QIODevice::WriteOnly) ) << f.toStdString();
    }
    const bool dialogsDisabled = appPTR->isDialogsDisabled();
    appPTR->setDialogsDisabled(false); // as in the GUI, where the question is asked
    Project::clearAutoSaves(dir);
    appPTR->setDialogsDisabled(dialogsDisabled);
    Q_FOREACH (const QString& f, removed) {
        EXPECT_FALSE( QFile::exists(dir + f) ) << f.toStdString() << " is not removed";
    }
    Q_FOREACH (const QString& f, kept) {
        EXPECT_TRUE( QFile::exists(dir + f) ) << f.toStdString() << " is removed";
    }
}

// Two saves to other folders while a node renders, each on the main thread (Save As during a render) or from another
// thread (firstOnMainThread, secondOnMainThread), each followed by a save as a Python script into the same folder,
// which runs on the main thread: the file path of the node, rebased on the new project folder ([Project]) by a set
// that its render queues, is saved rebased in both formats, and the node has it after the render. The saved project
// had the path relative to the old folder, which named another file once it was loaded (#3143).
static void
testSaveAsDuringRenderRebasesFilePaths(bool firstOnMainThread,
                                       bool secondOnMainThread)
{
    const NatronTest::ProjectResetScope resetProject;
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dirA = tmpDir.path() + QString::fromUtf8("/a/");
    const QString dirB = tmpDir.path() + QString::fromUtf8("/b/");
    const QString dirC = tmpDir.path() + QString::fromUtf8("/c/");
    ASSERT_TRUE( QDir().mkpath(dirA) && QDir().mkpath(dirB) && QDir().mkpath(dirC) );
    ASSERT_TRUE( appPTR->getCurrentSettings()->isAutoFixRelativeFilePathEnabled() );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    // a node with a file parameter, which needs no plug-in
    NodePtr group = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, NatronTest::GroupInitialNodes::eNone);
    ASSERT_TRUE(group);
    KnobFilePtr file = AppManager::createKnob<KnobFile>( group->getEffectInstance().get(), std::string("file") );
    ASSERT_TRUE(file);
    ASSERT_TRUE( project->saveProject( dirA, QString::fromUtf8("a.ntp"), 0 ) );
    file->setValue("[Project]/image.png");
    // relative to b/, then to c/, both next to a/
    const std::string expected("[Project]/../a/image.png");
    // a render to disk of the node, whose values are held until it ends (KnobHelper::holdForDiskRender()), as those of
    // a node that a Viewer renders in the Natron application, where the tests can't run
    const EffectInstancePtr effect = group->getEffectInstance();
    effect->setDiskRenderInProgress(true);
    // two saves during the render, the second from the path that the first queued
    for (const QString& dir : { dirB, dirC }) {
        if ( (dir == dirB) ? firstOnMainThread : secondOnMainThread ) {
            EXPECT_TRUE( project->saveProject( dir, QString::fromUtf8("saved.ntp"), 0, eProjectFileFormatBinary ) );
        } else {
            EXPECT_TRUE( runWithTimeout([&]() { return project->saveProject( dir, QString::fromUtf8("saved.ntp"), 0, eProjectFileFormatBinary ); }, 30) );
        }
        // the handlers of the value changes, which a save from another thread posts to the main thread
        QCoreApplication::processEvents();
        QFile saved( dir + QString::fromUtf8("saved.ntp") );
        ASSERT_TRUE( saved.open(QIODevice::ReadOnly) );
        const QByteArray bytes = saved.readAll();
        EXPECT_TRUE( bytes.contains( expected.c_str() ) ) << dir.toStdString() << "saved.ntp doesn't have " << expected;
        // (nor the path relative to the old folder, which names b/image.png, nor relative to b/)
        EXPECT_FALSE( bytes.contains("[Project]/image.png") ) << dir.toStdString() << "saved.ntp has the path relative to the old project folder";
        EXPECT_FALSE( bytes.contains("[Project]/../b/image.png") ) << dir.toStdString() << "saved.ntp has the path relative to b/";

        // the same folder: no rebase
        EXPECT_TRUE( project->saveProject( dir, QString::fromUtf8("saved.py"), 0, eProjectFileFormatPython ) );
        QFile savedPy( dir + QString::fromUtf8("saved.py") );
        ASSERT_TRUE( savedPy.open(QIODevice::ReadOnly) );
        const QByteArray script = savedPy.readAll();
        EXPECT_TRUE( script.contains( expected.c_str() ) ) << dir.toStdString() << "saved.py doesn't have " << expected;
        EXPECT_FALSE( script.contains("[Project]/image.png") ) << dir.toStdString() << "saved.py has the path relative to the old project folder";
        EXPECT_FALSE( script.contains("[Project]/../b/image.png") ) << dir.toStdString() << "saved.py has the path relative to b/";
    }
    effect->setDiskRenderInProgress(false);
    effect->applyValuesQueuedDuringDiskRender();
    EXPECT_EQ( expected, file->getValue() );
}

// the control of the two tests below: on the main thread, Natron read the values that the main thread queued (the
// GUI values), and this passes without the fix too
TEST(ProjectAutoSave, SaveAsOnMainThreadDuringRenderRebasesFilePaths)
{
    testSaveAsDuringRenderRebasesFilePaths(true, true);
}

TEST(ProjectAutoSave, SaveAsFromAnotherThreadDuringRenderRebasesFilePaths)
{
    testSaveAsDuringRenderRebasesFilePaths(false, false);
}

// the main thread reads the value that a set from another thread queued (the rebase of the first save), which it
// doesn't show: the second save rebased the path set before the render
TEST(ProjectAutoSave, SaveAsAfterASaveFromAnotherThreadDuringRenderRebasesFilePaths)
{
    testSaveAsDuringRenderRebasesFilePaths(false, true);
}

// The rename of a project path (NodeCollection::fixPathName(), from the project settings) while a node renders, after
// a set of its file path from another thread: the renamed path is the one that the set queued (#3143)
TEST(ProjectAutoSave, RenameOfAProjectPathDuringRenderReadsTheQueuedPath)
{
    const NatronTest::ProjectResetScope resetProject;
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    NodePtr group = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, NatronTest::GroupInitialNodes::eNone);
    ASSERT_TRUE(group);
    KnobFilePtr file = AppManager::createKnob<KnobFile>( group->getEffectInstance().get(), std::string("file") );
    ASSERT_TRUE(file);
    file->setValue("[Old]/before.png");
    const EffectInstancePtr effect = group->getEffectInstance();
    effect->setDiskRenderInProgress(true);
    std::thread setter([&file]() { file->setValue("[Old]/during.png"); });
    setter.join();
    project->fixPathName("Old", "New");
    effect->setDiskRenderInProgress(false);
    effect->applyValuesQueuedDuringDiskRender();
    EXPECT_EQ( std::string("[New]/during.png"), file->getValue() );
}

// Parameters at their default value that are set while their node renders, a number and a menu: their sets wait for
// the end of the render, and the saves during the render, from any thread and in both formats, save them with those
// values. They didn't save them at all: a parameter is saved only if it differs from its default, which the set hadn't
// changed yet. The Python format also wrote the option of the menu from before the set, which doesn't change until the
// render ends.
TEST(ProjectAutoSave, SaveDuringRenderSavesAValueSetFromItsDefault)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    NodePtr transform = NatronTest::createNode(PLUGINID_OFX_TRANSFORM);
    ASSERT_TRUE(transform);
    transform->setScriptName("Queued");
    KnobDoublePtr amount = std::dynamic_pointer_cast<KnobDouble>( transform->getKnobByName("skewX") );
    ASSERT_TRUE(amount);
    ASSERT_EQ( 0., amount->getValue() );
    KnobChoicePtr filter = std::dynamic_pointer_cast<KnobChoice>( transform->getKnobByName("filter") );
    ASSERT_TRUE(filter);
    const int defaultFilter = filter->getValue();
    const int newFilter = (defaultFilter == 0) ? 1 : 0;
    const std::string newOption = filter->getEntryID_mt_safe(newFilter);
    ASSERT_FALSE( newOption.empty() );
    ASSERT_NE( filter->getActiveEntry().id, newOption );
    const EffectInstancePtr effect = transform->getEffectInstance();
    effect->setDiskRenderInProgress(true);
    amount->setValue(2.);
    filter->setValue(newFilter);
    EXPECT_TRUE( amount->hasQueuedValues() );
    EXPECT_TRUE( filter->hasQueuedValues() );
    EXPECT_TRUE( project->saveProject( dir, QString::fromUtf8("main.ntp"), 0, eProjectFileFormatText ) );
    EXPECT_TRUE( runWithTimeout([&]() { return project->saveProject( dir, QString::fromUtf8("other.ntp"), 0, eProjectFileFormatText ); }, 30) );
    QCoreApplication::processEvents();
    EXPECT_TRUE( project->saveProject( dir, QString::fromUtf8("main.py"), 0, eProjectFileFormatPython ) );
    effect->setDiskRenderInProgress(false);
    effect->applyValuesQueuedDuringDiskRender();
    EXPECT_EQ( 2., amount->getValue() );
    EXPECT_EQ( newFilter, filter->getValue() );
    amount.reset();
    filter.reset();
    transform.reset();
    for (const char * name : { "main.ntp", "other.ntp", "main.py" }) {
        SCOPED_TRACE(name);
        project->resetProject();
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(name) ) );
        const NodePtr loaded = project->getNodeByName("Queued");
        ASSERT_TRUE(loaded);
        const KnobDoublePtr loadedAmount = std::dynamic_pointer_cast<KnobDouble>( loaded->getKnobByName("skewX") );
        ASSERT_TRUE(loadedAmount);
        EXPECT_EQ( 2., loadedAmount->getValue() );
        const KnobChoicePtr loadedFilter = std::dynamic_pointer_cast<KnobChoice>( loaded->getKnobByName("filter") );
        ASSERT_TRUE(loadedFilter);
        EXPECT_EQ( newFilter, loadedFilter->getValue() );
        EXPECT_EQ( newOption, loadedFilter->getActiveEntry().id );
    }
}

// A project parameter at its default value that a node rendering to disk listens to (as through an expression that
// reads it): its set during the render waits for the end of the render (KnobHelper::holdForDiskRender()), and the saves
// during the render, in both formats, save it with that value. Each format has its own gate for the project parameters,
// which left it out.
TEST(ProjectAutoSave, SaveDuringRenderSavesAProjectParameterSetFromItsDefault)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    KnobDoublePtr frameRate = std::dynamic_pointer_cast<KnobDouble>( project->getKnobByName("frameRate") );
    ASSERT_TRUE(frameRate);
    const double defaultRate = frameRate->getDefaultValue(0);
    ASSERT_EQ( defaultRate, frameRate->getValue() );
    const double newRate = defaultRate + 6.;
    NodePtr transform = NatronTest::createNode(PLUGINID_OFX_TRANSFORM);
    ASSERT_TRUE(transform);
    const KnobIPtr listening = transform->getKnobByName("rotate");
    ASSERT_TRUE(listening);
    frameRate->addListener(false /*isExpression*/, 0, 0, listening);
    // removed before the reset of the project, whose values notify their listeners, also when the test fails
    struct ListenerScope
    {
        KnobDoublePtr knob;
        KnobIPtr listener;
        ~ListenerScope() { knob->removeListener(listener.get(), 0); }
    };
    std::unique_ptr<ListenerScope> listenerScope( new ListenerScope{ frameRate, listening } );
    const EffectInstancePtr effect = transform->getEffectInstance();
    effect->setDiskRenderInProgress(true);
    frameRate->setValue(newRate);
    EXPECT_TRUE( frameRate->hasQueuedValues() );
    EXPECT_TRUE( project->saveProject( dir, QString::fromUtf8("rate.ntp"), 0, eProjectFileFormatText ) );
    EXPECT_TRUE( project->saveProject( dir, QString::fromUtf8("rate.py"), 0, eProjectFileFormatPython ) );
    effect->setDiskRenderInProgress(false);
    effect->applyValuesQueuedDuringDiskRender();
    EXPECT_EQ( newRate, frameRate->getValue() );
    listenerScope.reset();
    transform.reset();
    for (const char * name : { "rate.ntp", "rate.py" }) {
        SCOPED_TRACE(name);
        project->resetProject();
        ASSERT_EQ( defaultRate, frameRate->getValue() );
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(name) ) );
        EXPECT_EQ( newRate, frameRate->getValue() );
    }
}

// The keyframes edited while the node renders, with a GUI on its parameters as in the Natron application, where the
// edits during a render go to the GUI curves, which the internal curves get when the render ends. From another thread
// (a Python thread, a plug-in): a key added and one removed on the rotation, and the only key of the skew removed. On
// the main thread: a key added, which the GUI curve gets at once, then moved (the queued key must not come back at its
// first time), another key moved and an interpolation changed (moves and interpolations need the main thread). Then a
// save from another thread (.ntp) and one on the main thread (.py): both files have the curves as they are once the
// render ends, the skew without animation and with its static value. The saves wrote the internal curves: without the
// keys added, with the edits undone.
TEST(ProjectAutoSave, SaveDuringRenderSavesTheKeyframesSetDuringIt)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM }, "openfx-misc") ) {
        return;
    }
    const NatronTest::ProjectResetScope resetProject;
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    NodePtr transform = NatronTest::createNode(PLUGINID_OFX_TRANSFORM);
    ASSERT_TRUE(transform);
    transform->setScriptName("Animated");
    KnobDoublePtr rotation = std::dynamic_pointer_cast<KnobDouble>( transform->getKnobByName("rotate") );
    ASSERT_TRUE(rotation);
    for (double t : { 10., 20., 30. }) {
        rotation->setValueAtTime(t, t, ViewSpec::all(), 0);
    }
    KnobDoublePtr skew = std::dynamic_pointer_cast<KnobDouble>( transform->getKnobByName("skewY") );
    ASSERT_TRUE(skew);
    skew->setValueAtTime(10., 0.5, ViewSpec::all(), 0);
    const std::shared_ptr<KnobGuiI> rotationGui = std::make_shared<NatronTest::CurvesOnlyKnobGui>(rotation);
    rotation->setKnobGuiPointer(rotationGui);
    const std::shared_ptr<KnobGuiI> skewGui = std::make_shared<NatronTest::CurvesOnlyKnobGui>(skew);
    skew->setKnobGuiPointer(skewGui);
    const EffectInstancePtr effect = transform->getEffectInstance();
    effect->setDiskRenderInProgress(true);
    // (the KnobI interface, which the Python API, the plug-ins and the curve editor call)
    KnobI* knob = rotation.get();
    KnobI* skewKnob = skew.get();
    std::thread setter([&]() {
        rotation->setValueAtTime(40., 40., ViewSpec::all(), 0);
        knob->deleteValueAtTime(eCurveChangeReasonInternal, 20., ViewSpec::all(), 0, false);
        skewKnob->deleteValueAtTime(eCurveChangeReasonInternal, 10., ViewSpec::all(), 0, false);
    });
    setter.join();
    rotation->setValueAtTime(1., 100., ViewSpec::all(), 0);
    KeyFrame moved;
    EXPECT_TRUE( knob->moveValueAtTime(eCurveChangeReasonInternal, 1., ViewSpec::all(), 0, 4., 0., &moved) );
    EXPECT_TRUE( knob->moveValueAtTime(eCurveChangeReasonInternal, 10., ViewSpec::all(), 0, 2., 0., &moved) );
    KeyFrame constant;
    EXPECT_TRUE( knob->setInterpolationAtTime(eCurveChangeReasonInternal, ViewSpec::all(), 0, 30., eKeyframeTypeConstant, &constant) );
    EXPECT_TRUE( runWithTimeout([&]() { return project->saveProject( dir, QString::fromUtf8("keys.ntp"), 0, eProjectFileFormatText ); }, 30) );
    QCoreApplication::processEvents();
    EXPECT_TRUE( project->saveProject( dir, QString::fromUtf8("keys.py"), 0, eProjectFileFormatPython ) );
    effect->setDiskRenderInProgress(false);
    effect->applyValuesQueuedDuringDiskRender();

    // the curves once the render ended, then those of each file
    auto keysOf = [](const KnobIPtr & param) {
        std::vector<std::pair<double, KeyframeTypeEnum> > keys;
        const CurvePtr curve = param ? param->getCurve(ViewIdx(0), 0) : CurvePtr();
        if (curve) {
            for (const KeyFrame& key : curve->getKeyFrames_mt_safe()) {
                keys.push_back( std::make_pair( key.getTime(), key.getInterpolation() ) );
            }
        }

        return keys;
    };
    const std::vector<std::pair<double, KeyframeTypeEnum> > expected = keysOf(rotation);
    ASSERT_EQ( 4u, expected.size() );
    EXPECT_EQ( 5., expected[0].first );
    EXPECT_EQ( 12., expected[1].first );
    EXPECT_EQ( 30., expected[2].first );
    EXPECT_EQ( eKeyframeTypeConstant, expected[2].second );
    EXPECT_EQ( 40., expected[3].first );
    EXPECT_FALSE( skew->isAnimated(0) );
    const double skewValue = skew->getValue();
    EXPECT_EQ( 0., skewValue ); // the static value: the removal doesn't copy the key's 0.5
    rotation.reset();
    skew.reset();
    transform.reset();
    for (const char * name : { "keys.ntp", "keys.py" }) {
        SCOPED_TRACE(name);
        project->resetProject();
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(name) ) );
        const NodePtr loaded = project->getNodeByName("Animated");
        ASSERT_TRUE(loaded);
        EXPECT_EQ( expected, keysOf( loaded->getKnobByName("rotate") ) );
        const KnobDoublePtr loadedSkew = std::dynamic_pointer_cast<KnobDouble>( loaded->getKnobByName("skewY") );
        ASSERT_TRUE(loadedSkew);
        EXPECT_FALSE( loadedSkew->isAnimated(0) );
        EXPECT_EQ( skewValue, loadedSkew->getValue() );
    }
}
