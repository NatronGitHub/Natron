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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm>
#include <iostream>
#include <list>
#include <map>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QSettings>
#include <QtCore/QStandardPaths>
#include <QtCore/QString>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThread>
#include <QtCore/QThreadPool>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/MemoryInfo.h"
#include "Engine/Project.h"
#include "Engine/Settings.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

#if defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
namespace {
// Puts the native settings back at Qt's default location when destroyed, also after a failed ASSERT
class NativeSettingsPathRestorer
{
public:
    NativeSettingsPathRestorer() = default;
    NativeSettingsPathRestorer(const NativeSettingsPathRestorer&) = delete;
    NativeSettingsPathRestorer& operator=(const NativeSettingsPathRestorer&) = delete;

    ~NativeSettingsPathRestorer()
    {
        // Qt's default on XDG platforms (~/.qttest/config in the Tests binary, which enables the
        // QStandardPaths test mode, see wmain.cpp)
        QSettings::setPath( QSettings::NativeFormat, QSettings::UserScope,
                            QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) );
    }
};
} // anonymous namespace
#endif

// #1728: with --no-settings (which the Tests binary uses, see wmain.cpp), Restore defaults resets the
// settings in memory and leaves the settings file alone.
TEST(Settings, RestoreDefaultKeepsSettingsFileWithNoSettings)
{
    ASSERT_TRUE( appPTR );
    SettingsPtr settings = appPTR->getCurrentSettings();
    ASSERT_TRUE( bool(settings) );
    ASSERT_TRUE( settings->isUsingDefaultSettings() );
    ASSERT_FALSE( settings->getSaveSettings() );

#if defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
    // On Linux and the BSDs, the native settings are a file, which the test redirects to a temporary
    // directory (on macOS and Windows they are in the system's preferences, which the test doesn't touch)
    QTemporaryDir configDir;
    ASSERT_TRUE( configDir.isValid() );
    QSettings::setPath( QSettings::NativeFormat, QSettings::UserScope, configDir.path() );
    NativeSettingsPathRestorer pathRestorer;
    QString fileName;
    {
        QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
        qsettings.setValue( QString::fromUtf8("NatronTestsMarker"), 1 );
        qsettings.sync();
        fileName = qsettings.fileName();
    }
    ASSERT_TRUE( fileName.startsWith( configDir.path() ) );
    ASSERT_TRUE( QFile::exists(fileName) );
#endif

    settings->restoreDefault();
    settings->removeSettingsFile(); // what Save does after Restore defaults (#1808)

    // saving stays off: a later change of a preference doesn't write the settings file either
    EXPECT_FALSE( settings->getSaveSettings() );
    settings->setSaveSettings(false); // if the check failed: the next tests must not write the user's settings

#if defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
    EXPECT_TRUE( QFile::exists(fileName) );
#endif
}

#if defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
namespace {
// Turns saving the settings on, and when destroyed, also after a failed ASSERT, turns it off again (the Tests
// binary runs with --no-settings) and resets the setting the test changes
class SavingSettingsGuard
{
public:
    SavingSettingsGuard(const SettingsPtr& settings,
                        const KnobIntPtr& knob)
        : _settings(settings)
        , _knob(knob)
    {
        _settings->setSaveSettings(true);
    }

    SavingSettingsGuard(const SavingSettingsGuard&) = delete;
    SavingSettingsGuard& operator=(const SavingSettingsGuard&) = delete;

    ~SavingSettingsGuard()
    {
        _settings->setSaveSettings(false);
        _knob->resetToDefaultValue(0);
    }

private:
    SettingsPtr _settings;
    KnobIntPtr _knob;
};
} // anonymous namespace
#endif

// #1808: Preferences > Restore defaults, then Discard, must keep the user's settings. Restore defaults resets the
// settings in memory only: the settings file keeps the saved values, which Discard restores, until Save.
TEST(Settings, RestoreDefaultKeepsSettingsFileUntilSaved)
{
#if defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
    ASSERT_TRUE( appPTR );
    SettingsPtr settings = appPTR->getCurrentSettings();
    ASSERT_TRUE( bool(settings) );
    KnobIntPtr knob = settings->getKnobByNameAndType<KnobInt>("maxUndoRedo");
    ASSERT_TRUE( bool(knob) );
    const int defaultValue = knob->getDefaultValue(0);
    const int savedValue = defaultValue + 1;

    // The native settings are a file, which the test redirects to a temporary directory, with saving on (see
    // RestoreDefaultKeepsSettingsFileWithNoSettings)
    QTemporaryDir configDir;
    ASSERT_TRUE( configDir.isValid() );
    QSettings::setPath( QSettings::NativeFormat, QSettings::UserScope, configDir.path() );
    NativeSettingsPathRestorer pathRestorer;
    QString fileName;
    {
        QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
        fileName = qsettings.fileName();
    }
    ASSERT_TRUE( fileName.startsWith( configDir.path() ) ) << fileName.toStdString();
    SavingSettingsGuard saving(settings, knob);

    std::vector<KnobI*> changed(1, knob.get());
    knob->setValue(savedValue);
    settings->saveSettings(changed, false, false);
    ASSERT_TRUE( QFile::exists(fileName) );

    settings->restoreDefault();
    EXPECT_EQ( defaultValue, knob->getValue() );
    EXPECT_TRUE( settings->getSaveSettings() );
    EXPECT_TRUE( QFile::exists(fileName) ) << "Restore defaults removed the settings file";
    {
        QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
        EXPECT_EQ( savedValue, qsettings.value( QString::fromUtf8("maxUndoRedo") ).toInt() );
    }

    // Discard: the panel restores the changed settings from the file
    settings->restoreKnobsFromSettings(changed);
    EXPECT_EQ( savedValue, knob->getValue() );

    // Save: the panel removes the file, then saves the changed settings
    settings->removeSettingsFile();
    EXPECT_FALSE( QFile::exists(fileName) );
#else
    // On macOS and Windows the native settings are in the system's preferences, which can't be redirected
    NatronTest::skip("needs file-based native settings (Linux, BSD)");
#endif
}

// #1261: the custom OpenColorIO configuration may be a built-in config of the plug-ins' OpenColorIO, given by its URI
// ("ocio://default" since OpenColorIO 2.2, "ocio://studio-config-latest" since 2.3), which is not a file: it is passed
// to the plug-ins in the OCIO environment variable. It was rejected with "No such file". (The startup check,
// doOCIOStartupCheckIfNeeded(), which accepts it too, asks a question and is not tested here.)
TEST(Settings, CustomOcioConfigAcceptsBuiltinConfigUri)
{
    ASSERT_TRUE( appPTR );
    SettingsPtr settings = appPTR->getCurrentSettings();
    ASSERT_TRUE( bool(settings) );
    ASSERT_FALSE( settings->getSaveSettings() ); // --no-settings: the changes below are not saved
    KnobChoicePtr config = settings->getKnobByNameAndType<KnobChoice>("ocioConfig");
    ASSERT_TRUE( bool(config) );
    KnobFilePtr customFile = settings->getKnobByNameAndType<KnobFile>("ocioCustomConfigFile");
    ASSERT_TRUE( bool(customFile) );
    const int customIndex = config->getNumEntries() - 1; // "Custom config" is the last entry
    const int savedIndex = config->getValue();
    const std::string savedFile = customFile->getValue();
    const bool hadEnv = qEnvironmentVariableIsSet(NATRON_OCIO_ENV_VAR_NAME);
    const QByteArray savedEnv = qgetenv(NATRON_OCIO_ENV_VAR_NAME);

    // the OCIO environment variable overrides the preferences: unset it while the test chooses the config
    qunsetenv(NATRON_OCIO_ENV_VAR_NAME);
    config->setValue(customIndex);
    customFile->setValue("ocio://default");
    const QByteArray env = qgetenv(NATRON_OCIO_ENV_VAR_NAME);

    // restore the environment, then the preferences (which read it first)
    if (hadEnv) {
        qputenv(NATRON_OCIO_ENV_VAR_NAME, savedEnv);
    } else {
        qunsetenv(NATRON_OCIO_ENV_VAR_NAME);
    }
    customFile->setValue(savedFile);
    config->setValue(savedIndex);

    EXPECT_EQ( QByteArray("ocio://default"), env );
}

#if defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
namespace {
// Gives the OpenColorIO configuration menu the bundled entries of a Natron 2.6 installation, with saving on, and when
// destroyed, also after a failed ASSERT, puts back its entries, its value and the saved name it had, and turns saving
// off (the Tests binary runs with --no-settings)
class OcioConfigMenuGuard
{
public:
    OcioConfigMenuGuard(const SettingsPtr& settings,
                        const KnobChoicePtr& knob)
        : _settings(settings)
        , _knob(knob)
        , _entries( knob->getEntries_mt_safe() )
        , _value( knob->getValue() )
    {
        _settings->setSaveSettings(true);
    }

    OcioConfigMenuGuard(const OcioConfigMenuGuard&) = delete;
    OcioConfigMenuGuard& operator=(const OcioConfigMenuGuard&) = delete;

    ~OcioConfigMenuGuard()
    {
        _knob->populateChoices(_entries);
        // an entry of the menu: no configuration is missing any more
        {
            QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
            const std::string name = ( (_value >= 0) && ( _value < (int)_entries.size() ) ) ? _entries[_value].id : std::string();
            qsettings.setValue( QString::fromUtf8("ocioConfig"), QString::fromUtf8( name.c_str() ) );
        }
        std::vector<KnobI*> knobs(1, _knob.get());
        _settings->restoreKnobsFromSettings(knobs);
        _settings->setSaveSettings(false);
    }

private:
    SettingsPtr _settings;
    KnobChoicePtr _knob;
    std::vector<ChoiceOption> _entries;
    int _value;
};

std::vector<ChoiceOption>
ocioConfigMenu(const std::vector<std::string>& names)
{
    std::vector<ChoiceOption> entries;
    for (const std::string& name : names) {
        entries.push_back( ChoiceOption(name) );
    }

    return entries;
}

QString
savedOcioConfig()
{
    QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );

    return qsettings.value( QString::fromUtf8("ocioConfig") ).toString();
}
} // anonymous namespace
#endif

// #3082: the preferences of Natron 2.5 select "blender", its default, which Natron 2.6 no longer bundles. The saved
// name is kept (a later save doesn't replace it with the default that is used meanwhile), the user is told which
// configuration is used and how to install blender (unless $OCIO, which is used instead, was set), and once blender is
// installed, it is selected again; Restore Defaults keeps it, and another choice (by the user, from Python, or "Do Not
// Show This Again" in the message) replaces it. Before this fix, the name was dropped and the default used silently.
TEST(Settings, MissingSavedOcioConfigIsKeptAndReported)
{
#if defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
    ASSERT_TRUE( appPTR );
    SettingsPtr settings = appPTR->getCurrentSettings();
    ASSERT_TRUE( bool(settings) );
    KnobChoicePtr knob = settings->getKnobByNameAndType<KnobChoice>("ocioConfig");
    ASSERT_TRUE( bool(knob) );

    // the native settings are a file, in a temporary directory (see RestoreDefaultKeepsSettingsFileWithNoSettings)
    QTemporaryDir configDir;
    ASSERT_TRUE( configDir.isValid() );
    QSettings::setPath( QSettings::NativeFormat, QSettings::UserScope, configDir.path() );
    NativeSettingsPathRestorer pathRestorer;
    OcioConfigMenuGuard menuGuard(settings, knob);

    // the menu of a Natron 2.6 installation: natron is the default
    const std::vector<ChoiceOption> bundled = ocioConfigMenu({"natron", "nuke-default", "Custom config"});
    knob->populateChoices(bundled);
    knob->setValue(0);
    {
        QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
        qsettings.setValue( QString::fromUtf8("ocioConfig"), QString::fromUtf8("blender") ); // saved by Natron 2.5
    }
    std::vector<KnobI*> knobs(1, knob.get());
    settings->restoreKnobsFromSettings(knobs);

    // the default is used, the name is kept and reported
    EXPECT_EQ( std::string("natron"), knob->getActiveEntry().id );
    EXPECT_EQ( std::string("blender"), settings->getMissingOcioConfig() );
    const QString message = settings->getMissingOcioConfigMessage();
    EXPECT_TRUE( message.contains( QString::fromUtf8("\"blender\"") ) ) << message.toStdString();
    EXPECT_TRUE( message.contains( QString::fromUtf8("https://github.com/NatronGitHub/OpenColorIO-Configs/releases/download/") ) ) << message.toStdString();
    EXPECT_TRUE( message.contains( QString::fromUtf8("Custom config") ) ) << message.toStdString();
    const QString used = QFile::decodeName( qgetenv(NATRON_OCIO_ENV_VAR_NAME) );
    if ( !used.isEmpty() ) {
        EXPECT_TRUE( message.contains(used) ) << message.toStdString(); // the configuration used meanwhile
    }
    EXPECT_EQ( !settings->isOcioSetByEnvironment(), settings->isMissingOcioConfigReported() );
    // saving it (as Natron does when the preferences are saved) keeps it
    settings->saveSettings(knobs, false, false);
    EXPECT_EQ( QString::fromUtf8("blender"), savedOcioConfig() );

    // blender installed (unzipped into the configurations folder): it is in the menu, and selected again
    knob->populateChoices( ocioConfigMenu({"blender", "natron", "nuke-default", "Custom config"}) );
    settings->restoreKnobsFromSettings(knobs);
    EXPECT_EQ( std::string("blender"), knob->getActiveEntry().id );
    EXPECT_TRUE( settings->getMissingOcioConfig().empty() );
    EXPECT_TRUE( settings->getMissingOcioConfigMessage().isEmpty() );
    settings->saveSettings(knobs, false, false);
    EXPECT_EQ( QString::fromUtf8("blender"), savedOcioConfig() );

    // not installed again: Restore Defaults keeps blender in memory (for Discard; the panel's Save after it removes
    // the settings file, which resets every preference, blender included)
    knob->populateChoices(bundled);
    settings->restoreKnobsFromSettings(knobs);
    EXPECT_EQ( std::string("blender"), settings->getMissingOcioConfig() );
    settings->restoreDefault();
    EXPECT_EQ( std::string("blender"), settings->getMissingOcioConfig() );
    settings->saveSettings(knobs, false, false);
    EXPECT_EQ( QString::fromUtf8("blender"), savedOcioConfig() );

    // the user selects another configuration: the choice replaces blender
    knob->setValue(1, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL); // nuke-default
    EXPECT_TRUE( settings->getMissingOcioConfig().empty() );
    EXPECT_FALSE( settings->isMissingOcioConfigReported() );
    settings->saveSettings(knobs, false, false);
    EXPECT_EQ( QString::fromUtf8("nuke-default"), savedOcioConfig() );

    // a script (init.py) selects another configuration: the same
    {
        QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
        qsettings.setValue( QString::fromUtf8("ocioConfig"), QString::fromUtf8("blender") );
    }
    knob->setValue(0); // natron, the default, from the restore below
    settings->restoreKnobsFromSettings(knobs);
    ASSERT_EQ( std::string("blender"), settings->getMissingOcioConfig() );
    knob->setValue(1); // nuke-default, not a user edit
    EXPECT_TRUE( settings->getMissingOcioConfig().empty() );
    settings->saveSettings(knobs, false, false);
    EXPECT_EQ( QString::fromUtf8("nuke-default"), savedOcioConfig() );

    // "Do Not Show This Again" in the message: the configuration used now replaces blender
    {
        QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
        qsettings.setValue( QString::fromUtf8("ocioConfig"), QString::fromUtf8("blender") );
    }
    knob->setValue(0);
    settings->restoreKnobsFromSettings(knobs);
    ASSERT_EQ( std::string("blender"), settings->getMissingOcioConfig() );
    settings->acceptMissingOcioConfigReplacement();
    EXPECT_TRUE( settings->getMissingOcioConfig().empty() );
    EXPECT_EQ( QString::fromUtf8("natron"), savedOcioConfig() );

    // the user selects another configuration in the Preferences panel, then Discards: blender is kept (what
    // PreferencesPanel::closeEvent() does: the shown value back, then the missing name)
    {
        QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
        qsettings.setValue( QString::fromUtf8("ocioConfig"), QString::fromUtf8("blender") );
    }
    knob->setValue(0);
    settings->restoreKnobsFromSettings(knobs);
    const std::string shownMissing = settings->getMissingOcioConfig();
    ASSERT_EQ( std::string("blender"), shownMissing );
    knob->setValue(1, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL); // nuke-default
    EXPECT_TRUE( settings->getMissingOcioConfig().empty() );
    knob->setValue(0); // Discard: natron, the shown value
    settings->restoreMissingOcioConfig(shownMissing);
    EXPECT_EQ( std::string("blender"), settings->getMissingOcioConfig() );
    EXPECT_EQ( !settings->isOcioSetByEnvironment(), settings->isMissingOcioConfigReported() );
    settings->saveSettings(knobs, false, false);
    EXPECT_EQ( QString::fromUtf8("blender"), savedOcioConfig() );
#else
    // On macOS and Windows the native settings are in the system's preferences, which can't be redirected
    NatronTest::skip("needs file-based native settings (Linux, BSD)");
#endif
}

namespace {
// Sets a path variable of the project ([Project], [OCIO]…), and when destroyed, also after a failed ASSERT, restores
// all of them
class ProjectPathVariablesGuard
{
public:
    explicit ProjectPathVariablesGuard(const ProjectPtr& project)
        : _knob( project->getEnvVarKnob() )
        , _saved( _knob->getValue() )
    {
    }

    ProjectPathVariablesGuard(const ProjectPathVariablesGuard&) = delete;
    ProjectPathVariablesGuard& operator=(const ProjectPathVariablesGuard&) = delete;

    ~ProjectPathVariablesGuard()
    {
        _knob->setValue(_saved);
    }

    void set(const std::string& name,
             const std::string& value)
    {
        std::list<std::vector<std::string> > table;
        _knob->decodeFromKnobTableFormat(_knob->getValue(), &table);
        bool found = false;
        for (std::vector<std::string>& row : table) {
            if (row[0] == name) {
                row[1] = value;
                found = true;
            }
        }
        if (!found) {
            table.push_back( std::vector<std::string>{name, value} );
        }
        _knob->setValue( _knob->encodeToKnobTableFormat(table) );
    }

private:
    KnobPathPtr _knob;
    std::string _saved;
};
} // anonymous namespace

// #1261: a URI, e.g. a built-in OCIO config in the OCIO config file parameter of the OpenColorIO plug-ins (whose
// default is the OCIO environment variable), is not a path relative to the project folder. In a saved project, the
// plug-ins got "<project folder>/ocio://default".
TEST(ProjectPaths, UriIsNotRelativeToTheProject)
{
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    ProjectPathVariablesGuard variables(project);
    const std::string projectDir = QDir::tempPath().toStdString();
    variables.set(NATRON_PROJECT_ENV_VAR_NAME, projectDir); // a saved project

    std::string uri("ocio://default");
    project->canonicalizePath(uri);
    EXPECT_EQ("ocio://default", uri);
    EXPECT_FALSE( Project::isRelative("ocio://default") );
    EXPECT_FALSE( Project::isRelative("https://example.com/a.exr") );
    // a relative path still is relative to the project folder
    EXPECT_TRUE( Project::isRelative("image.png") );
    EXPECT_TRUE( Project::isRelative("dir/image://x.png") );
#ifdef __NATRON_WIN32__
    EXPECT_FALSE( Project::isRelative("C://dir/image.png") ); // a drive, not a one-letter scheme: still absolute
#endif
    std::string uriToMakeRelative("ocio://default");
    project->makeRelativeToProject(uriToMakeRelative);
    EXPECT_EQ("ocio://default", uriToMakeRelative);
    std::string relative("NatronTestNoSuchFile.png");
    project->canonicalizePath(relative);
    EXPECT_EQ(projectDir + (projectDir.back() == '/' ? "" : "/") + "NatronTestNoSuchFile.png", relative);
}

// #1261: a built-in OCIO config (ocio://...) has no folder: the [OCIO] path variable of the projects keeps its value,
// so that their [OCIO]/... paths still read the files they were saved with. It was set to "".
TEST(ProjectPaths, BuiltinOcioConfigKeepsOcioPathVariable)
{
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    ProjectPathVariablesGuard variables(project);
    variables.set(NATRON_OCIO_ENV_VAR_NAME, "/NatronTest/ocio");

    project->onOCIOConfigPathChanged(std::string(), false); // what a built-in config sets
    std::map<std::string, std::string> env;
    project->getEnvironmentVariables(env);
    EXPECT_EQ("/NatronTest/ocio", env[NATRON_OCIO_ENV_VAR_NAME]);

    // a config file still sets it to its folder
    project->onOCIOConfigPathChanged("/NatronTest/other", false);
    env.clear();
    project->getEnvironmentVariables(env);
    EXPECT_EQ("/NatronTest/other", env[NATRON_OCIO_ENV_VAR_NAME]);
}

// #2885: AppManager::setNThreadsToRender(), which Settings::restoreSettings() calls at launch with the restored
// value (the default 0 with --no-settings) and which changes no knob, sizes the global thread pool: 0 gives
// min(hardware threads, RAM / 3.5 GiB), at least 1, -1 gives 1, and a count gives that count. The pool kept Qt's
// default size until the setting changed.
TEST(Settings, NumberOfRenderThreadsSizesTheThreadPool)
{
    ASSERT_TRUE( appPTR );
    QThreadPool* pool = QThreadPool::globalInstance();
    const int maxThreadCount = pool->maxThreadCount();
    int nThreadsToRender = 0;
    int nThreadsPerEffect = 0;
    appPTR->getNThreadsSettings(&nThreadsToRender, &nThreadsPerEffect);

    const unsigned long long ramPerThread = 3584ULL * 1024ULL * 1024ULL; // 3.5 GiB
    const int guessed = (int)std::min<unsigned long long>( std::max<unsigned long long>(1, getSystemTotalRAM() / ramPerThread),
                                                           std::max( 1, QThread::idealThreadCount() ) );
    const int otherSize = (guessed == 1) ? 2 : 1;

    pool->setMaxThreadCount(otherSize);
    appPTR->setNThreadsToRender(0);
    EXPECT_EQ( guessed, pool->maxThreadCount() );

    appPTR->setNThreadsToRender(-1);
    EXPECT_EQ( 1, pool->maxThreadCount() );

    appPTR->setNThreadsToRender(3);
    EXPECT_EQ( 3, pool->maxThreadCount() );

    appPTR->setNThreadsToRender(nThreadsToRender);
    pool->setMaxThreadCount(maxThreadCount);
}
