/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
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

#include "Settings.h"

#include <algorithm>
#include <cmath>
#include <cassert>
#include <iostream>
#include <limits>
#include <map>
#include <stdexcept>

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QProcessEnvironment>
#include <QSettings>
#include <QThread>
#include <QTextStream>

#ifdef WINDOWS
#include <tchar.h>
#endif

#include "Global/ProcInfo.h"
#include "Global/StrUtils.h"

#include "Engine/AppManager.h"
#include "Engine/AppInstance.h"
#include "Engine/DocumentationPage.h"
#include "Engine/KnobFactory.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/LibraryBinary.h"
#include "Engine/MemoryInfo.h" // getSystemTotalRAM, isApplication32Bits, printAsRAM
#include "Engine/NatronQSettings.h"
#include "Engine/Node.h"
#include "Engine/GPUContextPool.h"
#include "Engine/GPURender.h"
#include "Engine/OutputSchedulerThread.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/StandardPaths.h"
#include "Engine/Utils.h"
#include "Engine/ViewIdx.h"
#include "Engine/ViewerInstance.h"

#include <SequenceParsing.h> // for removePath

#include <ofxSonyVegas.h> // kOfxVegasProHostName, kOfxSonyVegasHostName

#ifdef WINDOWS
#include <ofxhPluginCache.h>
#endif

#define NATRON_DEFAULT_OCIO_CONFIG_NAME "natron"

// Natron 2.5's default OpenColorIO configuration, no longer bundled: a release asset of NatronGitHub/OpenColorIO-Configs
// (the tag is natron_ocio_configs_revision in tools/jenkins/release-ref.sh)
#define NATRON_OCIO_BLENDER_CONFIG_NAME "blender"
#define NATRON_OCIO_BLENDER_CONFIG_URL "https://github.com/NatronGitHub/OpenColorIO-Configs/releases/download/Natron-v2.6_r2/OpenColorIO-Configs-blender-Natron-v2.6_r2.zip"


#define NATRON_CUSTOM_OCIO_CONFIG_NAME "Custom config"

#define NATRON_DEFAULT_APPEARANCE_VERSION 1

// the entries of the Theme preference
#define NATRON_APPEARANCE_THEME_DARK 0
#define NATRON_APPEARANCE_THEME_LIGHT 1
#define NATRON_APPEARANCE_THEME_SYSTEM 2
#define NATRON_APPEARANCE_THEME_CUSTOM 3

#define NATRON_CUSTOM_HOST_NAME_ENTRY "Custom..."

NATRON_NAMESPACE_ENTER

namespace {
// The hints of the Preferences that give this machine's values, without them: the documentation's Preferences page
// (Settings::makeHTMLDocumentation(false), _prefs.rst) describes no machine. The tooltips add the values.
QString
numberOfThreadsDocHint()
{
    return Settings::tr("Controls how many threads %1 should use to render. \n"
                        "-1: Disable multithreading totally (useful for debugging) \n"
                        "0: Guess the thread count from the number of cores and the available memory (min(num_cores,memory/3.5Gb)).").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) );
}

QString
maxRAMPercentDocHint()
{
    return Settings::tr("This setting indicates the percentage of the total RAM which can be used by the memory caches.");
}

QString
diskCachePathDocHint()
{
    return Settings::tr("WARNING: Changing this parameter requires a restart of the application. \n"
                        "This points to the location where %1 on-disk caches will be. "
                        "This variable should point to your fastest disk. This parameter can be "
                        "overridden by the value of the environment variable %2, and by the --cache-dir "
                        "command-line option.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ).arg( QString::fromUtf8(NATRON_DISK_CACHE_PATH_ENV_VAR) );
}

// the default location of the OpenFX plug-ins, in the hints of useStdOFXPluginsLocation and extraPluginsSearchPaths
QString
useStdOFXPluginsLocationHint(const QString& location)
{
    return Settings::tr("When checked, %1 also uses the OpenFX plug-ins found in the default location (%2).").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ).arg(location);
}

QString
extraPluginPathsHint(const QString& location)
{
    return Settings::tr("Extra search paths where %1 should scan for OpenFX plug-ins. "
                        "Extra plug-ins search paths can also be specified using the OFX_PLUGIN_PATH environment variable.\n"
                        "The priority order for system-wide plug-ins, from high to low, is:\n"
                        "- plugins bundled with the binary distribution of %1 (if \"Prefer bundled plug-ins over "
                        "system-wide plug-ins\" is checked)\n"
                        "- plug-ins found in OFX_PLUGIN_PATH\n"
                        "- plug-ins found in %2, then in the %1 and Nuke folders next to it (if \"Enable default OpenFX "
                        "plug-ins location\" is checked)\n"
                        "- plug-ins found in the search paths of this setting\n"
                        "- plugins bundled with the binary distribution of %1 (if \"Prefer bundled plug-ins over "
                        "system-wide plug-ins\" is not checked)\n"
                        "Of two copies of a plug-in with the same ID and version, the one with the higher priority is used; "
                        "a higher minor version of the same major version is always used, wherever it is.\n"
                        "Any change will take effect on the next launch of %1.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ).arg(location);
}

// the default location of the OpenFX plug-ins on each OS (PluginCache), for the documentation
QString
stdOFXPluginsLocationDocText()
{
    return Settings::tr("/usr/OFX/Plugins on Linux and FreeBSD, /Library/OFX/Plugins on macOS, "
                        "OFX\\Plugins in the Common Files folder (usually C:\\Program Files\\Common Files\\OFX\\Plugins) on Windows");
}
} // anon namespace

// The OCIO environment variable when the first Natron process started, which overrides the configuration of the
// projects: read before tryLoadOpenColorIOConfig() sets the variable. The first Natron process is one that no Natron
// started: the one that the user, a script outside Natron or a farm job starts. Natron then sets OCIO to the
// configuration of its project and records that value in NATRON_OCIO_SET_BY_NATRON (setCurrentOcioConfig()). The first
// process records its value in NATRON_OCIO_AT_STARTUP. A process that it starts (NatronRenderer started by a script of
// Natron) inherits both: while OCIO is the value that Natron set, it is not an override, and that process uses the
// configuration of the project it opens. A script that sets OCIO to another value for the process it starts makes it an
// override. A render process gets the OCIO of its parent as an override (setOcioOfRenderProcess()). Both are "="
// followed by the value (never empty: on Windows, an empty value unsets a variable). On Windows, they are read and
// written in the wide environment (qEnvironmentVariable(), ProcInfo::putenv_wrapper()), which OpenColorIO, the plug-ins
// and the child processes read: qgetenv() and qputenv() would give the path in the ANSI code page, which changes a
// character that is not ASCII, e.g. in a user folder's name.
#define NATRON_OCIO_AT_STARTUP_ENV_VAR_NAME "NATRON_OCIO_AT_STARTUP"
#define NATRON_OCIO_SET_BY_NATRON_ENV_VAR_NAME "NATRON_OCIO_SET_BY_NATRON"
// *inherited: whether the value is the one of the process that started this one
static QString
ocioEnvAtStartup(bool* inherited)
{
    const QString env = qEnvironmentVariable(NATRON_OCIO_ENV_VAR_NAME);
    const QString recorded = qEnvironmentVariable(NATRON_OCIO_AT_STARTUP_ENV_VAR_NAME);
    const QString setByNatron = qEnvironmentVariable(NATRON_OCIO_SET_BY_NATRON_ENV_VAR_NAME);
    *inherited = recorded.startsWith( QLatin1Char('=') ) && setByNatron.startsWith( QLatin1Char('=') ) && (setByNatron.mid(1) == env);
    if (*inherited) {
        return recorded.mid(1);
    }
    ProcInfo::putenv_wrapper( NATRON_OCIO_AT_STARTUP_ENV_VAR_NAME, '=' + env.toStdString() );

    return env;
}

void
Settings::setOcioOfRenderProcess(QProcessEnvironment* env)
{
    const QString marker = QString::fromUtf8("=") + env->value( QString::fromUtf8(NATRON_OCIO_ENV_VAR_NAME) );

    env->insert(QString::fromUtf8(NATRON_OCIO_AT_STARTUP_ENV_VAR_NAME), marker);
    env->insert(QString::fromUtf8(NATRON_OCIO_SET_BY_NATRON_ENV_VAR_NAME), marker);
}

Settings::Settings()
    : KnobHolder( AppInstancePtr() ) // < Settings are process wide and do not belong to a single AppInstance
    , _restoringSettings(false)
    , _ocioRestored(false)
    , _ocioEnvAtStartup( ocioEnvAtStartup(&_ocioEnvAtStartupInherited) )
    , _settingsExisted(false)
    , _defaultAppearanceOutdated(false)
{
}

// The folders where the OpenColorIO configs are searched, in order of preference: the bundled
// ones (next to the binary) come first, so that a system-wide folder doesn't override them.
static QStringList
getDefaultOcioConfigPaths()
{
    QString binaryPath = appPTR->getApplicationBinaryPath();
    StrUtils::ensureLastPathSeparator(binaryPath);

#ifdef __NATRON_LINUX__
    QStringList ret;
    ret.push_back( QString( binaryPath + QString::fromUtf8("../Resources/OpenColorIO-Configs") ) );
    ret.push_back( QString( binaryPath + QString::fromUtf8("../share/OpenColorIO-Configs") ) );
    ret.push_back( QString::fromUtf8("/usr/share/OpenColorIO-Configs") );

    return ret;
#elif defined(__NATRON_WIN32__)

    return QStringList( QString( binaryPath + QString::fromUtf8("../Resources/OpenColorIO-Configs") ) );
#elif defined(__NATRON_OSX__)

    return QStringList( QString( binaryPath + QString::fromUtf8("../Resources/OpenColorIO-Configs") ) );
#endif
}

// The OpenColorIO configs folder: the first existing one of getDefaultOcioConfigPaths(), or an
// empty string if there is none. The preference menu lists its configs, and the selected one is
// loaded from it (#1266).
static QString
getDefaultOcioConfigsDir()
{
    Q_FOREACH(const QString &dir, getDefaultOcioConfigPaths()) {
        if ( QDir(dir).exists() ) {
            return dir;
        }
    }

    return QString();
}

// The OpenColorIO configuration that is used instead of a missing one: the OCIO environment variable, which
// tryLoadOpenColorIOConfig() sets to the configuration it loads, or an empty string if none is loaded
static QString
getOcioConfigInUse()
{
    return qEnvironmentVariable(NATRON_OCIO_ENV_VAR_NAME);
}

void
Settings::initializeKnobs()
{
    initializeKnobsGeneral();
    initializeKnobsThreading();
    initializeKnobsRendering();
    initializeKnobsGPU();
    initializeKnobsProjectSetup();
    initializeKnobsDocumentation();
    initializeKnobsUserInterface();
    initializeKnobsColorManagement();
    initializeKnobsCaching();
    initializeKnobsViewers();
    initializeKnobsNodeGraph();
    initializeKnobsPlugins();
    initializeKnobsPython();
    initializeKnobsAppearance();
    initializeKnobsGuiColors();
    initializeKnobsCurveEditorColors();
    initializeKnobsDopeSheetColors();
    initializeKnobsNodeGraphColors();
    initializeKnobsScriptEditorColors();

    setDefaultValues();
}

void
Settings::initializeKnobsGeneral()
{
    _generalTab = AppManager::createKnob<KnobPage>( this, tr("General") );

    _natronSettingsExist = AppManager::createKnob<KnobBool>( this, tr("Existing settings") );
    _natronSettingsExist->setName("existingSettings");
    _natronSettingsExist->setSecretByDefault(true);
    _generalTab->addKnob(_natronSettingsExist);

    _saveSettings = AppManager::createKnob<KnobBool>( this, tr("Save settings on change") );
    _saveSettings->setName("saveSettings");
    _saveSettings->setDefaultValue(true);
    _saveSettings->setSecretByDefault(true);
    _generalTab->addKnob(_saveSettings);

    _checkForUpdates = AppManager::createKnob<KnobBool>( this, tr("Always check for updates on start-up") );
    _checkForUpdates->setName("checkForUpdates");
    _checkForUpdates->setHintToolTip( tr("When checked, %1 will check for new updates on start-up of the application.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _generalTab->addKnob(_checkForUpdates);

    _autoSaveDelay = AppManager::createKnob<KnobInt>( this, tr("Auto-save trigger delay") );
    _autoSaveDelay->setName("autoSaveDelay");
    _autoSaveDelay->disableSlider();
    _autoSaveDelay->setMinimum(0);
    _autoSaveDelay->setMaximum(60);
    _autoSaveDelay->setHintToolTip( tr("The number of seconds after an event that %1 should wait before "
                                       " auto-saving. Note that if a render is in progress, %1 will "
                                       " wait until it is done to actually auto-save.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _generalTab->addKnob(_autoSaveDelay);


    _autoSaveUnSavedProjects = AppManager::createKnob<KnobBool>( this, tr("Enable Auto-save for unsaved projects") );
    _autoSaveUnSavedProjects->setName("autoSaveUnSavedProjects");
    _autoSaveUnSavedProjects->setHintToolTip( tr("When activated %1 will auto-save projects that have never been "
                                                 "saved and will prompt you on startup if an auto-save of that unsaved project was found. "
                                                 "Disabling this will no longer save un-saved project.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _generalTab->addKnob(_autoSaveUnSavedProjects);

    _saveVersions = AppManager::createKnob<KnobInt>( this, tr("Save versions") );
    _saveVersions->setName("saveVersions");
    _saveVersions->disableSlider();
    _saveVersions->setMinimum(0);
    _saveVersions->setMaximum(32);
    _saveVersions->setHintToolTip( tr("Number of versions created (for backup) when saving newer versions of a file.\n"
                                      "This option keeps saved versions of your file in the same directory, adding "
                                      ".~1~, .~2~, etc., with the number increasing to the number of versions you specify.\n"
                                      "Older files will be named with a higher number. E.g. with the default setting of 2, "
                                      "you will have three versions of your file: *.ntp (last saved), *.ntp.~1~ (second "
                                      "last saved), *.ntp.~2~ (third last saved).") );
    _generalTab->addKnob(_saveVersions);

    _saveAsBinary = AppManager::createKnob<KnobBool>( this, tr("Save projects as binary by default") );
    _saveAsBinary->setName("saveAsBinary");
    _saveAsBinary->setHintToolTip( tr("The format of new projects, when they are saved for the first time. "
                                      "Binary projects are faster to save and to parse, and smaller, but can only be opened by %1 2.6 and later. "
                                      "Text (XML) projects are human-readable and diffable. %1 2.5 and earlier cannot open the projects saved by %1 2.6, in either format.\n"
                                      "A project keeps its format: a project opened from a text file is saved as text, and a binary project as binary. "
                                      "\"Save As...\" can change the format of a project.\n"
                                      "Auto-saves are always binary, but a project restored from an auto-save is saved in its original format.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _generalTab->addKnob(_saveAsBinary);

    _hostName = AppManager::createKnob<KnobChoice>( this, tr("Appear to plug-ins as") );
    _hostName->setName("pluginHostName");
    _hostName->setHintToolTip( tr("%1 will appear with the name of the selected application to the OpenFX plug-ins. "
                                  "Changing it to the name of another application can help loading plugins which "
                                  "restrict their usage to specific OpenFX host(s). "
                                  "If a Host is not listed here, use the \"Custom\" entry to enter a custom host name. Changing this requires "
                                  "a restart of the application and requires clearing "
                                  "the OpenFX plugins cache from the Cache menu.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _knownHostNames.clear();
    std::vector<ChoiceOption> visibleHostEntries;
    assert(visibleHostEntries.size() == (int)eKnownHostNameNatron);
    visibleHostEntries.push_back(ChoiceOption(NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB "." NATRON_APPLICATION_NAME, NATRON_APPLICATION_NAME, ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameNuke);
    visibleHostEntries.push_back(ChoiceOption("uk.co.thefoundry.nuke", "Nuke", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameFusion);
    visibleHostEntries.push_back(ChoiceOption("com.eyeonline.Fusion", "Fusion", "")); // or com.blackmagicdesign.Fusion
    assert(visibleHostEntries.size() == (int)eKnownHostNameCatalyst);
    visibleHostEntries.push_back(ChoiceOption("com.sony.Catalyst.Edit", "Sony Catalyst Edit", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameVegas);
    visibleHostEntries.push_back(ChoiceOption(kOfxVegasProHostName, "VEGAS Pro", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameToxik);
    visibleHostEntries.push_back(ChoiceOption("Autodesk Toxik", "Toxik", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameScratch);
    visibleHostEntries.push_back(ChoiceOption("Assimilator", "Scratch", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameDustBuster);
    visibleHostEntries.push_back(ChoiceOption("Dustbuster", "DustBuster", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameResolve);
    visibleHostEntries.push_back(ChoiceOption("DaVinciResolve", "Da Vinci Resolve", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameResolveLite);
    visibleHostEntries.push_back(ChoiceOption("DaVinciResolveLite", "Da Vinci Resolve Lite", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameMistika);
    visibleHostEntries.push_back(ChoiceOption("Mistika", "SGO Mistika", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNamePablo);
    visibleHostEntries.push_back(ChoiceOption("com.quantel.genq", "Quantel Pablo Rio", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameMotionStudio);
    visibleHostEntries.push_back(ChoiceOption("com.idtvision.MotionStudio", "IDT Motion Studio", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameShake);
    visibleHostEntries.push_back(ChoiceOption("com.apple.shake", "Shake", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameBaselight);
    visibleHostEntries.push_back(ChoiceOption("Baselight", "Baselight", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameFrameCycler);
    visibleHostEntries.push_back(ChoiceOption("IRIDAS Framecycler", "FrameCycler", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameNucoda);
    visibleHostEntries.push_back(ChoiceOption("Nucoda", "Nucoda Film Master", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameAvidDS);
    visibleHostEntries.push_back(ChoiceOption("DS OFX HOST", "Avid DS", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameDX);
    visibleHostEntries.push_back(ChoiceOption("com.chinadigitalvideo.dx", "China Digital Video DX", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameTitlerPro);
    visibleHostEntries.push_back(ChoiceOption("com.newblue.titlerpro", "NewBlueFX Titler Pro", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameNewBlueOFXBridge);
    visibleHostEntries.push_back(ChoiceOption("com.newblue.ofxbridge", "NewBlueFX OFX Bridge", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameRamen);
    visibleHostEntries.push_back(ChoiceOption("Ramen", "Ramen", ""));
    assert(visibleHostEntries.size() == (int)eKnownHostNameTuttleOfx);
    visibleHostEntries.push_back(ChoiceOption("TuttleOfx", "TuttleOFX", ""));

    _knownHostNames = visibleHostEntries;

    visibleHostEntries.push_back(ChoiceOption(NATRON_CUSTOM_HOST_NAME_ENTRY, "Custom host name", ""));

    _hostName->populateChoices(visibleHostEntries);
    _hostName->setAddNewLine(false);
    _generalTab->addKnob(_hostName);

    _customHostName = AppManager::createKnob<KnobString>( this, tr("Custom Host name") );
    _customHostName->setName("customHostName");
    _customHostName->setHintToolTip( tr("This is the name of the OpenFX host (application) as it appears to the OpenFX plugins. "
                                        "Changing it to the name of another application can help loading some plugins which "
                                        "restrict their usage to specific OpenFX hosts. You should leave "
                                        "this to its default value, unless a specific plugin refuses to load or run. "
                                        "Changing this takes effect upon the next application launch, and requires clearing "
                                        "the OpenFX plugins cache from the Cache menu. "
                                        "The default host name is: \n%1").arg( QString::fromUtf8(NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB "." NATRON_APPLICATION_NAME) ) );
    _customHostName->setSecretByDefault(true);
    _generalTab->addKnob(_customHostName);
} // Settings::initializeKnobsGeneral

void
Settings::initializeKnobsThreading()
{
    _threadingPage = AppManager::createKnob<KnobPage>( this, tr("Threading") );

    _numberOfThreads = AppManager::createKnob<KnobInt>( this, tr("Number of render threads (0=\"guess\")") );
    _numberOfThreads->setName("noRenderThreads");

    _numberOfThreads->setHintToolTip( numberOfThreadsDocHint() + QLatin1Char(' ') +
                                      tr("The ideal threads count for this hardware is %1.").arg( QThread::idealThreadCount() ) );
    _numberOfThreads->disableSlider();
    _numberOfThreads->setMinimum(-1);
    _numberOfThreads->setDisplayMinimum(-1);
    _threadingPage->addKnob(_numberOfThreads);

    _numberOfParallelRenders = AppManager::createKnob<KnobInt>( this, tr("Number of parallel renders (0=\"guess\")") );
    _numberOfParallelRenders->setHintToolTip( tr("Controls the number of parallel frame that will be rendered at the same time by the renderer. "
                                                 "A value of 0 indicate that %1 should automatically determine "
                                                 "the best number of parallel renders to launch given your CPU activity. "
                                                 "Setting a value different than 0 should be done only if you know what you're doing and can lead "
                                                 "in some situations to worse performances. Overall to get the best performances you should have your "
                                                 "CPU at 100% activity without idle times.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _numberOfParallelRenders->setName("nParallelRenders");
    _numberOfParallelRenders->setMinimum(0);
    _numberOfParallelRenders->disableSlider();
    _threadingPage->addKnob(_numberOfParallelRenders);

    _useThreadPool = AppManager::createKnob<KnobBool>( this, tr("Effects use the thread-pool") );
    _useThreadPool->setName("useThreadPool");
    _useThreadPool->setHintToolTip( tr("When checked, all effects will use a global thread-pool to do their processing instead of launching "
                                       "their own threads. "
                                       "This suppresses the overhead created by the operating system creating new threads on demand for "
                                       "each rendering of a special effect. As a result of this, the rendering might be faster on systems "
                                       "with a lot of cores (>= 8). \n"
                                       "WARNING: This is known not to work when using The Foundry's Furnace plug-ins (and potentially "
                                       "some other plug-ins that the dev team hasn't not tested against it). When using these plug-ins, "
                                       "make sure to uncheck this option first otherwise it will crash %1.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _threadingPage->addKnob(_useThreadPool);

    _nThreadsPerEffect = AppManager::createKnob<KnobInt>( this, tr("Max threads usable per effect (0=\"guess\")") );
    _nThreadsPerEffect->setName("nThreadsPerEffect");
    _nThreadsPerEffect->setHintToolTip( tr("Controls how many threads a specific effect can use at most to do its processing. "
                                           "A high value will allow 1 effect to spawn lots of thread and might not be efficient because "
                                           "the time spent to launch all the threads might exceed the time spent actually processing. "
                                           "By default (0) the renderer applies an heuristic to determine what's the best number of threads "
                                           "for an effect.") );

    _nThreadsPerEffect->setMinimum(0);
    _nThreadsPerEffect->disableSlider();
    _threadingPage->addKnob(_nThreadsPerEffect);

    _renderInSeparateProcess = AppManager::createKnob<KnobBool>( this, tr("Render in a separate process") );
    _renderInSeparateProcess->setName("renderNewProcess");
    _renderInSeparateProcess->setHintToolTip( tr("If true, %1 will render frames to disk in "
                                                 "a separate process so that if the main application crashes, the render goes on.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _threadingPage->addKnob(_renderInSeparateProcess);

    _queueRenders = AppManager::createKnob<KnobBool>( this, tr("Append new renders to queue") );
    _queueRenders->setHintToolTip( tr("When checked, renders will be queued in the Progress Panel and will start only when all "
                                      "other prior tasks are done.") );
    _queueRenders->setName("queueRenders");
    _threadingPage->addKnob(_queueRenders);
} // Settings::initializeKnobsThreading

void
Settings::initializeKnobsRendering()
{
    _renderingPage = AppManager::createKnob<KnobPage>( this, tr("Rendering") );

    _convertNaNValues = AppManager::createKnob<KnobBool>( this, tr("Convert NaN values") );
    _convertNaNValues->setName("convertNaNs");
    _convertNaNValues->setHintToolTip( tr("When activated, any pixel that is a Not-a-Number will be converted to 1 to avoid potential crashes from "
                                          "downstream nodes. These values can be produced by faulty plug-ins when they use wrong arithmetic such as "
                                          "division by zero. Between nodes that render with OpenGL, the conversion is done when the "
                                          "image is copied to RAM, after the last of them. Disabling this option will keep the NaN(s) in the buffers: this may lead to an "
                                          "undefined behavior.") );
    _renderingPage->addKnob(_convertNaNValues);

    _pluginUseImageCopyForSource = AppManager::createKnob<KnobBool>( this, tr("Copy input image before rendering any plug-in") );
    _pluginUseImageCopyForSource->setName("copyInputImage");
    _pluginUseImageCopyForSource->setHintToolTip( tr("If checked, when before rendering any node, %1 will copy "
                                                     "the input image to a local temporary image. This is to work-around some plug-ins "
                                                     "that write to the source image, thus modifying the output of the node upstream in "
                                                     "the cache. This is a known bug of an old version of RevisionFX REMap for instance. "
                                                     "By default, this parameter should be leaved unchecked, as this will require an extra "
                                                     "image allocation and copy before rendering any plug-in.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _renderingPage->addKnob(_pluginUseImageCopyForSource);

    _activateRGBSupport = AppManager::createKnob<KnobBool>( this, tr("RGB components support") );
    _activateRGBSupport->setHintToolTip( tr("When checked %1 is able to process images with only RGB components "
                                            "(support for images with RGBA and Alpha components is always enabled). "
                                            "Un-checking this option may prevent plugins that do not well support RGB components from crashing %1. "
                                            "Changing this option requires a restart of the application.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _activateRGBSupport->setName("rgbSupport");
    _renderingPage->addKnob(_activateRGBSupport);


    _activateTransformConcatenationSupport = AppManager::createKnob<KnobBool>( this, tr("Transforms concatenation support") );
    _activateTransformConcatenationSupport->setHintToolTip( tr("When checked %1 is able to concatenate transform effects "
                                                               "when they are chained in the compositing tree. This yields better results and faster "
                                                               "render times because the image is only filtered once instead of as many times as there are "
                                                               "transformations.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _activateTransformConcatenationSupport->setName("transformCatSupport");
    _renderingPage->addKnob(_activateTransformConcatenationSupport);

    // kOfxImageEffectPropBehaviourWhenUnlicensed (OFX after 1.5.1): the order of the choices is that of the values
    // that isUnlicensedRenderContinued() reads
    _unlicensedPlugins = AppManager::createKnob<KnobChoice>( this, tr("Unlicensed plug-ins") );
    _unlicensedPlugins->setName("unlicensedPlugins");
    _unlicensedPlugins->setHintToolTip( tr("What %1 asks an OpenFX plug-in that is not licensed (a demo, or a commercial "
                                           "plug-in without its licence) to do when it renders. Plug-ins that don't "
                                           "read this choice (OpenFX 1.4 and 1.5.1 plug-ins) render as before, "
                                           "usually a watermark, and %1 neither warns nor fails. Frames rendered "
                                           "before a change stay in the caches: use Cache > Clear All Caches after "
                                           "changing it.")
                                        .arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _unlicensedPlugins->appendChoice( ChoiceOption("continue",
                                                   tr("Render and warn").toStdString(),
                                                   tr("The plug-in renders, typically a watermarked or placeholder image, "
                                                      "and the render goes on. A render to disk that used such a "
                                                      "plug-in warns at its end that its frames may be degraded or "
                                                      "watermarked.").toStdString() ) );
    _unlicensedPlugins->appendChoice( ChoiceOption("fail",
                                                   tr("Fail the render").toStdString(),
                                                   tr("The plug-in may render nothing, and the render fails, saying "
                                                      "that the plug-in is not licensed.").toStdString() ) );
    _renderingPage->addKnob(_unlicensedPlugins);
}

namespace {
/// the names of the Preferences of each GPU API (OpenGL's are those of Natron 2.5 and RB-2.6, kept)
struct GPUApiKnobNames
{
    const char* active;
    const char* activeLabel;
    const char* devices;
    const char* device;
};

const GPUApiKnobNames&
gpuApiKnobNames(GPUApi api)
{
    static const GPUApiKnobNames names[kGPUApiCount] = {
        { "activeMetalDevice", QT_TRANSLATE_NOOP("Settings", "Active Metal devices"), "metalDevices", "metalDevice" },
        { "activeCUDADevice", QT_TRANSLATE_NOOP("Settings", "Active CUDA devices"), "cudaDevices", "cudaDevice" },
        { "activeOpenCLDevice", QT_TRANSLATE_NOOP("Settings", "Active OpenCL devices"), "openCLDevices", "openCLDevice" },
        { "activeOpenGLRenderer", QT_TRANSLATE_NOOP("Settings", "Active OpenGL renderer"), "openGLDevices", "openGLDevice" },
    };

    return names[static_cast<int>(api)];
}
} // anon namespace

void
Settings::populateOpenGLRenderers(const std::vector<OpenGLRendererInfo>& renderers)
{
    if ( renderers.empty() ) {
        // no OpenGL rendering: the GPU settings are hidden, and the pool is never asked for a context
        _nOpenGLContexts->setSecret(true);
        gpuKnobs(GPUApi::OpenGL).available = false;
        updateGPUSettingsVisibility();

        return;
    }

    _nOpenGLContexts->setSecret(false);

    // Natron 2.5's single choice, kept only to read its saved value (restoreGPUDevices())
    std::vector<ChoiceOption> entries;
    for (const OpenGLRendererInfo& r : renderers) {
        entries.push_back( ChoiceOption( r.label() ) );
    }
    _availableOpenGLRenderers->populateChoices(entries);
    // never saved: a Natron 2.5 install sharing these settings keeps its choice
    _sessionOnlyKnobs.insert( _availableOpenGLRenderers.get() );

    populateGPUDevices(GPUApi::OpenGL);
}

void
Settings::updateGPUSettingsVisibility()
{
    const bool available = std::any_of(_gpuApiKnobs.begin(), _gpuApiKnobs.end(), [](const GPUApiKnobs& knobs) { return knobs.available.load(); });
    // (the GPU API order is the same on every computer: shown)
    _gpuRendering->setSecret(!available);
}

void
Settings::populateGPUDevices(GPUApi api)
{
    GPUApiKnobs& knobs = gpuKnobs(api);
    GPUApiBackend* backend = appPTR->getGPUBackend(api);
    const std::vector<GPUDeviceInfo> devices = backend ? backend->devices() : std::vector<GPUDeviceInfo>();
    const bool available = backend && backend->hasUsableDevice();

    // no device that can render: the API's settings are hidden, and it never renders
    knobs.available = available;
    updateGPUSettingsVisibility();
    knobs.active->setSecret(!backend);
    if ( (api == GPUApi::Metal) && _preferMetalTextures ) {
        _preferMetalTextures->setSecret(!available);
    }

    // one checkbox per device: several may render at once (each frame on one of them). A probe again (the tests)
    // keeps the checkboxes it can and adds the others.
    const GPUApiKnobNames& names = gpuApiKnobNames(api);
    for (std::size_t i = 0; i < devices.size(); ++i) {
        const GPUDeviceInfo& d = devices[i];
        KnobBoolPtr k;
        if ( i < knobs.deviceKnobs.size() ) {
            k = knobs.deviceKnobs[i];
        } else {
            k = AppManager::createKnob<KnobBool>( this, QString::fromUtf8( d.label.c_str() ) );
            k->setName( std::string(names.device) + std::to_string(i) );
            k->setAnimationEnabled(false);
            // after the stored keys of the API (and its earlier checkboxes) in the page
            const std::vector<KnobIPtr> children = _gpuPage->getChildren();
            int index = (int)children.size();
            for (int c = 0; c < (int)children.size(); ++c) {
                if (children[c] == knobs.devices) {
                    index = c + 1 + (int)i;
                    break;
                }
            }
            _gpuPage->insertKnob(index, k);
            _sessionOnlyKnobs.insert( k.get() ); // the stored keys are saved instead
            knobs.deviceKnobs.push_back(k);
        }
        k->setLabel( QString::fromUtf8( d.label.c_str() ) );
        const bool usable = backend->usable( (int)i );
        QString hint = tr("Render with %1 on this device (%2). With several devices, each frame renders on one of them.")
                       .arg( QString::fromUtf8( gpuApiName(api) ) ).arg( QString::fromUtf8( d.key.c_str() ) );
        if (!usable) {
            hint += QLatin1Char(' ') + tr("This device is not a GPU: set %1=1 in the environment to render with it.")
                    .arg( QString::fromUtf8( backend->softwareAllowedVariable() ) );
        }
        k->setHintToolTip(hint);
        // a device that can't render is shown, greyed; a single device has no checkbox. By default, so that Restore
        // Defaults keeps these states.
        k->setDefaultAllDimensionsEnabled(usable);
        k->setSecretByDefault(devices.size() == 1);
    }
    for (std::size_t i = devices.size(); i < knobs.deviceKnobs.size(); ++i) {
        knobs.deviceKnobs[i]->setSecretByDefault(true);
    }
}

bool
Settings::isGPUDeviceKnob(const KnobI* k,
                          GPUApi* api) const
{
    for (GPUApi a : gpuApis()) {
        const GPUApiKnobs& knobs = gpuKnobs(a);
        for (const KnobBoolPtr& d : knobs.deviceKnobs) {
            if (d.get() == k) {
                *api = a;

                return true;
            }
        }
    }

    return false;
}

void
Settings::applyGPUDevices(GPUApi api,
                          const std::vector<int>& enabled)
{
    GPUApiKnobs& knobs = gpuKnobs(api);
    knobs.updating = true;
    for (std::size_t i = 0; i < knobs.deviceKnobs.size(); ++i) {
        knobs.deviceKnobs[i]->setValue( std::find(enabled.begin(), enabled.end(), (int)i) != enabled.end() );
    }
    knobs.updating = false;
    GPUApiBackend* backend = appPTR->getGPUBackend(api);
    if (!backend) {
        return;
    }
    backend->setEnabledDevices(enabled);

    // the active devices, in the GPU page
    const std::vector<GPUDeviceInfo> devices = backend->devices();
    std::string text;
    for (int d : enabled) {
        if ( (d >= 0) && ( d < (int)devices.size() ) ) {
            text += devices[d].details.empty() ? ( "<p>" + devices[d].label + "</p>" ) : devices[d].details;
        }
    }
    if ( !text.empty() ) {
        knobs.active->setValue(text);
    }
}

void
Settings::restoreGPUDevices(GPUApi api)
{
    GPUApiBackend* backend = appPTR->getGPUBackend(api);
    GPUApiKnobs& knobs = gpuKnobs(api);
    if ( !backend || !backend->hasUsableDevice() ) {
        return;
    }
    std::vector<std::string> stored;
    {
        const QStringList lines = QString::fromUtf8( knobs.devices->getValue().c_str() ).split( QLatin1Char('\n'), Qt::SkipEmptyParts );
        for (const QString& l : lines) {
            stored.push_back( l.toStdString() );
        }
    }
    if ( (api == GPUApi::OpenGL) && stored.empty() && (_availableOpenGLRenderers->getValue() > 0) ) {
        // Natron 2.5's choice of renderer (its label)
        stored.push_back( _availableOpenGLRenderers->getActiveEntry().id );
    }
    const std::vector<GPUDeviceInfo> devices = backend->devices();
    std::vector<std::string> missing;
    const std::vector<int> enabled = GPUDevices::enabled(devices, stored,
                                                         [backend](const GPUDeviceInfo& d, const std::string& key) { return backend->matchesByFallback(d, key); },
                                                         &missing,
                                                         [backend](const GPUDeviceInfo& d) { return backend->canRender(d); });
    // GPUDevices::enabled() gives the default device only when none of the stored ones is left
    const bool defaultDevice = !missing.empty() && ( missing.size() == stored.size() );
    for (const std::string& m : missing) {
        const QString message = ( defaultDevice ?
                                  tr("The %1 device \"%2\" chosen in the Preferences is not available: rendering on the default device.") :
                                  tr("The %1 device \"%2\" chosen in the Preferences is not available: rendering on the other devices chosen.") )
                                .arg( QString::fromUtf8( gpuApiName(api) ) ).arg( QString::fromUtf8( m.c_str() ) );
        appPTR->writeToErrorLog_mt_safe( QString::fromUtf8( gpuApiName(api) ), QDateTime::currentDateTime(), message, false, LogEntry::LogEntryColor(), true /*printed*/ );
        std::cerr << message.toStdString() << std::endl;
    }
    applyGPUDevices(api, enabled);
}

void
Settings::restoreOpenGLDevices()
{
    restoreGPUDevices(GPUApi::OpenGL);
}

bool
Settings::isGPUApiAvailable(GPUApi api) const
{
    return gpuKnobs(api).available;
}

bool
Settings::isGPURenderingEnabled(GPUApi api) const
{
    if ( !isGPUApiAvailable(api) ) {
        return false;
    }
    const EnableOpenGLEnum value = (EnableOpenGLEnum)_gpuRendering->getValue();

    return value == eEnableOpenGLEnabled || (value == eEnableOpenGLDisabledIfBackground && !appPTR->isBackground());
}

bool
Settings::isAnyGPURenderingEnabled() const
{
    for (GPUApi api : gpuApis()) {
        if ( isGPURenderingEnabled(api) ) {
            return true;
        }
    }

    return false;
}

std::string
Settings::getGPUApiOrder() const
{
    return _gpuApiOrder->getValue();
}

std::string
Settings::getPluginGPUApiOrder(const std::string& pluginID) const
{
    return GPUApiList::ofPlugin(_pluginGPUApiOrder->getValue(), pluginID);
}

void
Settings::setPluginGPUApiOrder(const std::string& pluginID,
                               const std::string& list)
{
    _pluginGPUApiOrder->setValue( GPUApiList::withPlugin(_pluginGPUApiOrder->getValue(), pluginID, list) );
}

bool
Settings::isOpenGLRenderingEnabled() const
{
    return isGPURenderingEnabled(GPUApi::OpenGL);
}

bool
Settings::isMetalTexturesPreferred() const
{
    return _preferMetalTextures && _preferMetalTextures->getValue();
}

bool
Settings::isGPURenderChainingEnabled() const
{
    return _chainGPURenders->getValue();
}

int
Settings::getMaxOpenGLContexts() const
{
    return _nOpenGLContexts->getValue();
}

void
Settings::refreshTexturesModeVisibility()
{
    if ( _texturesMode && appPTR->isOpenGLLoaded() && !appPTR->isTextureFloatSupported() ) {
        _texturesMode->setSecret(true);
    }
}

void
Settings::initializeKnobsGPUApi(GPUApi api)
{
    GPUApiKnobs& knobs = gpuKnobs(api);
    const GPUApiKnobNames& names = gpuApiKnobNames(api);
    const QString apiName = QString::fromUtf8( gpuApiName(api) );

    knobs.active = AppManager::createKnob<KnobString>( this, tr(names.activeLabel) );
    knobs.active->setName(names.active);
    knobs.active->setHintToolTip( tr("The %1 devices that render.").arg(apiName) );
    knobs.active->setAsLabel();
    knobs.active->setSecret(true); // until populateGPUDevices()
    _gpuPage->addKnob(knobs.active);

    if (api == GPUApi::OpenGL) {
        _availableOpenGLRenderers = AppManager::createKnob<KnobChoice>( this, tr("OpenGL renderer") );
        _availableOpenGLRenderers->setName("chooseOpenGLRenderer");
        _availableOpenGLRenderers->setHintToolTip( tr("The renderer used to perform OpenGL rendering. Changing the OpenGL renderer requires a restart of the application.") );
        // Natron 2.5's choice, never shown (populateOpenGLRenderers()): by default, so that the pages of the
        // documentation leave it out and Restore Defaults keeps it hidden
        _availableOpenGLRenderers->setSecretByDefault(true);
        _gpuPage->addKnob(_availableOpenGLRenderers);

        _nOpenGLContexts = AppManager::createKnob<KnobInt>( this, tr("No. of OpenGL Contexts") );
        _nOpenGLContexts->setName("maxOpenGLContexts");
        _nOpenGLContexts->setMinimum(1);
        _nOpenGLContexts->setDisplayMinimum(1);
        _nOpenGLContexts->setDisplayMaximum(8);
        _nOpenGLContexts->setMaximum(8);
        _nOpenGLContexts->setHintToolTip( tr("The number of OpenGL contexts created to perform OpenGL rendering. Each OpenGL context can be attached to a CPU thread, allowing for more frames to be rendered simultaneously. Increasing this value may increase performances for graphs with mixed CPU/GPU nodes but can drastically reduce performances if too many OpenGL contexts are active at once.") );
        _gpuPage->addKnob(_nOpenGLContexts);

        // Hidden: to find out whether a problem comes from the chains, and to compare with them
        _chainGPURenders = AppManager::createKnob<KnobBool>( this, tr("Keep images on the GPU between nodes") );
        _chainGPURenders->setName("chainGPURenders");
        _chainGPURenders->setHintToolTip( tr("When two connected nodes render with OpenGL, the image stays on the GPU between them, rather than "
                                             "being copied to RAM and back.") );
        _chainGPURenders->setAnimationEnabled(false);
        _chainGPURenders->setSecretByDefault(true);
        _gpuPage->addKnob(_chainGPURenders);
    }

    if (api == GPUApi::Metal) {
        _preferMetalTextures = AppManager::createKnob<KnobBool>( this, tr("Prefer Metal textures") );
        _preferMetalTextures->setName("preferMetalTextures");
        _preferMetalTextures->setHintToolTip( tr("When a plug-in can take its images both as Metal buffers and as Metal textures, "
                                                 "give it textures. Off by default: buffers avoid a copy and a wait per input on Apple "
                                                 "Silicon. A plug-in that only takes textures always gets them; an image larger than "
                                                 "16384 pixels is never a texture.") );
        _preferMetalTextures->setAnimationEnabled(false);
        _preferMetalTextures->setSecret(true); // until populateGPUDevices()
        _gpuPage->addKnob(_preferMetalTextures);
    }

    knobs.devices = AppManager::createKnob<KnobString>( this, tr("%1 devices").arg(apiName) );
    knobs.devices->setName(names.devices);
    knobs.devices->setHintToolTip( tr("The %1 devices that render, one per line (their identity). "
                                      "Empty: the default device. Set by the device checkboxes below.").arg(apiName) );
    // never shown (the checkboxes are): by default, so that the pages of the documentation leave it out
    knobs.devices->setSecretByDefault(true);
    _gpuPage->addKnob(knobs.devices);
    // the device checkboxes follow (populateGPUDevices())
}

void
Settings::initializeKnobsGPUApiOrder()
{
    _gpuRendering = AppManager::createKnob<KnobChoice>( this, tr("GPU Rendering") );
    _gpuRendering->setName("enableGPURendering");
    {
        // in the order of EnableOpenGLEnum
        std::vector<ChoiceOption> entries;
        entries.push_back( ChoiceOption( "enabled", tr("Enabled").toStdString(),
                                         tr("If a plug-in supports a GPU API that the GPU API Order allows, prefer rendering with it if possible.").toStdString() ) );
        entries.push_back( ChoiceOption( "disabled", tr("Disabled").toStdString(),
                                         tr("Disable GPU rendering for all plug-ins.").toStdString() ) );
        entries.push_back( ChoiceOption( "foreground", tr("Disabled If Background").toStdString(),
                                         tr("Disable GPU rendering when rendering with NatronRenderer but not in GUI mode.").toStdString() ) );
        _gpuRendering->populateChoices(entries);
    }
    _gpuRendering->setHintToolTip( tr("Select whether to render with the GPU or not. If disabled, no GPU API is used, even if a project or a node enables GPU rendering.") );
    _gpuPage->addKnob(_gpuRendering);

    _gpuApiOrder = AppManager::createKnob<KnobString>( this, tr("GPU API Order") );
    _gpuApiOrder->setName(kGPUApiOrderKnobName);
    _gpuApiOrder->setAsGPUApiOrder(GPUApiList::error);
    _gpuApiOrder->setHintToolTip( tr("The GPU APIs, in the order in which they are tried: a node renders with the first one that its plug-in "
                                     "supports and that this computer has. Those below CPU are not used: to avoid a GPU API, for example one that "
                                     "has a problem with this graphics card, move it below CPU. The plug-ins that can't render on the CPU also use those "
                                     "below CPU, after the others. A plug-in (in the Plug-ins page) or a "
                                     "node (in its Node tab) can have its own order, which is then used instead of this one.\n"
                                     "In a script, a list such as \"OpenCL,OpenGL,CPU,CUDA,Metal\".") );
    _gpuPage->addKnob(_gpuApiOrder);

    // never shown, by default, so that the pages of the documentation leave them out
    _pluginGPUApiOrder = AppManager::createKnob<KnobString>( this, tr("GPU API order of the plug-ins") );
    _pluginGPUApiOrder->setName(kPluginGPUApiOrderKnobName);
    _pluginGPUApiOrder->setValueError(GPUApiList::pluginsError);
    _pluginGPUApiOrder->setHintToolTip( tr("The GPU API order of the plug-ins that have their own, one per line: <plug-in ID>=<list>. Set in the Plug-ins page.") );
    _pluginGPUApiOrder->setSecretByDefault(true);
    _gpuPage->addKnob(_pluginGPUApiOrder);
}

void
Settings::initializeKnobsGPU()
{
    _gpuPage = AppManager::createKnob<KnobPage>( this, tr("GPU Rendering") );
    initializeKnobsGPUApiOrder();
    // OpenGL first, as in Natron 2.5, then the others in their default order
    initializeKnobsGPUApi(GPUApi::OpenGL);
    for (GPUApi api : gpuApis()) {
        if (api != GPUApi::OpenGL) {
            initializeKnobsGPUApi(api);
        }
    }
}

void
Settings::initializeKnobsProjectSetup()
{
    _projectsPage = AppManager::createKnob<KnobPage>( this, tr("Project Setup") );

    _firstReadSetProjectFormat = AppManager::createKnob<KnobBool>( this, tr("First image read set project format") );
    _firstReadSetProjectFormat->setName("autoProjectFormat");
    _firstReadSetProjectFormat->setHintToolTip( tr("If checked, the project size is set to this of the first image or video read within the project.") );
    _projectsPage->addKnob(_firstReadSetProjectFormat);


    _autoPreviewEnabledForNewProjects = AppManager::createKnob<KnobBool>( this, tr("Auto-preview enabled by default for new projects") );
    _autoPreviewEnabledForNewProjects->setName("enableAutoPreviewNewProjects");
    _autoPreviewEnabledForNewProjects->setHintToolTip( tr("If checked, then when creating a new project, the Auto-preview option"
                                                          " is enabled.") );
    _projectsPage->addKnob(_autoPreviewEnabledForNewProjects);


    _fixPathsOnProjectPathChanged = AppManager::createKnob<KnobBool>( this, tr("Auto fix relative file-paths") );
    _fixPathsOnProjectPathChanged->setHintToolTip( tr("If checked, when a project-path changes (either the name or the value pointed to), %1 checks all file-path parameters in the project and tries to fix them.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _fixPathsOnProjectPathChanged->setName("autoFixRelativePaths");

    _projectsPage->addKnob(_fixPathsOnProjectPathChanged);

    _enableMappingFromDriveLettersToUNCShareNames = AppManager::createKnob<KnobBool>( this, tr("Use drive letters instead of server names (Windows only)") );
    _enableMappingFromDriveLettersToUNCShareNames->setHintToolTip( tr("This is only relevant for Windows: If checked, %1 will not convert a path starting with a drive letter from the file dialog to a network share name. You may use this if for example you want to share a same project with several users across facilities with different servers but where users have all the same drive attached to a server.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _enableMappingFromDriveLettersToUNCShareNames->setName("useDriveLetters");
#ifndef __NATRON_WIN32__
    // by default, so that Restore Defaults keeps it disabled
    _enableMappingFromDriveLettersToUNCShareNames->setDefaultAllDimensionsEnabled(false);
#endif
    _projectsPage->addKnob(_enableMappingFromDriveLettersToUNCShareNames);
}

void
Settings::initializeKnobsDocumentation()
{
    _documentationPage = AppManager::createKnob<KnobPage>( this, tr("Documentation") );

#ifdef NATRON_DOCUMENTATION_ONLINE
    _documentationSource = AppManager::createKnob<KnobChoice>( this, tr("Documentation Source") );
    _documentationSource->setName("documentationSource");
    _documentationSource->setHintToolTip( tr("Documentation source.") );
    _documentationSource->appendChoice(ChoiceOption("local",
                                                    tr("Local").toStdString(),
                                                    tr("Use the documentation distributed with the software.").toStdString()));
    _documentationSource->appendChoice(ChoiceOption("online",
                                                    tr("Online").toStdString(),
                                                    tr("Use the online version of the documentation (requires an internet connection).").toStdString()));
    _documentationSource->appendChoice(ChoiceOption("none",
                                                    tr("None").toStdString(),
                                                    tr("Disable documentation").toStdString()));
    _documentationPage->addKnob(_documentationSource);
#endif

    /// used to store temp port for local webserver
    _wwwServerPort = AppManager::createKnob<KnobInt>( this, tr("Documentation local port (0=auto)") );
    _wwwServerPort->setName("webserverPort");
    _wwwServerPort->setHintToolTip( tr("The port onto which the documentation server will listen to. A value of 0 indicate that the documentation should automatically find a port by itself.") );
    _documentationPage->addKnob(_wwwServerPort);
}

void
Settings::initializeKnobsUserInterface()
{
    _uiPage = AppManager::createKnob<KnobPage>( this, tr("User Interface") );
    _uiPage->setName("userInterfacePage");

    _notifyOnFileChange = AppManager::createKnob<KnobBool>( this, tr("Warn when a file changes externally") );
    _notifyOnFileChange->setName("warnOnExternalChange");
    _notifyOnFileChange->setHintToolTip( tr("When checked, if a file read from a file parameter changes externally, a warning will be displayed "
                                            "on the viewer. Turning this off will suspend the notification system.") );
    _uiPage->addKnob(_notifyOnFileChange);

    _filedialogForWriters = AppManager::createKnob<KnobBool>( this, tr("Prompt with file dialog when creating Write node") );
    _filedialogForWriters->setName("writeUseDialog");
    _filedialogForWriters->setDefaultValue(true);
    _filedialogForWriters->setHintToolTip( tr("When checked, opens-up a file dialog when creating a Write node") );
    _uiPage->addKnob(_filedialogForWriters);


    _renderOnEditingFinished = AppManager::createKnob<KnobBool>( this, tr("Refresh viewer only when editing is finished") );
    _renderOnEditingFinished->setName("renderOnEditingFinished");
    _renderOnEditingFinished->setHintToolTip( tr("When checked, the viewer triggers a new render only when mouse is released when editing parameters, curves, "
                                                 "the timeline or the overlays of the viewer (handles, tracks), also those of the "
                                                 "nodes whose Interactive parameter is checked. A playback pauses during the drag of "
                                                 "an overlay. "
                                                 "Roto shapes are always rendered when the mouse is released, and the strokes of "
                                                 "RotoPaint while they are painted.") );
    _uiPage->addKnob(_renderOnEditingFinished);


    _linearPickers = AppManager::createKnob<KnobBool>( this, tr("Linear color pickers") );
    _linearPickers->setName("linearPickers");
    _linearPickers->setHintToolTip( tr("When activated, all colors picked from the color parameters are linearized "
                                       "before being fetched. Otherwise they are in the same colorspace "
                                       "as the viewer they were picked from.") );
    _uiPage->addKnob(_linearPickers);

    _maxPanelsOpened = AppManager::createKnob<KnobInt>( this, tr("Maximum number of open settings panels (0=\"unlimited\")") );
    _maxPanelsOpened->setName("maxPanels");
    _maxPanelsOpened->setHintToolTip( tr("This property holds the maximum number of settings panels that can be "
                                         "held by the properties dock at the same time. "
                                         "The special value of 0 indicates there can be an unlimited number of panels opened.") );
    _maxPanelsOpened->disableSlider();
    _maxPanelsOpened->setMinimum(0);
    _maxPanelsOpened->setMaximum(99);
    _uiPage->addKnob(_maxPanelsOpened);

    _useCursorPositionIncrements = AppManager::createKnob<KnobBool>( this, tr("Value increments based on cursor position") );
    _useCursorPositionIncrements->setName("cursorPositionAwareFields");
    _useCursorPositionIncrements->setHintToolTip( tr("When enabled, incrementing the value fields of parameters with the "
                                                     "mouse wheel or with arrow keys will increment the digits on the right "
                                                     "of the cursor. \n"
                                                     "When disabled, the value fields are incremented given what the plug-in "
                                                     "decided it should be. You can alter this increment by holding "
                                                     "Shift (x10) or Control (/10) while incrementing.") );
    _uiPage->addKnob(_useCursorPositionIncrements);

    _defaultLayoutFile = AppManager::createKnob<KnobFile>( this, tr("Default layout file") );
    _defaultLayoutFile->setName("defaultLayout");
    _defaultLayoutFile->setHintToolTip( tr("When set, %1 uses the given layout file "
                                           "as default layout for new projects. You can export/import a layout to/from a file "
                                           "from the Layout menu. If empty, the default application layout is used.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _uiPage->addKnob(_defaultLayoutFile);

    _loadProjectsWorkspace = AppManager::createKnob<KnobBool>( this, tr("Load workspace embedded within projects") );
    _loadProjectsWorkspace->setName("loadProjectWorkspace");
    _loadProjectsWorkspace->setHintToolTip( tr("When checked, when loading a project, the workspace (windows layout) will also be loaded, otherwise it "
                                               "will use your current layout.") );
    _uiPage->addKnob(_loadProjectsWorkspace);

    // on every OS, disabled outside Windows (as useDriveLetters), so that the documentation, wherever it is generated,
    // has it
    _enableConsoleWindow = AppManager::createKnob<KnobBool>( this, tr("Enable console window (Windows only)") );
    _enableConsoleWindow->setName("enableConsoleWindow");
    _enableConsoleWindow->setHintToolTip( tr("This is only relevant for Windows: when checked, %1 shows its console window.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
#ifndef Q_OS_WIN
    _enableConsoleWindow->setDefaultAllDimensionsEnabled(false); // by default: Restore Defaults keeps it disabled
#endif
    _uiPage->addKnob(_enableConsoleWindow);
} // Settings::initializeKnobsUserInterface

void
Settings::initializeKnobsColorManagement()
{
    _ocioTab = AppManager::createKnob<KnobPage>( this, tr("Color Management") );
    _ocioConfigKnob = AppManager::createKnob<KnobChoice>( this, tr("OpenColorIO configuration") );
    _ocioConfigKnob->setName("ocioConfig");

    std::vector<ChoiceOption> configs;
    int defaultIndex = 0;
    const QString defaultOcioConfigsDir = getDefaultOcioConfigsDir();
    if ( !defaultOcioConfigsDir.isEmpty() ) {
        QStringList entries = QDir(defaultOcioConfigsDir).entryList(QDir::AllDirs | QDir::NoDotAndDotDot);
        for (int j = 0; j < entries.size(); ++j) {
            if ( entries[j] == QString::fromUtf8(NATRON_DEFAULT_OCIO_CONFIG_NAME) ) {
                defaultIndex = j;
            }
            configs.push_back(ChoiceOption( entries[j].toStdString() ));
        }
    }
    const bool hasBundledConfigs = !configs.empty();
    // The configurations built into OpenColorIO (#1261): the plug-ins read them, Natron doesn't link OpenColorIO. Each
    // URI names the newest version of its configuration in the OpenColorIO that reads it.
    const QString builtinTip = tr("A configuration built into OpenColorIO, which the OpenColorIO plug-ins read: they "
                                  "need OpenColorIO %1 or later (every plug-in bundled with %2 has OpenColorIO 2.4 "
                                  "or later). This URI names the newest version of its configuration in the OpenColorIO of "
                                  "the plug-ins, so a project saved with it may open with another configuration after an "
                                  "upgrade of OpenColorIO: to keep one configuration, select \"%3\" and set the "
                                  "versioned name of a built-in configuration.");
    const struct
    {
        const char* uri;
        const char* minOcio;
    } builtinConfigs[] = {
        { "ocio://default", "2.2" },
        { "ocio://studio-config-latest", "2.3" },
        { "ocio://cg-config-latest", "2.3" },
    };
    for (const auto& builtin : builtinConfigs) {
        configs.push_back( ChoiceOption( builtin.uri, std::string(),
                                         builtinTip.arg( QString::fromUtf8(builtin.minOcio), QString::fromUtf8(NATRON_APPLICATION_NAME),
                                                         QString::fromUtf8(NATRON_CUSTOM_OCIO_CONFIG_NAME) ).toStdString() ) );
    }
    configs.push_back(ChoiceOption(NATRON_CUSTOM_OCIO_CONFIG_NAME)); // the last entry
    if (!hasBundledConfigs) {
        // without the bundled configurations, the default stays the custom file, as before the built-in entries
        defaultIndex = (int)configs.size() - 1;
    }
    _ocioConfigKnob->populateChoices(configs);
    _ocioConfigKnob->setDefaultValue(defaultIndex, 0);
    _ocioConfigKnob->setHintToolTip( tr("The OpenColorIO configuration of new projects. Each project saves its own "
                                        "configuration (the OpenColorIO Configuration of the LUT page of the Project "
                                        "Settings), which it uses when it is opened again, on this computer or another: "
                                        "changing this preference doesn't change the configuration of the existing projects. "
                                        "The nodes that use OpenColorIO get the configuration of the project through the "
                                        "\"OCIO\" environment variable: the Read and Write nodes and most OCIO nodes have "
                                        "their own \"OCIO Config File\" parameter, which defaults to it; OCIOFileTransform "
                                        "and OCIOCDLTransform always use it. If the OCIO environment variable is set when "
                                        "%2 starts, it overrides this preference and the configuration of the projects. "
                                        "The ocio:// entries are configurations built into OpenColorIO, which need "
                                        "OpenColorIO 2.2 or later in the plug-ins (2.3 for the -latest ones). "
                                        "When \"%1\" is selected, the \"Custom OpenColorIO configuration file\" parameter "
                                        "is used.")
                                     .arg( QString::fromUtf8(NATRON_CUSTOM_OCIO_CONFIG_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) ) );

    _ocioTab->addKnob(_ocioConfigKnob);

    _customOcioConfigFile = AppManager::createKnob<KnobFile>( this, tr("Custom OpenColorIO configuration file") );
    _customOcioConfigFile->setName("ocioCustomConfigFile");

    _customOcioConfigFile->setDefaultAllDimensionsEnabled(!hasBundledConfigs); // enabled when "Custom config" is the default

    _customOcioConfigFile->setHintToolTip( tr("The OpenColorIO configuration used when \"%1\" is selected: the path of a "
                                              "configuration file (config.ocio), or, if the OpenColorIO plug-ins use "
                                              "OpenColorIO 2.2 or later, the URI of a built-in configuration, by its "
                                              "versioned name, such as ocio://studio-config-v5.0.0_aces-v2.1_ocio-v2.6 "
                                              "(OpenColorIO 2.6): ocio://default and the -latest names give another "
                                              "configuration after an upgrade of OpenColorIO.").arg( QString::fromUtf8(NATRON_CUSTOM_OCIO_CONFIG_NAME) ) );
    _ocioTab->addKnob(_customOcioConfigFile);

    _warnOcioConfigKnobChanged = AppManager::createKnob<KnobBool>( this, tr("Warn on OpenColorIO config change") );
    _warnOcioConfigKnobChanged->setName("warnOCIOChanged");
    _warnOcioConfigKnobChanged->setHintToolTip( tr("Show a reminder, when the preferences are saved after a change of the "
                                                   "OpenColorIO configuration, that it is the configuration of new projects only.") );
    _ocioTab->addKnob(_warnOcioConfigKnobChanged);

    _ocioStartupCheck = AppManager::createKnob<KnobBool>( this, tr("Warn on startup if OpenColorIO config is not the default") );
    _ocioStartupCheck->setName("startupCheckOCIO");
    _ocioStartupCheck->setHintToolTip( tr("When the %1 user interface starts, check the OpenColorIO config selected above, "
                                          "and offer to switch to the default config (%2) if another config is selected.\n"
                                          "If the selected config is invalid, or if \"%3\" is selected but the custom OpenColorIO "
                                          "configuration file is not set or does not exist, the suggested answer is to switch to the "
                                          "default config (the custom file path is kept). If another bundled config is selected, the "
                                          "suggested answer is to keep it. A custom config whose file exists, and a configuration built "
                                          "into OpenColorIO (ocio://), are kept without asking. "
                                          "If the default config is not bundled, a warning is shown only when the selected config "
                                          "cannot be used.\n"
                                          "A config that the saved preferences select but that is not installed (such as blender, "
                                          "which is no longer bundled) is not replaced: a message says how to install it, also when "
                                          "this setting is unchecked (its \"Do Not Show This Again\" keeps the configuration used "
                                          "instead).\n"
                                          "Checking \"Do Not Show This Again\" in the question unchecks this setting.")
                                       .arg( QString::fromUtf8(NATRON_APPLICATION_NAME),
                                             QString::fromUtf8(NATRON_DEFAULT_OCIO_CONFIG_NAME),
                                             QString::fromUtf8(NATRON_CUSTOM_OCIO_CONFIG_NAME) ) );
    _ocioTab->addKnob(_ocioStartupCheck);
} // Settings::initializeKnobsColorManagement

void
Settings::initializeKnobsAppearance()
{
    //////////////APPEARANCE TAB/////////////////
    _appearanceTab = AppManager::createKnob<KnobPage>( this, tr("Appearance") );

    _defaultAppearanceVersion = AppManager::createKnob<KnobInt>( this, tr("Appearance version") );
    _defaultAppearanceVersion->setName("appearanceVersion");
    _defaultAppearanceVersion->setSecretByDefault(true);
    _appearanceTab->addKnob(_defaultAppearanceVersion);

    _appearanceTheme = AppManager::createKnob<KnobChoice>( this, tr("Theme") );
    _appearanceTheme->setName("appearanceTheme");
    {
        std::vector<ChoiceOption> themes;
        themes.push_back( ChoiceOption( "dark", tr("Dark").toStdString(), tr("Light text on dark backgrounds: the colours shipped with %1, the default.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ).toStdString() ) );
        themes.push_back( ChoiceOption( "light", tr("Light").toStdString(), tr("Dark text on light backgrounds: colours shipped with %1.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ).toStdString() ) );
        themes.push_back( ChoiceOption( "system", tr("System").toStdString(), tr("Dark or Light, as the operating system is in dark or light mode; Dark when the system doesn't say.").toStdString() ) );
        themes.push_back( ChoiceOption( "custom", tr("Custom").toStdString(), tr("The colours set in the Appearance pages.").toStdString() ) );
        _appearanceTheme->populateChoices(themes);
    }
    _appearanceTheme->setHintToolTip( tr("The colours of the interface. Dark and Light use colours shipped with %1, and "
                                         "System uses Dark or Light as the operating system is in dark or light mode, also when "
                                         "it changes while %1 runs. Custom uses the colours set in the Appearance pages (Main "
                                         "Window, Curve Editor, Dope Sheet, Node Graph, Script Editor), which can be changed only "
                                         "with Custom: with the other themes they keep their values, unused. Custom starts from "
                                         "those colours, the default ones until they are changed, or from those of Dark or Light "
                                         "with Start from Dark or Start from Light (Discard gives the earlier colours back until "
                                         "the preferences are saved). A script that sets one of them "
                                         "while another theme is selected selects Custom. The icons drawn for dark backgrounds get "
                                         "darker colours in a light theme: those of the toolbar at once, the others in the "
                                         "windows opened afterwards and at the next launch.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _appearanceTheme->setAddNewLine(false);
    _appearanceTab->addKnob(_appearanceTheme);

    // a custom theme made from one of the shipped themes: the buttons hold no value of their own
    _appearanceStartFromDark = AppManager::createKnob<KnobButton>( this, tr("Start from Dark") );
    _appearanceStartFromDark->setName("appearanceStartFromDark");
    _appearanceStartFromDark->setHintToolTip( tr("Copies the colours of the Dark theme to the colours of the Appearance "
                                                 "pages, then selects the Custom theme, to change them from there. With "
                                                 "Custom already selected, this replaces the current custom colours. "
                                                 "Discard gives the earlier colours and theme back until the preferences "
                                                 "are saved.") );
    _appearanceStartFromDark->setAddNewLine(false);
    _appearanceTab->addKnob(_appearanceStartFromDark);

    _appearanceStartFromLight = AppManager::createKnob<KnobButton>( this, tr("Start from Light") );
    _appearanceStartFromLight->setName("appearanceStartFromLight");
    _appearanceStartFromLight->setHintToolTip( tr("Copies the colours of the Light theme to the colours of the Appearance "
                                                  "pages, then selects the Custom theme, to change them from there. With "
                                                  "Custom already selected, this replaces the current custom colours. "
                                                  "Discard gives the earlier colours and theme back until the preferences "
                                                  "are saved.") );
    _appearanceTab->addKnob(_appearanceStartFromLight);

    _systemFontChoice = AppManager::createKnob<KnobChoice>( this, tr("Font") );
    _systemFontChoice->setHintToolTip( tr("List of all fonts available on your system") );
    _systemFontChoice->setName("systemFont");
    _systemFontChoice->setAddNewLine(false);
    _appearanceTab->addKnob(_systemFontChoice);

    _fontSize = AppManager::createKnob<KnobInt>( this, tr("Font size") );
    _fontSize->setName("fontSize");
    _appearanceTab->addKnob(_fontSize);

    _qssFile = AppManager::createKnob<KnobFile>( this, tr("Stylesheet file (.qss)") );
    _qssFile->setName("stylesheetFile");
    _qssFile->setHintToolTip( tr("When pointing to a valid .qss file, the stylesheet of the application will be set according to this file instead of the default "
                                 "stylesheet. You can adapt the default stylesheet that can be found in your distribution of %1.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _appearanceTab->addKnob(_qssFile);
} // Settings::initializeKnobsAppearance

void
Settings::initializeKnobsGuiColors()
{
    _guiColorsTab = AppManager::createKnob<KnobPage>( this, tr("Main Window") );
    _appearanceTab->addKnob(_guiColorsTab);

    _useBWIcons = AppManager::createKnob<KnobBool>( this, tr("Use black & white toolbutton icons") );
    _useBWIcons->setName("useBwIcons");
    _useBWIcons->setHintToolTip( tr("When checked, the tools icons in the left toolbar are greyscale. Changing this takes "
                                    "effect upon the next launch of the application.") );
    _guiColorsTab->addKnob(_useBWIcons);


    _sunkenColor =  AppManager::createKnob<KnobColor>(this, tr("Sunken"), 3);
    _sunkenColor->setName("sunken");
    _sunkenColor->setSimplified(true);
    _guiColorsTab->addKnob(_sunkenColor);

    _baseColor =  AppManager::createKnob<KnobColor>(this, tr("Base"), 3);
    _baseColor->setName("base");
    _baseColor->setSimplified(true);
    _guiColorsTab->addKnob(_baseColor);

    _raisedColor =  AppManager::createKnob<KnobColor>(this, tr("Raised"), 3);
    _raisedColor->setName("raised");
    _raisedColor->setSimplified(true);
    _guiColorsTab->addKnob(_raisedColor);

    _selectionColor =  AppManager::createKnob<KnobColor>(this, tr("Selection"), 3);
    _selectionColor->setName("selection");
    _selectionColor->setSimplified(true);
    _guiColorsTab->addKnob(_selectionColor);

    _textColor =  AppManager::createKnob<KnobColor>(this, tr("Text"), 3);
    _textColor->setName("text");
    _textColor->setSimplified(true);
    _guiColorsTab->addKnob(_textColor);

    _altTextColor =  AppManager::createKnob<KnobColor>(this, tr("Unmodified text"), 3);
    _altTextColor->setName("unmodifiedText");
    _altTextColor->setSimplified(true);
    _guiColorsTab->addKnob(_altTextColor);

    _timelinePlayheadColor =  AppManager::createKnob<KnobColor>(this, tr("Timeline playhead"), 3);
    _timelinePlayheadColor->setName("timelinePlayhead");
    _timelinePlayheadColor->setSimplified(true);
    _guiColorsTab->addKnob(_timelinePlayheadColor);


    _timelineBGColor =  AppManager::createKnob<KnobColor>(this, tr("Timeline background"), 3);
    _timelineBGColor->setName("timelineBG");
    _timelineBGColor->setSimplified(true);
    _guiColorsTab->addKnob(_timelineBGColor);

    _timelineBoundsColor =  AppManager::createKnob<KnobColor>(this, tr("Timeline bounds"), 3);
    _timelineBoundsColor->setName("timelineBound");
    _timelineBoundsColor->setSimplified(true);
    _guiColorsTab->addKnob(_timelineBoundsColor);

    _cachedFrameColor =  AppManager::createKnob<KnobColor>(this, tr("Cached frame"), 3);
    _cachedFrameColor->setName("cachedFrame");
    _cachedFrameColor->setSimplified(true);
    _guiColorsTab->addKnob(_cachedFrameColor);

    _diskCachedFrameColor =  AppManager::createKnob<KnobColor>(this, tr("Disk cached frame"), 3);
    _diskCachedFrameColor->setName("diskCachedFrame");
    _diskCachedFrameColor->setSimplified(true);
    _guiColorsTab->addKnob(_diskCachedFrameColor);

    _interpolatedColor =  AppManager::createKnob<KnobColor>(this, tr("Interpolated value"), 3);
    _interpolatedColor->setName("interpValue");
    _interpolatedColor->setSimplified(true);
    _guiColorsTab->addKnob(_interpolatedColor);

    _keyframeColor =  AppManager::createKnob<KnobColor>(this, tr("Keyframe"), 3);
    _keyframeColor->setName("keyframe");
    _keyframeColor->setSimplified(true);
    _guiColorsTab->addKnob(_keyframeColor);

    _trackerKeyframeColor =  AppManager::createKnob<KnobColor>(this, tr("Track User Keyframes"), 3);
    _trackerKeyframeColor->setName("trackUserKeyframe");
    _trackerKeyframeColor->setSimplified(true);
    _guiColorsTab->addKnob(_trackerKeyframeColor);

    _exprColor =  AppManager::createKnob<KnobColor>(this, tr("Expression"), 3);
    _exprColor->setName("exprColor");
    _exprColor->setSimplified(true);
    _guiColorsTab->addKnob(_exprColor);

    _sliderColor =  AppManager::createKnob<KnobColor>(this, tr("Slider"), 3);
    _sliderColor->setName("slider");
    _sliderColor->setSimplified(true);
    _guiColorsTab->addKnob(_sliderColor);
} // Settings::initializeKnobsGuiColors

void
Settings::initializeKnobsCurveEditorColors()
{
    _curveEditorColorsTab = AppManager::createKnob<KnobPage>( this, tr("Curve Editor") );
    _appearanceTab->addKnob(_curveEditorColorsTab);

    _curveEditorBGColor =  AppManager::createKnob<KnobColor>(this, tr("Background color"), 3);
    _curveEditorBGColor->setName("curveEditorBG");
    _curveEditorBGColor->setSimplified(true);
    _curveEditorColorsTab->addKnob(_curveEditorBGColor);

    _gridColor =  AppManager::createKnob<KnobColor>(this, tr("Grid color"), 3);
    _gridColor->setName("curveditorGrid");
    _gridColor->setSimplified(true);
    _curveEditorColorsTab->addKnob(_gridColor);

    _curveEditorScaleColor =  AppManager::createKnob<KnobColor>(this, tr("Scale color"), 3);
    _curveEditorScaleColor->setName("curveeditorScale");
    _curveEditorScaleColor->setSimplified(true);
    _curveEditorColorsTab->addKnob(_curveEditorScaleColor);
}

void
Settings::initializeKnobsDopeSheetColors()
{
    _dopeSheetEditorColorsTab = AppManager::createKnob<KnobPage>( this, tr("Dope Sheet") );
    _appearanceTab->addKnob(_dopeSheetEditorColorsTab);

    _dopeSheetEditorBackgroundColor = AppManager::createKnob<KnobColor>(this, tr("Sheet background color"), 3);
    _dopeSheetEditorBackgroundColor->setName("dopesheetBackground");
    _dopeSheetEditorBackgroundColor->setSimplified(true);
    _dopeSheetEditorColorsTab->addKnob(_dopeSheetEditorBackgroundColor);

    _dopeSheetEditorRootSectionBackgroundColor = AppManager::createKnob<KnobColor>(this, tr("Root section background color"), 4);
    _dopeSheetEditorRootSectionBackgroundColor->setName("dopesheetRootSectionBackground");
    _dopeSheetEditorRootSectionBackgroundColor->setSimplified(true);
    _dopeSheetEditorColorsTab->addKnob(_dopeSheetEditorRootSectionBackgroundColor);

    _dopeSheetEditorKnobSectionBackgroundColor = AppManager::createKnob<KnobColor>(this, tr("Knob section background color"), 4);
    _dopeSheetEditorKnobSectionBackgroundColor->setName("dopesheetKnobSectionBackground");
    _dopeSheetEditorKnobSectionBackgroundColor->setSimplified(true);
    _dopeSheetEditorColorsTab->addKnob(_dopeSheetEditorKnobSectionBackgroundColor);

    _dopeSheetEditorScaleColor = AppManager::createKnob<KnobColor>(this, tr("Sheet scale color"), 3);
    _dopeSheetEditorScaleColor->setName("dopesheetScale");
    _dopeSheetEditorScaleColor->setSimplified(true);
    _dopeSheetEditorColorsTab->addKnob(_dopeSheetEditorScaleColor);

    _dopeSheetEditorGridColor = AppManager::createKnob<KnobColor>(this, tr("Sheet grid color"), 3);
    _dopeSheetEditorGridColor->setName("dopesheetGrid");
    _dopeSheetEditorGridColor->setSimplified(true);
    _dopeSheetEditorColorsTab->addKnob(_dopeSheetEditorGridColor);
}

void
Settings::initializeKnobsNodeGraphColors()
{
    _nodegraphColorsTab = AppManager::createKnob<KnobPage>( this, tr("Node Graph") );
    _appearanceTab->addKnob(_nodegraphColorsTab);

    _usePluginIconsInNodeGraph = AppManager::createKnob<KnobBool>( this, tr("Display plug-in icon on node-graph") );
    _usePluginIconsInNodeGraph->setName("usePluginIcons");
    _usePluginIconsInNodeGraph->setHintToolTip( tr("When checked, each node that has a plug-in icon will display it in the node-graph. "
                                                   "Changing this option will not affect already existing nodes, unless a restart of Natron is made.") );
    _usePluginIconsInNodeGraph->setAddNewLine(false);
    _nodegraphColorsTab->addKnob(_usePluginIconsInNodeGraph);

    _useAntiAliasing = AppManager::createKnob<KnobBool>( this, tr("Anti-Aliasing") );
    _useAntiAliasing->setName("antiAliasing");
    _useAntiAliasing->setHintToolTip( tr("When checked, the node graph will be painted using anti-aliasing. Unchecking it may increase performance. "
                                         " Changing this requires a restart of Natron") );
    _nodegraphColorsTab->addKnob(_useAntiAliasing);

    _linkColor = AppManager::createKnob<KnobColor>(this, tr("Link color"), 3);
    _linkColor->setName("linkColor");
    _linkColor->setSimplified(true);
    _linkColor->setHintToolTip( tr("The color of the links (the arrows that connect the nodes) in the node graph. "
                                   "Selected, highlighted and rendering links keep their own colors.") );
    _nodegraphColorsTab->addKnob(_linkColor);

    _linkWidth = AppManager::createKnob<KnobDouble>( this, tr("Link thickness") );
    _linkWidth->setName("linkWidth");
    _linkWidth->setHintToolTip( tr("The width of the links in the node graph, in pixels at zoom 1, scaled with the "
                                   "interface on high-DPI screens like the nodes.") );
    _linkWidth->disableSlider();
    _linkWidth->setMinimum(0.5);
    _linkWidth->setMaximum(20.);
    _nodegraphColorsTab->addKnob(_linkWidth);

    _dotDiameter = AppManager::createKnob<KnobInt>( this, tr("Dot diameter") );
    _dotDiameter->setName("dotDiameter");
    _dotDiameter->setHintToolTip( tr("The diameter of the Dot nodes in the node graph, in pixels at zoom 1, scaled with "
                                     "the interface on high-DPI screens like the nodes. Their click area and their links "
                                     "follow it. A change never moves the centre of a Dot, so the links that were "
                                     "straight stay straight.") );
    _dotDiameter->disableSlider();
    _dotDiameter->setMinimum(4);
    _dotDiameter->setMaximum(60);
    _nodegraphColorsTab->addKnob(_dotDiameter);


    _defaultNodeColor = AppManager::createKnob<KnobColor>(this, tr("Default node color"), 3);
    _defaultNodeColor->setName("defaultNodeColor");
    _defaultNodeColor->setSimplified(true);
    _defaultNodeColor->setHintToolTip( tr("The default color used for newly created nodes.") );

    _nodegraphColorsTab->addKnob(_defaultNodeColor);


    _defaultBackdropColor =  AppManager::createKnob<KnobColor>(this, tr("Default backdrop color"), 3);
    _defaultBackdropColor->setName("backdropColor");
    _defaultBackdropColor->setSimplified(true);
    _defaultBackdropColor->setHintToolTip( tr("The default color used for newly created backdrop nodes.") );
    _nodegraphColorsTab->addKnob(_defaultBackdropColor);

    _defaultReaderColor =  AppManager::createKnob<KnobColor>(this, tr(PLUGIN_GROUP_IMAGE_READERS), 3);
    _defaultReaderColor->setName("readerColor");
    _defaultReaderColor->setSimplified(true);
    _defaultReaderColor->setHintToolTip( tr("The color used for newly created Reader nodes.") );
    _nodegraphColorsTab->addKnob(_defaultReaderColor);

    _defaultWriterColor =  AppManager::createKnob<KnobColor>(this, tr(PLUGIN_GROUP_IMAGE_WRITERS), 3);
    _defaultWriterColor->setName("writerColor");
    _defaultWriterColor->setSimplified(true);
    _defaultWriterColor->setHintToolTip( tr("The color used for newly created Writer nodes.") );
    _nodegraphColorsTab->addKnob(_defaultWriterColor);

    _defaultGeneratorColor =  AppManager::createKnob<KnobColor>(this, tr("Generators"), 3);
    _defaultGeneratorColor->setName("generatorColor");
    _defaultGeneratorColor->setSimplified(true);
    _defaultGeneratorColor->setHintToolTip( tr("The color used for newly created Generator nodes.") );
    _nodegraphColorsTab->addKnob(_defaultGeneratorColor);

    _defaultColorGroupColor =  AppManager::createKnob<KnobColor>(this, tr("Color group"), 3);
    _defaultColorGroupColor->setName("colorNodesColor");
    _defaultColorGroupColor->setSimplified(true);
    _defaultColorGroupColor->setHintToolTip( tr("The color used for newly created Color nodes.") );
    _nodegraphColorsTab->addKnob(_defaultColorGroupColor);

    _defaultFilterGroupColor =  AppManager::createKnob<KnobColor>(this, tr("Filter group"), 3);
    _defaultFilterGroupColor->setName("filterNodesColor");
    _defaultFilterGroupColor->setSimplified(true);
    _defaultFilterGroupColor->setHintToolTip( tr("The color used for newly created Filter nodes.") );
    _nodegraphColorsTab->addKnob(_defaultFilterGroupColor);

    _defaultTransformGroupColor =  AppManager::createKnob<KnobColor>(this, tr("Transform group"), 3);
    _defaultTransformGroupColor->setName("transformNodesColor");
    _defaultTransformGroupColor->setSimplified(true);
    _defaultTransformGroupColor->setHintToolTip( tr("The color used for newly created Transform nodes.") );
    _nodegraphColorsTab->addKnob(_defaultTransformGroupColor);

    _defaultTimeGroupColor =  AppManager::createKnob<KnobColor>(this, tr("Time group"), 3);
    _defaultTimeGroupColor->setName("timeNodesColor");
    _defaultTimeGroupColor->setSimplified(true);
    _defaultTimeGroupColor->setHintToolTip( tr("The color used for newly created Time nodes.") );
    _nodegraphColorsTab->addKnob(_defaultTimeGroupColor);

    _defaultDrawGroupColor =  AppManager::createKnob<KnobColor>(this, tr("Draw group"), 3);
    _defaultDrawGroupColor->setName("drawNodesColor");
    _defaultDrawGroupColor->setSimplified(true);
    _defaultDrawGroupColor->setHintToolTip( tr("The color used for newly created Draw nodes.") );
    _nodegraphColorsTab->addKnob(_defaultDrawGroupColor);

    _defaultKeyerGroupColor =  AppManager::createKnob<KnobColor>(this, tr("Keyer group"), 3);
    _defaultKeyerGroupColor->setName("keyerNodesColor");
    _defaultKeyerGroupColor->setSimplified(true);
    _defaultKeyerGroupColor->setHintToolTip( tr("The color used for newly created Keyer nodes.") );
    _nodegraphColorsTab->addKnob(_defaultKeyerGroupColor);

    _defaultChannelGroupColor =  AppManager::createKnob<KnobColor>(this, tr("Channel group"), 3);
    _defaultChannelGroupColor->setName("channelNodesColor");
    _defaultChannelGroupColor->setSimplified(true);
    _defaultChannelGroupColor->setHintToolTip( tr("The color used for newly created Channel nodes.") );
    _nodegraphColorsTab->addKnob(_defaultChannelGroupColor);

    _defaultMergeGroupColor =  AppManager::createKnob<KnobColor>(this, tr("Merge group"), 3);
    _defaultMergeGroupColor->setName("defaultMergeColor");
    _defaultMergeGroupColor->setSimplified(true);
    _defaultMergeGroupColor->setHintToolTip( tr("The color used for newly created Merge nodes.") );
    _nodegraphColorsTab->addKnob(_defaultMergeGroupColor);

    _defaultViewsGroupColor =  AppManager::createKnob<KnobColor>(this, tr("Views group"), 3);
    _defaultViewsGroupColor->setName("defaultViewsColor");
    _defaultViewsGroupColor->setSimplified(true);
    _defaultViewsGroupColor->setHintToolTip( tr("The color used for newly created Views nodes.") );
    _nodegraphColorsTab->addKnob(_defaultViewsGroupColor);

    _defaultDeepGroupColor =  AppManager::createKnob<KnobColor>(this, tr("Deep group"), 3);
    _defaultDeepGroupColor->setName("defaultDeepColor");
    _defaultDeepGroupColor->setSimplified(true);
    _defaultDeepGroupColor->setHintToolTip( tr("The color used for newly created Deep nodes.") );
    _nodegraphColorsTab->addKnob(_defaultDeepGroupColor);
} // Settings::initializeKnobsNodeGraphColors

void
Settings::initializeKnobsScriptEditorColors()
{
    _scriptEditorColorsTab = AppManager::createKnob<KnobPage>( this, tr("Script Editor") );
    _scriptEditorColorsTab->setParentKnob(_appearanceTab);

    _scriptEditorFontChoice = AppManager::createKnob<KnobChoice>( this, tr("Font") );
    _scriptEditorFontChoice->setHintToolTip( tr("List of all fonts available on your system") );
    _scriptEditorFontChoice->setName("scriptEditorFont");
    _scriptEditorColorsTab->addKnob(_scriptEditorFontChoice);

    _scriptEditorFontSize = AppManager::createKnob<KnobInt>( this, tr("Font Size") );
    _scriptEditorFontSize->setHintToolTip( tr("The font size") );
    _scriptEditorFontSize->setName("scriptEditorFontSize");
    _scriptEditorColorsTab->addKnob(_scriptEditorFontSize);

    _curLineColor = AppManager::createKnob<KnobColor>(this, tr("Current Line Color"), 3);
    _curLineColor->setName("currentLineColor");
    _curLineColor->setSimplified(true);
    _scriptEditorColorsTab->addKnob(_curLineColor);

    _keywordColor = AppManager::createKnob<KnobColor>(this, tr("Keyword Color"), 3);
    _keywordColor->setName("keywordColor");
    _keywordColor->setSimplified(true);
    _scriptEditorColorsTab->addKnob(_keywordColor);

    _operatorColor = AppManager::createKnob<KnobColor>(this, tr("Operator Color"), 3);
    _operatorColor->setName("operatorColor");
    _operatorColor->setSimplified(true);
    _scriptEditorColorsTab->addKnob(_operatorColor);

    _braceColor = AppManager::createKnob<KnobColor>(this, tr("Brace Color"), 3);
    _braceColor->setName("braceColor");
    _braceColor->setSimplified(true);
    _scriptEditorColorsTab->addKnob(_braceColor);

    _defClassColor = AppManager::createKnob<KnobColor>(this, tr("Class Def Color"), 3);
    _defClassColor->setName("classDefColor");
    _defClassColor->setSimplified(true);
    _scriptEditorColorsTab->addKnob(_defClassColor);

    _stringsColor = AppManager::createKnob<KnobColor>(this, tr("Strings Color"), 3);
    _stringsColor->setName("stringsColor");
    _stringsColor->setSimplified(true);
    _scriptEditorColorsTab->addKnob(_stringsColor);

    _commentsColor = AppManager::createKnob<KnobColor>(this, tr("Comments Color"), 3);
    _commentsColor->setName("commentsColor");
    _commentsColor->setSimplified(true);
    _scriptEditorColorsTab->addKnob(_commentsColor);

    _selfColor = AppManager::createKnob<KnobColor>(this, tr("Self Color"), 3);
    _selfColor->setName("selfColor");
    _selfColor->setSimplified(true);
    _scriptEditorColorsTab->addKnob(_selfColor);

    _numbersColor = AppManager::createKnob<KnobColor>(this, tr("Numbers Color"), 3);
    _numbersColor->setName("numbersColor");
    _numbersColor->setSimplified(true);
    _scriptEditorColorsTab->addKnob(_numbersColor);
} // Settings::initializeKnobsScriptEditorColors

void
Settings::initializeKnobsViewers()
{
    _viewersTab = AppManager::createKnob<KnobPage>( this, tr("Viewer") );

    _texturesMode = AppManager::createKnob<KnobChoice>( this, tr("Viewer textures bit depth") );
    _texturesMode->setName("texturesBitDepth");
    std::vector<ChoiceOption> textureModes;
    textureModes.push_back(ChoiceOption("8u",
                                        tr("8-bit").toStdString(),
                                        tr("Post-processing done by the viewer (such as colorspace conversion) is done "
                                           "by the CPU. The size of cached textures is thus smaller.").toStdString() ));

    //textureModes.push_back("16bits half-float");
    //helpStringsTextureModes.push_back("Not available yet. Similar to 32bits fp.");
    textureModes.push_back(ChoiceOption("32f",
                                        tr("32-bit floating-point").toStdString(),
                                        tr("Post-processing done by the viewer (such as colorspace conversion) is done "
                                           "by the GPU, using GLSL. The size of cached textures is thus larger.").toStdString()));
    _texturesMode->populateChoices(textureModes);


    _texturesMode->setHintToolTip( tr("Bit depth of the viewer textures used for rendering. "
                                      "Hover each option with the mouse for a detailed description.") );
    _viewersTab->addKnob(_texturesMode);

    _powerOf2Tiling = AppManager::createKnob<KnobInt>( this, tr("Viewer tile size is 2 to the power of...") );
    _powerOf2Tiling->setName("viewerTiling");
    _powerOf2Tiling->setHintToolTip( tr("The dimension of the viewer tiles is 2^n by 2^n (i.e. 256 by 256 pixels for n=8). "
                                        "A high value means that the viewer renders large tiles, so that "
                                        "rendering is done less often, but on larger areas.") );
    _powerOf2Tiling->disableSlider();
    _powerOf2Tiling->setMinimum(4);
    _powerOf2Tiling->setDisplayMinimum(4);
    _powerOf2Tiling->setMaximum(9);
    _powerOf2Tiling->setDisplayMaximum(9);

    _viewersTab->addKnob(_powerOf2Tiling);

    _checkerboardTileSize = AppManager::createKnob<KnobInt>( this, tr("Checkerboard tile size (pixels)") );
    _checkerboardTileSize->setName("checkerboardTileSize");
    _checkerboardTileSize->setMinimum(1);
    _checkerboardTileSize->setHintToolTip( tr("The size (in screen pixels) of one tile of the checkerboard.") );
    _viewersTab->addKnob(_checkerboardTileSize);

    _checkerboardColor1 = AppManager::createKnob<KnobColor>(this, tr("Checkerboard color 1"), 4);
    _checkerboardColor1->setName("checkerboardColor1");
    _checkerboardColor1->setHintToolTip( tr("The first color used by the checkerboard.") );
    _viewersTab->addKnob(_checkerboardColor1);

    _checkerboardColor2 = AppManager::createKnob<KnobColor>(this, tr("Checkerboard color 2"), 4);
    _checkerboardColor2->setName("checkerboardColor2");
    _checkerboardColor2->setHintToolTip( tr("The second color used by the checkerboard.") );
    _viewersTab->addKnob(_checkerboardColor2);

    _autoWipe = AppManager::createKnob<KnobBool>( this, tr("Automatically enable wipe") );
    _autoWipe->setName("autoWipeForViewer");
    _autoWipe->setHintToolTip( tr("When checked, the wipe tool of the viewer will be automatically enabled "
                                  "when the mouse is hovering the viewer and changing an input of a viewer." ) );
    _viewersTab->addKnob(_autoWipe);


    _autoProxyWhenScrubbingTimeline = AppManager::createKnob<KnobBool>( this, tr("Automatically enable proxy when scrubbing the timeline") );
    _autoProxyWhenScrubbingTimeline->setName("autoProxyScrubbing");
    _autoProxyWhenScrubbingTimeline->setHintToolTip( tr("When checked, the proxy mode will be at least at the level "
                                                        "indicated by the auto-proxy parameter.") );
    _autoProxyWhenScrubbingTimeline->setAddNewLine(false);
    _viewersTab->addKnob(_autoProxyWhenScrubbingTimeline);


    _autoProxyLevel = AppManager::createKnob<KnobChoice>( this, tr("Auto-proxy level") );
    _autoProxyLevel->setName("autoProxyLevel");
    std::vector<ChoiceOption> autoProxyChoices;
    autoProxyChoices.push_back(ChoiceOption("2", "",""));
    autoProxyChoices.push_back(ChoiceOption("4", "",""));
    autoProxyChoices.push_back(ChoiceOption("8", "",""));
    autoProxyChoices.push_back(ChoiceOption("16", "",""));
    autoProxyChoices.push_back(ChoiceOption("32", "",""));
    _autoProxyLevel->populateChoices(autoProxyChoices);

    _viewersTab->addKnob(_autoProxyLevel);

    _viewerPanPastScreenEdge = AppManager::createKnob<KnobBool>( this, tr("Continue a pan of the viewer past the edge of the screen") );
    _viewerPanPastScreenEdge->setName("viewerPanPastScreenEdge");
    _viewerPanPastScreenEdge->setHintToolTip( tr("When checked, a pan of the image with the mouse goes on when the mouse pointer "
                                                 "reaches the edge of the screen: the pointer jumps to the opposite edge. "
                                                 "When unchecked, the pan stops at the edge.\n"
                                                 "This has no effect on macOS, on Wayland and with a tablet pen, where the pan "
                                                 "always stops at the edge, nor on the Node Graph, the Curve Editor and the Dope "
                                                 "Sheet.") );
    _viewersTab->addKnob(_viewerPanPastScreenEdge);

    _maximumNodeViewerUIOpened = AppManager::createKnob<KnobInt>( this, tr("Max. opened node viewer interface") );
    _maximumNodeViewerUIOpened->setName("maxNodeUiOpened");
    _maximumNodeViewerUIOpened->setMinimum(1);
    _maximumNodeViewerUIOpened->disableSlider();
    _maximumNodeViewerUIOpened->setHintToolTip( tr("Controls the maximum amount of nodes that can have their interface showing up at the same time in the viewer") );
    _viewersTab->addKnob(_maximumNodeViewerUIOpened);

    _viewerNumberKeys = AppManager::createKnob<KnobBool>( this, tr("Use number keys for the viewer") );
    _viewerNumberKeys->setName("viewerNumberKeys");
    _viewerNumberKeys->setHintToolTip( tr("When enabled, the row of number keys on the keyboard "
                                    "is used for switching input (<key> connects input to A side, "
                                    "<shift-key> connects input to B side), even if the corresponding "
                                    "character in the current keyboard layout is not a number.\n"
                                    "This may have to be disabled when using a remote display connection "
                                    "to Linux from a different OS.") );
    _viewersTab->addKnob(_viewerNumberKeys);

    _viewerOverlaysPath = AppManager::createKnob<KnobBool>( this, tr("Only display overlays for the viewer render path") );
    _viewerOverlaysPath->setName("viewerOverlaysPath");
    _viewerOverlaysPath->setHintToolTip( tr("When disabled, overlays for all the non-minimized open "
                                            "properties panels are displayed. When enabled, overlays are "
                                            "displayed only for the render path for the current viewer "
                                            "inputs.") );
    _viewersTab->addKnob(_viewerOverlaysPath);

    _drawSuiteShadows = AppManager::createKnob<KnobBool>( this, tr("Draw shadows on plug-in overlays drawn without OpenGL") );
    _drawSuiteShadows->setName("drawSuiteShadows");
    _drawSuiteShadows->setHintToolTip( tr("Some plug-ins draw their viewer overlays (handles, outlines, labels) with the "
                                          "OpenFX DrawSuite instead of OpenGL. When this is checked, the lines and the text "
                                          "of these overlays get a dark drop shadow, like Natron's own overlays and the "
                                          "OpenGL overlays of most plug-ins, so that they stay visible on any image. "
                                          "It also applies to the OpenGL overlays of plug-ins that draw them with the DrawSuite "
                                          "emulation of the OpenFX Support library. Other OpenGL overlays draw their own "
                                          "shadows.") );
    _viewersTab->addKnob(_drawSuiteShadows);
} // Settings::initializeKnobsViewers

void
Settings::initializeKnobsNodeGraph()
{
    /////////// Nodegraph tab
    _nodegraphTab = AppManager::createKnob<KnobPage>( this, tr("Nodegraph") );

    _autoScroll = AppManager::createKnob<KnobBool>( this, tr("Auto Scroll") );
    _autoScroll->setName("autoScroll");
    _autoScroll->setHintToolTip( tr("When checked the node graph will auto scroll if you move a node outside the current graph view.") );
    _nodegraphTab->addKnob(_autoScroll);

    _autoTurbo = AppManager::createKnob<KnobBool>( this, tr("Auto-turbo") );
    _autoTurbo->setName("autoTurbo");
    _autoTurbo->setHintToolTip( tr("When checked the Turbo-mode will be enabled automatically when playback is started and disabled "
                                   "when finished.") );
    _nodegraphTab->addKnob(_autoTurbo);

    _snapNodesToConnections = AppManager::createKnob<KnobBool>( this, tr("Snap to node") );
    _snapNodesToConnections->setName("enableSnapToNode");
    _snapNodesToConnections->setHintToolTip( tr("When moving nodes on the node graph, snap to positions where they are lined up "
                                                "with the inputs and output nodes.") );
    _nodegraphTab->addKnob(_snapNodesToConnections);

    _connectionHintsWithoutModifier = AppManager::createKnob<KnobBool>( this, tr("Connection hints without Ctrl") );
    _connectionHintsWithoutModifier->setName("connectionHintsWithoutModifier");
    _connectionHintsWithoutModifier->setHintToolTip( tr("When checked, dragging a node near another node or onto a link shows "
                                                        "the connection hints, and releasing it makes the connection, "
                                                        "without holding Ctrl (Cmd on macOS). "
                                                        "When unchecked, the hints show only while Ctrl is held. "
                                                        "The merge hint always needs Ctrl+Shift.") );
    _nodegraphTab->addKnob(_connectionHintsWithoutModifier);


    _maxUndoRedoNodeGraph = AppManager::createKnob<KnobInt>( this, tr("Maximum undo/redo for the node graph") );
    _maxUndoRedoNodeGraph->setName("maxUndoRedo");
    _maxUndoRedoNodeGraph->disableSlider();
    _maxUndoRedoNodeGraph->setMinimum(0);
    _maxUndoRedoNodeGraph->setHintToolTip( tr("Set the maximum of events related to the node graph %1 "
                                              "remembers. Past this limit, older events will be deleted forever, "
                                              "allowing to re-use the RAM for other purposes. \n"
                                              "Changing this value will clear the undo/redo stack.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _nodegraphTab->addKnob(_maxUndoRedoNodeGraph);


    _disconnectedArrowLength = AppManager::createKnob<KnobInt>( this, tr("Disconnected arrow length") );
    _disconnectedArrowLength->setName("disconnectedArrowLength");
    _disconnectedArrowLength->setHintToolTip( tr("The size of a disconnected node input arrow in pixels.") );
    _disconnectedArrowLength->disableSlider();

    _nodegraphTab->addKnob(_disconnectedArrowLength);

    _hideOptionalInputsAutomatically = AppManager::createKnob<KnobBool>( this, tr("Auto hide masks inputs") );
    _hideOptionalInputsAutomatically->setName("autoHideInputs");
    _hideOptionalInputsAutomatically->setHintToolTip( tr("When checked, any diconnected mask input of a node in the nodegraph "
                                                         "will be visible only when the mouse is hovering the node or when it is "
                                                         "selected.") );
    _nodegraphTab->addKnob(_hideOptionalInputsAutomatically);

    _useInputAForMergeAutoConnect = AppManager::createKnob<KnobBool>( this, tr("Merge node connect to A input") );
    _useInputAForMergeAutoConnect->setName("mergeConnectToA");
    _useInputAForMergeAutoConnect->setHintToolTip( tr("If checked, upon creation of a new Merge node, or any other node with inputs named "
                                                      "A and B, input A is preferred "
                                                      "for auto-connection. Shuffle ignores this setting: it connects the input it outputs by default (B). "
                                                      "When the node is disabled, B is always output, whether this is checked or not.") );
    _nodegraphTab->addKnob(_useInputAForMergeAutoConnect);

    _singleClickOpensPanel = AppManager::createKnob<KnobBool>( this, tr("Single click opens the settings panel") );
    _singleClickOpensPanel->setName("singleClickOpensPanel");
    _singleClickOpensPanel->setHintToolTip( tr("When checked, a click on a node in the node graph also opens its settings "
                                               "panel, as a double click does. A Shift+click only changes the selection.") );
    _nodegraphTab->addKnob(_singleClickOpensPanel);
} // Settings::initializeKnobsNodeGraph

void
Settings::initializeKnobsCaching()
{
    /////////// Caching tab
    _cachingTab = AppManager::createKnob<KnobPage>( this, tr("Caching") );

    _aggressiveCaching = AppManager::createKnob<KnobBool>( this, tr("Aggressive caching") );
    _aggressiveCaching->setName("aggressiveCaching");
    _aggressiveCaching->setHintToolTip( tr("When checked, %1 will cache the output of all images "
                                           "rendered by all nodes, regardless of their \"Force caching\" parameter. When enabling this option "
                                           "you need to have at least 8GiB of RAM, and 16GiB is recommended.\n"
                                           "If not checked, %1 will only cache the  nodes "
                                           "which have multiple outputs, or their parameter \"Force caching\" checked or if one of its "
                                           "output has its settings panel opened.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _cachingTab->addKnob(_aggressiveCaching);

    _maxRAMPercent = AppManager::createKnob<KnobInt>( this, tr("Maximum amount of RAM memory used for caching (% of total RAM)") );
    _maxRAMPercent->setName("maxRAMPercent");
    _maxRAMPercent->disableSlider();
    _maxRAMPercent->setMinimum(0);
    _maxRAMPercent->setMaximum(100);
    QString ramHint( maxRAMPercentDocHint() + QLatin1Char(' ') + tr("This system has %1 of RAM.").arg( printAsRAM( getSystemTotalRAM() ) ) );
    if ( isApplication32Bits() && (getSystemTotalRAM() > 4ULL * 1024ULL * 1024ULL * 1024ULL) ) {
        ramHint.append( QString::fromUtf8("\n") );
        ramHint.append( tr("The version of %1 you are running is 32 bits, which means the available RAM "
                           "is limited to 4GiB. The amount of RAM used for caching is 4GiB * MaxRamPercent.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    }

    _maxRAMPercent->setHintToolTip(ramHint);
    _maxRAMPercent->setAddNewLine(false);
    _cachingTab->addKnob(_maxRAMPercent);

    _maxRAMLabel = AppManager::createKnob<KnobString>( this, std::string() );
    _maxRAMLabel->setName("maxRamLabel");
    _maxRAMLabel->setIsPersistent(false);
    _maxRAMLabel->setAsLabel();
    _cachingTab->addKnob(_maxRAMLabel);


    _unreachableRAMPercent = AppManager::createKnob<KnobInt>( this, tr("System RAM to keep free (% of total RAM)") );
    _unreachableRAMPercent->setName("unreachableRAMPercent");
    _unreachableRAMPercent->disableSlider();
    _unreachableRAMPercent->setMinimum(0);
    _unreachableRAMPercent->setMaximum(90);
    _unreachableRAMPercent->setHintToolTip(tr("How much RAM to leave to the system and the other applications. When "
                                              "the free RAM goes below this limit, the RAM cache is trimmed by a "
                                              "quarter at a time, the least recently used images first, and it grows "
                                              "again only once this much RAM plus 5 % of the RAM is free. On macOS, "
                                              "on Windows and on Linux with pressure stall information, the RAM cache "
                                              "is also trimmed when the system reports memory pressure, and this "
                                              "limit decides the rest of the time (on macOS, a report that the "
                                              "pressure is back to normal also lets the RAM cache grow again). On "
                                              "macOS, the free RAM is the "
                                              "memory that macOS counts as available (neither wired nor compressed). "
                                              "A value that is too low can make the whole computer slow.")
                                           );
    _unreachableRAMPercent->setAddNewLine(false);
    _cachingTab->addKnob(_unreachableRAMPercent);
    _unreachableRAMLabel = AppManager::createKnob<KnobString>( this, std::string() );
    _unreachableRAMLabel->setName("unreachableRAMLabel");
    _unreachableRAMLabel->setIsPersistent(false);
    _unreachableRAMLabel->setAsLabel();
    _cachingTab->addKnob(_unreachableRAMLabel);

    _maxViewerDiskCacheGB = AppManager::createKnob<KnobInt>( this, tr("Maximum playback disk cache size (GiB)") );
    _maxViewerDiskCacheGB->setName("maxViewerDiskCache");
    _maxViewerDiskCacheGB->disableSlider();
    _maxViewerDiskCacheGB->setMinimum(0);
    _maxViewerDiskCacheGB->setMaximum(100);
    _maxViewerDiskCacheGB->setHintToolTip( tr("The maximum size that may be used by the playback cache on disk (in GiB)") );
    _cachingTab->addKnob(_maxViewerDiskCacheGB);

    _maxDiskCacheNodeGB = AppManager::createKnob<KnobInt>( this, tr("Maximum DiskCache node disk usage (GiB)") );
    _maxDiskCacheNodeGB->setName("maxDiskCacheNode");
    _maxDiskCacheNodeGB->disableSlider();
    _maxDiskCacheNodeGB->setMinimum(0);
    _maxDiskCacheNodeGB->setMaximum(100);
    _maxDiskCacheNodeGB->setHintToolTip( tr("The maximum size that may be used by the DiskCache node on disk (in GiB)") );
    _cachingTab->addKnob(_maxDiskCacheNodeGB);


    _diskCachePath = AppManager::createKnob<KnobPath>( this, tr("Disk cache path") );
    _diskCachePath->setName("diskCachePath");
    _diskCachePath->setMultiPath(false);

    QString defaultLocation = StandardPaths::writableLocation(StandardPaths::eStandardLocationCache);
    const QString diskCacheTt = diskCachePathDocHint();

    QString diskCacheTt2( tr("If the parameter is left empty or the location set is invalid, "
                             "the default location will be used. The default location is: %1").arg(defaultLocation) );

    _diskCachePath->setHintToolTip( diskCacheTt + QLatin1Char('\n') + diskCacheTt2 );
    _cachingTab->addKnob(_diskCachePath);

    _wipeDiskCache = AppManager::createKnob<KnobButton>( this, tr("Wipe Disk Cache") );
    _wipeDiskCache->setHintToolTip( tr("Cleans-up all caches, deleting all folders that may contain cached data. "
                                       "This is provided in case %1 lost track of cached images "
                                       "for some reason.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _cachingTab->addKnob(_wipeDiskCache);
} // Settings::initializeKnobsCaching

void
Settings::initializeKnobsPlugins()
{
    _pluginsTab = AppManager::createKnob<KnobPage>( this, tr("Plug-ins") );
    _pluginsTab->setName("plugins");

#if defined(__linux__) || defined(__FreeBSD__)
    std::string searchPath("/usr/OFX/Plugins");
#elif defined(__APPLE__)
    std::string searchPath("/Library/OFX/Plugins");
#elif defined(WINDOWS)

    std::wstring basePath = std::wstring( OFX::Host::PluginCache::getStdOFXPluginPath() );
    basePath.append( std::wstring(L" and C:\\Program Files\\Common Files\\OFX\\Plugins") );
    std::string searchPath = StrUtils::utf16_to_utf8(basePath);

#endif

    _loadBundledPlugins = AppManager::createKnob<KnobBool>( this, tr("Use bundled plug-ins") );
    _loadBundledPlugins->setName("useBundledPlugins");
    _loadBundledPlugins->setHintToolTip( tr("When checked, %1 also uses the plug-ins bundled "
                                            "with the binary distribution.\n"
                                            "When unchecked, only system-wide plug-ins found in are loaded (more information can be "
                                            "found in the help for the \"Extra plug-ins search paths\" setting).").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _pluginsTab->addKnob(_loadBundledPlugins);

    _preferBundledPlugins = AppManager::createKnob<KnobBool>( this, tr("Prefer bundled plug-ins over system-wide plug-ins") );
    _preferBundledPlugins->setName("preferBundledPlugins");
    _preferBundledPlugins->setHintToolTip( tr("When checked, and if \"Use bundled plug-ins\" is also checked, plug-ins bundled with the %1 binary distribution will take precedence over system-wide plug-ins "
                                              "that have the same ID and version (a higher minor version of the same major version is always used, wherever it is).").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _pluginsTab->addKnob(_preferBundledPlugins);

    _useStdOFXPluginsLocation = AppManager::createKnob<KnobBool>( this, tr("Enable default OpenFX plugins location") );
    _useStdOFXPluginsLocation->setName("useStdOFXPluginsLocation");
    _useStdOFXPluginsLocation->setHintToolTip( useStdOFXPluginsLocationHint( QString::fromUtf8( searchPath.c_str() ) ) );
    _pluginsTab->addKnob(_useStdOFXPluginsLocation);

    _extraPluginPaths = AppManager::createKnob<KnobPath>( this, tr("OpenFX plug-ins search path") );
    _extraPluginPaths->setName("extraPluginsSearchPaths");
    _extraPluginPaths->setHintToolTip( extraPluginPathsHint( QString::fromUtf8( searchPath.c_str() ) ) );
    _extraPluginPaths->setMultiPath(true);
    _pluginsTab->addKnob(_extraPluginPaths);


    _templatesPluginPaths = AppManager::createKnob<KnobPath>( this, tr("PyPlugs search path") );
    _templatesPluginPaths->setName("groupPluginsSearchPath");
    _templatesPluginPaths->setHintToolTip( tr("Search path where %1 should scan for Python group scripts (PyPlugs). "
                                              "The search paths for groups can also be specified using the "
                                              "NATRON_PLUGIN_PATH environment variable.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _templatesPluginPaths->setMultiPath(true);
    _pluginsTab->addKnob(_templatesPluginPaths);

} // Settings::initializeKnobsPlugins

void
Settings::initializeKnobsPython()
{
    _pythonPage = AppManager::createKnob<KnobPage>( this, tr("Python") );


    _onProjectCreated = AppManager::createKnob<KnobString>( this, tr("After project created") );
    _onProjectCreated->setName("afterProjectCreated");
    _onProjectCreated->setHintToolTip( tr("Callback called once a new project is created (this is never called "
                                          "when \"After project loaded\" is called.)\n"
                                          "The signature of the callback is: callback(app) where:\n"
                                          "- app: points to the current application instance\n") );
    _pythonPage->addKnob(_onProjectCreated);


    _defaultOnProjectLoaded = AppManager::createKnob<KnobString>( this, tr("Default after project loaded") );
    _defaultOnProjectLoaded->setName("defOnProjectLoaded");
    _defaultOnProjectLoaded->setHintToolTip( tr("The default afterProjectLoad callback that will be set for new projects.") );
    _pythonPage->addKnob(_defaultOnProjectLoaded);

    _defaultOnProjectSave = AppManager::createKnob<KnobString>( this, tr("Default before project save") );
    _defaultOnProjectSave->setName("defOnProjectSave");
    _defaultOnProjectSave->setHintToolTip( tr("The default beforeProjectSave callback that will be set for new projects.") );
    _pythonPage->addKnob(_defaultOnProjectSave);


    _defaultOnProjectClose = AppManager::createKnob<KnobString>( this, tr("Default before project close") );
    _defaultOnProjectClose->setName("defOnProjectClose");
    _defaultOnProjectClose->setHintToolTip( tr("The default beforeProjectClose callback that will be set for new projects.") );
    _pythonPage->addKnob(_defaultOnProjectClose);


    _defaultOnNodeCreated = AppManager::createKnob<KnobString>( this, tr("Default after node created") );
    _defaultOnNodeCreated->setName("defOnNodeCreated");
    _defaultOnNodeCreated->setHintToolTip( tr("The default afterNodeCreated callback that will be set for new projects.") );
    _pythonPage->addKnob(_defaultOnNodeCreated);


    _defaultOnNodeDelete = AppManager::createKnob<KnobString>( this, tr("Default before node removal") );
    _defaultOnNodeDelete->setName("defOnNodeDelete");
    _defaultOnNodeDelete->setHintToolTip( tr("The default beforeNodeRemoval callback that will be set for new projects.") );
    _pythonPage->addKnob(_defaultOnNodeDelete);

    _loadPyPlugsFromPythonScript = AppManager::createKnob<KnobBool>( this, tr("Load PyPlugs in projects from .py if possible") );
    _loadPyPlugsFromPythonScript->setName("loadFromPyFile");
    _loadPyPlugsFromPythonScript->setHintToolTip( tr("When checked, if a project contains a PyPlug, it will try to first load the PyPlug "
                                                     "from the .py file, if it has the version saved in the project. A project saved by "
                                                     "%1 2.5 or older uses the version of the .py file. "
                                                     "If the .py file is not found, or has another version in a project saved by %1 2.6 "
                                                     "or later, it will fallback to the same behavior "
                                                     "as when this option is unchecked. When unchecked the PyPlug will load "
                                                     "with the information embedded in the project file, and keep its saved version. "
                                                     "A project saved as a Python script always loads each PyPlug "
                                                     "with the information it saved, regardless of this option.")
                                                  .arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _loadPyPlugsFromPythonScript->setDefaultValue(true);
    _pythonPage->addKnob(_loadPyPlugsFromPythonScript);

    _echoVariableDeclarationToPython = AppManager::createKnob<KnobBool>( this, tr("Print auto-declared variables in the Script Editor") );
    _echoVariableDeclarationToPython->setName("printAutoDeclaredVars");
    _echoVariableDeclarationToPython->setHintToolTip( tr("When checked, %1 will print in the Script Editor all variables that are "
                                                         "automatically declared, such as the app variable or node attributes.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _pythonPage->addKnob(_echoVariableDeclarationToPython);
} // initializeKnobs

void
Settings::setCachingLabels()
{
    int maxTotalRam = _maxRAMPercent->getValue();
    U64 systemTotalRam = getSystemTotalRAM();
    U64 maxRAM = (U64)( ( (double)maxTotalRam / 100. ) * systemTotalRam );

    _maxRAMLabel->setValue( printAsRAM(maxRAM).toStdString() );
    _unreachableRAMLabel->setValue( printAsRAM( (double)systemTotalRam * ( (double)_unreachableRAMPercent->getValue() / 100. ) ).toStdString() );
}

void
Settings::setDefaultValues()
{
    const KnobChanges_RAII changes(this);

    _natronSettingsExist->setDefaultValue(false);

    // General
    _checkForUpdates->setDefaultValue(false);
    _autoSaveUnSavedProjects->setDefaultValue(true);
    _autoSaveDelay->setDefaultValue(5, 0);
    _saveVersions->setDefaultValue(1);
    _saveAsBinary->setDefaultValue(true);
    _hostName->setDefaultValue(0);
    _customHostName->setDefaultValue(NATRON_ORGANIZATION_DOMAIN_TOPLEVEL "." NATRON_ORGANIZATION_DOMAIN_SUB "." NATRON_APPLICATION_NAME);

    // General/Threading
    _numberOfThreads->setDefaultValue(0, 0);
    _numberOfParallelRenders->setDefaultValue(0, 0);
    _useThreadPool->setDefaultValue(true);
    _nThreadsPerEffect->setDefaultValue(0);
    _renderInSeparateProcess->setDefaultValue(false, 0);
    _queueRenders->setDefaultValue(false);

    // General/Rendering
    _convertNaNValues->setDefaultValue(true);
    _pluginUseImageCopyForSource->setDefaultValue(false);
    _activateRGBSupport->setDefaultValue(true);
    _activateTransformConcatenationSupport->setDefaultValue(true);
    _unlicensedPlugins->setDefaultValue(0);

    // General/GPU rendering
    _nOpenGLContexts->setDefaultValue(2);
    _chainGPURenders->setDefaultValue(true);
    _preferMetalTextures->setDefaultValue(false);
    // enabled in GUI sessions, disabled in background renders (NatronRenderer)
    _gpuRendering->setDefaultValue( (int)eEnableOpenGLDisabledIfBackground );
    _gpuApiOrder->setDefaultValue( GPUApiList::defaultList() );

    // General/Projects setup
    _firstReadSetProjectFormat->setDefaultValue(true);
    _autoPreviewEnabledForNewProjects->setDefaultValue(true, 0);
    _fixPathsOnProjectPathChanged->setDefaultValue(true);
    //_enableMappingFromDriveLettersToUNCShareNames

    // General/Documentation
    _wwwServerPort->setDefaultValue(0);
#ifdef NATRON_DOCUMENTATION_ONLINE
    _documentationSource->setDefaultValue(0);
#endif

    // General/User Interface
    _notifyOnFileChange->setDefaultValue(true);
    _renderOnEditingFinished->setDefaultValue(false);
    _linearPickers->setDefaultValue(true, 0);
    _maxPanelsOpened->setDefaultValue(10, 0);
    _useCursorPositionIncrements->setDefaultValue(true);
    //_defaultLayoutFile
    _loadProjectsWorkspace->setDefaultValue(false);
    _enableConsoleWindow->setDefaultValue(false);

    // Color-Management
    //_ocioConfigKnob
    _warnOcioConfigKnobChanged->setDefaultValue(true);
    _ocioStartupCheck->setDefaultValue(true);
    //_customOcioConfigFile

    // Caching
    _aggressiveCaching->setDefaultValue(false);
    _maxRAMPercent->setDefaultValue(50, 0);
    _unreachableRAMPercent->setDefaultValue(10); // the free-RAM rule of MemoryPressureMonitor: alone where the system reports no memory pressure, between its signals elsewhere
    _maxViewerDiskCacheGB->setDefaultValue(5, 0);
    _maxDiskCacheNodeGB->setDefaultValue(10, 0);
    //_diskCachePath
    setCachingLabels();

    // Viewer
    _texturesMode->setDefaultValue(0, 0);
    _powerOf2Tiling->setDefaultValue(8, 0);
    _checkerboardTileSize->setDefaultValue(5);
    _checkerboardColor1->setDefaultValue(0.5, 0);
    _checkerboardColor1->setDefaultValue(0.5, 1);
    _checkerboardColor1->setDefaultValue(0.5, 2);
    _checkerboardColor1->setDefaultValue(0.5, 3);
    _checkerboardColor2->setDefaultValue(0., 0);
    _checkerboardColor2->setDefaultValue(0., 1);
    _checkerboardColor2->setDefaultValue(0., 2);
    _checkerboardColor2->setDefaultValue(0., 3);
    _autoWipe->setDefaultValue(true);
    _autoProxyWhenScrubbingTimeline->setDefaultValue(true);
    _autoProxyLevel->setDefaultValue(1);
    _viewerPanPastScreenEdge->setDefaultValue(true);
    _maximumNodeViewerUIOpened->setDefaultValue(2);
    _viewerNumberKeys->setDefaultValue(true);
    _viewerOverlaysPath->setDefaultValue(true);
    // on by default, like the shadows of Natron's own OpenGL overlays
    _drawSuiteShadows->setDefaultValue(true);

    // Nodegraph
    _autoScroll->setDefaultValue(false);
    _autoTurbo->setDefaultValue(false);
    _snapNodesToConnections->setDefaultValue(true);
    _connectionHintsWithoutModifier->setDefaultValue(false);
    _useBWIcons->setDefaultValue(false);
    _maxUndoRedoNodeGraph->setDefaultValue(20, 0);
    _disconnectedArrowLength->setDefaultValue(30);
    _hideOptionalInputsAutomatically->setDefaultValue(true);
    _useInputAForMergeAutoConnect->setDefaultValue(true);
    _singleClickOpensPanel->setDefaultValue(false);
    _usePluginIconsInNodeGraph->setDefaultValue(true);
    _useAntiAliasing->setDefaultValue(true);

    // Plugins
    _extraPluginPaths->setDefaultValue("", 0);
    _useStdOFXPluginsLocation->setDefaultValue(true);
    //_templatesPluginPaths
    _preferBundledPlugins->setDefaultValue(true);
    _loadBundledPlugins->setDefaultValue(true);

    // Python
    //_onProjectCreated;
    //_defaultOnProjectLoaded;
    //_defaultOnProjectSave;
    //_defaultOnProjectClose;
    //_defaultOnNodeCreated;
    //_defaultOnNodeDelete;
    //_loadPyPlugsFromPythonScript;
    _echoVariableDeclarationToPython->setDefaultValue(false);

    // Appearance
    _systemFontChoice->setDefaultValue(0);
    _fontSize->setDefaultValue(NATRON_FONT_SIZE_DEFAULT);
    _appearanceTheme->setDefaultValue(NATRON_APPEARANCE_THEME_DARK);
    //_qssFile
    //_defaultAppearanceVersion

    // Appearance/Main Window
    _sunkenColor->setDefaultValue(0.12, 0);
    _sunkenColor->setDefaultValue(0.12, 1);
    _sunkenColor->setDefaultValue(0.12, 2);
    _baseColor->setDefaultValue(0.19, 0);
    _baseColor->setDefaultValue(0.19, 1);
    _baseColor->setDefaultValue(0.19, 2);
    _raisedColor->setDefaultValue(0.28, 0);
    _raisedColor->setDefaultValue(0.28, 1);
    _raisedColor->setDefaultValue(0.28, 2);
    _selectionColor->setDefaultValue(0.95, 0);
    _selectionColor->setDefaultValue(0.54, 1);
    _selectionColor->setDefaultValue(0., 2);
    _textColor->setDefaultValue(0.78, 0);
    _textColor->setDefaultValue(0.78, 1);
    _textColor->setDefaultValue(0.78, 2);
    _altTextColor->setDefaultValue(0.71, 0);
    _altTextColor->setDefaultValue(0.71, 1);
    _altTextColor->setDefaultValue(0.71, 2);
    _timelinePlayheadColor->setDefaultValue(0.95, 0);
    _timelinePlayheadColor->setDefaultValue(0.54, 1);
    _timelinePlayheadColor->setDefaultValue(0., 2);
    _timelineBGColor->setDefaultValue(0, 0);
    _timelineBGColor->setDefaultValue(0, 1);
    _timelineBGColor->setDefaultValue(0., 2);
    _timelineBoundsColor->setDefaultValue(0.81, 0);
    _timelineBoundsColor->setDefaultValue(0.27, 1);
    _timelineBoundsColor->setDefaultValue(0.02, 2);
    _interpolatedColor->setDefaultValue(0.34, 0);
    _interpolatedColor->setDefaultValue(0.46, 1);
    _interpolatedColor->setDefaultValue(0.6, 2);
    _keyframeColor->setDefaultValue(0.08, 0);
    _keyframeColor->setDefaultValue(0.38, 1);
    _keyframeColor->setDefaultValue(0.97, 2);
    _trackerKeyframeColor->setDefaultValue(0.7, 0);
    _trackerKeyframeColor->setDefaultValue(0.78, 1);
    _trackerKeyframeColor->setDefaultValue(0.39, 2);
    _exprColor->setDefaultValue(0.7, 0);
    _exprColor->setDefaultValue(0.78, 1);
    _exprColor->setDefaultValue(0.39, 2);
    _cachedFrameColor->setDefaultValue(0.56, 0);
    _cachedFrameColor->setDefaultValue(0.79, 1);
    _cachedFrameColor->setDefaultValue(0.4, 2);
    _diskCachedFrameColor->setDefaultValue(0.27, 0);
    _diskCachedFrameColor->setDefaultValue(0.38, 1);
    _diskCachedFrameColor->setDefaultValue(0.25, 2);
    _sliderColor->setDefaultValue(0.33, 0);
    _sliderColor->setDefaultValue(0.45, 1);
    _sliderColor->setDefaultValue(0.44, 2);

    // Apprance/Curve Editor
    _curveEditorBGColor->setDefaultValue(0., 0);
    _curveEditorBGColor->setDefaultValue(0., 1);
    _curveEditorBGColor->setDefaultValue(0., 2);
    _gridColor->setDefaultValue(0.46, 0);
    _gridColor->setDefaultValue(0.84, 1);
    _gridColor->setDefaultValue(0.35, 2);
    _curveEditorScaleColor->setDefaultValue(0.26, 0);
    _curveEditorScaleColor->setDefaultValue(0.48, 1);
    _curveEditorScaleColor->setDefaultValue(0.2, 2);

    // Appearance/Dope Sheet
    _dopeSheetEditorBackgroundColor->setDefaultValue(0.208, 0);
    _dopeSheetEditorBackgroundColor->setDefaultValue(0.208, 1);
    _dopeSheetEditorBackgroundColor->setDefaultValue(0.208, 2);
    _dopeSheetEditorRootSectionBackgroundColor->setDefaultValue(0.204, 0);
    _dopeSheetEditorRootSectionBackgroundColor->setDefaultValue(0.204, 1);
    _dopeSheetEditorRootSectionBackgroundColor->setDefaultValue(0.204, 2);
    _dopeSheetEditorRootSectionBackgroundColor->setDefaultValue(0.2, 3);
    _dopeSheetEditorKnobSectionBackgroundColor->setDefaultValue(0.443, 0);
    _dopeSheetEditorKnobSectionBackgroundColor->setDefaultValue(0.443, 1);
    _dopeSheetEditorKnobSectionBackgroundColor->setDefaultValue(0.443, 2);
    _dopeSheetEditorKnobSectionBackgroundColor->setDefaultValue(0.2, 3);
    _dopeSheetEditorScaleColor->setDefaultValue(0.714, 0);
    _dopeSheetEditorScaleColor->setDefaultValue(0.718, 1);
    _dopeSheetEditorScaleColor->setDefaultValue(0.714, 2);
    _dopeSheetEditorGridColor->setDefaultValue(0.714, 0);
    _dopeSheetEditorGridColor->setDefaultValue(0.714, 1);
    _dopeSheetEditorGridColor->setDefaultValue(0.714, 2);

    // Appearance/Script Editor
    _curLineColor->setDefaultValue(0.35, 0);
    _curLineColor->setDefaultValue(0.35, 1);
    _curLineColor->setDefaultValue(0.35, 2);
    _keywordColor->setDefaultValue(0.7, 0);
    _keywordColor->setDefaultValue(0.7, 1);
    _keywordColor->setDefaultValue(0., 2);
    _operatorColor->setDefaultValue(0.78, 0);
    _operatorColor->setDefaultValue(0.78, 1);
    _operatorColor->setDefaultValue(0.78, 2);
    _braceColor->setDefaultValue(0.85, 0);
    _braceColor->setDefaultValue(0.85, 1);
    _braceColor->setDefaultValue(0.85, 2);
    _defClassColor->setDefaultValue(0.7, 0);
    _defClassColor->setDefaultValue(0.7, 1);
    _defClassColor->setDefaultValue(0., 2);
    _stringsColor->setDefaultValue(0.8, 0);
    _stringsColor->setDefaultValue(0.2, 1);
    _stringsColor->setDefaultValue(0., 2);
    _commentsColor->setDefaultValue(0.25, 0);
    _commentsColor->setDefaultValue(0.6, 1);
    _commentsColor->setDefaultValue(0.25, 2);
    _selfColor->setDefaultValue(0.7, 0);
    _selfColor->setDefaultValue(0.7, 1);
    _selfColor->setDefaultValue(0., 2);
    _numbersColor->setDefaultValue(0.25, 0);
    _numbersColor->setDefaultValue(0.8, 1);
    _numbersColor->setDefaultValue(0.9, 2);
    _scriptEditorFontChoice->setDefaultValue(0);
    _scriptEditorFontSize->setDefaultValue(NATRON_FONT_SIZE_DEFAULT);


    // Appearance/Node Graph
    _linkColor->setDefaultValue(0., 0);
    _linkColor->setDefaultValue(0., 1);
    _linkColor->setDefaultValue(0., 2);
    _linkWidth->setDefaultValue(kNodeGraphDefaultLinkWidth);
    _dotDiameter->setDefaultValue(15);
    _defaultNodeColor->setDefaultValue(0.7, 0);
    _defaultNodeColor->setDefaultValue(0.7, 1);
    _defaultNodeColor->setDefaultValue(0.7, 2);
    _defaultBackdropColor->setDefaultValue(0.45, 0);
    _defaultBackdropColor->setDefaultValue(0.45, 1);
    _defaultBackdropColor->setDefaultValue(0.45, 2);
    _defaultGeneratorColor->setDefaultValue(0.3, 0);
    _defaultGeneratorColor->setDefaultValue(0.5, 1);
    _defaultGeneratorColor->setDefaultValue(0.2, 2);
    _defaultReaderColor->setDefaultValue(0.7, 0);
    _defaultReaderColor->setDefaultValue(0.7, 1);
    _defaultReaderColor->setDefaultValue(0.7, 2);
    _defaultWriterColor->setDefaultValue(0.75, 0);
    _defaultWriterColor->setDefaultValue(0.75, 1);
    _defaultWriterColor->setDefaultValue(0., 2);
    _defaultColorGroupColor->setDefaultValue(0.48, 0);
    _defaultColorGroupColor->setDefaultValue(0.66, 1);
    _defaultColorGroupColor->setDefaultValue(1., 2);
    _defaultFilterGroupColor->setDefaultValue(0.8, 0);
    _defaultFilterGroupColor->setDefaultValue(0.5, 1);
    _defaultFilterGroupColor->setDefaultValue(0.3, 2);
    _defaultTransformGroupColor->setDefaultValue(0.7, 0);
    _defaultTransformGroupColor->setDefaultValue(0.3, 1);
    _defaultTransformGroupColor->setDefaultValue(0.1, 2);
    _defaultTimeGroupColor->setDefaultValue(0.7, 0);
    _defaultTimeGroupColor->setDefaultValue(0.65, 1);
    _defaultTimeGroupColor->setDefaultValue(0.35, 2);
    _defaultDrawGroupColor->setDefaultValue(0.75, 0);
    _defaultDrawGroupColor->setDefaultValue(0.75, 1);
    _defaultDrawGroupColor->setDefaultValue(0.75, 2);
    _defaultKeyerGroupColor->setDefaultValue(0., 0);
    _defaultKeyerGroupColor->setDefaultValue(1, 1);
    _defaultKeyerGroupColor->setDefaultValue(0., 2);
    _defaultChannelGroupColor->setDefaultValue(0.6, 0);
    _defaultChannelGroupColor->setDefaultValue(0.24, 1);
    _defaultChannelGroupColor->setDefaultValue(0.39, 2);
    _defaultMergeGroupColor->setDefaultValue(0.3, 0);
    _defaultMergeGroupColor->setDefaultValue(0.37, 1);
    _defaultMergeGroupColor->setDefaultValue(0.776, 2);
    _defaultViewsGroupColor->setDefaultValue(0.5, 0);
    _defaultViewsGroupColor->setDefaultValue(0.9, 1);
    _defaultViewsGroupColor->setDefaultValue(0.7, 2);
    _defaultDeepGroupColor->setDefaultValue(0., 0);
    _defaultDeepGroupColor->setDefaultValue(0., 1);
    _defaultDeepGroupColor->setDefaultValue(0.38, 2);
} // setDefaultValues

void
Settings::warnChangedKnobs(const std::vector<KnobI*>& knobs)
{
    bool didFontWarn = false;
    bool didOCIOWarn = false;
    bool didOFXCacheWarn = false;

    for (U32 i = 0; i < knobs.size(); ++i) {
        if ( ( ( knobs[i] == _fontSize.get() ) ||
               ( knobs[i] == _systemFontChoice.get() ) )
             && !didFontWarn ) {
            didFontWarn = true;
            Dialogs::warningDialog( tr("Font change").toStdString(),
                                    tr("Changing the font requires a restart of %1.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ).toStdString() );
        } else if ( ( ( knobs[i] == _ocioConfigKnob.get() ) ||
                      ( knobs[i] == _customOcioConfigFile.get() ) )
                    && !didOCIOWarn ) {
            didOCIOWarn = true;
            bool warnOcioChanged = _warnOcioConfigKnobChanged->getValue();
            if (warnOcioChanged) {
                bool stopAsking = false;
                Dialogs::warningDialog(tr("OCIO config changed").toStdString(),
                                       tr("The OpenColorIO configuration of the preferences is the one of new projects: "
                                          "the projects that exist keep their own (the OpenColorIO Configuration of the LUT "
                                          "page of the Project Settings).").toStdString(), &stopAsking);
                if (stopAsking) {
                    _warnOcioConfigKnobChanged->setValue(false);
                    saveSetting( _warnOcioConfigKnobChanged.get() );
                }
            }
        } else if ( knobs[i] == _texturesMode.get() ) {
            AppInstanceVec apps = appPTR->getAppInstances();
            for (AppInstanceVec::iterator it = apps.begin(); it != apps.end(); ++it) {
                std::list<ViewerInstance*> allViewers;
                (*it)->getProject()->getViewers(&allViewers);
                for (std::list<ViewerInstance*>::iterator it = allViewers.begin(); it != allViewers.end(); ++it) {
                    (*it)->renderCurrentFrame(true);
                }
            }
        } else if ( ( ( knobs[i] == _loadBundledPlugins.get() ) ||
                      ( knobs[i] == _preferBundledPlugins.get() ) ||
                      ( knobs[i] == _useStdOFXPluginsLocation.get() ) ||
                      ( knobs[i] == _extraPluginPaths.get() ) )
                    && !didOFXCacheWarn ) {
            didOFXCacheWarn = true;
            appPTR->clearPluginsLoadedCache(); // clear the cache for next restart
            Dialogs::warningDialog( tr("OpenFX plugins path changed").toStdString(),
                                    tr("The OpenFX plugins path change requires a restart of %1 to be effective.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ).toStdString() );
        }
    }
} // Settings::warnChangedKnobs

void
Settings::saveAllSettings()
{
    if ( !_saveSettings->getValue() ) {
        return;
    }
    const KnobsVec &knobs = getKnobs();
    std::vector<KnobI*> k( knobs.size() );

    for (U32 i = 0; i < knobs.size(); ++i) {
        k[i] = knobs[i].get();
    }
    saveSettings(k, false, true);
}

// The Enabled flag of a deprecated plug-in has its own key: a plug-in that becomes deprecated is disabled
// by default (Plugin::isActivated()), even if it was saved as enabled before, and the user may enable it (#171)
static QString
pluginEnabledKey(const Plugin* plugin,
                 const QString& pluginIDKey)
{
    return pluginIDKey + QString::fromUtf8( plugin->getIsDeprecated() ? "_deprecated_enabled" : "_enabled" );
}

void
Settings::restorePluginSettings()
{
    if ( isUsingDefaultSettings() ) {
        // --no-settings (and --test, which implies it): the plug-ins keep their defaults, and the
        // user's plug-in preferences are neither read nor written
        return;
    }
    const PluginsMap& plugins = appPTR->getPluginsList();
    NatronQSettings settings;

    for (PluginsMap::const_iterator it = plugins.begin(); it != plugins.end(); ++it) {
        if ( it->first.empty() ) {
            continue;
        }
        assert(it->second.size() > 0);

        for (PluginVersionsOrdered::const_reverse_iterator itver = it->second.rbegin(); itver != it->second.rend(); ++itver) {
            Plugin* plugin  = *itver;
            assert(plugin);

            if ( plugin->getIsForInternalUseOnly() ) {
                continue;
            }


            {
                QString pluginIDKey = plugin->getPluginID() + QString::fromUtf8("_") + QString::number( plugin->getMajorVersion() ) + QString::fromUtf8("_") + QString::number( plugin->getMinorVersion() );
                QString enabledKey = pluginEnabledKey(plugin, pluginIDKey);
                if ( settings.contains(enabledKey) ) {
                    bool enabled = settings.value(enabledKey).toBool();
                    plugin->setActivated(enabled);
                } else {
                    settings.setValue( enabledKey, plugin->isActivated() );
                }

                QString rsKey = pluginIDKey + QString::fromUtf8("_rs");
                if ( settings.contains(rsKey) ) {
                    bool renderScaleEnabled = settings.value(rsKey).toBool();
                    plugin->setRenderScaleEnabled(renderScaleEnabled);
                } else {
                    settings.setValue( rsKey, plugin->isRenderScaleEnabled() );
                }

                QString mtKey = pluginIDKey + QString::fromUtf8("_mt");
                if ( settings.contains(mtKey) ) {
                    bool multiThreadingEnabled = settings.value(mtKey).toBool();
                    plugin->setMultiThreadingEnabled(multiThreadingEnabled);
                } else {
                    settings.setValue( mtKey, plugin->isMultiThreadingEnabled() );
                }
            }
        }
    }
} // Settings::restorePluginSettings

void
Settings::savePluginsSettings()
{
    const PluginsMap& plugins = appPTR->getPluginsList();
    NatronQSettings settings;

    for (PluginsMap::const_iterator it = plugins.begin(); it != plugins.end(); ++it) {
        assert(it->second.size() > 0);

        for (PluginVersionsOrdered::const_reverse_iterator itver = it->second.rbegin(); itver != it->second.rend(); ++itver) {
            Plugin* plugin  = *itver;
            assert(plugin);

            QString pluginID = plugin->getPluginID() + QString::fromUtf8("_") + QString::number( plugin->getMajorVersion() ) + QString::fromUtf8("_") + QString::number( plugin->getMinorVersion() );
            QString enabledKey = pluginEnabledKey(plugin, pluginID);
            settings.setValue( enabledKey, plugin->isActivated() );

            QString rsKey = pluginID + QString::fromUtf8("_rs");
            settings.setValue( rsKey, plugin->isRenderScaleEnabled() );

            QString mtKey = pluginID + QString::fromUtf8("_mt");
            settings.setValue(mtKey, plugin->isMultiThreadingEnabled());
        }
    }
}

void
Settings::setSaveSettings(bool v)
{
    _saveSettings->setValue(v);
}

bool
Settings::getSaveSettings() const
{
    return _saveSettings->getValue();
}

void
Settings::saveSettings(const std::vector<KnobI*>& knobs,
                       bool doWarnings,
                       bool pluginSettings)
{
    if ( !_saveSettings->getValue() ) {
        return;
    }
    if (pluginSettings) {
        savePluginsSettings();
    }
    std::vector<KnobI*> changedKnobs;
    NatronQSettings settings;

    settings.setValue(QString::fromUtf8(kQSettingsSoftwareMajorVersionSettingName), NATRON_VERSION_MAJOR);
    for (U32 i = 0; i < knobs.size(); ++i) {
        if ( _sessionOnlyKnobs.count(knobs[i]) ) {
            continue; // an answer given by --no-dialogs, not by the user
        }
        KnobStringBase* isString = dynamic_cast<KnobStringBase*>(knobs[i]);
        KnobIntBase* isInt = dynamic_cast<KnobIntBase*>(knobs[i]);
        KnobChoice* isChoice = dynamic_cast<KnobChoice*>(knobs[i]);
        KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase*>(knobs[i]);
        KnobBoolBase* isBool = dynamic_cast<KnobBoolBase*>(knobs[i]);

        const std::string& name = knobs[i]->getName();
        for (int j = 0; j < knobs[i]->getDimension(); ++j) {
            QString dimensionName;
            if (knobs[i]->getDimension() > 1) {
                dimensionName =  QString::fromUtf8( name.c_str() ) + QLatin1Char('.') + QString::fromUtf8( knobs[i]->getDimensionName(j).c_str() );
            } else {
                dimensionName = QString::fromUtf8( name.c_str() );
            }
            try {
                if (isString) {
                    QString old = settings.value(dimensionName).toString();
                    QString newValue = QString::fromUtf8( isString->getValue(j).c_str() );
                    if (old != newValue) {
                        changedKnobs.push_back(knobs[i]);
                    }
                    settings.setValue( dimensionName, QVariant(newValue) );
                } else if (isInt) {
                    if (isChoice) {
                        ///For choices,serialize the choice name instead
                        int newIndex = isChoice->getValue(j);
                        const std::vector<ChoiceOption> entries = isChoice->getEntries_mt_safe();
                        if ( newIndex < (int)entries.size() ) {
                            QString oldValue = settings.value(dimensionName).toString();
                            QString newValue = QString::fromUtf8( entries[newIndex].id.c_str());
                            if (oldValue != newValue) {
                                changedKnobs.push_back(knobs[i]);
                            }
                            settings.setValue( dimensionName, QVariant(newValue) );
                        }
                    } else {
                        int newValue = isInt->getValue(j);
                        int oldValue = settings.value( dimensionName, QVariant(std::numeric_limits<int>::min()) ).toInt();
                        if (newValue != oldValue) {
                            changedKnobs.push_back(knobs[i]);
                        }
                        settings.setValue( dimensionName, QVariant(newValue) );
                    }
                } else if (isDouble) {
                    double newValue = isDouble->getValue(j);
                    double oldValue = settings.value( dimensionName, QVariant(std::numeric_limits<int>::min()) ).toDouble();
                    if (newValue != oldValue) {
                        changedKnobs.push_back(knobs[i]);
                    }
                    settings.setValue( dimensionName, QVariant(newValue) );
                } else if (isBool) {
                    bool newValue = isBool->getValue(j);
                    bool oldValue = settings.value(dimensionName).toBool();
                    if (newValue != oldValue) {
                        changedKnobs.push_back(knobs[i]);
                    }
                    settings.setValue( dimensionName, QVariant(newValue) );
                } else {
                    assert(false);
                }
            } catch (std::logic_error&) {
                // ignore
            }
        } // for (int j = 0; j < knobs[i]->getDimension(); ++j) {
    } // for (U32 i = 0; i < knobs.size(); ++i) {

    if (doWarnings) {
        warnChangedKnobs(changedKnobs);
    }
} // saveSettings

void
Settings::restoreKnobsFromSettings(const std::vector<KnobI*>& knobs)
{
    NatronQSettings settings;
    // the values of the file: an Appearance colour read doesn't select the Custom theme; whether the file has a theme
    // and colours, for restoreAppearanceTheme() (a file of Natron 2.5 has colours and no theme)
    const bool loading = _loadingSettings;
    _loadingSettings = true;
    _settingsFileHasTheme = settings.contains( QString::fromUtf8( _appearanceTheme->getName().c_str() ) );
    _settingsFileHasColors = false;
    for (KnobColor* knob : getAppearanceColorKnobs()) {
        _settingsFileHasColors = _settingsFileHasColors ||
                                 settings.contains( QString::fromStdString( knob->getName() + "." + knob->getDimensionName(0) ) );
    }

    for (U32 i = 0; i < knobs.size(); ++i) {
        KnobStringBase* isString = dynamic_cast<KnobStringBase*>(knobs[i]);
        KnobIntBase* isInt = dynamic_cast<KnobIntBase*>(knobs[i]);
        KnobChoice* isChoice = dynamic_cast<KnobChoice*>(knobs[i]);
        KnobDoubleBase* isDouble = dynamic_cast<KnobDoubleBase*>(knobs[i]);
        KnobBoolBase* isBool = dynamic_cast<KnobBoolBase*>(knobs[i]);

        const std::string& name = knobs[i]->getName();

        for (int j = 0; j < knobs[i]->getDimension(); ++j) {
            std::string dimensionName = knobs[i]->getDimension() > 1 ? name + '.' + knobs[i]->getDimensionName(j) : name;
            QString qDimName = QString::fromUtf8( dimensionName.c_str() );

            if ( settings.contains(qDimName) ) {
                if (isString) {
                    isString->setValue(settings.value(qDimName).toString().toStdString(), ViewSpec::all(), j);
                } else if (isInt) {
                    if (isChoice) {
                        ///For choices,serialize the choice name instead
                        std::string value = settings.value(qDimName).toString().toStdString();
                        // Settings saved before 2.6 name the VEGAS host entry by its old Sony ID.
                        if ( (value == kOfxSonyVegasHostName) && (isChoice == _hostName.get()) ) {
                            value = kOfxVegasProHostName;
                        }
                        const std::vector<ChoiceOption> entries = isChoice->getEntries_mt_safe();
                        int found = -1;

                        for (U32 k = 0; k < entries.size(); ++k) {
                            if (entries[k].id == value) {
                                found = (int)k;
                                break;
                            }
                        }

                        if (found >= 0) {
                            isChoice->setValue(found, ViewSpec::all(), j);
                        }
                        if ( isChoice == _ocioConfigKnob.get() ) {
                            // A configuration that is not installed (Natron 2.5's default, blender, which 2.6 no
                            // longer bundles): the knob keeps its default, the saved name stays in the settings
                            // (not saved over) until the user selects another configuration, and the user is told
                            // (doOCIOStartupCheckIfNeeded(), restoreSettings()).
                            if ( (found < 0) && !value.empty() ) {
                                _missingOcioConfig = value;
                                _sessionOnlyKnobs.insert(isChoice);
                            } else if ( !_missingOcioConfig.empty() ) {
                                _missingOcioConfig.clear();
                                _sessionOnlyKnobs.erase(isChoice);
                            }
                        }
                    } else {
                        isInt->setValue(settings.value(qDimName).toInt(), ViewSpec::all(), j);
                    }
                } else if (isDouble) {
                    isDouble->setValue(settings.value(qDimName).toDouble(), ViewSpec::all(), j);
                } else if (isBool) {
                    isBool->setValue(settings.value(qDimName).toBool(), ViewSpec::all(), j);
                } else {
                    assert(false);
                }
            }
        }
    }
    _loadingSettings = loading;
} // Settings::restoreKnobsFromSettings

void
Settings::restoreKnobsFromSettings(const KnobsVec& knobs)
{
    std::vector<KnobI*> k( knobs.size() );

    for (U32 i = 0; i < knobs.size(); ++i) {
        k[i] = knobs[i].get();
    }
    restoreKnobsFromSettings(k);
}

void
Settings::restoreSettings(bool useDefault)
{
    _restoringSettings = true;
    _usingDefaultSettings = useDefault;

    // call restoreKnobsFromSettings only if --no-settings is not part of the command-line arguments
    if (!useDefault) {
        const KnobsVec& knobs = getKnobs();
        restoreKnobsFromSettings(knobs);
    }

    if (!_ocioRestored) {
        // once, also without settings (onKnobValueChanged() doesn't load it while the settings are restored, so that
        // a configuration that fails is reported once)
        tryLoadOpenColorIOConfig();
    }
    // the user interface tells it in doOCIOStartupCheckIfNeeded(), once its window exists
    if ( isMissingOcioConfigReported() && appPTR->isBackground() ) {
        // one line, printed at every start of a background process (render farm logs)
        Dialogs::warningDialog( "OpenColorIO", getMissingOcioConfigLine().toStdString() );
    }

    // Restore the OpenGL devices
    {
        QString missingGLError;
        const bool hasGL = appPTR->hasOpenGLForRequirements(eOpenGLRequirementsTypeRendering, &missingGLError);
        if ( appPTR->getOpenGLRenderers().empty() || !hasGL ) {
            if ( missingGLError.isEmpty() ) {
                gpuKnobs(GPUApi::OpenGL).active->setValue( tr("OpenGL rendering disabled: No device meeting %1 requirements could be found.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ).toStdString() );
            } else {
                gpuKnobs(GPUApi::OpenGL).active->setValue( missingGLError.toStdString() );
            }
        } else {
            restoreGPUDevices(GPUApi::OpenGL);
        }
    }
    // and those of the other GPU APIs
    for (GPUApi api : gpuApis()) {
        if (api != GPUApi::OpenGL) {
            restoreGPUDevices(api);
        }
    }

    refreshTexturesModeVisibility();

    _settingsExisted = false;
    try {
        _settingsExisted = _natronSettingsExist->getValue();

        if (!_settingsExisted && !useDefault) {
            _natronSettingsExist->setValue(true);
            saveSetting( _natronSettingsExist.get() );
        }

        int appearanceVersion = _defaultAppearanceVersion->getValue();
        if ( _settingsExisted && (appearanceVersion < NATRON_DEFAULT_APPEARANCE_VERSION) ) {
            _defaultAppearanceOutdated = true;
            _defaultAppearanceVersion->setValue(NATRON_DEFAULT_APPEARANCE_VERSION);
            // --no-dialogs: the question about the new appearance is not shown, ask it next time
            if ( !appPTR->isDialogsDisabled() ) {
                saveSetting( _defaultAppearanceVersion.get() );
            }
        }

        appPTR->setNThreadsPerEffect( getNumberOfThreadsPerEffect() );
        appPTR->setNThreadsToRender( getNumberOfThreads() );
        appPTR->setUseThreadPool( _useThreadPool->getValue() );
        appPTR->setPluginsUseInputImageCopyToRender( _pluginUseImageCopyForSource->getValue() );
    } catch (std::logic_error&) {
        // ignore
    }

    restoreAppearanceTheme( appPTR->getSystemColorScheme() );

    _restoringSettings = false;
} // restoreSettings

void
Settings::onGPURenderingChanged()
{
    // the idle device memory of the finished renders; when an API no longer renders, its Devices too, so that those of
    // the renders still running go, with the buffers they give back, when these renders end. (A plug-in or a node whose
    // own order has the API, or that can't render on the CPU, creates them again.)
    const GPUApiOrder order = GPUApiList::order(getGPUApiOrder(), true);
    for (GPUApi api : gpuApis()) {
        if ( GPUApiBackend* backend = appPTR->getGPUBackend(api) ) {
            backend->trimBufferPools();
            if ( !isGPURenderingEnabled(api) || !order.allows(api) ) {
                backend->dropDevices();
            }
        }
    }
}

void
Settings::restoreAppearanceTheme(SystemColorScheme scheme)
{
    // a settings file of Natron 2.5 has no theme. This version saves the theme once it is chosen, and the colours can
    // be changed only with Custom, so a file with colours other than the default ones (of this version or of 2.5) and
    // no theme is of 2.5: Custom, its colours; otherwise Dark, the default theme, and the colours at a default of 2.5
    // take the current one.
    _systemColorScheme = scheme;
    // the file last read (restoreKnobsFromSettings()), once: none read (--no-settings, no file) keeps the theme
    const bool fileOf25 = !_settingsFileHasTheme && _settingsFileHasColors;
    _settingsFileHasTheme = _settingsFileHasColors = false;
    if (!fileOf25) {
        updateAppearanceColorsEnabled();

        return;
    }
    const std::vector<KnobColor*> colors = getAppearanceColorKnobs();
    // the defaults of Natron 2.5 that changed since, which a file of 2.5 may hold (it saved every preference after
    // Restore Defaults, or from natron.settings.saveSettings()): each entry is a default colour of 2.5, a grey
    struct Natron25Default
    {
        const char* name;
        double value;
    };
    static const Natron25Default natron25Defaults[] = {
        { "unmodifiedText", 0.6 }, // 0.71 since 2.6, readable on the fields of the Dark theme
    };
    // the 8-bit colours of the interface: values within half a step are the same colour (a saved value comes back
    // rounded to its text)
    const double tolerance = 0.5 / 255.;
    bool isDefault = true;
    std::vector<KnobColor*> withOldDefault; // the colours at a default of 2.5, reset to the current one with Dark
    for (KnobColor* knob : colors) {
        const Natron25Default* old = nullptr;
        for (const Natron25Default& d : natron25Defaults) {
            if (knob->getName() == d.name) {
                old = &d;
            }
        }
        bool atOldDefault = old != nullptr;
        for (int j = 0; j < knob->getDimension(); ++j) {
            const double value = knob->getValue(j);
            const bool atDefault = std::abs( value - knob->getDefaultValue(j) ) <= tolerance;
            // the alpha of a colour kept its default
            const bool atOld = old && ( atDefault || (std::abs(value - old->value) <= tolerance) );
            atOldDefault = atOldDefault && atOld;
            isDefault = isDefault && (atDefault || atOld);
        }
        if (atOldDefault) {
            withOldDefault.push_back(knob);
        }
    }
    const bool restoring = _restoringSettings;
    _restoringSettings = true; // the interface is styled after the settings are restored
    if (isDefault) {
        for (KnobColor * knob : withOldDefault) {
            for (int j = 0; j < knob->getDimension(); ++j) {
                knob->resetToDefaultValue(j);
            }
        }
    }
    _appearanceTheme->setValue(isDefault ? NATRON_APPEARANCE_THEME_DARK : NATRON_APPEARANCE_THEME_CUSTOM);
    _restoringSettings = restoring;
    updateAppearanceColorsEnabled();
}

// The built-in configs of OpenColorIO ("ocio://default" since 2.2, "ocio://studio-config-latest" since 2.3) are not
// files: the plug-ins give the URI to OCIO::Config::CreateFromFile(), which resolves it.
static bool
isOcioBuiltinConfigUri(const QString& config)
{
    return config.startsWith( QString::fromUtf8("ocio://") );
}

// The message that tells how to install the blender configuration, which Natron 2.5 used by default and this version
// doesn't bundle
static QString
blenderOcioConfigInstallHint()
{
    return Settings::tr("The blender OpenColorIO configuration is not bundled with this version of %1: "
                        "download and unzip %2, and select the config.ocio file of its blender folder.")
           .arg( QString::fromUtf8(NATRON_APPLICATION_NAME), Settings::getBlenderOcioConfigUrl() );
}

std::string
Settings::getOcioConfigForNewProjects() const
{
    if ( !_ocioEnvAtStartup.isEmpty() ) {
        return ocioConfigName(_ocioEnvAtStartup);
    }
    // "Custom config" (also the default, without the bundled configurations)
    if ( _customOcioConfigFile->isEnabled(0) ) {
        try {
            return ocioConfigName( QString::fromUtf8( _customOcioConfigFile->getValue().c_str() ) );
        } catch (...) {
            return std::string();
        }
    }

    return _ocioConfigKnob->getActiveEntry().id;
}

QString
Settings::resolveOcioConfig(const std::string& config,
                            Project* project,
                            QString* error) const
{
    assert(error);
    error->clear();
    const QString str = QString::fromUtf8( config.c_str() );
    if ( str.isEmpty() ) {
        return QString();
    }
    if ( isOcioBuiltinConfigUri(str) ) {
        return str;
    }
    // A name, as the menu of the preferences lists the bundled configurations (a path has a folder or the .ocio
    // extension; [Name] is a project path)
    if ( !str.contains( QLatin1Char('/') ) && !str.contains( QLatin1Char('\\') ) && !str.contains( QLatin1Char('[') ) &&
         !str.endsWith( QString::fromUtf8(".ocio") ) ) {
        const QString configsDir = getDefaultOcioConfigsDir();
        if ( configsDir.isEmpty() ) {
            qDebug() << "Attempt to read an OpenColorIO configuration but none of the configuration directories"
                     << getDefaultOcioConfigPaths() << "exists.";
            if (str == QString::fromUtf8(NATRON_OCIO_BLENDER_CONFIG_NAME)) {
                *error = blenderOcioConfigInstallHint();
            }

            return QString();
        }
        // the .ocio config file in the folder of the configurations, or the config.ocio file of its subfolder
        const QDir dir(configsDir);
        if ( dir.exists( str + QString::fromUtf8(".ocio") ) ) {
            return dir.absoluteFilePath( str + QString::fromUtf8(".ocio") );
        }
        const QDir subDir( configsDir + QDir::separator() + str );
        if ( subDir.exists( QString::fromUtf8("config.ocio") ) ) {
            return subDir.absoluteFilePath( QString::fromUtf8("config.ocio") );
        }
        *error = tr("%1: No such file or directory.").arg( subDir.absoluteFilePath( QString::fromUtf8("config.ocio") ) );
        if (str == QString::fromUtf8(NATRON_OCIO_BLENDER_CONFIG_NAME)) {
            *error += QLatin1Char('\n');
            *error += blenderOcioConfigInstallHint();
        }

        return QString();
    }
    std::string path = config;
    if (project) {
        project->canonicalizePath(path); // [Name]/... and a path relative to [Project]
    }
    const QString file = QString::fromUtf8( path.c_str() );
    if ( !QFile::exists(file) ) {
        *error = tr("%1: No such file.").arg(file);
        if ( QDir::fromNativeSeparators(file).endsWith( QString::fromUtf8("/" NATRON_OCIO_BLENDER_CONFIG_NAME "/config.ocio") ) ) {
            // e.g. the blender configuration of an earlier installation, which this version doesn't bundle
            *error += QLatin1Char('\n');
            *error += blenderOcioConfigInstallHint();
        }

        return QString();
    }

    return file;
} // Settings::resolveOcioConfig

std::string
Settings::ocioConfigName(const QString& file) const
{
    const QString configsDir = getDefaultOcioConfigsDir();
    if ( !configsDir.isEmpty() && !file.isEmpty() && !isOcioBuiltinConfigUri(file) ) {
        const QFileInfo info(file);
        const QString canonicalConfigsDir = QDir(configsDir).canonicalPath();
        // <configs>/<name>/config.ocio, or <configs>/<name>.ocio
        if ( ( info.fileName() == QString::fromUtf8("config.ocio") ) &&
             ( QFileInfo( info.absolutePath() ).dir().canonicalPath() == canonicalConfigsDir ) ) {
            return info.dir().dirName().toStdString();
        }
        if ( ( info.suffix() == QString::fromUtf8("ocio") ) && ( info.dir().canonicalPath() == canonicalConfigsDir ) ) {
            return info.completeBaseName().toStdString();
        }
    }

    return file.toStdString();
}

bool
Settings::isSameOcioConfig(const QString& a,
                           const QString& b)
{
    if (a == b) {
        return true;
    }
    if ( a.isEmpty() || b.isEmpty() || isOcioBuiltinConfigUri(a) || isOcioBuiltinConfigUri(b) ) {
        return false;
    }
    const QString canonicalA = QFileInfo(a).canonicalFilePath();

    return !canonicalA.isEmpty() && ( canonicalA == QFileInfo(b).canonicalFilePath() );
}

bool
Settings::isBlenderOcioConfig(const QString& file) const
{
    return ( ocioConfigName(file) == NATRON_OCIO_BLENDER_CONFIG_NAME ) ||
           QDir::fromNativeSeparators(file).endsWith( QString::fromUtf8("/" NATRON_OCIO_BLENDER_CONFIG_NAME "/config.ocio") );
}

// OCIO belongs to the process: every open project gets the [OCIO] path of the new configuration
// (AppManager::onOCIOConfigPathChanged()), and the OpenColorIO nodes made afterwards in any of them use it. Natron
// changes it only until the first OpenColorIO node is made (Project::useOcioConfig()): setting it on the main thread
// would otherwise race with the plug-ins' getenv() in render threads.
void
Settings::setCurrentOcioConfig(const QString& configFile)
{
#ifdef DEBUG
    qDebug() << "setting OCIO=" << configFile;
#endif
    std::string stdConfigFile = configFile.toStdString();
    // (in the wide environment on Windows: see ocioEnvAtStartup())
    ProcInfo::putenv_wrapper(NATRON_OCIO_ENV_VAR_NAME, stdConfigFile);
    ProcInfo::putenv_wrapper(NATRON_OCIO_SET_BY_NATRON_ENV_VAR_NAME, '=' + stdConfigFile);

    std::string configPath;
    // a built-in config has no folder: the projects keep the value of their [OCIO] path variable
    // (Project::onOCIOConfigPathChanged())
    if ( !isOcioBuiltinConfigUri(configFile) ) {
        // without its final "/", except a root's ("" would keep the previous [OCIO], see
        // Project::onOCIOConfigPathChanged(), and "D:" is the current folder of drive D); a final backslash stays,
        // as in 2.5, whose values in the folder of OCIO=C:\ocio\config.ocio are [OCIO]luts/a.cube
        configPath = SequenceParsing::removePath(stdConfigFile);
        if ( !configPath.empty() && (configPath[configPath.size() - 1] == '/') && !StrUtils::isRootFolder(configPath) ) {
            configPath.erase(configPath.size() - 1, 1);
        }
    }
    appPTR->onOCIOConfigPathChanged(configPath);
}

// The configuration of the session when Natron starts: the OCIO environment variable at startup if it was set, else
// the configuration of the preferences, which new projects get. A project then uses its own (Project::useOcioConfig()).
bool
Settings::tryLoadOpenColorIOConfig()
{
    QString configFile = _ocioEnvAtStartup;
    if ( !configFile.isEmpty() ) {
        // the OCIO environment variable overrides everything
        if ( !isOcioBuiltinConfigUri(configFile) && !QFile::exists(configFile) )  {
            QString error = tr("%1: No such file.").arg(configFile);
            if ( QDir::fromNativeSeparators(configFile).endsWith( QString::fromUtf8("/" NATRON_OCIO_BLENDER_CONFIG_NAME "/config.ocio") ) ) {
                error += QLatin1Char('\n');
                error += blenderOcioConfigInstallHint();
            }
            Dialogs::errorDialog( "OpenColorIO", error.toStdString() );

            return false;
        }
    } else {
        // the custom config, or the bundled configuration of the menu
        QString error;
        configFile = resolveOcioConfig(getOcioConfigForNewProjects(), NULL, &error);
        if ( configFile.isEmpty() ) {
            if ( !error.isEmpty() ) {
                Dialogs::errorDialog( "OpenColorIO", error.toStdString() );
            }

            return false;
        }
    }
    _ocioRestored = true;
    setCurrentOcioConfig(configFile);

    return true;
} // tryLoadOpenColorIOConfig

// The configuration of the preferences is the one of new projects: the projects keep theirs, except a new project that
// is still empty, which takes the new one (e.g. after the startup check, doOCIOStartupCheckIfNeeded())
void
Settings::onOcioConfigPreferenceChanged()
{
    if (_restoringSettings) {
        // restoreSettings() loads the configuration once, after both knobs are set
        return;
    }
    if ( _ocioEnvAtStartup.isEmpty() ) {
        QString error;
        const std::string config = getOcioConfigForNewProjects();
        if ( !config.empty() && resolveOcioConfig(config, NULL, &error).isEmpty() && !error.isEmpty() ) {
            Dialogs::errorDialog( "OpenColorIO", error.toStdString() );
        }
    }
    const AppInstanceVec apps = appPTR->getAppInstances();
    for (AppInstanceVec::const_iterator it = apps.begin(); it != apps.end(); ++it) {
        const ProjectPtr project = (*it)->getProject();
        if ( project && project->isNewAndEmpty() ) {
            project->setOcioConfigOfNewProject();
        }
    }
}

bool
Settings::onKnobValueChanged(KnobI* k,
                             ValueChangedReasonEnum reason,
                             double /*time*/,
                             ViewSpec /*view*/,
                             bool /*originatedFromMainThread*/)
{
    Q_EMIT settingChanged(k);
    bool ret = true;

    // the colours of the Appearance pages are those that the interface uses only with the Custom theme
    const bool customAppearance = ( effectiveAppearanceTheme() == NATRON_APPEARANCE_THEME_CUSTOM );
    if ( k == _appearanceTheme.get() ) {
        updateAppearanceColorsEnabled();
        if (!_restoringSettings) {
            refreshAppearance();
        }
    } else if ( ( (k == _appearanceStartFromDark.get()) || (k == _appearanceStartFromLight.get()) ) &&
                !_restoringSettings && !_loadingSettings && (reason != eValueChangedReasonRestoreDefault) ) {
        startCustomThemeFrom( (k == _appearanceStartFromDark.get()) ? NATRON_APPEARANCE_THEME_DARK : NATRON_APPEARANCE_THEME_LIGHT );
    } else if ( !customAppearance && !_restoringSettings && !_loadingSettings && (reason != eValueChangedReasonRestoreDefault) &&
                dynamic_cast<KnobColor*>(k) ) {
        // a colour set while the theme is Dark, Light or System (from Python: the Preferences window shows it disabled)
        // selects Custom, whose colours are the stored ones, this one included: a theme change like any other
        const std::vector<KnobColor*> colors = getAppearanceColorKnobs();
        if ( std::find( colors.begin(), colors.end(), dynamic_cast<KnobColor*>(k) ) != colors.end() ) {
            _appearanceTheme->setValue(NATRON_APPEARANCE_THEME_CUSTOM);
        }
    }

    GPUApi deviceApi = GPUApi::OpenGL;
    const bool isDeviceKnob = isGPUDeviceKnob(k, &deviceApi);
    if ( (reason == eValueChangedReasonUserEdited) && !isDeviceKnob ) {
        _sessionOnlyKnobs.erase(k); // the user chose this value: save it (the device checkboxes: <api>Devices is)
    }
    if ( (k == _ocioConfigKnob.get()) && !_missingOcioConfig.empty() ) {
        // another configuration was chosen (by the user, Python or init.py): it replaces the missing one, and is saved
        // (restoreKnobsFromSettings() changes the knob only when the saved one is installed, and handles it)
        _missingOcioConfig.clear();
        _sessionOnlyKnobs.erase(k);
    }

    if ( k == _maxViewerDiskCacheGB.get() ) {
        if (!_restoringSettings) {
            appPTR->setApplicationsCachesMaximumViewerDiskSpace( getMaximumViewerDiskCacheSize() );
        }
    } else if ( k == _maxDiskCacheNodeGB.get() ) {
        if (!_restoringSettings) {
            appPTR->setApplicationsCachesMaximumDiskSpace( getMaximumDiskCacheNodeSize() );
        }
    } else if ( k == _maxRAMPercent.get() ) {
        if (!_restoringSettings) {
            appPTR->setApplicationsCachesMaximumMemoryPercent( getRamMaximumPercent() );
        }
        setCachingLabels();
    } else if ( k == _diskCachePath.get() ) {
        // --cache-dir, then the environment variable, take precedence over the preference (#1265, #2276, see
        // AppManager::chooseDiskCacheLocation()): don't overwrite them
        appPTR->refreshDiskCacheLocation();
    } else if ( k == _wipeDiskCache.get() ) {
        if ( !appPTR->wipeAndCreateDiskCacheStructure() ) {
            Dialogs::warningDialog( tr("Wipe Disk Cache").toStdString(),
                                    tr("The disk cache folder is used by another %1 process, so its files were not deleted: "
                                       "only the cache entries of this process were removed. Quit the other %1 processes "
                                       "(including the background renders), then wipe the disk cache again.")
                                    .arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ).toStdString() );
        }
    } else if ( k == _numberOfThreads.get() ) {
        int nbThreads = getNumberOfThreads();
        appPTR->setNThreadsToRender(nbThreads); // also sizes the global thread pool
        if (nbThreads == -1) {
            appPTR->abortAnyProcessing();
        }
    } else if ( k == _nThreadsPerEffect.get() ) {
        appPTR->setNThreadsPerEffect( getNumberOfThreadsPerEffect() );
    } else if ( k == _ocioConfigKnob.get() ) {
        if (_ocioConfigKnob->getActiveEntry().id == NATRON_CUSTOM_OCIO_CONFIG_NAME) {
            _customOcioConfigFile->setAllDimensionsEnabled(true);
        } else {
            _customOcioConfigFile->setAllDimensionsEnabled(false);
        }
        onOcioConfigPreferenceChanged();
    } else if ( k == _useThreadPool.get() ) {
        bool useTP = _useThreadPool->getValue();
        appPTR->setUseThreadPool(useTP);
    } else if ( k == _customOcioConfigFile.get() ) {
        if ( _customOcioConfigFile->isEnabled(0) ) {
            onOcioConfigPreferenceChanged();
            // No warning here: the file is not saved yet (#841). warnChangedKnobs() gives it when the preferences
            // are saved.
        }
    } else if ( k == _maxUndoRedoNodeGraph.get() ) {
        appPTR->setUndoRedoStackLimit( _maxUndoRedoNodeGraph->getValue() );
    } else if ( k == _maxPanelsOpened.get() ) {
        appPTR->onMaxPanelsOpenedChanged( _maxPanelsOpened->getValue() );
    } else if ( k == _queueRenders.get() ) {
        appPTR->onQueueRendersChanged( _queueRenders->getValue() );
    } else if ( ( k == _checkerboardTileSize.get() ) || ( k == _checkerboardColor1.get() ) || ( k == _checkerboardColor2.get() ) ) {
        appPTR->onCheckerboardSettingsChanged();
    } else if ( k == _powerOf2Tiling.get() && !_restoringSettings) {
        appPTR->onViewerTileCacheSizeChanged();
    } else if ( k == _texturesMode.get() &&  !_restoringSettings) {
         appPTR->onViewerTileCacheSizeChanged();
    } else if ( ( k == _hideOptionalInputsAutomatically.get() ) && !_restoringSettings && (reason == eValueChangedReasonUserEdited) ) {
        appPTR->toggleAutoHideGraphInputs();
    } else if ( k == _autoProxyWhenScrubbingTimeline.get() ) {
        _autoProxyLevel->setSecret( !_autoProxyWhenScrubbingTimeline->getValue() );
    } else if ( ( k == _drawSuiteShadows.get() ) && !_restoringSettings ) {
        // the overlays drawn with the DrawSuite get or lose their shadows
        const AppInstanceVec& apps = appPTR->getAppInstances();
        for (AppInstanceVec::const_iterator it = apps.begin(); it != apps.end(); ++it) {
            (*it)->redrawAllViewers();
        }
    } else if ( !_restoringSettings && customAppearance &&
                ( ( k == _sunkenColor.get() ) ||
                  ( k == _baseColor.get() ) ||
                  ( k == _raisedColor.get() ) ||
                  ( k == _selectionColor.get() ) ||
                  ( k == _textColor.get() ) ||
                  ( k == _altTextColor.get() ) ||
                  ( k == _exprColor.get() ) ||
                  ( k == _interpolatedColor.get() ) ||
                  ( k == _keyframeColor.get() ) ) ) {
        // the colours of the application stylesheet and palette (Gui::loadStyleSheet())
        appPTR->reloadStylesheets();
    } else if ( !_restoringSettings && customAppearance &&
                ( ( k == _keywordColor.get() ) ||
                  ( k == _operatorColor.get() ) ||
                  ( k == _curLineColor.get() ) ||
                  ( k == _braceColor.get() ) ||
                  ( k == _defClassColor.get() ) ||
                  ( k == _stringsColor.get() ) ||
                  ( k == _commentsColor.get() ) ||
                  ( k == _selfColor.get() ) ||
                  ( k == _numbersColor.get() ) ) ) {
        appPTR->reloadScriptEditorColors();
    } else if ( !_restoringSettings && customAppearance &&
                ( ( k == _timelinePlayheadColor.get() ) ||
                  ( k == _timelineBoundsColor.get() ) ||
                  ( k == _timelineBGColor.get() ) ||
                  ( k == _trackerKeyframeColor.get() ) ||
                  ( k == _cachedFrameColor.get() ) ||
                  ( k == _diskCachedFrameColor.get() ) ||
                  ( k == _curveEditorBGColor.get() ) ||
                  ( k == _gridColor.get() ) ||
                  ( k == _curveEditorScaleColor.get() ) ||
                  ( k == _dopeSheetEditorBackgroundColor.get() ) ||
                  ( k == _dopeSheetEditorRootSectionBackgroundColor.get() ) ||
                  ( k == _dopeSheetEditorKnobSectionBackgroundColor.get() ) ||
                  ( k == _dopeSheetEditorScaleColor.get() ) ||
                  ( k == _dopeSheetEditorGridColor.get() ) ||
                  ( k == _sliderColor.get() ) ) ) {
        // read when the widgets paint: not in the stylesheet, which a restyle of every widget would apply
        appPTR->repaintAllWidgets();
    } else if ( k == _qssFile.get() ) {
        appPTR->reloadStylesheets();
    } else if ( k == _hostName.get() ) {
        std::string hostName = _hostName->getActiveEntry().id;
        bool isCustom = hostName == NATRON_CUSTOM_HOST_NAME_ENTRY;
        _customHostName->setSecret(!isCustom);
    } else if ( ( k == _scriptEditorFontChoice.get() ) || ( k == _scriptEditorFontSize.get() ) ) {
        appPTR->reloadScriptEditorFonts();
    } else if ( k == _pluginUseImageCopyForSource.get() ) {
        appPTR->setPluginsUseInputImageCopyToRender( _pluginUseImageCopyForSource->getValue() );
    } else if ( ( k == _nOpenGLContexts.get() ) && !_restoringSettings ) {
        if ( GPUContextPool* pool = appPTR->getGPUContextPool() ) {
            pool->setDevices( pool->devices(), getMaxOpenGLContexts() );
        }
    } else if (isDeviceKnob) {
        GPUApiKnobs& knobs = gpuKnobs(deviceApi);
        GPUApiBackend* backend = appPTR->getGPUBackend(deviceApi);
        if (backend && !knobs.updating && !_restoringSettings) {
            // the checked devices render from now on (each frame on one of them); none checked: the default one
            const std::vector<GPUDeviceInfo> devices = backend->devices();
            std::vector<int> enabled;
            std::string keys;
            for (std::size_t i = 0; i < knobs.deviceKnobs.size() && i < devices.size(); ++i) {
                if ( knobs.deviceKnobs[i]->getValue() && backend->usable( (int)i ) ) {
                    enabled.push_back( (int)i );
                    keys += devices[i].key + '\n';
                }
            }
            if ( enabled.empty() ) {
                enabled = GPUDevices::enabled( devices, std::vector<std::string>(), GPUDevices::FallbackMatch(), nullptr,
                                               [backend](const GPUDeviceInfo& d) { return backend->canRender(d); } );
            }
            knobs.devices->setValue(keys);
            applyGPUDevices(deviceApi, enabled);
            // the idle device memory of the API's devices (any device change trims: a device that no longer renders
            // keeps none)
            backend->trimBufferPools();
        }
    } else if ( k == _gpuRendering.get() ) {
        appPTR->refreshOpenGLRenderingFlagOnAllInstances();
        if (!_restoringSettings) {
            appPTR->clearPluginsLoadedCache();
            onGPURenderingChanged();
        }
    } else if ( k == _gpuApiOrder.get() ) {
        if (!_restoringSettings) {
            onGPURenderingChanged();
        }
    } else {
        ret = false;
    }
    if (ret) {
        if ( ( ( k == _hostName.get() ) || ( k == _customHostName.get() ) ) && !_restoringSettings ) {
            Dialogs::warningDialog( tr("Host-name change").toStdString(), tr("Changing this requires a restart of %1 and clearing the OpenFX plug-ins load cache from the Cache menu.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ).toStdString() );
        }
    }

    return ret;
} // onKnobValueChanged

////////////////////////////////////////////////////////
// "Viewers" pane

ImageBitDepthEnum
Settings::getViewersBitDepth() const
{
    if (!appPTR->isTextureFloatSupported()) {
        return eImageBitDepthByte;
    }
    int v = _texturesMode->getValue();

    if (v == 0) {
        return eImageBitDepthByte;
    } else if (v == 1) {
        return eImageBitDepthFloat;
    } else {
        return eImageBitDepthByte;
    }
}

int
Settings::getViewerTilesPowerOf2() const
{
    return _powerOf2Tiling->getValue();
}

int
Settings::getCheckerboardTileSize() const
{
    return _checkerboardTileSize->getValue();
}

void
Settings::getCheckerboardColor1(double* r,
                                double* g,
                                double* b,
                                double* a) const
{
    *r = _checkerboardColor1->getValue(0);
    *g = _checkerboardColor1->getValue(1);
    *b = _checkerboardColor1->getValue(2);
    *a = _checkerboardColor1->getValue(3);
}

void
Settings::getCheckerboardColor2(double* r,
                                double* g,
                                double* b,
                                double* a) const
{
    *r = _checkerboardColor2->getValue(0);
    *g = _checkerboardColor2->getValue(1);
    *b = _checkerboardColor2->getValue(2);
    *a = _checkerboardColor2->getValue(3);
}

bool
Settings::isAutoWipeEnabled() const
{
    return _autoWipe->getValue();
}

bool
Settings::isAutoProxyEnabled() const
{
    return _autoProxyWhenScrubbingTimeline->getValue();
}

unsigned int
Settings::getAutoProxyMipmapLevel() const
{
    return (unsigned int)_autoProxyLevel->getValue() + 1;
}

bool
Settings::isViewerPanPastScreenEdgeEnabled() const
{
    return _viewerPanPastScreenEdge->getValue();
}

int
Settings::getMaxOpenedNodesViewerContext() const
{
    return _maximumNodeViewerUIOpened->getValue();
}

bool
Settings::viewerNumberKeys() const
{
    return _viewerNumberKeys->getValue();
}

bool
Settings::viewerOverlaysPath() const
{
    return _viewerOverlaysPath->getValue();
}

bool
Settings::drawSuiteShadows() const
{
    return _drawSuiteShadows->getValue();
}

///////////////////////////////////////////////////////
// "Caching" pane

bool
Settings::isAggressiveCachingEnabled() const
{
    return _aggressiveCaching->getValue();
}

double
Settings::getRamMaximumPercent() const
{
    return (double)_maxRAMPercent->getValue() / 100.;
}

U64
Settings::getMaximumViewerDiskCacheSize() const
{
    return (U64)( _maxViewerDiskCacheGB->getValue() ) * 1024 * 1024 * 1024;
}

U64
Settings::getMaximumDiskCacheNodeSize() const
{
    return (U64)( _maxDiskCacheNodeGB->getValue() ) * 1024 * 1024 * 1024;
}

QString
Settings::getDiskCachePath() const
{
    return _diskCachePath ? QString::fromUtf8( _diskCachePath->getValue().c_str() ) : QString();
}

///////////////////////////////////////////////////

double
Settings::getUnreachableRamPercent() const
{
    return (double)_unreachableRAMPercent->getValue() / 100.;
}

bool
Settings::getColorPickerLinear() const
{
    return _linearPickers->getValue();
}

int
Settings::getNumberOfThreadsPerEffect() const
{
    return _nThreadsPerEffect->getValue();
}

int
Settings::getNumberOfThreads() const
{
    return _numberOfThreads->getValue();
}

void
Settings::setNumberOfThreads(int threadsNb)
{
    _numberOfThreads->setValue(threadsNb);
}

bool
Settings::isAutoPreviewOnForNewProjects() const
{
    return _autoPreviewEnabledForNewProjects->getValue();
}

#ifdef NATRON_DOCUMENTATION_ONLINE
int
Settings::getDocumentationSource() const
{
    return _documentationSource->getValue();
}
#endif

int
Settings::getServerPort() const
{
    return _wwwServerPort->getValue();
}

void
Settings::setServerPort(int port) const
{
    _wwwServerPort->setValue(port);
}

bool
Settings::isAutoScrollEnabled() const
{
    return _autoScroll->getValue();
}

QString
Settings::makeHTMLDocumentation(bool genHTML) const
{
    // the markdown export (genHTML false) is the page of the documentation (tools/genStaticDocs.sh, _prefs.rst): it
    // describes no machine, so it has the hints without this machine's values and no GPU device. The HTML page is
    // the live one of this Natron (DocumentationManager), with this machine's values.
    const bool forThisMachine = genHTML;
    // QStandardPaths::CacheLocation, with the organization and application names of AppManager
    const QString diskCacheDocHint = diskCachePathDocHint() + QLatin1Char('\n') +
                                     tr("If the parameter is left empty or the location set is invalid, "
                                        "the default location will be used. The default location is the cache folder of the user: "
                                        "$XDG_CACHE_HOME/%1/%2 (usually ~/.cache/%1/%2) on Linux and FreeBSD, ~/Library/Caches/%1/%2 on macOS, "
                                        "and %LOCALAPPDATA%\\%1\\%2\\cache on Windows.")
                                     .arg( QString::fromUtf8(NATRON_ORGANIZATION_NAME) ).arg( QString::fromUtf8(NATRON_APPLICATION_NAME) );
    const std::map<const KnobI*, QString> docHints = {
        { _numberOfThreads.get(), numberOfThreadsDocHint() },
        { _maxRAMPercent.get(), maxRAMPercentDocHint() },
        { _diskCachePath.get(), diskCacheDocHint },
        { _useStdOFXPluginsLocation.get(), useStdOFXPluginsLocationHint( stdOFXPluginsLocationDocText() ) },
        { _extraPluginPaths.get(), extraPluginPathsHint( stdOFXPluginsLocationDocText() ) },
    };
    QString ret;
    QString markdown;
    QTextStream ts(&ret);
    QTextStream ms(&markdown);

    ms << ( QString::fromUtf8("<!--") + tr("Do not edit this file! It is generated automatically by %1 itself.").arg ( QString::fromUtf8( NATRON_APPLICATION_NAME) ) + QString::fromUtf8(" -->\n\n") );
    ms << tr("Preferences") << "\n==========\n\n";

    const KnobsVec& knobs = getKnobs_mt_safe();
    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        if ( (*it)->getDefaultIsSecret() ) {
            continue;
        }
        GPUApi deviceApi = GPUApi::OpenGL;
        if ( !forThisMachine && isGPUDeviceKnob(it->get(), &deviceApi) ) {
            continue;
        }
        //QString knobScriptName = QString::fromUtf8( (*it)->getName().c_str() );
        QString knobLabel = convertFromPlainTextToMarkdown( QString::fromStdString( (*it)->getLabel() ), genHTML, false );
        const std::map<const KnobI*, QString>::const_iterator docHint = docHints.find( it->get() );
        const QString hint = ( !forThisMachine && ( docHint != docHints.end() ) ) ? docHint->second : QString::fromStdString( (*it)->getHintToolTip() );
        QString knobHint = convertFromPlainTextToMarkdown(hint, genHTML, false);
        KnobPage* isPage = dynamic_cast<KnobPage*>( it->get() );
        KnobSeparator* isSep = dynamic_cast<KnobSeparator*>( it->get() );
        if (isPage) {
            if (isPage->getParentKnob()) {
                ms << "### " << knobLabel << "\n\n";
            } else {
                ms << knobLabel << "\n----------\n\n";
            }
        } else if (isSep) {
            ms << "**" << knobLabel << "**\n\n";
        } else if ( !knobLabel.isEmpty() && !knobHint.isEmpty() ) {
            if ( ( knobLabel != QString::fromUtf8("Enabled") ) && ( knobLabel != QString::fromUtf8("Zoom support") ) ) {
                ms << "**" << knobLabel << "**\n\n";
                ms << knobHint << "\n\n";
            }
        }
    }

    if (genHTML) {
        QString title = QString::fromUtf8("Preferences");
        ts << DocumentationPage::header( QString(), title,
                                         DocumentationPage::breadcrumb( QString::fromUtf8("_group.html"), QString::fromUtf8("Reference Guide") ) + title );
        QString html = Markdown::convert2html(markdown);
        ts << Markdown::fixSettingsHTML(html);
        ts << DocumentationPage::footer();
    } else {
        ts << markdown;
    }

    return ret;
} // Settings::makeHTMLDocumentation

void
Settings::populateSystemFonts(const QSettings& settings,
                              const std::vector<std::string>& fonts,
                              const std::vector<std::string>& scriptEditorFonts,
                              const std::string& fixedPitchFamily)
{
    std::vector<ChoiceOption> options(fonts.size());
    for (std::size_t i = 0; i < fonts.size(); ++i) {
        options[i].id = fonts[i];
    }
    _systemFontChoice->populateChoices(options);
    std::vector<ChoiceOption> scriptEditorOptions(scriptEditorFonts.size());
    for (std::size_t i = 0; i < scriptEditorFonts.size(); ++i) {
        scriptEditorOptions[i].id = scriptEditorFonts[i];
    }
    _scriptEditorFontChoice->populateChoices(scriptEditorOptions);

    for (U32 i = 0; i < fonts.size(); ++i) {
        if (fonts[i] == NATRON_FONT) {
            _systemFontChoice->setDefaultValue(i);
        }
    }
    int scriptFont = -1;
    int fixedPitchFont = -1;
    for (U32 i = 0; i < scriptEditorFonts.size(); ++i) {
        if (scriptEditorFonts[i] == NATRON_SCRIPT_FONT) {
            scriptFont = i;
        }
        if ( !fixedPitchFamily.empty() && (scriptEditorFonts[i] == fixedPitchFamily) ) {
            fixedPitchFont = i;
        }
    }
    // without NATRON_SCRIPT_FONT (most Linux systems), the first family of the list would be the default,
    // often a proportional font: the fixed-pitch family of the system is used instead
    if (scriptFont < 0) {
        scriptFont = fixedPitchFont;
    }
    if (scriptFont >= 0) {
        _scriptEditorFontChoice->setDefaultValue(scriptFont);
    }
    ///Now restore properly the system font choice
    {
        QString name = QString::fromUtf8( _systemFontChoice->getName().c_str() );
        if ( settings.contains(name) ) {
            std::string value = settings.value(name).toString().toStdString();
            for (U32 i = 0; i < fonts.size(); ++i) {
                if (fonts[i] == value) {
                    _systemFontChoice->setValue(i);
                    break;
                }
            }
        }
    }
    {
        QString name = QString::fromUtf8( _scriptEditorFontChoice->getName().c_str() );
        if ( settings.contains(name) ) {
            std::string value = settings.value(name).toString().toStdString();
            for (U32 i = 0; i < scriptEditorFonts.size(); ++i) {
                if (scriptEditorFonts[i] == value) {
                    _scriptEditorFontChoice->setValue(i);
                    break;
                }
            }
        }
    }
}

void
Settings::getOpenFXPluginsSearchPaths(std::list<std::string>* paths) const
{
    assert(paths);
    try {
        _extraPluginPaths->getPaths(paths);
    } catch (std::logic_error&) {
        paths->clear();
    }
}

bool
Settings::getUseStdOFXPluginsLocation() const
{
    return _useStdOFXPluginsLocation->getValue();
}

void
Settings::removeSettingsFile()
{
    // When saving is off (--no-settings, --test which implies it, or --setting), the settings file
    // is not the session's: leave it alone (#1728).
    if ( _saveSettings->getValue() ) {
        NatronQSettings settings;

        if ( !QFile::remove( settings.fileName() ) ) {
            qDebug() << "Failed to remove settings ( " << settings.fileName() << " ).";
        }
    }
}

void
Settings::restoreDefault()
{
    // The GPU settings that this machine's GPUs hide (populateOpenGLRenderers(), populateGPUDevices(),
    // refreshTexturesModeVisibility()) are not hidden by default, so that the documentation page describes no machine:
    // the reset below, which gives each preference its default hidden state, must not show them.
    std::vector<std::pair<KnobIPtr, bool> > availability;
    const KnobIPtr availabilityKnobs[] = { _gpuRendering, _nOpenGLContexts, _texturesMode, _preferMetalTextures };
    for (const KnobIPtr& k : availabilityKnobs) {
        if (k) {
            availability.push_back( std::make_pair( k, k->getIsSecret() ) );
        }
    }
    for (GPUApi api : gpuApis()) {
        const GPUApiKnobs& apiKnobs = gpuKnobs(api);
        if (apiKnobs.active) {
            availability.push_back( std::make_pair( KnobIPtr(apiKnobs.active), apiKnobs.active->getIsSecret() ) );
        }
    }

    const KnobChanges_RAII changes(this);
    const KnobsVec & knobs = getKnobs();
    for (U32 i = 0; i < knobs.size(); ++i) {
        if (knobs[i] == _saveSettings) {
            continue; // not a preference: resetting it would turn saving back on
        }
        for (int j = 0; j < knobs[i]->getDimension(); ++j) {
            knobs[i]->resetToDefaultValue(j);
        }
    }
    for (const std::pair<KnobIPtr, bool>& a : availability) {
        a.first->setSecret(a.second);
    }
    // resetToDefaultValue() enables each colour again: they can be changed only with the Custom theme
    updateAppearanceColorsEnabled();
    setCachingLabels();
}

bool
Settings::isRenderInSeparatedProcessEnabled() const
{
    return _renderInSeparateProcess->getValue();
}

int
Settings::getMaximumUndoRedoNodeGraph() const
{
    return _maxUndoRedoNodeGraph->getValue();
}

int
Settings::getAutoSaveDelayMS() const
{
    return _autoSaveDelay->getValue() * 1000;
}

bool
Settings::isAutoSaveEnabledForUnsavedProjects() const
{
    return _autoSaveUnSavedProjects->getValue();
}

int
Settings::saveVersions() const
{
    return _saveVersions->getValue();
}

bool
Settings::saveAsBinary() const
{
    return _saveAsBinary->getValue();
}


bool
Settings::isSnapToNodeEnabled() const
{
    return _snapNodesToConnections->getValue();
}

bool
Settings::isCheckForUpdatesEnabled() const
{
    return _checkForUpdates->getValue();
}

void
Settings::setCheckUpdatesEnabled(bool enabled)
{
    _checkForUpdates->setValue(enabled);
    saveSetting( _checkForUpdates.get() );
}

int
Settings::getMaxPanelsOpened() const
{
    return _maxPanelsOpened->getValue();
}

void
Settings::setMaxPanelsOpened(int maxPanels)
{
    _maxPanelsOpened->setValue(maxPanels);
    saveSetting( _maxPanelsOpened.get() );
}

bool
Settings::loadBundledPlugins() const
{
    return _loadBundledPlugins->getValue();
}

bool
Settings::preferBundledPlugins() const
{
    return _preferBundledPlugins->getValue();
}

void
Settings::getDefaultNodeColor(float *r,
                              float *g,
                              float *b) const
{
    *r = appearanceValue(_defaultNodeColor.get(), 0);
    *g = appearanceValue(_defaultNodeColor.get(), 1);
    *b = appearanceValue(_defaultNodeColor.get(), 2);
}

void
Settings::getDefaultBackdropColor(float *r,
                                  float *g,
                                  float *b) const
{
    *r = appearanceValue(_defaultBackdropColor.get(), 0);
    *g = appearanceValue(_defaultBackdropColor.get(), 1);
    *b = appearanceValue(_defaultBackdropColor.get(), 2);
}

void
Settings::getGeneratorColor(float *r,
                            float *g,
                            float *b) const
{
    *r = appearanceValue(_defaultGeneratorColor.get(), 0);
    *g = appearanceValue(_defaultGeneratorColor.get(), 1);
    *b = appearanceValue(_defaultGeneratorColor.get(), 2);
}

void
Settings::getReaderColor(float *r,
                         float *g,
                         float *b) const
{
    *r = appearanceValue(_defaultReaderColor.get(), 0);
    *g = appearanceValue(_defaultReaderColor.get(), 1);
    *b = appearanceValue(_defaultReaderColor.get(), 2);
}

void
Settings::getWriterColor(float *r,
                         float *g,
                         float *b) const
{
    *r = appearanceValue(_defaultWriterColor.get(), 0);
    *g = appearanceValue(_defaultWriterColor.get(), 1);
    *b = appearanceValue(_defaultWriterColor.get(), 2);
}

void
Settings::getColorGroupColor(float *r,
                             float *g,
                             float *b) const
{
    *r = appearanceValue(_defaultColorGroupColor.get(), 0);
    *g = appearanceValue(_defaultColorGroupColor.get(), 1);
    *b = appearanceValue(_defaultColorGroupColor.get(), 2);
}

void
Settings::getFilterGroupColor(float *r,
                              float *g,
                              float *b) const
{
    *r = appearanceValue(_defaultFilterGroupColor.get(), 0);
    *g = appearanceValue(_defaultFilterGroupColor.get(), 1);
    *b = appearanceValue(_defaultFilterGroupColor.get(), 2);
}

void
Settings::getTransformGroupColor(float *r,
                                 float *g,
                                 float *b) const
{
    *r = appearanceValue(_defaultTransformGroupColor.get(), 0);
    *g = appearanceValue(_defaultTransformGroupColor.get(), 1);
    *b = appearanceValue(_defaultTransformGroupColor.get(), 2);
}

void
Settings::getTimeGroupColor(float *r,
                            float *g,
                            float *b) const
{
    *r = appearanceValue(_defaultTimeGroupColor.get(), 0);
    *g = appearanceValue(_defaultTimeGroupColor.get(), 1);
    *b = appearanceValue(_defaultTimeGroupColor.get(), 2);
}

void
Settings::getDrawGroupColor(float *r,
                            float *g,
                            float *b) const
{
    *r = appearanceValue(_defaultDrawGroupColor.get(), 0);
    *g = appearanceValue(_defaultDrawGroupColor.get(), 1);
    *b = appearanceValue(_defaultDrawGroupColor.get(), 2);
}

void
Settings::getKeyerGroupColor(float *r,
                             float *g,
                             float *b) const
{
    *r = appearanceValue(_defaultKeyerGroupColor.get(), 0);
    *g = appearanceValue(_defaultKeyerGroupColor.get(), 1);
    *b = appearanceValue(_defaultKeyerGroupColor.get(), 2);
}

void
Settings::getChannelGroupColor(float *r,
                               float *g,
                               float *b) const
{
    *r = appearanceValue(_defaultChannelGroupColor.get(), 0);
    *g = appearanceValue(_defaultChannelGroupColor.get(), 1);
    *b = appearanceValue(_defaultChannelGroupColor.get(), 2);
}

void
Settings::getMergeGroupColor(float *r,
                             float *g,
                             float *b) const
{
    *r = appearanceValue(_defaultMergeGroupColor.get(), 0);
    *g = appearanceValue(_defaultMergeGroupColor.get(), 1);
    *b = appearanceValue(_defaultMergeGroupColor.get(), 2);
}

void
Settings::getViewsGroupColor(float *r,
                             float *g,
                             float *b) const
{
    *r = appearanceValue(_defaultViewsGroupColor.get(), 0);
    *g = appearanceValue(_defaultViewsGroupColor.get(), 1);
    *b = appearanceValue(_defaultViewsGroupColor.get(), 2);
}

void
Settings::getDeepGroupColor(float *r,
                            float *g,
                            float *b) const
{
    *r = appearanceValue(_defaultDeepGroupColor.get(), 0);
    *g = appearanceValue(_defaultDeepGroupColor.get(), 1);
    *b = appearanceValue(_defaultDeepGroupColor.get(), 2);
}

bool
Settings::areConnectionHintsWithoutModifier() const
{
    return _connectionHintsWithoutModifier->getValue();
}

bool
Settings::isSingleClickOpeningSettingsPanel() const
{
    return _singleClickOpensPanel->getValue();
}

int
Settings::getDisconnectedArrowLength() const
{
    return _disconnectedArrowLength->getValue();
}

std::string
Settings::getHostName() const
{
    int entry_i =  _hostName->getValue();
    std::vector<ChoiceOption> entries = _hostName->getEntries_mt_safe();

    if ( (entry_i >= 0) && ( entry_i < (int)entries.size() ) && (entries[entry_i].id == NATRON_CUSTOM_HOST_NAME_ENTRY) ) {
        return _customHostName->getValue();
    } else {
        if ( (entry_i >= 0) && ( entry_i < (int)_knownHostNames.size() ) ) {
            return _knownHostNames[entry_i].id;
        }

        return std::string();
    }
}

bool
Settings::getRenderOnEditingFinishedOnly() const
{
    return _renderOnEditingFinished->getValue();
}

void
Settings::setRenderOnEditingFinishedOnly(bool render)
{
    _renderOnEditingFinished->setValue(render);
}

bool
Settings::getIconsBlackAndWhite() const
{
    return _useBWIcons->getValue();
}

std::string
Settings::getDefaultLayoutFile() const
{
    return _defaultLayoutFile->getValue();
}

bool
Settings::getLoadProjectWorkspce() const
{
    return _loadProjectsWorkspace->getValue();
}

#ifdef Q_OS_WIN
bool
Settings::getEnableConsoleWindow() const
{
    return _enableConsoleWindow->getValue();
}
#endif

bool
Settings::useCursorPositionIncrements() const
{
    return _useCursorPositionIncrements->getValue();
}

bool
Settings::isAutoProjectFormatEnabled() const
{
    return _firstReadSetProjectFormat->getValue();
}

bool
Settings::isAutoFixRelativeFilePathEnabled() const
{
    return _fixPathsOnProjectPathChanged->getValue();
}

int
Settings::getNumberOfParallelRenders() const
{
    return _numberOfParallelRenders->getValue();
}

void
Settings::setNumberOfParallelRenders(int nb)
{
    _numberOfParallelRenders->setValue(nb);
}

bool
Settings::areRGBPixelComponentsSupported() const
{
    return _activateRGBSupport->getValue();
}

bool
Settings::isTransformConcatenationEnabled() const
{
    return _activateTransformConcatenationSupport->getValue();
}

bool
Settings::isUnlicensedRenderContinued() const
{
    return _unlicensedPlugins->getValue() == 0;
}

bool
Settings::useGlobalThreadPool() const
{
    return _useThreadPool->getValue();
}

void
Settings::setUseGlobalThreadPool(bool use)
{
    _useThreadPool->setValue(use);
}

bool
Settings::useInputAForMergeAutoConnect() const
{
    return _useInputAForMergeAutoConnect->getValue();
}

void
Settings::doOCIOStartupCheckIfNeeded()
{
    bool docheck = _ocioStartupCheck->getValue();
    AppInstancePtr mainInstance = appPTR->getTopLevelInstance();

    if (!mainInstance) {
        qDebug() << "WARNING: doOCIOStartupCheckIfNeeded() called without a AppInstance";

        return;
    }

    if ( !_missingOcioConfig.empty() ) {
        if ( !isMissingOcioConfigReported() ) {
            return; // $OCIO is used, not the preferences
        }
        // not a choice between configurations: the saved one is not installed, tell it whether the check is on or not
        QString message = getMissingOcioConfigMessage();
        message += QLatin1Char(' ');
        message += tr("Check \"Do Not Show This Again\" to keep the configuration that is used now (%1).").arg( QString::fromUtf8( _ocioConfigKnob->getActiveEntry().id.c_str() ) );
        bool stopAsking = false;
        Dialogs::warningDialog( "OpenColorIO", message.toStdString(), &stopAsking );
        if ( stopAsking && !appPTR->isDialogsDisabled() ) {
            acceptMissingOcioConfigReplacement();
        }

        return;
    }

    if (docheck && mainInstance) {
        int entry_i = _ocioConfigKnob->getValue();
        std::vector<ChoiceOption> entries = _ocioConfigKnob->getEntries_mt_safe();
        std::string warnText;
        // When the selected config is invalid or unusable (custom config without an existing file),
        // switching to the default config loses nothing, so Yes is the default answer. Otherwise the
        // user chose a non-default config on purpose: only replace it if they explicitly answer Yes.
        StandardButtonEnum defaultButton = eStandardButtonNo;
        // the default config, if it is bundled with this installation
        int defaultIndex = -1;
        for (unsigned i = 0; i < entries.size(); ++i) {
            if (entries[i].id == NATRON_DEFAULT_OCIO_CONFIG_NAME) {
                defaultIndex = i;
                break;
            }
        }
        if ( (entry_i < 0) || ( entry_i >= (int)entries.size() ) ) {
            warnText = tr("The current OCIO config selected in the preferences is invalid, would you like to set it to the default config (%1)?").arg( QString::fromUtf8(NATRON_DEFAULT_OCIO_CONFIG_NAME) ).toStdString();
            defaultButton = eStandardButtonYes;
        } else if (entries[entry_i].id == NATRON_CUSTOM_OCIO_CONFIG_NAME) {
            // A custom config file was explicitly selected: don't ask if that file exists.
            std::string file;
            try {
                file = _customOcioConfigFile->getValue();
            } catch (...) {
                // ignore exceptions
            }
            QString customFile = QString::fromUtf8( file.c_str() );
            if ( !customFile.isEmpty() && ( isOcioBuiltinConfigUri(customFile) || QFile::exists(customFile) ) ) {
                return;
            }
            if ( customFile.isEmpty() ) {
                warnText = tr("\"%1\" is selected as the OCIO config in the preferences, but no custom OpenColorIO configuration file is set. "
                              "Would you like to set it to the default config (%2)?").arg( QString::fromUtf8(NATRON_CUSTOM_OCIO_CONFIG_NAME), QString::fromUtf8(NATRON_DEFAULT_OCIO_CONFIG_NAME) ).toStdString();
            } else {
                warnText = tr("The custom OpenColorIO configuration file selected in the preferences does not exist:\n%1\n"
                              "Would you like to set the OCIO config to the default config (%2)? "
                              "The custom file path is kept in the preferences.").arg( customFile, QString::fromUtf8(NATRON_DEFAULT_OCIO_CONFIG_NAME) ).toStdString();
            }
            defaultButton = eStandardButtonYes;
        } else if ( isOcioBuiltinConfigUri( QString::fromUtf8( entries[entry_i].id.c_str() ) ) ) {
            // a configuration built into OpenColorIO, chosen in the menu: kept without asking, as the same URI set as
            // the custom file
            return;
        } else if (entries[entry_i].id != NATRON_DEFAULT_OCIO_CONFIG_NAME) {
            warnText = tr("The current OCIO config selected in the preferences (%1) is not the default one (%2), would you like to set it to the default config?\n"
                          "Answer No to keep the current config.").arg( QString::fromUtf8( entries[entry_i].id.c_str() ), QString::fromUtf8(NATRON_DEFAULT_OCIO_CONFIG_NAME) ).toStdString();
        } else {
            return;
        }

        if ( (defaultIndex == -1) && (defaultButton == eStandardButtonNo) ) {
            // a usable non-default config is selected and the default one isn't available: nothing to offer
            return;
        }
        if (defaultIndex == -1) {
            // the default config isn't bundled (e.g. a build without the OpenColorIO-Configs folder):
            // switching to it is impossible, so don't ask, just tell the user what to do
            Dialogs::warningDialog( "OCIO config", tr("%1\n\n"
                                                      "The %2 OCIO config could not be found, probably because the OpenColorIO-Configs folder "
                                                      "that should be bundled with %3 is missing. Set a custom OpenColorIO configuration file "
                                                      "in the Color Management preferences.").arg( QString::fromUtf8( warnText.c_str() ), QString::fromUtf8(NATRON_DEFAULT_OCIO_CONFIG_NAME), QString::fromUtf8(NATRON_APPLICATION_NAME) ).toStdString() );

            return;
        }

        bool stopAsking = false;
        StandardButtonEnum reply = mainInstance->questionDialog("OCIO config", warnText, false,
                                                                StandardButtons(eStandardButtonYes | eStandardButtonNo),
                                                                defaultButton,
                                                                &stopAsking);
        // --no-dialogs: the answer was not given by the user, apply it to this session only
        const bool saveAnswer = !appPTR->isDialogsDisabled();
        if ( saveAnswer && (stopAsking != !docheck) ) {
            _ocioStartupCheck->setValue(!stopAsking);
            saveSetting( _ocioStartupCheck.get() );
        }

        if (reply == eStandardButtonYes) {
            if (defaultIndex != -1) {
                _ocioConfigKnob->setValue(defaultIndex);
                if (saveAnswer) {
                    saveSetting( _ocioConfigKnob.get() );
                } else {
                    // not saved either by a later saveSettings() (e.g. from Python), unless
                    // the user changes it in the preferences
                    _sessionOnlyKnobs.insert( _ocioConfigKnob.get() );
                }
            } else {
                Dialogs::warningDialog( "OCIO config", tr("The %2 OCIO config could not be found.\n"
                                                          "This is probably because you're not using the OpenColorIO-Configs folder that should "
                                                          "be bundled with your %1 installation.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME), QString::fromUtf8(NATRON_DEFAULT_OCIO_CONFIG_NAME) ).toStdString() );
            }
        }
    }
} // Settings::doOCIOStartupCheckIfNeeded

QString
Settings::getMissingOcioConfigMessage() const
{
    if ( _missingOcioConfig.empty() ) {
        return QString();
    }
    const QString name = QString::fromUtf8( _missingOcioConfig.c_str() );
    const QString appName = QString::fromUtf8(NATRON_APPLICATION_NAME);
    QString used = getOcioConfigInUse();
    if ( used.isEmpty() ) {
        used = tr("none");
    }
    const bool isBlender = (_missingOcioConfig == NATRON_OCIO_BLENDER_CONFIG_NAME);
    const QString configsDir = QDir::toNativeSeparators( QDir::cleanPath( getDefaultOcioConfigsDir() ) );
    QString message = tr("The OpenColorIO configuration \"%1\" selected in the preferences is not installed: "
                         "it is not one of the configurations bundled with this version of %2.\n"
                         "%2 uses this configuration instead: %3\n"
                         "The OpenColorIO nodes of projects made with \"%1\" may not find their color spaces "
                         "until it is installed.").arg( name, appName, used );
    message += QLatin1String("\n\n");
    if (isBlender) {
        message += tr("To install it, download and unzip %1, then select \"%2\" as the OpenColorIO configuration "
                      "in the Color Management preferences, and the config.ocio file of the unzipped blender "
                      "folder as the custom OpenColorIO configuration file; or set the OCIO environment "
                      "variable to that file.").arg( getBlenderOcioConfigUrl(),
                                                     QString::fromUtf8(NATRON_CUSTOM_OCIO_CONFIG_NAME) );
    } else {
        message += tr("If it was added to the configurations folder of an earlier installation, select its config.ocio "
                      "file as the custom OpenColorIO configuration file, with \"%1\" as the OpenColorIO "
                      "configuration in the Color Management preferences; or set the OCIO environment variable to "
                      "that file.").arg( QString::fromUtf8(NATRON_CUSTOM_OCIO_CONFIG_NAME) );
    }
#ifndef __NATRON_OSX__
    if ( !configsDir.isEmpty() ) {
        message += QLatin1Char(' ');
        message += tr("Putting its folder into %1 instead, if you can write to it, adds it to the menu and brings "
                      "this choice back.").arg(configsDir);
    }
#endif
    message += QLatin1String("\n\n");
    message += tr("The preferences keep \"%1\" until another configuration is selected.").arg(name);

    return message;
} // Settings::getMissingOcioConfigMessage

QString
Settings::getMissingOcioConfigLine() const
{
    if ( _missingOcioConfig.empty() ) {
        return QString();
    }
    const QString name = QString::fromUtf8( _missingOcioConfig.c_str() );
    const QString used = getOcioConfigInUse();
    QString line;
    if ( used.isEmpty() ) {
        line = tr("The configuration \"%1\" selected in the preferences is not installed, and no configuration is used "
                  "instead: OpenColorIO nodes may not find their color spaces.").arg(name);
    } else {
        line = tr("The configuration \"%1\" selected in the preferences is not installed, and %2 is used instead: "
                  "OpenColorIO nodes may not find their color spaces.").arg(name, used);
    }
    line += QLatin1Char(' ');
    if (_missingOcioConfig == NATRON_OCIO_BLENDER_CONFIG_NAME) {
        line += tr("To install it, download and unzip %1, and set the OCIO environment variable to the config.ocio "
                   "file of its blender folder, or select \"%2\" and that file in the Color Management "
                   "preferences.").arg( QString::fromUtf8(NATRON_OCIO_BLENDER_CONFIG_URL),
                                        QString::fromUtf8(NATRON_CUSTOM_OCIO_CONFIG_NAME) );
    } else {
        line += tr("To use it, set the OCIO environment variable to its config.ocio file, or select \"%1\" and that "
                   "file in the Color Management preferences.").arg( QString::fromUtf8(NATRON_CUSTOM_OCIO_CONFIG_NAME) );
    }
#ifndef __NATRON_OSX__
    const QString configsDir = QDir::toNativeSeparators( QDir::cleanPath( getDefaultOcioConfigsDir() ) );
    if ( !configsDir.isEmpty() ) {
        line += QLatin1Char(' ');
        line += tr("Putting the folder of the configuration into %1 instead, if you can write to it, installs "
                   "it.").arg(configsDir);
    }
#endif
    line += QLatin1Char(' ');
    line += tr("This warning is printed at each start until the configuration is installed, the OCIO environment "
               "variable is set, or another configuration is selected (the preferences keep \"%1\").").arg(name);

    return line;
}

bool
Settings::isMissingOcioConfigReported() const
{
    return !_missingOcioConfig.empty() && !isOcioSetByEnvironment();
}

void
Settings::acceptMissingOcioConfigReplacement()
{
    if ( _missingOcioConfig.empty() ) {
        return;
    }
    _missingOcioConfig.clear();
    _sessionOnlyKnobs.erase( _ocioConfigKnob.get() );
    saveSetting( _ocioConfigKnob.get() );
}

void
Settings::restoreMissingOcioConfig(const std::string& name)
{
    if ( name.empty() ) {
        return;
    }
    _missingOcioConfig = name;
    _sessionOnlyKnobs.insert( _ocioConfigKnob.get() );
}

QString
Settings::getBlenderOcioConfigUrl()
{
    return QString::fromUtf8(NATRON_OCIO_BLENDER_CONFIG_URL);
}

bool
Settings::didSettingsExistOnStartup() const
{
    return _settingsExisted;
}

bool
Settings::notifyOnFileChange() const
{
    return _notifyOnFileChange->getValue();
}

bool
Settings::isAutoTurboEnabled() const
{
    return _autoTurbo->getValue();
}

void
Settings::setAutoTurboModeEnabled(bool e)
{
    _autoTurbo->setValue(e);
}

void
Settings::setOptionalInputsAutoHidden(bool hidden)
{
    _hideOptionalInputsAutomatically->setValue(hidden);
}

bool
Settings::areOptionalInputsAutoHidden() const
{
    return _hideOptionalInputsAutomatically->getValue();
}

void
Settings::getPythonGroupsSearchPaths(std::list<std::string>* templates) const
{
    _templatesPluginPaths->getPaths(templates);
}

void
Settings::appendPythonGroupsPath(const std::string& path)
{
    _templatesPluginPaths->appendPath(path);
    if ( isUsingDefaultSettings() ) {
        return; // --no-settings (and --test): the path is not saved in the user's preferences
    }
    NatronQSettings settings;
    settings.setValue( QString::fromUtf8( _templatesPluginPaths->getName().c_str() ), QVariant( QString::fromUtf8( _templatesPluginPaths->getValue(0).c_str() ) ) );
}

std::string
Settings::getDefaultOnProjectLoadedCB()
{
    return _defaultOnProjectLoaded->getValue();
}

std::string
Settings::getDefaultOnProjectSaveCB()
{
    return _defaultOnProjectSave->getValue();
}

std::string
Settings::getDefaultOnProjectCloseCB()
{
    return _defaultOnProjectClose->getValue();
}

std::string
Settings::getDefaultOnNodeCreatedCB()
{
    return _defaultOnNodeCreated->getValue();
}

std::string
Settings::getDefaultOnNodeDeleteCB()
{
    return _defaultOnNodeDelete->getValue();
}

std::string
Settings::getOnProjectCreatedCB()
{
    return _onProjectCreated->getValue();
}

bool
Settings::isLoadFromPyPlugsEnabled() const
{
    return _loadPyPlugsFromPythonScript->getValue();
}

bool
Settings::isAutoDeclaredVariablePrintActivated() const
{
    return _echoVariableDeclarationToPython->getValue();
}

void
Settings::setAutoDeclaredVariablePrintEnabled(bool enabled)
{
    _echoVariableDeclarationToPython->setValue(enabled);
    saveSetting( _echoVariableDeclarationToPython.get() );
}

bool
Settings::isPluginIconActivatedOnNodeGraph() const
{
    return _usePluginIconsInNodeGraph->getValue();
}

bool
Settings::isNodeGraphAntiAliasingEnabled() const
{
    return _useAntiAliasing->getValue();
}

void
Settings::getLinkColor(double* r,
                       double* g,
                       double* b) const
{
    *r = appearanceValue(_linkColor.get(), 0);
    *g = appearanceValue(_linkColor.get(), 1);
    *b = appearanceValue(_linkColor.get(), 2);
}

double
Settings::getLinkWidth() const
{
    return _linkWidth->getValue();
}

int
Settings::getDotDiameter() const
{
    return _dotDiameter->getValue();
}

bool
Settings::isNodeGraphLinkKnob(const KnobI* knob) const
{
    return (knob == _linkColor.get() ) || (knob == _linkWidth.get() ) || (knob == _dotDiameter.get() );
}

void
Settings::getSunkenColor(double* r,
                         double* g,
                         double* b) const
{
    *r = appearanceValue(_sunkenColor.get(), 0);
    *g = appearanceValue(_sunkenColor.get(), 1);
    *b = appearanceValue(_sunkenColor.get(), 2);
}

void
Settings::getBaseColor(double* r,
                       double* g,
                       double* b) const
{
    *r = appearanceValue(_baseColor.get(), 0);
    *g = appearanceValue(_baseColor.get(), 1);
    *b = appearanceValue(_baseColor.get(), 2);
}

void
Settings::getRaisedColor(double* r,
                         double* g,
                         double* b) const
{
    *r = appearanceValue(_raisedColor.get(), 0);
    *g = appearanceValue(_raisedColor.get(), 1);
    *b = appearanceValue(_raisedColor.get(), 2);
}

void
Settings::getSelectionColor(double* r,
                            double* g,
                            double* b) const
{
    *r = appearanceValue(_selectionColor.get(), 0);
    *g = appearanceValue(_selectionColor.get(), 1);
    *b = appearanceValue(_selectionColor.get(), 2);
}

void
Settings::getInterpolatedColor(double* r,
                               double* g,
                               double* b) const
{
    *r = appearanceValue(_interpolatedColor.get(), 0);
    *g = appearanceValue(_interpolatedColor.get(), 1);
    *b = appearanceValue(_interpolatedColor.get(), 2);
}

void
Settings::getKeyframeColor(double* r,
                           double* g,
                           double* b) const
{
    *r = appearanceValue(_keyframeColor.get(), 0);
    *g = appearanceValue(_keyframeColor.get(), 1);
    *b = appearanceValue(_keyframeColor.get(), 2);
}

void
Settings::getTrackerKeyframeColor(double* r,
                                  double* g,
                                  double* b) const
{
    *r = appearanceValue(_trackerKeyframeColor.get(), 0);
    *g = appearanceValue(_trackerKeyframeColor.get(), 1);
    *b = appearanceValue(_trackerKeyframeColor.get(), 2);
}

void
Settings::getExprColor(double* r,
                       double* g,
                       double* b) const
{
    *r = appearanceValue(_exprColor.get(), 0);
    *g = appearanceValue(_exprColor.get(), 1);
    *b = appearanceValue(_exprColor.get(), 2);
}

void
Settings::getTextColor(double* r,
                       double* g,
                       double* b) const
{
    *r = appearanceValue(_textColor.get(), 0);
    *g = appearanceValue(_textColor.get(), 1);
    *b = appearanceValue(_textColor.get(), 2);
}

void
Settings::getAltTextColor(double* r,
                          double* g,
                          double* b) const
{
    *r = appearanceValue(_altTextColor.get(), 0);
    *g = appearanceValue(_altTextColor.get(), 1);
    *b = appearanceValue(_altTextColor.get(), 2);
}

void
Settings::getTimelinePlayheadColor(double* r,
                                   double* g,
                                   double* b) const
{
    *r = appearanceValue(_timelinePlayheadColor.get(), 0);
    *g = appearanceValue(_timelinePlayheadColor.get(), 1);
    *b = appearanceValue(_timelinePlayheadColor.get(), 2);
}

void
Settings::getTimelineBoundsColor(double* r,
                                 double* g,
                                 double* b) const
{
    *r = appearanceValue(_timelineBoundsColor.get(), 0);
    *g = appearanceValue(_timelineBoundsColor.get(), 1);
    *b = appearanceValue(_timelineBoundsColor.get(), 2);
}

void
Settings::getTimelineBGColor(double* r,
                             double* g,
                             double* b) const
{
    *r = appearanceValue(_timelineBGColor.get(), 0);
    *g = appearanceValue(_timelineBGColor.get(), 1);
    *b = appearanceValue(_timelineBGColor.get(), 2);
}

void
Settings::getCachedFrameColor(double* r,
                              double* g,
                              double* b) const
{
    *r = appearanceValue(_cachedFrameColor.get(), 0);
    *g = appearanceValue(_cachedFrameColor.get(), 1);
    *b = appearanceValue(_cachedFrameColor.get(), 2);
}

void
Settings::getDiskCachedColor(double* r,
                             double* g,
                             double* b) const
{
    *r = appearanceValue(_diskCachedFrameColor.get(), 0);
    *g = appearanceValue(_diskCachedFrameColor.get(), 1);
    *b = appearanceValue(_diskCachedFrameColor.get(), 2);
}

void
Settings::getCurveEditorBGColor(double* r,
                                double* g,
                                double* b) const
{
    *r = appearanceValue(_curveEditorBGColor.get(), 0);
    *g = appearanceValue(_curveEditorBGColor.get(), 1);
    *b = appearanceValue(_curveEditorBGColor.get(), 2);
}

void
Settings::getCurveEditorGridColor(double* r,
                                  double* g,
                                  double* b) const
{
    *r = appearanceValue(_gridColor.get(), 0);
    *g = appearanceValue(_gridColor.get(), 1);
    *b = appearanceValue(_gridColor.get(), 2);
}

void
Settings::getCurveEditorScaleColor(double* r,
                                   double* g,
                                   double* b) const
{
    *r = appearanceValue(_curveEditorScaleColor.get(), 0);
    *g = appearanceValue(_curveEditorScaleColor.get(), 1);
    *b = appearanceValue(_curveEditorScaleColor.get(), 2);
}

void
Settings::getDopeSheetEditorBackgroundColor(double *r,
                                            double *g,
                                            double *b) const
{
    *r = appearanceValue(_dopeSheetEditorBackgroundColor.get(), 0);
    *g = appearanceValue(_dopeSheetEditorBackgroundColor.get(), 1);
    *b = appearanceValue(_dopeSheetEditorBackgroundColor.get(), 2);
}

void
Settings::getDopeSheetEditorRootRowBackgroundColor(double *r,
                                                   double *g,
                                                   double *b,
                                                   double *a) const
{
    *r = appearanceValue(_dopeSheetEditorRootSectionBackgroundColor.get(), 0);
    *g = appearanceValue(_dopeSheetEditorRootSectionBackgroundColor.get(), 1);
    *b = appearanceValue(_dopeSheetEditorRootSectionBackgroundColor.get(), 2);
    *a = appearanceValue(_dopeSheetEditorRootSectionBackgroundColor.get(), 3);
}

void
Settings::getDopeSheetEditorKnobRowBackgroundColor(double *r,
                                                   double *g,
                                                   double *b,
                                                   double *a) const
{
    *r = appearanceValue(_dopeSheetEditorKnobSectionBackgroundColor.get(), 0);
    *g = appearanceValue(_dopeSheetEditorKnobSectionBackgroundColor.get(), 1);
    *b = appearanceValue(_dopeSheetEditorKnobSectionBackgroundColor.get(), 2);
    *a = appearanceValue(_dopeSheetEditorKnobSectionBackgroundColor.get(), 3);
}

void
Settings::getDopeSheetEditorScaleColor(double *r,
                                       double *g,
                                       double *b) const
{
    *r = appearanceValue(_dopeSheetEditorScaleColor.get(), 0);
    *g = appearanceValue(_dopeSheetEditorScaleColor.get(), 1);
    *b = appearanceValue(_dopeSheetEditorScaleColor.get(), 2);
}

void
Settings::getDopeSheetEditorGridColor(double *r,
                                      double *g,
                                      double *b) const
{
    *r = appearanceValue(_dopeSheetEditorGridColor.get(), 0);
    *g = appearanceValue(_dopeSheetEditorGridColor.get(), 1);
    *b = appearanceValue(_dopeSheetEditorGridColor.get(), 2);
}

void
Settings::getSEKeywordColor(double* r,
                            double* g,
                            double* b) const
{
    *r = appearanceValue(_keywordColor.get(), 0);
    *g = appearanceValue(_keywordColor.get(), 1);
    *b = appearanceValue(_keywordColor.get(), 2);
}

void
Settings::getSEOperatorColor(double* r,
                             double* g,
                             double* b) const
{
    *r = appearanceValue(_operatorColor.get(), 0);
    *g = appearanceValue(_operatorColor.get(), 1);
    *b = appearanceValue(_operatorColor.get(), 2);
}

void
Settings::getSEBraceColor(double* r,
                          double* g,
                          double* b) const
{
    *r = appearanceValue(_braceColor.get(), 0);
    *g = appearanceValue(_braceColor.get(), 1);
    *b = appearanceValue(_braceColor.get(), 2);
}

void
Settings::getSEDefClassColor(double* r,
                             double* g,
                             double* b) const
{
    *r = appearanceValue(_defClassColor.get(), 0);
    *g = appearanceValue(_defClassColor.get(), 1);
    *b = appearanceValue(_defClassColor.get(), 2);
}

void
Settings::getSEStringsColor(double* r,
                            double* g,
                            double* b) const
{
    *r = appearanceValue(_stringsColor.get(), 0);
    *g = appearanceValue(_stringsColor.get(), 1);
    *b = appearanceValue(_stringsColor.get(), 2);
}

void
Settings::getSECommentsColor(double* r,
                             double* g,
                             double* b) const
{
    *r = appearanceValue(_commentsColor.get(), 0);
    *g = appearanceValue(_commentsColor.get(), 1);
    *b = appearanceValue(_commentsColor.get(), 2);
}

void
Settings::getSESelfColor(double* r,
                         double* g,
                         double* b) const
{
    *r = appearanceValue(_selfColor.get(), 0);
    *g = appearanceValue(_selfColor.get(), 1);
    *b = appearanceValue(_selfColor.get(), 2);
}

void
Settings::getSENumbersColor(double* r,
                            double* g,
                            double* b) const
{
    *r = appearanceValue(_numbersColor.get(), 0);
    *g = appearanceValue(_numbersColor.get(), 1);
    *b = appearanceValue(_numbersColor.get(), 2);
}

void
Settings::getSECurLineColor(double* r,
                            double* g,
                            double* b) const
{
    *r = appearanceValue(_curLineColor.get(), 0);
    *g = appearanceValue(_curLineColor.get(), 1);
    *b = appearanceValue(_curLineColor.get(), 2);
}

void
Settings::getSliderColor(double* r,
                            double* g,
                            double* b) const
{
    *r = appearanceValue(_sliderColor.get(), 0);
    *g = appearanceValue(_sliderColor.get(), 1);
    *b = appearanceValue(_sliderColor.get(), 2);
}

int
Settings::getSEFontSize() const
{
    return _scriptEditorFontSize->getValue();
}

std::string
Settings::getSEFontFamily() const
{
    return _scriptEditorFontChoice->getActiveEntry().id;
}

void
Settings::getPluginIconFrameColor(int *r,
                                  int *g,
                                  int *b) const
{
    *r = 50;
    *g = 50;
    *b = 50;
}

int
Settings::getDopeSheetEditorNodeSeparationWith() const
{
    return 4;
}

bool
Settings::isNaNHandlingEnabled() const
{
    return _convertNaNValues->getValue();
}

bool
Settings::isCopyInputImageForPluginRenderEnabled() const
{
    return _pluginUseImageCopyForSource->getValue();
}

void
Settings::setOnProjectCreatedCB(const std::string& func)
{
    _onProjectCreated->setValue(func);
}

void
Settings::setOnProjectLoadedCB(const std::string& func)
{
    _defaultOnProjectLoaded->setValue(func);
}

bool
Settings::isDefaultAppearanceOutdated() const
{
    return _defaultAppearanceOutdated;
}

std::vector<KnobColor*>
Settings::getAppearanceColorKnobs() const
{
    // the colours of the Appearance page are on its sub-pages (Main Window, Curve Editor, Dope Sheet,
    // Node Graph, Script Editor): the knobs whose page is the Appearance page or one of its sub-pages
    std::vector<KnobColor*> colors;
    const std::vector<KnobIPtr>& knobs = getKnobs();

    for (std::size_t i = 0; i < knobs.size(); ++i) {
        KnobColor* isColorKnob = dynamic_cast<KnobColor*>( knobs[i].get() );
        if ( !isColorKnob || !isColorKnob->isSimplified() ) {
            continue;
        }
        bool inAppearance = false;
        for (KnobIPtr parent = isColorKnob->getParentKnob(); parent && !inAppearance; parent = parent->getParentKnob()) {
            inAppearance = ( parent == _appearanceTab );
        }
        if (inAppearance) {
            colors.push_back(isColorKnob);
        }
    }

    return colors;
}

NATRON_NAMESPACE_ANONYMOUS_ENTER

// The colours of the Light theme that differ from the defaults (the Dark theme), by preference name. The others (the
// default node colours except the backdrop colour, the links, the slider) are the same in both themes.
struct ThemeColor
{
    const char* name;
    double rgba[4];
};

const ThemeColor kLightThemeColors[] = {
    // Main Window: dark text on light greys; the selection, playhead and keyframes darker, to show on them
    { "sunken", { 0.75, 0.75, 0.75, 1. } },
    { "base", { 0.85, 0.85, 0.85, 1. } },
    { "raised", { 0.93, 0.93, 0.93, 1. } },
    { "selection", { 0.85, 0.42, 0., 1. } },
    { "text", { 0.08, 0.08, 0.08, 1. } },
    { "unmodifiedText", { 0.36, 0.36, 0.36, 1. } },
    { "timelinePlayhead", { 0.85, 0.42, 0., 1. } },
    { "timelineBG", { 0.96, 0.96, 0.96, 1. } },
    { "timelineBound", { 0.7, 0.2, 0., 1. } },
    { "cachedFrame", { 0.3, 0.62, 0.15, 1. } },
    { "diskCachedFrame", { 0.45, 0.55, 0.4, 1. } },
    { "interpValue", { 0.62, 0.74, 0.88, 1. } },
    { "keyframe", { 0.45, 0.65, 1., 1. } },
    { "trackUserKeyframe", { 0.45, 0.6, 0.1, 1. } },
    { "exprColor", { 0.78, 0.86, 0.5, 1. } },
    // Node Graph: new backdrops lighter than the Dark theme's 0.45 grey, on the 0.85 node graph, so that the links
    // (black by default) and the selected ones (the darker selection colour) show on them with a contrast of 3:1 or more
    { "backdropColor", { 0.75, 0.75, 0.75, 1. } },
    // Curve Editor
    { "curveEditorBG", { 0.96, 0.96, 0.96, 1. } },
    { "curveditorGrid", { 0.3, 0.55, 0.2, 1. } },
    { "curveeditorScale", { 0.2, 0.4, 0.15, 1. } },
    // Dope Sheet
    { "dopesheetBackground", { 0.9, 0.9, 0.9, 1. } },
    { "dopesheetRootSectionBackground", { 0.78, 0.78, 0.78, 0.2 } },
    { "dopesheetKnobSectionBackground", { 0.62, 0.62, 0.62, 0.2 } },
    { "dopesheetScale", { 0.3, 0.3, 0.3, 1. } },
    { "dopesheetGrid", { 0.3, 0.3, 0.3, 1. } },
    // Script Editor: the colours of a light code editor
    { "currentLineColor", { 0.9, 0.9, 0.82, 1. } },
    { "keywordColor", { 0.55, 0.35, 0., 1. } },
    { "operatorColor", { 0.15, 0.15, 0.15, 1. } },
    { "braceColor", { 0.1, 0.1, 0.1, 1. } },
    { "classDefColor", { 0.55, 0.35, 0., 1. } },
    { "stringsColor", { 0.7, 0.1, 0., 1. } },
    { "commentsColor", { 0.15, 0.45, 0.15, 1. } },
    { "selfColor", { 0.55, 0.35, 0., 1. } },
    { "numbersColor", { 0., 0.4, 0.6, 1. } },
};

// the value of dimension dim of the colour knob in the theme (Dark or Light)
double
themeValue(KnobColor* knob,
           int theme,
           int dim)
{
    assert(theme == NATRON_APPEARANCE_THEME_DARK || theme == NATRON_APPEARANCE_THEME_LIGHT);
    if (theme == NATRON_APPEARANCE_THEME_LIGHT) {
        for (const ThemeColor& c : kLightThemeColors) {
            if (knob->getName() == c.name) {
                return c.rgba[dim];
            }
        }
    }

    return knob->getDefaultValue(dim);
}

NATRON_NAMESPACE_ANONYMOUS_EXIT

int
Settings::effectiveAppearanceTheme() const
{
    const int theme = _appearanceTheme->getValue();
    if (theme == NATRON_APPEARANCE_THEME_SYSTEM) {
        return (_systemColorScheme == SystemColorScheme::Light) ? NATRON_APPEARANCE_THEME_LIGHT : NATRON_APPEARANCE_THEME_DARK;
    }
    if ( (theme == NATRON_APPEARANCE_THEME_LIGHT) || (theme == NATRON_APPEARANCE_THEME_CUSTOM) ) {
        return theme;
    }

    return NATRON_APPEARANCE_THEME_DARK;
}

double
Settings::appearanceValue(KnobColor* knob,
                          int dim) const
{
    const int theme = effectiveAppearanceTheme();

    return (theme == NATRON_APPEARANCE_THEME_CUSTOM) ? knob->getValue(dim) : themeValue(knob, theme, dim);
}

std::map<std::string, std::vector<double> >
Settings::getThemeColors(bool light) const
{
    std::map<std::string, std::vector<double> > colors;
    for (KnobColor * knob : getAppearanceColorKnobs()) {
        std::vector<double>& values = colors[knob->getName()];
        for (int dim = 0; dim < knob->getDimension(); ++dim) {
            values.push_back( themeValue(knob, light ? NATRON_APPEARANCE_THEME_LIGHT : NATRON_APPEARANCE_THEME_DARK, dim) );
        }
    }

    return colors;
}

void
Settings::startCustomThemeFrom(int theme)
{
    // Custom first: the colours are then set as Custom colours (a colour set with another theme selects Custom anyway),
    // and the interface is restyled once, at the next pass of the event loop, with all of them
    _appearanceTheme->setValue(NATRON_APPEARANCE_THEME_CUSTOM);
    for (KnobColor * knob : getAppearanceColorKnobs()) {
        for (int dim = 0; dim < knob->getDimension(); ++dim) {
            knob->setValue(themeValue(knob, theme, dim), ViewSpec::all(), dim);
        }
    }
}

void
Settings::updateAppearanceColorsEnabled()
{
    // the colours can be changed only with the Custom theme, which uses them; with the others they keep their values
    const bool custom = ( _appearanceTheme->getValue() == NATRON_APPEARANCE_THEME_CUSTOM );
    for (KnobColor* knob : getAppearanceColorKnobs()) {
        knob->setAllDimensionsEnabled(custom);
    }
}

void
Settings::refreshAppearance()
{
    // what shows the colours: the stylesheet, the Script Editor, the widgets that paint with them; each refresh is
    // done once, at the next pass of the event loop
    appPTR->reloadStylesheets();
    appPTR->reloadScriptEditorColors();
    appPTR->repaintAllWidgets();
}

void
Settings::applySystemColorScheme(SystemColorScheme scheme)
{
    const int before = effectiveAppearanceTheme();
    _systemColorScheme = scheme;
    if ( effectiveAppearanceTheme() != before ) {
        refreshAppearance();
    }
}

bool
Settings::isLightAppearance() const
{
    // the text is darker than the background of the widgets
    const double text = 0.2126 * appearanceValue(_textColor.get(), 0) + 0.7152 * appearanceValue(_textColor.get(), 1) + 0.0722 * appearanceValue(_textColor.get(), 2);
    const double base = 0.2126 * appearanceValue(_baseColor.get(), 0) + 0.7152 * appearanceValue(_baseColor.get(), 1) + 0.0722 * appearanceValue(_baseColor.get(), 2);

    return text < base;
}

void
Settings::restoreDefaultAppearance()
{
    std::vector<KnobI*> resetKnobs;
    const std::vector<KnobColor*> colors = getAppearanceColorKnobs();

    for (KnobColor* isColorKnob : colors) {
        // the changes go through onKnobValueChanged(), which refreshes what shows the colour (the stylesheet,
        // the Script Editor, the widgets that paint with it, the node graph), once for all of them
        for (int j = 0; j < isColorKnob->getDimension(); ++j) {
            isColorKnob->resetToDefaultValue(j);
        }
        resetKnobs.push_back(isColorKnob);
    }
    // the default appearance: that of the Dark theme (resetToDefaultValue() enabled each colour again)
    _appearanceTheme->resetToDefaultValue(0);
    updateAppearanceColorsEnabled();
    resetKnobs.push_back( _appearanceTheme.get() );
    _defaultAppearanceOutdated = false;
    // the new default appearance is kept at the next launch
    saveSettings(resetKnobs, false, false);
}

std::string
Settings::getUserStyleSheetFilePath() const
{
    return _qssFile->getValue();
}

void
Settings::setRenderQueuingEnabled(bool enabled)
{
    _queueRenders->setValue(enabled);
    saveSetting( _queueRenders.get() );
}

bool
Settings::isRenderQueuingEnabled() const
{
    return _queueRenders->getValue();
}

bool
Settings::isFileDialogEnabledForNewWriters() const
{
    return _filedialogForWriters->getValue();
}

bool
Settings::isDriveLetterToUNCPathConversionEnabled() const
{
    return !_enableMappingFromDriveLettersToUNCShareNames->getValue();
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_Settings.cpp"
