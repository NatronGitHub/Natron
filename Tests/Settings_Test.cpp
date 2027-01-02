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
#include <cmath>
#include <iostream>
#include <list>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QProcess>
#include <QtCore/QStringList>
#include <QtCore/QRegularExpression>
#include <QtCore/QSettings>
#include <QtCore/QStandardPaths>
#include <QtCore/QString>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThread>
#include <QtCore/QThreadPool>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/GPURender.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/LogEntry.h"
#include "Engine/MemoryInfo.h"
#include "Engine/NatronQSettings.h"
#include "Engine/Project.h"
#include "Engine/SavedPaths.h"
#include "Engine/Settings.h"
#include "Engine/StandardPaths.h"
#include "Global/StrUtils.h"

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
// ("ocio://default" since OpenColorIO 2.2, "ocio://studio-config-latest" since 2.3), which is not a file: it is the
// configuration of new projects, which passes it to the plug-ins in the OCIO environment variable. It was rejected with
// "No such file". (The startup check, doOCIOStartupCheckIfNeeded(), which accepts it too, asks a question and is not
// tested here.)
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
    const QString savedEnvAtStartup = settings->getOcioEnvAtStartup();
    const bool savedEnvAtStartupInherited = settings->isOcioEnvAtStartupInherited();
    // the plug-ins keep the configuration of the session: the new project that the change gives doesn't change it
    QString pluginsConfig;
    const bool pluginsUsedConfig = appPTR->setOCIOConfigUsedByPluginsForTesting(true, qEnvironmentVariable(NATRON_OCIO_ENV_VAR_NAME),
                                                                                &pluginsConfig);

    // the OCIO environment variable at startup overrides the preferences: none while the test chooses the config
    settings->setOcioEnvAtStartupForTesting( QString() );
    config->setValue(customIndex);
    customFile->setValue("ocio://default");
    const std::string forNewProjects = settings->getOcioConfigForNewProjects();
    QString error;
    const QString resolved = settings->resolveOcioConfig(forNewProjects, NULL, &error);

    settings->setOcioEnvAtStartupForTesting(savedEnvAtStartup, savedEnvAtStartupInherited);
    customFile->setValue(savedFile);
    config->setValue(savedIndex);
    QString ignored;
    appPTR->setOCIOConfigUsedByPluginsForTesting(pluginsUsedConfig, pluginsConfig, &ignored);

    EXPECT_EQ( std::string("ocio://default"), forNewProjects );
    EXPECT_EQ( QString::fromUtf8("ocio://default"), resolved ) << error.toStdString();
}

// #1261: the menu of the OpenColorIO configuration lists the configurations built into OpenColorIO, by their URIs,
// before "Custom config", the last entry; choosing one makes it the configuration of new projects, which passes it to
// the plug-ins as is (Natron doesn't link OpenColorIO: the plug-ins read it).
TEST(Settings, OcioConfigMenuListsBuiltinConfigs)
{
    ASSERT_TRUE( appPTR );
    SettingsPtr settings = appPTR->getCurrentSettings();
    ASSERT_TRUE( bool(settings) );
    ASSERT_FALSE( settings->getSaveSettings() ); // --no-settings: the changes below are not saved
    KnobChoicePtr config = settings->getKnobByNameAndType<KnobChoice>("ocioConfig");
    ASSERT_TRUE( bool(config) );
    KnobFilePtr customFile = settings->getKnobByNameAndType<KnobFile>("ocioCustomConfigFile");
    ASSERT_TRUE( bool(customFile) );
    const std::vector<ChoiceOption> entries = config->getEntries_mt_safe();
    const char* const uris[] = { "ocio://default", "ocio://studio-config-latest", "ocio://cg-config-latest" };
    const char* const minOcio[] = { "OpenColorIO 2.2 or later", "OpenColorIO 2.3 or later", "OpenColorIO 2.3 or later" };
    const std::size_t n = sizeof(uris) / sizeof(uris[0]);
    ASSERT_GE( entries.size(), n + 1 );
    EXPECT_EQ( std::string("Custom config"), entries.back().id );
    for (std::size_t i = 0; i < n; ++i) {
        const ChoiceOption& entry = entries[entries.size() - 1 - n + i];
        EXPECT_EQ( std::string(uris[i]), entry.id );
        EXPECT_NE( std::string::npos, entry.tooltip.find(minOcio[i]) ) << entry.tooltip;
    }

    const int savedIndex = config->getValue();
    const QString savedEnvAtStartup = settings->getOcioEnvAtStartup();
    const bool savedEnvAtStartupInherited = settings->isOcioEnvAtStartupInherited();
    // the plug-ins keep the configuration of the session: the new project that the change gives doesn't change it
    QString pluginsConfig;
    const bool pluginsUsedConfig = appPTR->setOCIOConfigUsedByPluginsForTesting(true, qEnvironmentVariable(NATRON_OCIO_ENV_VAR_NAME),
                                                                                &pluginsConfig);
    // the OCIO environment variable at startup overrides the preferences: none while the test chooses the config
    settings->setOcioEnvAtStartupForTesting( QString() );
    std::vector<std::string> forNewProjects, resolved;
    std::vector<bool> customFileEnabled;
    QString errors;
    for (std::size_t i = 0; i < n; ++i) {
        config->setValue( (int)(entries.size() - 1 - n + i) );
        customFileEnabled.push_back( customFile->isEnabled(0) );
        forNewProjects.push_back( settings->getOcioConfigForNewProjects() );
        QString error;
        resolved.push_back( settings->resolveOcioConfig(forNewProjects.back(), NULL, &error).toStdString() );
        errors += error;
    }

    settings->setOcioEnvAtStartupForTesting(savedEnvAtStartup, savedEnvAtStartupInherited);
    config->setValue(savedIndex);
    QString ignored;
    appPTR->setOCIOConfigUsedByPluginsForTesting(pluginsUsedConfig, pluginsConfig, &ignored);

    for (std::size_t i = 0; i < n; ++i) {
        SCOPED_TRACE(uris[i]);
        EXPECT_FALSE( customFileEnabled[i] );
        EXPECT_EQ( std::string(uris[i]), forNewProjects[i] );
        EXPECT_EQ( std::string(uris[i]), resolved[i] );
    }
    EXPECT_TRUE( errors.isEmpty() ) << errors.toStdString();
}

// #1261: the startup check (doOCIOStartupCheckIfNeeded(), on by default) offers to switch to the default natron
// configuration when another bundled one is selected, and keeps a configuration built into OpenColorIO without asking,
// whether it is chosen in the menu or set as the custom file. It asked at every start when an ocio:// entry of the
// menu was selected. Without a user interface, the question is answered Yes (AppInstance::questionDialog()): a
// configuration that the check asks about is replaced by natron.
TEST(Settings, OcioStartupCheckKeepsBuiltinConfigs)
{
    ASSERT_TRUE( appPTR );
    ASSERT_TRUE( bool( appPTR->getTopLevelInstance() ) );
    SettingsPtr settings = appPTR->getCurrentSettings();
    ASSERT_TRUE( bool(settings) );
    ASSERT_FALSE( settings->getSaveSettings() ); // --no-settings: the changes below are not saved
    ASSERT_TRUE( settings->getMissingOcioConfig().empty() ); // the check would report it instead
    KnobChoicePtr config = settings->getKnobByNameAndType<KnobChoice>("ocioConfig");
    ASSERT_TRUE( bool(config) );
    KnobFilePtr customFile = settings->getKnobByNameAndType<KnobFile>("ocioCustomConfigFile");
    ASSERT_TRUE( bool(customFile) );
    KnobBoolPtr check = settings->getKnobByNameAndType<KnobBool>("startupCheckOCIO");
    ASSERT_TRUE( bool(check) );
    const std::vector<ChoiceOption> savedEntries = config->getEntries_mt_safe();
    const int savedIndex = config->getValue();
    const int savedDefault = config->getDefaultValue(0);
    const bool savedCheck = check->getValue();
    const std::string savedFile = customFile->getValue();
    const bool savedFileEnabled = customFile->isEnabled(0);
    QString pluginsConfig;
    const bool pluginsUsedConfig = appPTR->setOCIOConfigUsedByPluginsForTesting(true, qEnvironmentVariable(NATRON_OCIO_ENV_VAR_NAME),
                                                                                &pluginsConfig);

    // the menu of a Natron 2.6 installation, whose default is natron
    const std::vector<std::string> menu = { "natron", "nuke-default", "ocio://default", "ocio://studio-config-latest",
                                            "ocio://cg-config-latest", "Custom config" };
    std::vector<ChoiceOption> entries;
    for (const std::string& id : menu) {
        entries.push_back( ChoiceOption(id) );
    }
    config->populateChoices(entries);
    config->setDefaultValueWithoutApplying(0);
    check->setValue(true);
    // what the check leaves selected, for each entry (and, for "Custom config", a built-in URI as the file)
    std::vector<std::string> after;
    for (std::size_t i = 0; i < menu.size(); ++i) {
        config->setValue(0);
        config->setValue( (int)i );
        if (menu[i] == "Custom config") {
            customFile->setValue("ocio://default");
        }
        settings->doOCIOStartupCheckIfNeeded();
        after.push_back( config->getActiveEntry().id );
    }

    customFile->setValue(savedFile);
    check->setValue(savedCheck);
    config->setDefaultValueWithoutApplying(savedDefault);
    config->populateChoices(savedEntries);
    // a user edit: not a session-only value (the check's answer, without a user interface, is one)
    config->setValue( savedIndex == 0 ? 1 : 0, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
    config->setValue( savedIndex, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL );
    customFile->setAllDimensionsEnabled(savedFileEnabled);
    QString ignored;
    appPTR->setOCIOConfigUsedByPluginsForTesting(pluginsUsedConfig, pluginsConfig, &ignored);

    ASSERT_EQ( menu.size(), after.size() );
    EXPECT_EQ( std::string("natron"), after[0] ); // the default: nothing to ask
    EXPECT_EQ( std::string("natron"), after[1] ); // another bundled configuration: asked, and replaced
    for (std::size_t i = 2; i < 5; ++i) {
        EXPECT_EQ( menu[i], after[i] ); // built into OpenColorIO: kept without asking
    }
    EXPECT_EQ( std::string("Custom config"), after[5] ); // a built-in URI as the custom file: kept without asking
}

#if defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
namespace {
// Gives the OpenColorIO configuration menu the bundled entries of a Natron 2.6 installation, with saving on, and when
// destroyed, also after a failed ASSERT, puts back its entries, its default, its value and active entry, the saved name
// it had and the state of the custom file, and turns saving off (the Tests binary runs with --no-settings). The tests
// set the menu's default to its natron entry: the default is an index, which is "Custom config" in a build without the
// bundled configurations, such as the tests' (a reset to it would select another configuration).
class OcioConfigMenuGuard
{
public:
    OcioConfigMenuGuard(const SettingsPtr& settings,
                        const KnobChoicePtr& knob)
        : _settings(settings)
        , _knob(knob)
        , _entries( knob->getEntries_mt_safe() )
        , _value( knob->getValue() )
        , _default( knob->getDefaultValue(0) )
        , _customFile( settings->getKnobByNameAndType<KnobFile>("ocioCustomConfigFile") )
        , _customFileEnabled( _customFile && _customFile->isEnabled(0) )
    {
        _settings->setSaveSettings(true);
        // the plug-ins keep the configuration of the session: the changes of the preference don't change it for the
        // new project
        _pluginsUsedConfig = appPTR->setOCIOConfigUsedByPluginsForTesting(true, qEnvironmentVariable(NATRON_OCIO_ENV_VAR_NAME),
                                                                          &_pluginsConfig);
    }

    OcioConfigMenuGuard(const OcioConfigMenuGuard&) = delete;
    OcioConfigMenuGuard& operator=(const OcioConfigMenuGuard&) = delete;

    ~OcioConfigMenuGuard()
    {
        _knob->setDefaultValueWithoutApplying(_default);
        _knob->populateChoices(_entries);
        // an entry of the menu: no configuration is missing any more
        {
            QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
            const std::string name = ( (_value >= 0) && ( _value < (int)_entries.size() ) ) ? _entries[_value].id : std::string();
            qsettings.setValue( QString::fromUtf8("ocioConfig"), QString::fromUtf8( name.c_str() ) );
        }
        std::vector<KnobI*> knobs(1, _knob.get());
        _settings->restoreKnobsFromSettings(knobs);
        // populateChoices() keeps the test's option as the active entry, missing, when the value stays at its index,
        // and the custom file keeps its state
        if ( (_value >= 0) && ( _value < (int)_entries.size() ) ) {
            _knob->setActiveEntry(_entries[_value]);
        }
        if (_customFile) {
            _customFile->setAllDimensionsEnabled(_customFileEnabled);
        }
        _settings->setSaveSettings(false);
        QString ignored;
        appPTR->setOCIOConfigUsedByPluginsForTesting(_pluginsUsedConfig, _pluginsConfig, &ignored);
    }

private:
    SettingsPtr _settings;
    KnobChoicePtr _knob;
    std::vector<ChoiceOption> _entries;
    int _value;
    int _default;
    KnobFilePtr _customFile;
    bool _customFileEnabled;
    bool _pluginsUsedConfig = false;
    QString _pluginsConfig;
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
    knob->setDefaultValueWithoutApplying(0);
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
    const QString used = qEnvironmentVariable(NATRON_OCIO_ENV_VAR_NAME);
    if ( !used.isEmpty() ) {
        EXPECT_TRUE( message.contains(used) ) << message.toStdString(); // the configuration used meanwhile
    }
    EXPECT_EQ( !settings->isOcioSetByEnvironment(), settings->isMissingOcioConfigReported() );
    // the one line that NatronRenderer prints at each start (#3165): the same facts, without a newline
    {
        const QString line = settings->getMissingOcioConfigLine();
        EXPECT_FALSE( line.contains( QLatin1Char('\n') ) ) << line.toStdString();
        EXPECT_TRUE( line.contains( QString::fromUtf8("\"blender\"") ) ) << line.toStdString();
        EXPECT_TRUE( line.contains( QString::fromUtf8("https://github.com/NatronGitHub/OpenColorIO-Configs/releases/download/") ) ) << line.toStdString();
        EXPECT_TRUE( line.contains( QString::fromUtf8("OCIO environment variable") ) ) << line.toStdString();
        EXPECT_TRUE( line.contains( QString::fromUtf8("\"Custom config\"") ) ) << line.toStdString();
        EXPECT_TRUE( line.contains( used.isEmpty() ? QString::fromUtf8("no configuration is used") : used ) ) << line.toStdString();
    }
    // another configuration that is not installed: no download address
    {
        QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
        qsettings.setValue( QString::fromUtf8("ocioConfig"), QString::fromUtf8("aces_1.0.3") );
    }
    settings->restoreKnobsFromSettings(knobs);
    ASSERT_EQ( std::string("aces_1.0.3"), settings->getMissingOcioConfig() );
    {
        const QString line = settings->getMissingOcioConfigLine();
        EXPECT_FALSE( line.contains( QLatin1Char('\n') ) ) << line.toStdString();
        EXPECT_TRUE( line.contains( QString::fromUtf8("\"aces_1.0.3\"") ) ) << line.toStdString();
        EXPECT_FALSE( line.contains( QString::fromUtf8("https://") ) ) << line.toStdString();
        EXPECT_TRUE( line.contains( QString::fromUtf8("OCIO environment variable") ) ) << line.toStdString();
        EXPECT_TRUE( line.contains( QString::fromUtf8("\"Custom config\"") ) ) << line.toStdString();
    }
    {
        QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
        qsettings.setValue( QString::fromUtf8("ocioConfig"), QString::fromUtf8("blender") );
    }
    settings->restoreKnobsFromSettings(knobs);
    ASSERT_EQ( std::string("blender"), settings->getMissingOcioConfig() );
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

// #1261: the menu gained the built-in configurations before "Custom config", which moved; the preferences save the
// entry by its name, so that those of Natron 2.5 that select "Custom config" with a file load unchanged, and are saved
// unchanged.
TEST(Settings, Natron25CustomOcioConfigFileLoadsUnchanged)
{
#if defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
    ASSERT_TRUE( appPTR );
    SettingsPtr settings = appPTR->getCurrentSettings();
    ASSERT_TRUE( bool(settings) );
    KnobChoicePtr knob = settings->getKnobByNameAndType<KnobChoice>("ocioConfig");
    ASSERT_TRUE( bool(knob) );
    KnobFilePtr customFile = settings->getKnobByNameAndType<KnobFile>("ocioCustomConfigFile");
    ASSERT_TRUE( bool(customFile) );

    // the native settings are a file, in a temporary directory (see RestoreDefaultKeepsSettingsFileWithNoSettings)
    QTemporaryDir configDir;
    ASSERT_TRUE( configDir.isValid() );
    QSettings::setPath( QSettings::NativeFormat, QSettings::UserScope, configDir.path() );
    NativeSettingsPathRestorer pathRestorer;
    const QString file = configDir.path() + QString::fromUtf8("/mine/config.ocio");
    ASSERT_TRUE( QDir( configDir.path() ).mkpath( QString::fromUtf8("mine") ) );
    ASSERT_TRUE( NatronTest::writeFile( file, QByteArray("ocio_profile_version: 2\n") ) );
    const std::string savedFile = customFile->getValue();
    const QString savedEnvAtStartup = settings->getOcioEnvAtStartup();
    const bool savedEnvAtStartupInherited = settings->isOcioEnvAtStartupInherited();
    OcioConfigMenuGuard menuGuard(settings, knob);
    settings->setOcioEnvAtStartupForTesting( QString() );
    // the menu of a Natron 2.6 installation, where "Custom config" has another index than in Natron 2.5's menu (the
    // bundled configurations, then "Custom config")
    knob->populateChoices( ocioConfigMenu( {"natron", "nuke-default", "ocio://default", "ocio://studio-config-latest",
                                            "ocio://cg-config-latest", "Custom config"} ) );
    knob->setDefaultValueWithoutApplying(0);
    knob->setValue(0); // natron, the default
    {
        // saved by Natron 2.5
        QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
        qsettings.setValue( QString::fromUtf8("ocioConfig"), QString::fromUtf8("Custom config") );
        qsettings.setValue( QString::fromUtf8("ocioCustomConfigFile"), file );
    }
    std::vector<KnobI*> knobs;
    knobs.push_back( knob.get() );
    knobs.push_back( customFile.get() );
    settings->restoreKnobsFromSettings(knobs);
    EXPECT_EQ( std::string("Custom config"), knob->getActiveEntry().id );
    EXPECT_EQ( file.toStdString(), customFile->getValue() );
    EXPECT_TRUE( customFile->isEnabled(0) );
    EXPECT_TRUE( settings->getMissingOcioConfig().empty() );
    EXPECT_EQ( file.toStdString(), settings->getOcioConfigForNewProjects() );
    settings->saveSettings(knobs, false, false);
    EXPECT_EQ( QString::fromUtf8("Custom config"), savedOcioConfig() );
    {
        QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
        EXPECT_EQ( file, qsettings.value( QString::fromUtf8("ocioCustomConfigFile") ).toString() );
    }

    customFile->setValue(savedFile);
    settings->setOcioEnvAtStartupForTesting(savedEnvAtStartup, savedEnvAtStartupInherited);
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

// #3122: a path that is a project path variable alone, such as [Project], is the variable's value (the project's
// folder); it was kept as it is, and then taken as a relative path named "[Project]". [Name]... still expands as a
// prefix, and an unknown [Name] stays as it is.
TEST(ProjectPaths, BareVariableExpands)
{
    std::map<std::string, std::string> env;
    env[NATRON_PROJECT_ENV_VAR_NAME] = "/NatronTest/project";
    env["Shots"] = "[" NATRON_PROJECT_ENV_VAR_NAME "]/shots";
    const std::string project("[" NATRON_PROJECT_ENV_VAR_NAME "]");
    const std::pair<std::string, std::string> cases[] = {
        { project, "/NatronTest/project" },
        { project + "/x", "/NatronTest/project/x" },
        { project + "x", "/NatronTest/projectx" },
        { project + "shot[1]", "/NatronTest/projectshot[1]" },
        { "[Shots]", "/NatronTest/project/shots" }, // through another variable
        { "[Name]", "[Name]" }, // unknown
        { "[Name]/x", "[Name]/x" },
        { "[" NATRON_PROJECT_ENV_VAR_NAME "ile]", "[" NATRON_PROJECT_ENV_VAR_NAME "ile]" },
        { "[" NATRON_PROJECT_ENV_VAR_NAME, "[" NATRON_PROJECT_ENV_VAR_NAME },
    };
    for (const std::pair<std::string, std::string>& c : cases) {
        std::string str = c.first;
        Project::expandVariable(env, str);
        EXPECT_EQ(c.second, str) << c.first;
    }

    // a value with a trailing slash
    std::string str = project;
    EXPECT_TRUE( Project::expandVariable(NATRON_PROJECT_ENV_VAR_NAME, "/NatronTest/project/", str) );
    EXPECT_EQ("/NatronTest/project/", str);
    str = project + "x";
    EXPECT_TRUE( Project::expandVariable(NATRON_PROJECT_ENV_VAR_NAME, "/NatronTest/project/", str) );
    EXPECT_EQ("/NatronTest/project/x", str);
    str = "[Name]";
    EXPECT_FALSE( Project::expandVariable(NATRON_PROJECT_ENV_VAR_NAME, "/NatronTest/project/", str) );
    EXPECT_EQ("[Name]", str);
}

// #3122: in a saved project, a bare [Project] file path is the project's folder; in an unsaved one, it uses the
// unset [Project] path, which file parameters refuse, as they refuse [Project]/x.
TEST(ProjectPaths, BareProjectVariableIsTheProjectFolder)
{
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    ProjectPathVariablesGuard variables(project);
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const std::string projectDir = tmpDir.path().toStdString();
    const std::string canonicalDir = QDir( tmpDir.path() ).canonicalPath().toStdString();
    const std::string bare("[" NATRON_PROJECT_ENV_VAR_NAME "]");

    variables.set(NATRON_PROJECT_ENV_VAR_NAME, projectDir);
    variables.set("Shots", bare);
    std::string path = bare;
    project->canonicalizePath(path);
    EXPECT_EQ(canonicalDir, path);
    path = "[Shots]";
    project->canonicalizePath(path);
    EXPECT_EQ(canonicalDir, path);
    EXPECT_FALSE( project->usesUnsetProjectPath(bare) );

    // the project's folder is the bare variable, and back
    path = projectDir;
    project->simplifyPath(path);
    EXPECT_EQ(bare, path);
    path = projectDir;
    project->makeRelativeToProject(path);
    EXPECT_EQ(bare, path);
    project->canonicalizePath(path);
    EXPECT_EQ(canonicalDir, path);

    variables.set(NATRON_PROJECT_ENV_VAR_NAME, std::string()); // not saved
    EXPECT_TRUE( project->usesUnsetProjectPath(bare) );
    EXPECT_TRUE( project->usesUnsetProjectPath("[Shots]") );
    EXPECT_TRUE( project->usesUnsetProjectPath(bare + "/x") );
}

// #3122: making a path relative to a variable, or replacing its folder by the variable, takes only whole folder
// names: with [Project] = /NatronTest/project, /NatronTest/projectx/a is not in the project's folder. It became
// [Project]//a, in the project's folder (makeRelativeToVariable() dropped the "x"), and [Project]x/a
// (findReplaceVariable()).
TEST(ProjectPaths, RelativeToVariableTakesWholeFolderNames)
{
    const std::string bare("[" NATRON_PROJECT_ENV_VAR_NAME "]");
    const std::pair<std::string, std::string> cases[] = {
        { "/NatronTest/project", bare },
        { "/NatronTest/project/", bare },
        { "/NatronTest/project/a", bare + "/a" },
        { "/NatronTest/projectx/a", bare + "/../projectx/a" },
    };
    for (const std::pair<std::string, std::string>& c : cases) {
        std::string str = c.first;
        Project::makeRelativeToVariable(NATRON_PROJECT_ENV_VAR_NAME, "/NatronTest/project", str);
        EXPECT_EQ(c.second, str) << c.first;
    }
    // a value with a trailing slash
    std::string str = "/NatronTest/project/";
    Project::makeRelativeToVariable(NATRON_PROJECT_ENV_VAR_NAME, "/NatronTest/project/", str);
    EXPECT_EQ(bare, str);
    str = "/NatronTest/project/a";
    Project::makeRelativeToVariable(NATRON_PROJECT_ENV_VAR_NAME, "/NatronTest/project/", str);
    EXPECT_EQ(bare + "a", str);

    std::map<std::string, std::string> env;
    env[NATRON_PROJECT_ENV_VAR_NAME] = "/NatronTest/project";
    str = "/NatronTest/project";
    Project::findReplaceVariable(env, str);
    EXPECT_EQ(bare, str);
    str = "/NatronTest/project/a";
    Project::findReplaceVariable(env, str);
    EXPECT_EQ(bare + "/a", str);
    str = "/NatronTest/projectx/a";
    Project::findReplaceVariable(env, str);
    EXPECT_EQ("/NatronTest/projectx/a", str);

    // a backslash separates folders too (Windows paths, also in a project opened on another system)
    env[NATRON_PROJECT_ENV_VAR_NAME] = "C:\\proj";
    str = "C:\\proj\\x";
    Project::findReplaceVariable(env, str);
    EXPECT_EQ(bare + "\\x", str);
    str = "C:\\projx\\a";
    Project::findReplaceVariable(env, str);
    EXPECT_EQ("C:\\projx\\a", str);
    str = "C:\\proj\\x";
    Project::makeRelativeToVariable(NATRON_PROJECT_ENV_VAR_NAME, "C:\\proj", str);
    EXPECT_EQ(bare + "/x", str);

    // no folder, or no relative path from it: unchanged
    str = "/NatronTest/project/a";
    Project::makeRelativeToVariable(NATRON_PROJECT_ENV_VAR_NAME, std::string(), str);
    EXPECT_EQ("/NatronTest/project/a", str);
#ifdef __NATRON_WIN32__
    const char* const otherRoots[] = { "D:/shots/x.exr", "//server/share/x.exr" };
    for (const char * other : otherRoots) {
        str = other;
        Project::makeRelativeToVariable(NATRON_PROJECT_ENV_VAR_NAME, "C:/proj", str);
        EXPECT_EQ(other, str);
    }
#endif
}

// A project saved in a root folder: [Project] keeps the root's separator ("/" was "", as in an unsaved project,
// whose [Project] paths are refused; "D:/" was "D:", the current folder of drive D), and a value through it names the
// file in the root: [Project]/a.exr is /a.exr or D:/a.exr, not //a.exr or D://a.exr, also in a project saved by 2.5,
// whose [Project] was "D:" for the root of drive D
TEST(ProjectPaths, ProjectInARootFolder)
{
    const std::string bare("[" NATRON_PROJECT_ENV_VAR_NAME "]");

    for (const std::string& root : { std::string("/"), std::string("D:/") }) {
        // the expansion, with a separator after the variable (as 2.5 wrote it) or without
        for (const std::string& value : { bare + "/a.exr", bare + "a.exr" }) {
            std::string str = value;
            EXPECT_TRUE( Project::expandVariable(NATRON_PROJECT_ENV_VAR_NAME, root, str) );
            EXPECT_EQ(root + "a.exr", str) << root << " " << value;
        }
        std::string str = bare;
        EXPECT_TRUE( Project::expandVariable(NATRON_PROJECT_ENV_VAR_NAME, root, str) );
        EXPECT_EQ(root, str);
        // and back: a file in the root is [Project]/a.exr, as 2.5 wrote it
        str = root + "a.exr";
        Project::makeRelativeToVariable(NATRON_PROJECT_ENV_VAR_NAME, root, str);
        EXPECT_EQ(bare + "/a.exr", str) << root;
        std::map<std::string, std::string> env;
        env[NATRON_PROJECT_ENV_VAR_NAME] = root;
        str = root + "s/a.exr";
        Project::findReplaceVariable(env, str);
        EXPECT_EQ(bare + "/s/a.exr", str) << root;
        str = root;
        Project::findReplaceVariable(env, str);
        EXPECT_EQ(bare, str) << root;
        // a project path defined as "[Project]/" (as a save writes a path of the project's folder): [Disk]/a.exr
        // and [Disk]a.exr are root + "a.exr", not root + "/a.exr"
        env["Disk"] = bare + "/";
        for (const std::string& value : { std::string("[Disk]/a.exr"), std::string("[Disk]a.exr") }) {
            str = value;
            Project::expandVariable(env, str);
            EXPECT_EQ(root + "a.exr", str) << root << " " << value;
        }
    }
    // "//server/share" is not a path in "/": it stays as it is, which expandVariable() would not give back
    // ([Project]//server/share is /server/share)
    std::map<std::string, std::string> inRootEnv;
    inRootEnv[NATRON_PROJECT_ENV_VAR_NAME] = "/";
    std::string unc = "//server/share/a.exr";
    Project::makeRelativeToVariable(NATRON_PROJECT_ENV_VAR_NAME, "/", unc);
    EXPECT_EQ("//server/share/a.exr", unc);
    Project::findReplaceVariable(inRootEnv, unc);
    EXPECT_EQ("//server/share/a.exr", unc);
    // a project saved by 2.5 in the root of drive D: its values name the same files with [Project] = "D:/"
    std::string from25 = bare + "/a.exr";
    std::string from26 = from25;
    Project::expandVariable(NATRON_PROJECT_ENV_VAR_NAME, "D:", from25);
    Project::expandVariable(NATRON_PROJECT_ENV_VAR_NAME, "D:/", from26);
    EXPECT_EQ(from25, from26);

    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    ProjectPathVariablesGuard variables(project);
#ifndef __NATRON_WIN32__
    // "/" is not a folder that values are saved through (as before): a file in it is saved as it is (on Windows, "/"
    // is the root of the current drive, below)
    const SavedPathFolders inRoot = savedPathFolders( *project, std::string("/") );
    EXPECT_EQ( std::string("/a.exr"), filePathToSave(inRoot, "/a.exr") );
#else
    // a drive's root is (as "D:" was): a file in it is saved through [Project], and named again from it
    const std::string drive = QDir::rootPath().toStdString(); // e.g. "C:/"
    variables.set(NATRON_PROJECT_ENV_VAR_NAME, StrUtils::withoutTrailingSeparators(drive));
    const SavedPathFolders inDrive = savedPathFolders( *project, drive );
    std::string saved = filePathToSave(inDrive, drive + "a.exr");
    EXPECT_EQ(bare + "/a.exr", saved);
    Project::expandVariable(NATRON_PROJECT_ENV_VAR_NAME, drive, saved);
    EXPECT_EQ(drive + "a.exr", saved);
#endif
}

// The function that sets [Project] when a project is saved or loaded (ProjectPrivate::autoSetProjectDirectory()),
// with the root as the folder: saveProject() and loadProject() take the folder and the file name, which may have
// folders of its own, so the file goes to a temporary folder, without writing in the root
TEST(ProjectPaths, ProjectSavedInARootFolder)
{
    NatronTest::ProjectResetScope resetProject; // the project is reset, also when an ASSERT fails
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    ProjectPathVariablesGuard variables(project);
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = QDir( tmpDir.path() ).canonicalPath();
    // the root of the temporary folder: "/", or its drive on Windows ("D:/" on the CI runners, not QDir::rootPath())
    const QString root = dir.left( dir.indexOf( QLatin1Char('/') ) + 1 );
    ASSERT_TRUE( StrUtils::isRootFolder( root.toStdString() ) ) << dir.toStdString();
    const QString name = dir.mid( root.size() ) + QString::fromUtf8("/p.ntp"); // e.g. tmp/Natron-XXXX/p.ntp
    const std::string bare("[" NATRON_PROJECT_ENV_VAR_NAME "]");

    QString saved;
    ASSERT_TRUE( project->saveProject(root, name, &saved, eProjectFileFormatText) );
    ASSERT_TRUE( QFileInfo::exists( dir + QString::fromUtf8("/p.ntp") ) );
    std::map<std::string, std::string> env;
    project->getEnvironmentVariables(env);
    EXPECT_EQ(root.toStdString(), env[NATRON_PROJECT_ENV_VAR_NAME]); // was "", as in an unsaved project
    EXPECT_FALSE( project->usesUnsetProjectPath(bare + "/a.exr") );

    project->resetProject();
    ASSERT_TRUE( project->loadProject(root, name) );
    env.clear();
    project->getEnvironmentVariables(env);
    EXPECT_EQ(root.toStdString(), env[NATRON_PROJECT_ENV_VAR_NAME]);
    EXPECT_FALSE( project->usesUnsetProjectPath(bare + "/a.exr") );
}

// #3122: when the project moves to another folder (Save As, with "Auto fix relative file-paths"), fixFilePath() makes
// a [Project]... path relative to the new folder, through makeRelativeToVariable(): the new folder itself is the bare
// [Project], which it was not ([Project]/.), and a bare [Project] is the old folder.
TEST(ProjectPaths, FixFilePathToTheNewProjectFolder)
{
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    ProjectPathVariablesGuard variables(project);
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString root = QDir( tmpDir.path() ).canonicalPath();
    ASSERT_TRUE( QDir(root).mkpath( QString::fromUtf8("old") ) );
    ASSERT_TRUE( QDir(root).mkpath( QString::fromUtf8("new") ) );
    const std::string rootDir = root.toStdString();
    const std::string oldDir = rootDir + "/old";
    const std::string newDir = rootDir + "/new";
    const std::string bare("[" NATRON_PROJECT_ENV_VAR_NAME "]");
    variables.set(NATRON_PROJECT_ENV_VAR_NAME, oldDir);

    struct Case
    {
        std::string filePath, newProjectPath, expected;
    };
    const Case cases[] = {
        { bare + "/x", rootDir, bare + "/old/x" },
        { bare, newDir, bare + "/../old" },
        { bare, oldDir, bare },
        { bare + "/../new", newDir, bare },
        { bare + "/../newx/a", newDir, bare + "/../newx/a" }, // not in the new folder
        // as written: after a symbolic link "latest" to a folder, "latest/.." is not the folder of latest (#3097)
        { bare + "/latest/../x", oldDir, bare + "/latest/../x" },
    };
    for (const Case& c : cases) {
        std::string filePath = c.filePath;
        EXPECT_TRUE( project->fixFilePath(NATRON_PROJECT_ENV_VAR_NAME, c.newProjectPath, filePath) ) << c.filePath;
        EXPECT_EQ(c.expected, filePath) << c.filePath << " to " << c.newProjectPath;
    }
    std::string other("[Name]/x");
    EXPECT_FALSE( project->fixFilePath(NATRON_PROJECT_ENV_VAR_NAME, newDir, other) );
    EXPECT_EQ("[Name]/x", other);
}

// A link at link to the folder target: a symbolic link, or on Windows a symbolic link or else a junction, which needs
// no privilege (QFile::link() makes a .lnk shortcut there, which is no link for the file system).
static bool
makeFolderLink(const QString& target,
               const QString& link)
{
#ifdef __NATRON_WIN32__
    // a symbolic link where the system allows it (Developer Mode, or the privilege), else a junction
    for (const char * kind : { "/D", "/J" }) {
        if ( QProcess::execute( QString::fromUtf8("cmd.exe"),
                                QStringList() << QString::fromUtf8("/c") << QString::fromUtf8("mklink") << QString::fromUtf8(kind)
                                << QDir::toNativeSeparators(link) << QDir::toNativeSeparators(target) ) == 0 ) {
            return true;
        }
    }

    return false;
#else

    return QFile::link(target, link);
#endif
}

// #3097: symbolic links and [Project]. A path in the project's folder as written stays as written, through any link;
// only a path that is not in it is compared with the folder with the links of both resolved. The auto-fix of relative
// paths at a Save As (fixFilePath()) resolved the links of an existing file (canonicalizePath()) and compared it with
// the folder as written, and "Make relative to project" a path whose links were resolved ("Make absolute", a file
// dialog): with the folder reached through a link, [Project]/a.pfm was saved as [Project]/../../real/p/a.pfm (on
// macOS, every temporary folder: /var is a link to /private/var, and headless.project_relative_paths saved
// [Project]/../../../../../../../private/var/folders/.../in.pfm); through a link in the folder, the link's target
// replaced it ([Project]/v002/a.pfm for [Project]/latest/a.pfm), also out of the folder ([Project]/../store/b.pfm).
TEST(ProjectPaths, SymbolicLinks)
{
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    ProjectPathVariablesGuard variables(project);
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString root = QDir( tmpDir.path() ).canonicalPath();
    for (const char * folder : { "real/p/v002", "real/q", "store", "deep" }) {
        ASSERT_TRUE( QDir(root).mkpath( QString::fromUtf8(folder) ) ) << folder;
    }
    for (const char * file : { "real/p/a.pfm", "real/p/v002/a.pfm", "store/b.pfm", "real/v.pfm", "v.pfm" }) {
        ASSERT_TRUE( NatronTest::writeFile( root + QLatin1Char('/') + QString::fromUtf8(file), QByteArray("x") ) ) << file;
    }
    // link -> real (the project's folder reached through a link), real/p/latest -> real/p/v002 (a link in the folder),
    // real/p/plates -> store (a link out of the folder), deep/link2 -> real (a link at another depth than its target),
    // cur -> real/p (a folder reached through a link whose parent is another folder);
    // removed before the temporary folder (a junction itself, not the files it points to)
    struct Links
    {
        std::vector<QString> made;
        ~Links()
        {
            for (std::vector<QString>::const_reverse_iterator it = made.rbegin(); it != made.rend(); ++it) {
#ifdef __NATRON_WIN32__
                QDir().rmdir(*it);
#else
                QFile::remove(*it);
#endif
            }
        }
    } links;
    const char* const linkTargets[][2] = { { "real", "link" }, { "real/p/v002", "real/p/latest" }, { "store", "real/p/plates" }, { "real", "deep/link2" },
        { "real/p", "cur" }
    };
    for (const auto& l : linkTargets) {
        const QString link = root + QLatin1Char('/') + QString::fromUtf8(l[1]);
        const bool made = makeFolderLink(root + QLatin1Char('/') + QString::fromUtf8(l[0]), link);
#ifdef __NATRON_WIN32__
        if (!made) {
            NatronTest::skip( std::string("cmd.exe /c mklink made no link nor junction ") + l[1] + " -> " + l[0] );

            return;
        }
#else
        ASSERT_TRUE(made) << l[1] << " -> " << l[0];
#endif
        links.made.push_back(link);
    }
    const std::string bare("[" NATRON_PROJECT_ENV_VAR_NAME "]");
    const std::string folder = root.toStdString() + "/link/p";
    // the folder with its links resolved (real/p)
    const std::string resolved = QFileInfo( QString::fromStdString(folder) ).canonicalFilePath().toStdString();
    ASSERT_FALSE( resolved.empty() );
#ifdef __NATRON_WIN32__
    if (resolved == folder) {
        NatronTest::skip("QFileInfo::canonicalFilePath() resolves no link made by mklink here: no path has its links resolved");

        return;
    }
#endif
    ASSERT_NE(folder, resolved);
    variables.set(NATRON_PROJECT_ENV_VAR_NAME, folder);

    // the auto-fix, in the same folder and in the folder as its link's target names it
    const struct
    {
        std::string filePath, newProjectPath, expected;
    } fixes[] = {
        { bare + "/a.pfm", folder, bare + "/a.pfm" }, // 1. the folder reached through a link
        { bare + "/a.pfm", resolved, bare + "/a.pfm" },
        { bare + "/latest/a.pfm", folder, bare + "/latest/a.pfm" }, // 2. a file through a link in the folder
        { bare + "/plates/b.pfm", folder, bare + "/plates/b.pfm" }, // 3. a link out of the folder
        { bare + "/renders/v1/out.exr", folder, bare + "/renders/v1/out.exr" }, // 4. a file to write, in new folders
    };
    for (const auto& c : fixes) {
        std::string filePath = c.filePath;
        EXPECT_TRUE( project->fixFilePath(NATRON_PROJECT_ENV_VAR_NAME, c.newProjectPath, filePath) ) << c.filePath;
        EXPECT_EQ(c.expected, filePath) << c.filePath << " to " << c.newProjectPath;
    }

    // "Make relative to project", of paths as written and of paths whose links are resolved
    const struct
    {
        std::string path, expected;
    } cases[] = {
        { folder + "/a.pfm", bare + "/a.pfm" }, // 1.
        { resolved + "/a.pfm", bare + "/a.pfm" },
        { folder + "/latest/a.pfm", bare + "/latest/a.pfm" }, // 2.
        { folder + "/plates/b.pfm", bare + "/plates/b.pfm" }, // 3.
        { folder + "/renders/v1/out.exr", bare + "/renders/v1/out.exr" }, // 4.
        { resolved + "/renders/v1/out.exr", bare + "/renders/v1/out.exr" },
    };
    for (const auto& c : cases) {
        std::string path = c.path;
        project->makeRelativeToProject(path);
        EXPECT_EQ(c.expected, path) << c.path;
    }
    // "Make absolute" then "Make relative to project": back to the path as it was, through its links
    std::string path;
    for (const char * file : { "/a.pfm", "/latest/a.pfm", "/plates/b.pfm" }) {
        path = bare + file;
        project->makeAbsolute(path);
        EXPECT_EQ(folder + file, path);
        project->makeRelativeToProject(path);
        EXPECT_EQ(bare + file, path);
    }
    // a folder written with its links resolved, files through the link: the rest as written
    const struct
    {
        std::string path, expected;
    } toResolved[] = {
        { folder + "/a.pfm", bare + "/a.pfm" }, // 1.
        { folder + "/latest/a.pfm", bare + "/latest/a.pfm" }, // 2.
        { folder + "/plates/b.pfm", bare + "/plates/b.pfm" }, // 3.
        { folder + "/renders/v1/out.exr", bare + "/renders/v1/out.exr" }, // 4.
        { folder, bare },
    };
    for (const auto& c : toResolved) {
        path = c.path;
        Project::makeRelativeToVariable(NATRON_PROJECT_ENV_VAR_NAME, resolved, path);
        EXPECT_EQ(c.expected, path) << c.path;
    }
    // the file keeps its own links: from a folder with none, the path through the file's links as written
    path = folder + "/a.pfm";
    Project::makeRelativeToVariable(NATRON_PROJECT_ENV_VAR_NAME, root.toStdString() + "/store", path);
    EXPECT_EQ(bare + "/../link/p/a.pfm", path);
    // a file out of a folder reached through a link at another depth than its target (deep/link2/p is real/p): the
    // relative path names the file, as the system finds it (on macOS and Linux, ".." after a link to a folder is the
    // parent of its target; Windows removes "name\.." as text), also a file with ".."
    const std::string deep = root.toStdString() + "/deep/link2/p";
    const std::string outOfDeep[] = {
        root.toStdString() + "/store/b.pfm", root.toStdString() + "/link/p/plates/b.pfm", root.toStdString() + "/deep/../store/b.pfm",
    };
    for (const std::string& file : outOfDeep) {
        path = file;
        Project::makeRelativeToVariable(NATRON_PROJECT_ENV_VAR_NAME, deep, path);
        ASSERT_EQ( 0u, path.find(bare + "/") ) << file << " gave " << path;
        const QString named = QString::fromStdString( deep + path.substr( bare.size() ) );
        const QString expected = QFileInfo( QString::fromStdString(file) ).canonicalFilePath();
        EXPECT_EQ( expected.toStdString(), QFileInfo(named).canonicalFilePath().toStdString() ) << file << " gave " << path;
    }

    // the save of an absolute value through the project path of its folder (findReplaceVariable()): a project saved
    // through a relative path has the working directory's form of its folder, which the system gives with its links
    // resolved (macOS: headless.project_relative_paths saved [Project]/abs.pfm and [Inside] as /var/folders/...)
    const std::string store = root.toStdString() + "/store";
    const struct
    {
        std::string project, path, expected;
    } saves[] = {
        { resolved, folder + "/a.pfm", bare + "/a.pfm" }, // 1.
        { folder, resolved + "/a.pfm", bare + "/a.pfm" },
        { resolved, folder + "/latest/a.pfm", bare + "/latest/a.pfm" }, // 2., the link kept as written
        { resolved, folder + "/plates/b.pfm", bare + "/plates/b.pfm" }, // 3.
        { folder, folder + "/latest/a.pfm", bare + "/latest/a.pfm" }, // as written
        { folder, folder + "/plates/b.pfm", bare + "/plates/b.pfm" }, // 3., in [Project] as written, not [Store]
        { resolved, folder + "/renders/v1/out.exr", bare + "/renders/v1/out.exr" }, // 4.
        { resolved + "/", folder + "/a.pfm", bare + "a.pfm" }, // a folder with its separator
        { resolved, root.toStdString() + "/elsewhere/x.exr", root.toStdString() + "/elsewhere/x.exr" }, // in no folder
    };
    for (const auto& c : saves) {
        std::map<std::string, std::string> env;
        env[NATRON_PROJECT_ENV_VAR_NAME] = c.project;
        env["Store"] = store;
        std::string saved = c.path;
        Project::findReplaceVariable(env, saved);
        EXPECT_EQ(c.expected, saved) << c.path << " with [Project] = " << c.project;
    }
    // project paths in one another ([Sub] is [Project]/v002), both written in one form, and a path in none as written,
    // in the other form: the longest folder once resolved, as for a path written as they are
    const struct
    {
        std::string projectFolder, path, expected;
    } nested[] = {
        { resolved, folder + "/v002/a.pfm", "[Sub]/a.pfm" },
        { resolved, folder + "/latest/a.pfm", bare + "/latest/a.pfm" },
        { resolved, resolved + "/v002/a.pfm", "[Sub]/a.pfm" },
        { folder, resolved + "/v002/a.pfm", "[Sub]/a.pfm" },
        { folder, resolved + "/a.pfm", bare + "/a.pfm" },
    };
    for (const auto& c : nested) {
        std::map<std::string, std::string> env;
        env[NATRON_PROJECT_ENV_VAR_NAME] = c.projectFolder;
        env["Sub"] = c.projectFolder + "/v002";
        std::string saved = c.path;
        Project::findReplaceVariable(env, saved);
        EXPECT_EQ(c.expected, saved) << c.path << " with [Project] = " << c.projectFolder;
    }
    // another letter case, where the disk ignores it (macOS and Windows by default): on macOS the folder once
    // resolved, which QFileInfo::canonicalFilePath() gives as the disk writes it; on Windows, where Qt 5 keeps the
    // letter case as written, a full path, as on Linux, where it is another folder
    const QString otherCase = root + QString::fromUtf8("/REAL/P/a.pfm");
    if ( QFileInfo(otherCase).exists() ) {
        std::cout << "ProjectPaths.SymbolicLinks: another letter case names the same file here: checked" << std::endl;
        std::map<std::string, std::string> env;
        env[NATRON_PROJECT_ENV_VAR_NAME] = resolved;
        std::string saved = otherCase.toStdString();
        Project::findReplaceVariable(env, saved);
#ifdef __NATRON_OSX__
        EXPECT_EQ(bare + "/a.pfm", saved);
#else
        EXPECT_EQ(otherCase.toStdString(), saved);
#endif
    } else {
        std::cout << "ProjectPaths.SymbolicLinks: another letter case names another file here: not checked" << std::endl;
    }
    // a path with "..": matched only as written, as the save keeps it (after a link ".." is the parent of the link's
    // target on macOS and Linux, but removed as text on Windows)
    {
        std::map<std::string, std::string> env;
        env[NATRON_PROJECT_ENV_VAR_NAME] = resolved;
        const std::string throughParent = root.toStdString() + "/deep/link2/p/../../store/b.pfm";
        std::string saved = throughParent;
        Project::findReplaceVariable(env, saved);
        EXPECT_EQ(throughParent, saved);
    }
    // a save in the project's folder written with its links resolved (a save through a relative path, from the
    // working directory): the same folder, whose values are saved as they are, and through it
    const SavedPathFolders here = savedPathFolders( *project, resolved );
    for (const std::string& value : { bare + "/latest/a.pfm", folder + "/latest/a.pfm", resolved + "/latest/a.pfm" }) {
        EXPECT_EQ( bare + "/latest/a.pfm", filePathToSave(here, value) ) << value;
    }
    // the auto-fix of a value with ".." through a project folder reached through a link (cur -> real/p): it names the
    // same file from the new folder ([Project]/../v.pfm is real/v.pfm on macOS and Linux, v.pfm on Windows, which
    // removes "cur\.." as text), also a file not written yet and a sequence's pattern (the folder up to the last ".."
    // resolved), and keeps a link after it (real/p/latest)
    const std::string cur = root.toStdString() + "/cur";
    variables.set(NATRON_PROJECT_ENV_VAR_NAME, cur);
    std::string filePath = bare + "/../v.pfm";
    EXPECT_TRUE( project->fixFilePath(NATRON_PROJECT_ENV_VAR_NAME, store, filePath) );
    ASSERT_EQ( 0u, filePath.find(bare + "/") ) << filePath;
    const QString named = QFileInfo( QString::fromStdString(cur + "/../v.pfm") ).canonicalFilePath();
#ifdef __NATRON_WIN32__
    ASSERT_EQ( QFileInfo( root + QString::fromUtf8("/v.pfm") ).canonicalFilePath().toStdString(), named.toStdString() );
#else
    ASSERT_EQ( QFileInfo( root + QString::fromUtf8("/real/v.pfm") ).canonicalFilePath().toStdString(), named.toStdString() );
#endif
    const QString fixedFile = QString::fromStdString( store + filePath.substr( bare.size() ) );
    EXPECT_EQ( named.toStdString(), QFileInfo(fixedFile).canonicalFilePath().toStdString() ) << filePath;
#ifdef __NATRON_WIN32__
    const std::string up = bare + "/..";
#else
    const std::string up = bare + "/../real";
#endif
    const std::pair<std::string, std::string> afterParent[] = {
        { bare + "/../renders/out.exr", up + "/renders/out.exr" },
        { bare + "/../v.####.pfm", up + "/v.####.pfm" },
        { bare + "/../p/latest/a.pfm", up + "/p/latest/a.pfm" },
        { bare + "/missing/../v.pfm", bare + "/../cur/v.pfm" }, // its folders up to ".." don't exist: read as text
    };
    for (const auto& c : afterParent) {
        filePath = c.first;
        EXPECT_TRUE( project->fixFilePath(NATRON_PROJECT_ENV_VAR_NAME, store, filePath) );
        EXPECT_EQ(c.second, filePath) << c.first;
    }
    // a link in the folders that the folder and the file share (link -> real): the path through the shared folder,
    // not through the root, for the folder, a Save As to a sibling folder, and a folder that doesn't exist yet
    path = root.toStdString() + "/link/v.pfm";
    Project::makeRelativeToVariable(NATRON_PROJECT_ENV_VAR_NAME, folder, path);
    EXPECT_EQ(bare + "/../v.pfm", path);
    variables.set(NATRON_PROJECT_ENV_VAR_NAME, folder);
    path = bare + "/a.pfm";
    EXPECT_TRUE( project->fixFilePath(NATRON_PROJECT_ENV_VAR_NAME, root.toStdString() + "/link/q", path) );
    EXPECT_EQ(bare + "/../p/a.pfm", path);
    path = root.toStdString() + "/link/v.pfm";
    Project::makeRelativeToVariable(NATRON_PROJECT_ENV_VAR_NAME, root.toStdString() + "/link/new2", path);
    EXPECT_EQ(bare + "/../v.pfm", path);
    // also for a folder with ".." (link/p/v002/.. is real/p) and a file whose folders up to ".." don't exist
    path = root.toStdString() + "/link/v.pfm";
    Project::makeRelativeToVariable(NATRON_PROJECT_ENV_VAR_NAME, folder + "/v002/..", path);
    EXPECT_EQ(bare + "/../v.pfm", path);
    path = root.toStdString() + "/link/missing/../v.pfm";
    Project::makeRelativeToVariable(NATRON_PROJECT_ENV_VAR_NAME, folder, path);
    EXPECT_EQ(bare + "/../v.pfm", path);
    // a folder whose ".." follows a link (cur -> real/p): cur/.. is real on macOS and Linux, root on Windows
    path = root.toStdString() + "/v.pfm";
    Project::makeRelativeToVariable(NATRON_PROJECT_ENV_VAR_NAME, cur + "/..", path);
#ifdef __NATRON_WIN32__
    EXPECT_EQ(bare + "/v.pfm", path);
#else
    EXPECT_EQ(bare + "/../v.pfm", path);
#endif
    // to a folder that doesn't exist yet: through its deepest existing folder, resolved, as the file
    path = folder + "/../new/a.pfm";
    Project::makeRelativeToVariable(NATRON_PROJECT_ENV_VAR_NAME, root.toStdString() + "/link/new", path);
    EXPECT_EQ(bare + "/a.pfm", path);
    path = root.toStdString() + "/store/x.exr";
    Project::makeRelativeToVariable(NATRON_PROJECT_ENV_VAR_NAME, root.toStdString() + "/deep/link2/new", path);
#ifdef __NATRON_WIN32__
    EXPECT_EQ(bare + "/../../../store/x.exr", path); // (Windows removes "link2\.." as text)
#else
    EXPECT_EQ(bare + "/../../store/x.exr", path); // deep/link2/new/.. is real
#endif
}

// #3097: a path on a share that can't be reached (RFC 2606's .invalid, which no name service resolves) is in no
// project path, and is saved as written: the walk up its folders stops at the share's root, not at the root of the
// current drive (Windows)
TEST(ProjectPaths, UnreachableShare)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const std::string folder = QDir( tmpDir.path() ).canonicalPath().toStdString();
    const std::string share("//natron-test.invalid/share/a.exr");
    std::map<std::string, std::string> env;
    env[NATRON_PROJECT_ENV_VAR_NAME] = folder;
    std::string saved = share;
    Project::findReplaceVariable(env, saved);
    EXPECT_EQ(share, saved);
#ifdef __NATRON_WIN32__
    // nor in the root of the current drive, which "/" names on Windows
    env[NATRON_PROJECT_ENV_VAR_NAME] = QFileInfo( QString::fromUtf8("/") ).canonicalFilePath().toStdString();
    saved = share;
    Project::findReplaceVariable(env, saved);
    EXPECT_EQ(share, saved) << "with [Project] = " << env[NATRON_PROJECT_ENV_VAR_NAME];
    // no relative path from the folder's drive
    saved = share;
    Project::makeRelativeToVariable(NATRON_PROJECT_ENV_VAR_NAME, folder, saved);
    EXPECT_EQ(share, saved);
#endif
}

// #3097: a save writes a file parameter's absolute value in the project's folder through [Project], matched as a clean
// path ("/p/./a.exr" is [Project]/a.exr), but a value with "..", which after a symbolic link to a folder names the
// parent of the link's target, as written, as 2.5 saved it: removed as text, "latest/.." named another file. So is a
// value through [Project] with ".." in a copy saved in another folder, by its absolute path.
TEST(ProjectPaths, SaveKeepsParentFolderNamesAsWritten)
{
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    ProjectPathVariablesGuard variables(project);
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString root = QDir( tmpDir.path() ).canonicalPath();
    ASSERT_TRUE( QDir(root).mkpath( QString::fromUtf8("p") ) );
    ASSERT_TRUE( QDir(root).mkpath( QString::fromUtf8("copy") ) );
    const std::string projectDir = root.toStdString() + "/p";
    const std::string bare("[" NATRON_PROJECT_ENV_VAR_NAME "]");
    variables.set(NATRON_PROJECT_ENV_VAR_NAME, projectDir);

    const SavedPathFolders here = savedPathFolders( *project, std::string() );
    EXPECT_EQ( bare + "/a.exr", filePathToSave(here, projectDir + "/./a.exr") );
    EXPECT_EQ( projectDir + "/latest/../a.exr", filePathToSave(here, projectDir + "/latest/../a.exr") );
    EXPECT_EQ( bare + "/latest/../a.exr", filePathToSave(here, bare + "/latest/../a.exr") );

    const SavedPathFolders copy = savedPathFolders( *project, root.toStdString() + "/copy" );
    EXPECT_EQ( projectDir + "/a.exr", filePathToSave(copy, bare + "/./a.exr") );
    EXPECT_EQ( projectDir + "/latest/../a.exr", filePathToSave(copy, bare + "/latest/../a.exr") );

    // a copy saved in a folder written with "..": not the project's folder, and saves nothing through [Project]
    const SavedPathFolders copyThroughParent = savedPathFolders( *project, projectDir + "/latest/.." );
    EXPECT_EQ( projectDir + "/a.exr", filePathToSave(copyThroughParent, bare + "/a.exr") );
    EXPECT_EQ( projectDir + "/a.exr", filePathToSave(copyThroughParent, projectDir + "/a.exr") );
    // also when the folder before ".." exists, a link to a folder in the project's (linked -> p/v002): linked/.. is
    // the project's folder for the system on every OS, but a folder written with ".." is never compared resolved
    ASSERT_TRUE( QDir(root).mkpath( QString::fromUtf8("p/v002") ) );
    const QString linked = root + QString::fromUtf8("/p/linked");
    struct LinkGuard
    {
        QString path;
        ~LinkGuard()
        {
            if ( !path.isEmpty() ) {
#ifdef __NATRON_WIN32__
                QDir().rmdir(path); // the junction or link itself, before the temporary folder
#else
                QFile::remove(path);
#endif
            }
        }
    } linkGuard;
    if ( makeFolderLink(root + QString::fromUtf8("/p/v002"), linked) ) {
        linkGuard.path = linked;
        const SavedPathFolders copyThroughLink = savedPathFolders( *project, projectDir + "/linked/.." );
        EXPECT_EQ( projectDir + "/a.exr", filePathToSave(copyThroughLink, bare + "/a.exr") );
        EXPECT_EQ( projectDir + "/a.exr", filePathToSave(copyThroughLink, projectDir + "/a.exr") );
    } else {
#ifdef __NATRON_WIN32__
        std::cout << "cmd.exe /c mklink made no link nor junction p/linked: the case of an existing folder "
                     "before \"..\" is not checked here (the missing one above is)" << std::endl;
#else
        ADD_FAILURE() << "no symbolic link p/linked -> p/v002";
#endif
    }

    // a project folder (a project loaded through ".../latest/../x.ntp") or a project path written with "..": the values
    // in its clean folder are saved as typed, not through it
    variables.set(NATRON_PROJECT_ENV_VAR_NAME, projectDir + "/latest/..");
    variables.set("NatronTestShots", root.toStdString() + "/s/latest/../shots");
    const SavedPathFolders throughParent = savedPathFolders( *project, std::string() );
    EXPECT_EQ( projectDir + "/a.exr", filePathToSave(throughParent, projectDir + "/a.exr") );
    EXPECT_EQ( root.toStdString() + "/s/shots/b.exr", filePathToSave(throughParent, root.toStdString() + "/s/shots/b.exr") );
}

// The ".." folder names that keep a path as written (above): whole folder names only.
TEST(ProjectPaths, HasParentFolderName)
{
    EXPECT_TRUE( Project::hasParentFolderName("..") );
    EXPECT_TRUE( Project::hasParentFolderName("/p/../x") );
    EXPECT_TRUE( Project::hasParentFolderName("/p/..") );
    EXPECT_TRUE( Project::hasParentFolderName("../x") );
    EXPECT_FALSE( Project::hasParentFolderName("/p/a..b/x") );
    EXPECT_FALSE( Project::hasParentFolderName("/p/.../x") );
    EXPECT_FALSE( Project::hasParentFolderName("/p/./x") );
    EXPECT_FALSE( Project::hasParentFolderName("/p/x..") );
    EXPECT_FALSE( Project::hasParentFolderName("") );
#ifdef __NATRON_WIN32__
    EXPECT_TRUE( Project::hasParentFolderName("C:\\p\\..\\x") );
#else
    EXPECT_FALSE( Project::hasParentFolderName("/p\\..\\x") ); // a backslash is a character of file names
#endif
}

// A project saved through a relative path with ".." (App.saveProjectAs("q/latest/../p.ntp")) has that folder as
// [Project], absolute but with its "..", which, after a symbolic link, removing as text would make another folder.
TEST(ProjectPaths, RelativeSaveFolderKeepsParentFolderNames)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const QString root = QDir( tmpDir.path() ).canonicalPath();
    ASSERT_TRUE( QDir(root).mkpath( QString::fromUtf8("q/latest") ) );
    struct RestoreCurrent
    {
        QString path;
        ~RestoreCurrent() { QDir::setCurrent(path); }
    } restoreCurrent{ QDir::currentPath() };
    ASSERT_TRUE( QDir::setCurrent(root) );
    project->resetProject();
    QString savedPath;
    ASSERT_TRUE( project->saveProject(QString::fromUtf8("q/latest/../"), QString::fromUtf8("p.ntp"), &savedPath, eProjectFileFormatText) );
    QString projectPath = project->getProjectPath();
    while ( projectPath.endsWith( QLatin1Char('/') ) ) {
        projectPath.chop(1);
    }
    EXPECT_EQ( (root + QString::fromUtf8("/q/latest/..")).toStdString(), projectPath.toStdString() );
}

// A project path in the project's folder, which a saved project writes as [Project]/... (projectPathsToSave()), is
// still the folder that Simplify replaces by its name (the menu of a file parameter, and a file path that an OpenFX
// plug-in sets): after a save and a load, a file in [Inside] = [Project]/inside, given by its path or as
// [Project]/inside/a, is simplified to [Inside]/a; its path gave [Project]/inside/a. A value through a project path
// keeps it when another one has the same folder. A project path through an unset [Project] has no folder, and
// simplifies nothing.
TEST(ProjectPaths, SimplifyUsesPathsDefinedThroughAnother)
{
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    NatronTest::ProjectResetScope resetProject;
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = QDir( tmpDir.path() ).canonicalPath() + QLatin1Char('/');
    const std::string folder = QDir( tmpDir.path() ).canonicalPath().toStdString();
    const QString name = QString::fromUtf8("simplify.ntp");
    project->resetProject();
    QString savedPath;
    ASSERT_TRUE( project->saveProject(dir, name, &savedPath, eProjectFileFormatText) ); // [Project] = folder
    KnobPathPtr envVars = project->getEnvVarKnob();
    std::list<std::vector<std::string> > table;
    envVars->decodeFromKnobTableFormat(envVars->getValue(), &table);
    table.push_back( std::vector<std::string> {"Inside", folder + "/inside"} );
    table.push_back( std::vector<std::string> {"Shots", folder} ); // the project is in its shots folder
    envVars->setValue( envVars->encodeToKnobTableFormat(table) );
    std::string path = folder + "/inside/a.exr";
    project->simplifyPath(path);
    EXPECT_EQ("[Inside]/a.exr", path);

    ASSERT_TRUE( project->saveProject(dir, name, &savedPath, eProjectFileFormatText) );
    project->resetProject();
    ASSERT_TRUE( project->loadProject(dir, name) );
    std::map<std::string, std::string> env;
    project->getEnvironmentVariables(env);
    EXPECT_EQ("[" NATRON_PROJECT_ENV_VAR_NAME "]/inside", env["Inside"]);
    EXPECT_EQ("[" NATRON_PROJECT_ENV_VAR_NAME "]", env["Shots"]);
    path = folder + "/inside/a.exr";
    project->simplifyPath(path);
    EXPECT_EQ("[Inside]/a.exr", path);
    path = folder + "/b.exr";
    project->simplifyPath(path);
    EXPECT_EQ("[" NATRON_PROJECT_ENV_VAR_NAME "]/b.exr", path);
    // a value through [Project] too (e.g. after "Make relative to project"); and one that is already simple
    path = "[" NATRON_PROJECT_ENV_VAR_NAME "]/inside/a.exr";
    project->simplifyPath(path);
    EXPECT_EQ("[Inside]/a.exr", path);
    path = "[Inside]/a.exr";
    project->simplifyPath(path);
    EXPECT_EQ("[Inside]/a.exr", path);
    // a value through a project path keeps it when another one has the same folder ([Shots] = [Project]): the Read
    // follows [Shots] when it changes
    path = "[Shots]/a.exr";
    project->simplifyPath(path);
    EXPECT_EQ("[Shots]/a.exr", path);

    ProjectPathVariablesGuard variables(project);
    variables.set(NATRON_PROJECT_ENV_VAR_NAME, std::string()); // not saved
    variables.set("Shots", "[" NATRON_PROJECT_ENV_VAR_NAME "]/shots");
    path = "/shots/a.exr";
    project->simplifyPath(path);
    EXPECT_EQ("/shots/a.exr", path);
    path = "[" NATRON_PROJECT_ENV_VAR_NAME "]/shots/a.exr";
    project->simplifyPath(path);
    EXPECT_EQ("[" NATRON_PROJECT_ENV_VAR_NAME "]/shots/a.exr", path);
    // nor does a project path without a value (the [OCIO] of a built-in OCIO config): a path through it stays
    variables.set(NATRON_OCIO_ENV_VAR_NAME, std::string());
    path = "[" NATRON_OCIO_ENV_VAR_NAME "]/luts/x.cube";
    project->simplifyPath(path);
    EXPECT_EQ("[" NATRON_OCIO_ENV_VAR_NAME "]/luts/x.cube", path);
}

// A change of the OpenColorIO configuration's folder ends its block of the project's changes (KnobChanges_RAII) also
// when the project's paths table can't be read (a std::logic_error, which onOCIOConfigPathChanged() ignores): the block
// stayed open, and the project's changes were never evaluated again (#2105).
TEST(ProjectPaths, OcioConfigChangeEndsItsBlockOnABadTable)
{
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    NatronTest::ProjectResetScope resetProject;
    project->resetProject();
    ASSERT_FALSE( project->isEvaluationBlocked() );
    KnobPathPtr envVars = project->getEnvVarKnob();
    std::list<std::vector<std::string> > table;
    envVars->blockValueChanges();
    envVars->setValue("<Name>OCIO"); // no </Name>: decodeFromKnobTableFormat() throws
    envVars->unblockValueChanges();
    ASSERT_THROW(envVars->decodeFromKnobTableFormat(envVars->getValue(), &table), std::logic_error);
    project->onOCIOConfigPathChanged("/nonexistent/config.ocio", true);
    EXPECT_FALSE( project->isEvaluationBlocked() );
    project->resetProject();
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

// #2801: the Preferences page of the documentation (the markdown export of tools/genStaticDocs.sh, _prefs.rst)
// describes no machine: neither this machine's thread count, RAM size, cache path and OpenFX plug-in location, nor
// its GPU devices. The live page (HTML, the documentation server of this Natron) keeps them.
TEST(Settings, DocumentationExportHasNoValuesOfThisMachine)
{
    ASSERT_TRUE( appPTR );
    SettingsPtr settings = appPTR->getCurrentSettings();
    ASSERT_TRUE( bool(settings) );
    const QString doc = settings->makeHTMLDocumentation(false);
    const QString live = settings->makeHTMLDocumentation(true);

    // the hints are still there, without the values
    EXPECT_TRUE( doc.contains( QString::fromUtf8("Guess the thread count from the number of cores") ) );
    EXPECT_TRUE( doc.contains( QString::fromUtf8("percentage of the total RAM") ) );
    EXPECT_TRUE( doc.contains( QString::fromUtf8("The default location is the cache folder of the user") ) );
    const QString threads = QString::fromUtf8("The ideal threads count for this hardware is");
    const QString ram = QString::fromUtf8("This system has");
    EXPECT_FALSE( doc.contains(threads) );
    EXPECT_FALSE( doc.contains(ram) );
    EXPECT_TRUE( live.contains(threads) );
    EXPECT_TRUE( live.contains(ram) );
    const QString cachePath = StandardPaths::writableLocation(StandardPaths::eStandardLocationCache);
    ASSERT_FALSE( cachePath.isEmpty() );
    EXPECT_FALSE( doc.contains(cachePath) ) << cachePath.toStdString();
    // the home folder of this user (a check that means nothing where it is the root folder)
    const QString home = QDir::homePath();
    if (home.size() > 1) {
        EXPECT_FALSE( doc.contains(home) ) << home.toStdString();
    }

    // the default location of the OpenFX plug-ins is given for each OS, not for this one only
    EXPECT_TRUE( doc.contains( QString::fromUtf8("/usr/OFX/Plugins on Linux and FreeBSD, /Library/OFX/Plugins on macOS") ) );
    EXPECT_FALSE( doc.contains( QString::fromUtf8("default location (/") ) );

    // the same page on every OS: the Windows-only preference is there too
    EXPECT_TRUE( doc.contains( QString::fromUtf8("Enable console window") ) );

    // no GPU device: the checkbox of each device, labelled with its name, and its hint; nor the hidden list of the
    // devices that these checkboxes set (in the live page neither: it is never shown)
    EXPECT_FALSE( doc.contains( QString::fromUtf8("on this device") ) );
    EXPECT_FALSE( doc.contains( QString::fromUtf8("Set by the device checkboxes below") ) );
    EXPECT_FALSE( live.contains( QString::fromUtf8("Set by the device checkboxes below") ) );
    for (GPUApi api : gpuApis()) {
        const GPUApiBackend* backend = appPTR->getGPUBackend(api);
        if (!backend) {
            continue;
        }
        for (const GPUDeviceInfo& d : backend->devices()) {
            EXPECT_FALSE( doc.contains( QString::fromStdString(d.key) ) ) << gpuApiName(api) << " device " << d.key;
            EXPECT_FALSE( doc.contains( QString::fromUtf8("**") + QString::fromStdString(d.label) + QString::fromUtf8("**") ) )
                    << gpuApiName(api) << " device " << d.label;
        }
    }
}

// Preferences > Restore Defaults resets the values, and keeps the hidden and enabled states of every preference: the
// Windows-only preferences stay disabled on the other OSes, and the states that this machine's GPUs give stay (the GPU
// settings of an API without device hidden, a device that can't render greyed, the checkbox of a single device
// hidden), although these are not defaults, which would make the documentation page depend on the machine.
TEST(Settings, PreferenceStatesSurviveRestoreDefaults)
{
    ASSERT_TRUE( appPTR );
    SettingsPtr settings = appPTR->getCurrentSettings();
    ASSERT_TRUE( bool(settings) );
    ASSERT_FALSE( settings->getSaveSettings() ); // Restore Defaults below changes the settings in memory only

    // The default values first, since the states of some preferences follow the values of others (the custom OCIO
    // file follows the OCIO configuration, which earlier tests change), then the states that this machine's GPUs give,
    // as at startup (AppManager::loadInternal()), which that Restore Defaults must not have changed, nor the next one.
    settings->restoreDefault();
    settings->populateOpenGLRenderers( appPTR->hasOpenGLForRequirements(eOpenGLRequirementsTypeRendering, 0) ?
                                       appPTR->getOpenGLRenderers() : std::vector<OpenGLRendererInfo>() );
    for (GPUApi api : gpuApis()) {
        if (api != GPUApi::OpenGL) {
            settings->populateGPUDevices(api);
        }
    }
    settings->refreshTexturesModeVisibility();

    // every preference, with its hidden and enabled states; the GPU device checkboxes (populateGPUDevices():
    // metalDevice0, openGLDevice1, ...) are counted, since there are none on a machine without GPU devices
    const QRegularExpression deviceName( QString::fromUtf8("^(metal|cuda|openCL|openGL)Device[0-9]+$") );
    std::vector<std::pair<KnobIPtr, std::pair<bool, bool> > > states;
    int deviceCheckboxes = 0;
    for (const KnobIPtr& k : settings->getKnobs_mt_safe()) {
        states.push_back( std::make_pair( k, std::make_pair( k->getIsSecret(), (k->getDimension() > 0) && k->isEnabled(0) ) ) );
        if ( deviceName.match( QString::fromStdString( k->getName() ) ).hasMatch() ) {
            ++deviceCheckboxes;
        }
    }
    std::cout << deviceCheckboxes << " GPU device checkboxes" << std::endl;

    settings->restoreDefault();
    for (const auto& st : states) {
        EXPECT_EQ( st.second.first, st.first->getIsSecret() ) << st.first->getName() << " hidden";
        EXPECT_EQ( st.second.second, (st.first->getDimension() > 0) && st.first->isEnabled(0) ) << st.first->getName() << " enabled";
    }
    // the Appearance colours can be changed only with the Custom theme, and the default theme is Dark
    for (const char * name : {"sunken", "curveEditorBG", "linkColor"}) {
        const KnobIPtr knob = settings->getKnobByName(name);
        ASSERT_TRUE( bool(knob) ) << name;
        EXPECT_FALSE( knob->isEnabled(0) ) << name << " enabled with the Dark theme after Restore Defaults";
    }
    for (const char * name : {"useDriveLetters", "enableConsoleWindow"}) {
        const KnobIPtr knob = settings->getKnobByName(name);
        ASSERT_TRUE( bool(knob) ) << name;
#ifdef __NATRON_WIN32__
        EXPECT_TRUE( knob->isEnabled(0) ) << name;
#else
        EXPECT_FALSE( knob->isEnabled(0) ) << name;
#endif
    }
}

#if defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
namespace {
// Turns saving the settings on, and when destroyed, also after a failed ASSERT, off again (the Tests binary runs
// with --no-settings, and the next tests must not write the user's settings)
class SaveSettingsOn
{
public:
    explicit SaveSettingsOn(const SettingsPtr& settings)
        : _settings(settings)
    {
        _settings->setSaveSettings(true);
    }

    SaveSettingsOn(const SaveSettingsOn&) = delete;
    SaveSettingsOn& operator=(const SaveSettingsOn&) = delete;

    ~SaveSettingsOn()
    {
        _settings->setSaveSettings(false);
    }

private:
    SettingsPtr _settings;
};
} // anonymous namespace
#endif

// "Use the new default appearance" at startup (Settings::restoreDefaultAppearance()) resets every colour of
// Preferences > Appearance, which are on its sub-pages (Main Window, Curve Editor, Node Graph, Script Editor...),
// through the usual change notification, which refreshes what shows each colour (the stylesheet, the Script Editor,
// the widgets that paint with it, the node graph), and saves them, so that the next launch keeps them. It reset only
// the colours directly on the Appearance page (there are none), without notification, and saved nothing.
TEST(Settings, RestoreDefaultAppearanceResetsNotifiesAndSavesTheColors)
{
    ASSERT_TRUE( appPTR );
    SettingsPtr settings = appPTR->getCurrentSettings();
    ASSERT_TRUE( bool(settings) );
    ASSERT_FALSE( settings->getSaveSettings() );

    // one colour of each kind: stylesheet, painted, Script Editor (the Script Editor page has the Appearance page
    // as parent without being one of its children), node graph
    std::vector<KnobColorPtr> colors;
    for (const char * name : {"sunken", "curveEditorBG", "keywordColor", "currentLineColor", "linkColor"}) {
        KnobColorPtr knob = settings->getKnobByNameAndType<KnobColor>(name);
        ASSERT_TRUE( bool(knob) ) << name;
        colors.push_back(knob);
    }
    std::map<KnobI*, int> notified;
    QMetaObject::Connection connection = QObject::connect( settings.get(), &Settings::settingChanged,
                                                           [&notified](KnobI* knob) { ++notified[knob]; } );

#if defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
    // the settings file in a temporary directory, with saving on (see RestoreDefaultKeepsSettingsFileWithNoSettings)
    QTemporaryDir configDir;
    ASSERT_TRUE( configDir.isValid() );
    QSettings::setPath( QSettings::NativeFormat, QSettings::UserScope, configDir.path() );
    NativeSettingsPathRestorer pathRestorer;
    SaveSettingsOn saving(settings);
#endif
    for (const KnobColorPtr& knob : colors) {
        for (int j = 0; j < knob->getDimension(); ++j) {
            const double def = knob->getDefaultValue(j);
            ignore_result( knob->setValue(def > 0.5 ? def - 0.25 : def + 0.25, ViewSpec::all(), j) );
        }
    }
    notified.clear();

    settings->restoreDefaultAppearance();
    QObject::disconnect(connection);

    for (const KnobColorPtr& knob : colors) {
        for (int j = 0; j < knob->getDimension(); ++j) {
            EXPECT_EQ( knob->getDefaultValue(j), knob->getValue(j) ) << knob->getName() << "." << knob->getDimensionName(j);
        }
        EXPECT_GT( notified[knob.get()], 0 ) << knob->getName() << " reset without notification";
    }
    EXPECT_FALSE( settings->isDefaultAppearanceOutdated() );
    // the colours set (by a script, with the Dark theme) selected Custom; the default appearance is Dark's
    KnobChoicePtr theme = settings->getKnobByNameAndType<KnobChoice>("appearanceTheme");
    ASSERT_TRUE( bool(theme) );
    EXPECT_EQ( 0, theme->getValue() ) << "not Dark";
    for (const KnobColorPtr& knob : colors) {
        EXPECT_FALSE( knob->isEnabled(0) ) << knob->getName() << " enabled with the Dark theme";
    }

#if defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
    QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
    for (const KnobColorPtr& knob : colors) {
        for (int j = 0; j < knob->getDimension(); ++j) {
            const QString key = QString::fromStdString( knob->getName() + "." + knob->getDimensionName(j) );
            ASSERT_TRUE( qsettings.contains(key) ) << key.toStdString() << " not saved";
            EXPECT_EQ( knob->getDefaultValue(j), qsettings.value(key).toDouble() ) << key.toStdString();
        }
    }
#endif
}

namespace {
// the entries of Preferences > Appearance > Theme
const int kThemeDark = 0, kThemeLight = 1, kThemeSystem = 2, kThemeCustom = 3;

// Puts the default colours and theme back when destroyed, also after a failed ASSERT
class DefaultAppearanceRestorer
{
public:
    explicit DefaultAppearanceRestorer(const SettingsPtr& settings)
        : _settings(settings)
    {
    }

    DefaultAppearanceRestorer(const DefaultAppearanceRestorer&) = delete;
    DefaultAppearanceRestorer& operator=(const DefaultAppearanceRestorer&) = delete;

    ~DefaultAppearanceRestorer()
    {
        // Dark and the default colours (not saved: saving is off in the tests)
        _settings->restoreDefaultAppearance();
        _settings->applySystemColorScheme(SystemColorScheme::Unknown);
    }

private:
    SettingsPtr _settings;
};
// the red of the Sunken colour, as the interface uses it
double
sunkenRed(const SettingsPtr& settings)
{
    double r, g, b;
    settings->getSunkenColor(&r, &g, &b);

    return r;
}

double
linkRed(const SettingsPtr& settings)
{
    double r, g, b;
    settings->getLinkColor(&r, &g, &b);

    return r;
}

} // anonymous namespace

// Preferences > Appearance > Theme: Dark and Light use the colours shipped with Natron, Custom those of the Appearance
// pages, which can be changed only with Custom and keep their values with the other themes (nothing is lost).
TEST(Settings, ThemeUsesItsColorsAndKeepsTheCustomOnes)
{
    ASSERT_TRUE( appPTR );
    SettingsPtr settings = appPTR->getCurrentSettings();
    ASSERT_TRUE( bool(settings) );
    KnobChoicePtr theme = settings->getKnobByNameAndType<KnobChoice>("appearanceTheme");
    KnobColorPtr sunken = settings->getKnobByNameAndType<KnobColor>("sunken");
    KnobColorPtr link = settings->getKnobByNameAndType<KnobColor>("linkColor");
    ASSERT_TRUE( theme && sunken && link );
    DefaultAppearanceRestorer restorer(settings);

    // --no-settings: Dark, the default colours, which can't be changed
    EXPECT_EQ( kThemeDark, theme->getValue() );
    EXPECT_FALSE( settings->isLightAppearance() );
    EXPECT_EQ( sunken->getDefaultValue(0), sunkenRed(settings) );
    EXPECT_FALSE( sunken->isEnabled(0) );

    // Custom starts from the stored colours (the default ones), which can now be changed
    theme->setValue(kThemeCustom);
    EXPECT_TRUE( sunken->isEnabled(0) );
    EXPECT_TRUE( link->isEnabled(0) );
    EXPECT_EQ( sunken->getDefaultValue(0), sunkenRed(settings) );
    ignore_result( sunken->setValue(0.5, ViewSpec::all(), 0) );
    ignore_result( link->setValue(0.25, ViewSpec::all(), 0) );
    EXPECT_EQ( kThemeCustom, theme->getValue() );
    EXPECT_EQ( 0.5, sunkenRed(settings) );
    EXPECT_EQ( 0.25, linkRed(settings) );

    std::map<KnobI*, int> notified;
    QMetaObject::Connection connection = QObject::connect( settings.get(), &Settings::settingChanged,
                                                           [&notified](KnobI* knob) { ++notified[knob]; } );
    // Light: its colours (the link's is the same in both themes: the default), the stored ones kept and disabled
    theme->setValue(kThemeLight);
    EXPECT_EQ( 1, notified[theme.get()] );
    EXPECT_EQ( 0, notified[sunken.get()] ) << "choosing a theme changed a stored colour";
    EXPECT_TRUE( settings->isLightAppearance() );
    EXPECT_EQ( 0.75, sunkenRed(settings) );
    EXPECT_EQ( link->getDefaultValue(0), linkRed(settings) );
    EXPECT_EQ( 0.5, sunken->getValue(0) );
    EXPECT_EQ( 0.25, link->getValue(0) );
    EXPECT_FALSE( sunken->isEnabled(0) );
    EXPECT_FALSE( link->isEnabled(0) );

    // Dark: the default colours
    theme->setValue(kThemeDark);
    QObject::disconnect(connection);
    EXPECT_FALSE( settings->isLightAppearance() );
    EXPECT_EQ( sunken->getDefaultValue(0), sunkenRed(settings) );
    EXPECT_EQ( 0.5, sunken->getValue(0) );

    // Custom again: the stored colours
    theme->setValue(kThemeCustom);
    EXPECT_EQ( 0.5, sunkenRed(settings) );
    EXPECT_EQ( 0.25, linkRed(settings) );
}

// A colour set while the theme is Dark, Light or System (by a script: the Preferences window shows it disabled)
// selects Custom, which then has the stored colours with that one: one theme change for several colours set in a row,
// whatever the dimension set. Restoring a default value or reading the settings file doesn't select Custom.
TEST(Settings, ColorSetWithAThemeSelectsCustom)
{
    ASSERT_TRUE( appPTR );
    SettingsPtr settings = appPTR->getCurrentSettings();
    ASSERT_TRUE( bool(settings) );
    KnobChoicePtr theme = settings->getKnobByNameAndType<KnobChoice>("appearanceTheme");
    KnobColorPtr sunken = settings->getKnobByNameAndType<KnobColor>("sunken");
    KnobColorPtr base = settings->getKnobByNameAndType<KnobColor>("base");
    ASSERT_TRUE( theme && sunken && base );
    DefaultAppearanceRestorer restorer(settings);

    for (int chosen : {kThemeDark, kThemeLight, kThemeSystem}) {
        theme->setValue(kThemeCustom);
        settings->restoreDefaultAppearance(); // Dark and the default colours
        settings->applySystemColorScheme(SystemColorScheme::Light);
        theme->setValue(kThemeCustom);
        ignore_result( sunken->setValue(0.125, ViewSpec::all(), 1) );
        theme->setValue(chosen);
        // a default restored: the theme stays
        sunken->resetToDefaultValue(1);
        EXPECT_EQ( chosen, theme->getValue() ) << chosen;
        EXPECT_EQ( sunken->getDefaultValue(1), sunken->getValue(1) ) << chosen;

        std::map<KnobI*, int> notified;
        QMetaObject::Connection connection = QObject::connect( settings.get(), &Settings::settingChanged,
                                                               [&notified](KnobI* knob) { ++notified[knob]; } );
        ignore_result( sunken->setValue(0.5, ViewSpec::all(), 1) ); // green
        ignore_result( base->setValue(0.25, ViewSpec::all(), 0) );
        ignore_result( base->setValue(0.375, ViewSpec::all(), 2) );
        QObject::disconnect(connection);
        EXPECT_EQ( kThemeCustom, theme->getValue() ) << chosen;
        EXPECT_EQ( 1, notified[theme.get()] ) << chosen;
        EXPECT_TRUE( sunken->isEnabled(0) ) << chosen;
        double r, g, b;
        settings->getSunkenColor(&r, &g, &b);
        EXPECT_EQ( sunken->getDefaultValue(0), r ) << chosen << ": Custom starts from the stored colours";
        EXPECT_EQ( 0.5, g ) << chosen;
        settings->getBaseColor(&r, &g, &b);
        EXPECT_EQ( 0.25, r ) << chosen;
        EXPECT_EQ( base->getDefaultValue(1), g ) << chosen;
        EXPECT_EQ( 0.375, b ) << chosen;
    }
}

// The System theme uses the colours of the Dark or the Light theme as the operating system is in dark or light mode,
// also when the mode changes while Natron runs; when the system doesn't tell (Unknown), those of the Dark theme.
// Custom doesn't follow the system.
TEST(Settings, SystemThemeFollowsTheSystemColorScheme)
{
    ASSERT_TRUE( appPTR );
    SettingsPtr settings = appPTR->getCurrentSettings();
    ASSERT_TRUE( bool(settings) );
    KnobChoicePtr theme = settings->getKnobByNameAndType<KnobChoice>("appearanceTheme");
    KnobColorPtr sunken = settings->getKnobByNameAndType<KnobColor>("sunken");
    ASSERT_TRUE( theme && sunken );
    DefaultAppearanceRestorer restorer(settings);

    const double dark = sunken->getDefaultValue(0), light = 0.75;
    settings->applySystemColorScheme(SystemColorScheme::Light);
    EXPECT_EQ( dark, sunkenRed(settings) ) << "the scheme changed the colours of the Dark theme";
    theme->setValue(kThemeSystem);
    EXPECT_FALSE( sunken->isEnabled(0) );

    struct Case { SystemColorScheme scheme; const char* name; bool isLight; };
    const Case cases[] = {
        { SystemColorScheme::Light, "Light", true },
        { SystemColorScheme::Dark, "Dark", false },
        { SystemColorScheme::Light, "Light", true },
        { SystemColorScheme::Unknown, "Unknown", false },
    };
    for (const Case& c : cases) {
        settings->applySystemColorScheme(c.scheme);
        EXPECT_EQ( kThemeSystem, theme->getValue() ) << c.name;
        EXPECT_EQ( c.isLight, settings->isLightAppearance() ) << c.name;
        EXPECT_EQ( c.isLight ? light : dark, sunkenRed(settings) ) << c.name;
    }

    // Custom: the stored colours, whatever the system's scheme
    theme->setValue(kThemeCustom);
    ignore_result( sunken->setValue(0.5, ViewSpec::all(), 0) );
    settings->applySystemColorScheme(SystemColorScheme::Dark);
    EXPECT_EQ( 0.5, sunkenRed(settings) );
    settings->applySystemColorScheme(SystemColorScheme::Light);
    EXPECT_EQ( 0.5, sunkenRed(settings) );
    EXPECT_EQ( kThemeCustom, theme->getValue() );
}

#if defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
// The OpenGL Rendering preference in a settings file of Natron 2.5 is ignored, with no message, and the defaults apply
TEST(Settings, Natron25GPUSettingsAreIgnored)
{
    SettingsPtr settings = appPTR->getCurrentSettings();
    KnobChoicePtr gpu = settings->getKnobByNameAndType<KnobChoice>("enableGPURendering");
    KnobStringPtr order = settings->getKnobByNameAndType<KnobString>("gpuAPIOrder");
    ASSERT_TRUE(gpu && order);
    QTemporaryDir configDir;
    ASSERT_TRUE( configDir.isValid() );
    QSettings::setPath( QSettings::NativeFormat, QSettings::UserScope, configDir.path() );
    NativeSettingsPathRestorer pathRestorer;
    {
        NatronQSettings file;
        file.setValue( QString::fromUtf8("enableOpenGLRendering"), QString::fromUtf8("disabled") );
    }
    std::list<LogEntry> before, after;
    appPTR->getErrorLog_mt_safe(&before);
    settings->restoreKnobsFromSettings( std::vector<KnobI*>{ gpu.get(), order.get() } );
    appPTR->getErrorLog_mt_safe(&after);
    EXPECT_EQ( before.size(), after.size() );
    EXPECT_EQ( (int)Settings::eEnableOpenGLDisabledIfBackground, gpu->getValue() );
    EXPECT_EQ( "Metal,CUDA,OpenCL,OpenGL,CPU", order->getValue() );
}

// A settings file of Natron 2.5 has no theme: it opens with the Dark theme when its colours are the default ones, and
// with Custom, its colours, when they are not. A file with a theme opens with it (System: that of the system's mode),
// and its colours are kept.
TEST(Settings, Natron25SettingsOpenWithTheDarkTheme)
{
    ASSERT_TRUE( appPTR );
    SettingsPtr settings = appPTR->getCurrentSettings();
    ASSERT_TRUE( bool(settings) );
    KnobChoicePtr theme = settings->getKnobByNameAndType<KnobChoice>("appearanceTheme");
    KnobColorPtr sunken = settings->getKnobByNameAndType<KnobColor>("sunken");
    ASSERT_TRUE( theme && sunken );
    DefaultAppearanceRestorer restorer(settings);

    // the settings file in a temporary directory (see RestoreDefaultKeepsSettingsFileWithNoSettings)
    QTemporaryDir configDir;
    ASSERT_TRUE( configDir.isValid() );
    QSettings::setPath( QSettings::NativeFormat, QSettings::UserScope, configDir.path() );
    NativeSettingsPathRestorer pathRestorer;
    std::vector<KnobI*> knobs(1, theme.get());
    for (const KnobIPtr& knob : settings->getKnobs()) {
        if ( dynamic_cast<KnobColor*>( knob.get() ) ) {
            knobs.push_back( knob.get() );
        }
    }
    const QString sunkenRedKey = QString::fromStdString( sunken->getName() + "." + sunken->getDimensionName(0) );
    {
        // the default colours, as Natron 2.5 saved them, and no theme
        QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
        for (int j = 0; j < 3; ++j) {
            qsettings.setValue( QString::fromStdString( sunken->getName() + "." + sunken->getDimensionName(j) ), sunken->getDefaultValue(j) );
        }
    }
    // at startup, the preferences have their default values, then the file's (a light system changes nothing)
    settings->restoreKnobsFromSettings(knobs);
    settings->restoreAppearanceTheme(SystemColorScheme::Light);
    EXPECT_EQ( kThemeDark, theme->getValue() );
    EXPECT_EQ( sunken->getDefaultValue(0), sunkenRed(settings) );
    EXPECT_FALSE( sunken->isEnabled(0) );

    // a default colour of Natron 2.5 that changed since (the 0.6 grey of Unmodified Text, now 0.71): Dark too, and
    // the colour takes the current default
    KnobColorPtr unmodified = settings->getKnobByNameAndType<KnobColor>("unmodifiedText");
    ASSERT_TRUE( bool(unmodified) );
    ASSERT_GT( std::abs(unmodified->getDefaultValue(0) - 0.6), 0.01 );
    {
        QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
        for (int j = 0; j < 3; ++j) {
            qsettings.setValue(QString::fromStdString( unmodified->getName() + "." + unmodified->getDimensionName(j) ), 0.6);
        }
    }
    settings->restoreKnobsFromSettings(knobs);
    EXPECT_NEAR( 0.6, unmodified->getValue(0), 1e-6 );
    settings->restoreAppearanceTheme(SystemColorScheme::Light);
    EXPECT_EQ( kThemeDark, theme->getValue() );
    for (int j = 0; j < 3; ++j) {
        EXPECT_EQ( unmodified->getDefaultValue(j), unmodified->getValue(j) );
    }
    // ... and another grey: Custom, with it
    {
        QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
        qsettings.setValue(QString::fromStdString( unmodified->getName() + "." + unmodified->getDimensionName(0) ), 0.5);
    }
    settings->restoreKnobsFromSettings(knobs);
    settings->restoreAppearanceTheme(SystemColorScheme::Light);
    EXPECT_EQ( kThemeCustom, theme->getValue() );
    EXPECT_NEAR( 0.5, unmodified->getValue(0), 1e-6 );
    {
        QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
        for (int j = 0; j < 3; ++j) {
            qsettings.remove( QString::fromStdString( unmodified->getName() + "." + unmodified->getDimensionName(j) ) );
        }
    }
    for (int j = 0; j < 3; ++j) {
        unmodified->resetToDefaultValue(j);
    }
    theme->setValue(kThemeDark);

    // colours of its own: Custom, with them
    {
        QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
        qsettings.setValue(sunkenRedKey, 0.5);
    }
    settings->restoreKnobsFromSettings(knobs);
    settings->restoreAppearanceTheme(SystemColorScheme::Light);
    EXPECT_EQ( 0.5, sunken->getValue(0) );
    EXPECT_EQ( kThemeCustom, theme->getValue() );
    EXPECT_EQ( 0.5, sunkenRed(settings) );
    EXPECT_TRUE( sunken->isEnabled(0) );

    // a file of this version, with the Light theme and colours of its own: Light, the colours kept, unused (reading the
    // file doesn't select Custom)
    theme->setValue(kThemeDark);
    {
        QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
        qsettings.setValue( QString::fromStdString( theme->getName() ), QString::fromUtf8("light") );
        qsettings.setValue(sunkenRedKey, 0.25);
    }
    settings->restoreKnobsFromSettings(knobs);
    settings->restoreAppearanceTheme(SystemColorScheme::Dark);
    EXPECT_EQ( kThemeLight, theme->getValue() );
    EXPECT_EQ( 0.25, sunken->getValue(0) );
    EXPECT_EQ( 0.75, sunkenRed(settings) );
    EXPECT_FALSE( sunken->isEnabled(0) );

    // ... with the System theme, at startup on a system in light mode: the colours of the Light theme
    {
        QSettings qsettings( QString::fromUtf8(NATRON_ORGANIZATION_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) );
        qsettings.setValue( QString::fromStdString( theme->getName() ), QString::fromUtf8("system") );
    }
    settings->restoreKnobsFromSettings(knobs);
    settings->restoreAppearanceTheme(SystemColorScheme::Light);
    EXPECT_EQ( kThemeSystem, theme->getValue() );
    EXPECT_EQ( 0.75, sunkenRed(settings) );
    EXPECT_TRUE( settings->isLightAppearance() );
}
#endif
