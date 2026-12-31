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

#include <cstdlib>
#include <map>
#include <vector>
#include <memory>
#include <string>

#include <gtest/gtest.h>

#include <QtCore/QByteArray>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QProcessEnvironment>
#include <QtCore/QRegularExpression>
#include <QtCore/QString>
#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/Settings.h"
#include "Global/ProcInfo.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

// A project saves its OpenColorIO configuration, and uses it when it is loaded (#3083): Natron 2.5 used the
// configuration of the preferences (or $OCIO), so that a project opened on another computer, or after a change of the
// preference, silently used another one. The preferences now give the configuration of new projects only; $OCIO, if it
// was set when Natron started, overrides the project's. The configurations of these tests are empty config.ocio files,
// which no plug-in reads: the OpenColorIO plug-ins read the configuration when they are first described, and the two
// tests that describe some (Natron25ProjectWithRead, OcioPluginWithoutOcioParamsReadsTheConfig) do it under the
// configuration of the process.

namespace {
// The OpenColorIO state of the process, restored when the scope ends, also after a failed ASSERT: the OCIO
// environment variable, the one at startup (Settings::getOcioEnvAtStartup(), none meanwhile), the configuration of
// the plug-ins (none meanwhile: a project may change it), and the preference; the project is reset.
class OcioConfigScope
{
public:
    OcioConfigScope()
        : _settings( appPTR->getCurrentSettings() )
        , _hadEnv( qEnvironmentVariableIsSet(NATRON_OCIO_ENV_VAR_NAME) )
        , _env( qEnvironmentVariable(NATRON_OCIO_ENV_VAR_NAME) )
        , _envAtStartup( _settings->getOcioEnvAtStartup() )
        , _envAtStartupInherited( _settings->isOcioEnvAtStartupInherited() )
        , _menu( _settings->getKnobByNameAndType<KnobChoice>("ocioConfig") )
        , _customFile( _settings->getKnobByNameAndType<KnobFile>("ocioCustomConfigFile") )
        , _menuValue( _menu ? _menu->getValue() : 0 )
        , _customFileValue( _customFile ? _customFile->getValue() : std::string() )
    {
        _pluginsUsedConfig = appPTR->setOCIOConfigUsedByPluginsForTesting(false, QString(), &_pluginsConfig);
        _settings->setOcioEnvAtStartupForTesting( QString() );
    }

    OcioConfigScope(const OcioConfigScope&) = delete;
    OcioConfigScope& operator=(const OcioConfigScope&) = delete;

    // a destructor must not throw (C.36, C.37): a failure, whatever its type, is reported as a test failure
    ~OcioConfigScope()
    {
        try {
            if (_customFile && _menu) {
                _customFile->setValue(_customFileValue);
                _menu->setValue(_menuValue);
            }
            // $OCIO first, so that the reset doesn't give the project a temporary configuration of the test
            if (_hadEnv) {
                _settings->setCurrentOcioConfig(_env); // and the [OCIO] project path
            } else {
                qunsetenv(NATRON_OCIO_ENV_VAR_NAME);
            }
            QString ignored;
            appPTR->setOCIOConfigUsedByPluginsForTesting(true, _env, &ignored); // the reset doesn't change it
            _settings->setOcioEnvAtStartupForTesting(_envAtStartup, _envAtStartupInherited);
            appPTR->getTopLevelInstance()->getProject()->resetProject();
            appPTR->setOCIOConfigUsedByPluginsForTesting(_pluginsUsedConfig, _pluginsConfig, &ignored);
        } catch (const std::exception& e) {
            ADD_FAILURE() << "restoring the OpenColorIO configuration: " << e.what();
        } catch (...) {
            ADD_FAILURE() << "restoring the OpenColorIO configuration: unknown exception";
        }
    }

    // the preferences select "Custom config" (the last entry of the menu), with file
    [[nodiscard]] bool setPreference(const QString& file)
    {
        if (!_menu || !_customFile) {
            return false;
        }
        _menu->setValue(_menu->getNumEntries() - 1);
        _customFile->setValue( file.toStdString() );

        return _settings->getOcioConfigForNewProjects() == file.toStdString();
    }

    // the preferences select the entry of the menu whose ID is id (a bundled or built-in configuration)
    [[nodiscard]] bool selectMenuEntry(const std::string& id)
    {
        if (!_menu) {
            return false;
        }
        const std::vector<ChoiceOption> entries = _menu->getEntries_mt_safe();
        for (std::size_t i = 0; i < entries.size(); ++i) {
            if (entries[i].id == id) {
                _menu->setValue( (int)i );

                return _settings->getOcioConfigForNewProjects() == id;
            }
        }

        return false;
    }

    const QString& envAtStartup() const
    {
        return _envAtStartup;
    }

private:
    SettingsPtr _settings;
    bool _hadEnv;
    QString _env;
    QString _envAtStartup;
    bool _envAtStartupInherited;
    bool _pluginsUsedConfig = false;
    QString _pluginsConfig;
    KnobChoicePtr _menu;
    KnobFilePtr _customFile;
    int _menuValue;
    std::string _customFileValue;
};

// Two configurations, a/config.ocio and b/config.ocio, outside the folder of the saved projects (dir()), which a
// project saves by their paths, and inProject(), the configuration in/config.ocio of that folder, which a project
// saves as [Project]/in/config.ocio
class TwoConfigs
{
public:
    TwoConfigs()
    {
        if ( !_dir.isValid() || !_projects.isValid() ) {
            return;
        }
        _ok = QDir(_dir.path()).mkpath( QString::fromUtf8("a") ) && QDir(_dir.path()).mkpath( QString::fromUtf8("b") ) &&
              QDir(_projects.path()).mkpath( QString::fromUtf8("in") ) &&
              NatronTest::writeFile( a(), QByteArray("ocio_profile_version: 2\n") ) &&
              NatronTest::writeFile( b(), QByteArray("ocio_profile_version: 2\n") ) &&
              NatronTest::writeFile( inProject(), QByteArray("ocio_profile_version: 2\n") );
    }

    bool isValid() const
    {
        return _ok;
    }

    // the folder of the saved projects
    QString dir() const
    {
        return _projects.path() + QLatin1Char('/');
    }

    QString configsDir() const
    {
        return _dir.path() + QLatin1Char('/');
    }

    QString a() const
    {
        return configsDir() + QString::fromUtf8("a/config.ocio");
    }

    QString b() const
    {
        return configsDir() + QString::fromUtf8("b/config.ocio");
    }

    QString inProject() const
    {
        return dir() + QString::fromUtf8("in/config.ocio");
    }

private:
    QTemporaryDir _dir;
    QTemporaryDir _projects;
    bool _ok = false;
};

// (from the wide environment on Windows, as Natron sets it)
QString
currentOcioConfig()
{
    return qEnvironmentVariable(NATRON_OCIO_ENV_VAR_NAME);
}

std::string
projectOcioConfig(const ProjectPtr& project)
{
    const KnobFilePtr knob = project->getKnobByNameAndType<KnobFile>("ocioConfig");

    return knob ? knob->getValue() : std::string("(no ocioConfig parameter)");
}

void
setProjectOcioConfig(const ProjectPtr& project,
                     const std::string& config)
{
    const KnobFilePtr knob = project->getKnobByNameAndType<KnobFile>("ocioConfig");

    ASSERT_TRUE( bool(knob) );
    knob->setValue(config);
}

std::string
ocioProjectPath(const ProjectPtr& project)
{
    std::map<std::string, std::string> env;

    project->getEnvironmentVariables(env);

    return env[NATRON_OCIO_ENV_VAR_NAME];
}

// A node with an OCIO Config File and a colorspace that the project set, as the OpenColorIO plug-ins have
// (ProjectPrivate::hasOcioNodes()), without those plug-ins: a Group with user parameters
void
createOcioNode(const AppInstancePtr& app)
{
    const std::string a = app->getAppIDString();
    const std::string script =
        "g = " + a + ".createNode('fr.inria.built-in.Group')\n"
        "g.createStringParam('ocioConfigFile', 'OCIO Config File')\n"
        "p = g.createStringParam('ocioTestSpace', 'Colorspace')\n"
        "p.setValue('scene_linear')\n"
        "g.refreshUserParamsGUI()\n";
    std::string error, output;

    ASSERT_TRUE( ::Natron::Python::interpretPythonScript(script, &error, &output) ) << error << output;
}

// A Python project without its ocioConfig line, as a script written by hand or by another program
bool
stripOcioConfigFromPython(QByteArray* contents)
{
    QString text = QString::fromUtf8(*contents);
    const QRegularExpression line( QString::fromUtf8("param = app\\.getProjectParam\\([\"']ocioConfig[\"']\\)\\r?\\n(?:[ \\t][^\\n]*\\n|del param\\r?\\n)*") );
    if ( !line.match(text).hasMatch() ) {
        return false;
    }
    text.replace( line, QString() );
    *contents = text.toUtf8();

    // the OCIO Config File of an OpenColorIO node stays
    return !text.contains( QRegularExpression( QString::fromUtf8("getProjectParam\\([\"']ocioConfig[\"']\\)") ) );
}

// Whether the project file contents (text or Python; a binary file isn't checked, its load is) has the project's
// ocioConfig (not the OCIO Config File, ocioConfigFile, of a node)
bool
savesOcioConfig(const QByteArray& contents,
                ProjectFileFormatEnum format)
{
    switch (format) {
    case eProjectFileFormatText:
        return contents.contains("<Name>ocioConfig</Name>");
    case eProjectFileFormatPython:
        return QString::fromUtf8(contents).contains( QRegularExpression( QString::fromUtf8("getProjectParam\\([\"']ocioConfig[\"']\\)") ) );
    default:
        return false;
    }
}

bool
saveCopy(const ProjectPtr& project,
         const QString& dir,
         const QString& name,
         ProjectFileFormatEnum format)
{
    return project->saveProject_imp(dir, name, false /*autoSave*/, false /*updateProjectProperties*/, 0, 0, format);
}
// The saved value of the parameters named name, in the text of a project, replaced by value
void
replaceSavedValues(QString* text,
                   const char* name,
                   const char* value)
{
    const QRegularExpression saved( QString::fromUtf8("(<Name>%1</Name>.*?<Value>)[^<]*(</Value>)").arg( QString::fromUtf8(name) ),
                                    QRegularExpression::DotMatchesEverythingOption );
    ASSERT_TRUE( saved.match(*text).hasMatch() ) << name;
    text->replace( saved, QString::fromUtf8("\\1%1\\2").arg( QString::fromUtf8(value) ) );
}

// Saves the project as Natron 2.5 did, without its configuration. The colorspaces of the OpenColorIO plug-ins have the
// declared default that Natron 2.5.0 saved (Tests/data/DecoderChoice-2.5.ntp, OcioRoles-2.5.ntp), scene_linear, which
// the load restores: since openfx-io's commit cbb7bcfb, the readers and writers declare none.
void
saveAsNatron25(const ProjectPtr& project,
               const QString& dir,
               const QString& name)
{
    ASSERT_TRUE( saveCopy( project, dir, QString::fromUtf8("saved.ntp"), eProjectFileFormatText ) );
    QByteArray contents = NatronTest::readFile( dir + QString::fromUtf8("saved.ntp") );
    QString text = QString::fromUtf8(contents);
    const QRegularExpression ocioConfigKnob( QString::fromUtf8("\\r?\\n\\t<item>\\r?\\n\\t\\t<Name>ocioConfig</Name>.*?\\r?\\n\\t</item>"),
                                             QRegularExpression::DotMatchesEverythingOption );
    ASSERT_TRUE( ocioConfigKnob.match(text).hasMatch() ) << "the project doesn't save ocioConfig";
    text.replace( ocioConfigKnob, QString() );
    const QRegularExpression knobsCount( QString::fromUtf8("<ProjectKnobsCount>([0-9]+)</ProjectKnobsCount>") );
    const QRegularExpressionMatch count = knobsCount.match(text);
    ASSERT_TRUE( count.hasMatch() );
    text.replace( count.capturedStart(), count.capturedLength(),
                  QString::fromUtf8("<ProjectKnobsCount>%1</ProjectKnobsCount>").arg(count.captured(1).toInt() - 1) );
    const QRegularExpression colorspaceDefault( QString::fromUtf8("(<Name>ocio(?:Input|Output)Space</Name>.*?<Default>)[^<]*(</Default>)"),
                                                QRegularExpression::DotMatchesEverythingOption );
    text.replace( colorspaceDefault, QString::fromUtf8("\\1scene_linear\\2") );
    contents = text.toUtf8();
    ASSERT_TRUE( NatronTest::markSavedByNatron25(&contents) );
    ASSERT_TRUE( NatronTest::writeFile(dir + name, contents) );
}
// A node of pluginID in the project of the top-level app, created as a script creates it
NodePtr
createNodeSilently(const char* pluginID)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( pluginID, app->getProject() );

    // without a file name, a Read that isn't created silently asks for a file (and fails without a GUI)
    args.setProperty<bool>(kCreateNodeArgsPropSilent, true);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);

    return app->createNode(args);
}

// A Read without a file, in the project of the top-level app
NodePtr
createReadWithoutFile()
{
    return createNodeSilently(PLUGINID_NATRON_READ);
}

// The index of an entry of the menu menuName of node, not its current one, whose ID names its colorspace without
// ambiguity ("name", or "family/name" in a cascading menu; a name may have a '/'), with that colorspace in *colorspace;
// -1 if there is none
int
otherOcioMenuEntry(const NodePtr& node,
                   const char* menuName,
                   std::string* colorspace)
{
    const KnobChoicePtr menu = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(menuName) );
    if (!menu) {
        return -1;
    }
    const std::vector<ChoiceOption> entries = menu->getEntries_mt_safe();
    const int current = menu->getValue();
    for (int i = 0; i < (int)entries.size(); ++i) {
        const std::string& id = entries[i].id;
        const std::size_t slash = id.find('/');
        if ( (i != current) && ( (slash == std::string::npos) || (id.find('/', slash + 1) == std::string::npos) ) ) {
            *colorspace = (slash == std::string::npos) ? id : id.substr(slash + 1);

            return i;
        }
    }

    return -1;
}

// Sets the colorspace parameter name of node, which has a menu (name + "Index"), to another colorspace of that menu,
// as a user does (by its name: a Read without a file doesn't follow an edit of its menu). The plug-in keeps the name,
// or gives it the canonical name of its colorspace (a role: color_picking for Raw in blender), which its menu then
// shows; it gives a name that its configuration doesn't have its default colorspace.
void
setOtherOcioColorspace(const NodePtr& node,
                       const char* name)
{
    const std::string menuName = std::string(name) + "Index";
    std::string colorspace;
    const int entry = otherOcioMenuEntry(node, menuName.c_str(), &colorspace);
    ASSERT_GE(entry, 0) << name;
    const KnobStringPtr str = std::dynamic_pointer_cast<KnobString>( node->getKnobByName(name) );
    const KnobChoicePtr menu = std::dynamic_pointer_cast<KnobChoice>( node->getKnobByName(menuName) );
    ASSERT_TRUE(str && menu) << name;
    const std::string before = str->getValue();
    str->setValue(colorspace);
    ASSERT_NE( before, str->getValue() ) << name;
    EXPECT_TRUE( (str->getValue() == colorspace) || (menu->getValue() == entry) )
            << name << ": " << colorspace << " (entry " << entry << ") became " << str->getValue() << " (entry "
            << menu->getValue() << ")";
}
} // anonymous namespace

// A new project gets the configuration of the preferences, which the plug-ins then use, and saves its own: a text,
// binary or Python project loads with it, whatever the preference is then. A path may start with [Project].
TEST(ProjectOcioConfig, SavedAndLoaded)
{
    TwoConfigs configs;
    ASSERT_TRUE( configs.isValid() );
    OcioConfigScope scope;
    ASSERT_TRUE( scope.setPreference( configs.a() ) );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    EXPECT_EQ( configs.a().toStdString(), projectOcioConfig(project) );
    EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
    EXPECT_EQ( QDir::cleanPath( configs.configsDir() + QString::fromUtf8("a") ).toStdString(), ocioProjectPath(project) );

    // the project's configuration changes: the plug-ins use it (no OpenColorIO node was made)
    setProjectOcioConfig( project, configs.b().toStdString() );
    EXPECT_EQ( configs.b().toStdString(), currentOcioConfig().toStdString() );
    EXPECT_EQ( QDir::cleanPath( configs.configsDir() + QString::fromUtf8("b") ).toStdString(), ocioProjectPath(project) );
    EXPECT_TRUE( project->getOcioConfigNote().isEmpty() ) << project->getOcioConfigNote().toStdString();

    // Restore Defaults: the configuration of new projects
    setProjectOcioConfig( project, std::string() );
    EXPECT_EQ( configs.a().toStdString(), projectOcioConfig(project) );
    EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
    setProjectOcioConfig( project, configs.b().toStdString() );
    EXPECT_EQ( configs.b().toStdString(), currentOcioConfig().toStdString() );

    // with a node: a Python project sets its configuration before its first node is made
    createOcioNode( appPTR->getTopLevelInstance() );

    const struct
    {
        ProjectFileFormatEnum format;
        const char* file;
    } formats[] = {
        { eProjectFileFormatText, "text.ntp" },
        { eProjectFileFormatBinary, "binary.ntp" },
        { eProjectFileFormatPython, "python.py" },
    };
    for (const auto& f : formats) {
        SCOPED_TRACE(f.file);
        const QString file = QString::fromUtf8(f.file);
        ASSERT_TRUE( saveCopy(project, configs.dir(), file, f.format) );
        project->resetProject(); // a new project: the preference's
        EXPECT_EQ( configs.a().toStdString(), projectOcioConfig(project) );
        EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
        ASSERT_TRUE( project->loadProject(configs.dir(), file) );
        EXPECT_TRUE( project->hasNodes() );
        EXPECT_EQ( configs.b().toStdString(), projectOcioConfig(project) );
        EXPECT_EQ( configs.b().toStdString(), currentOcioConfig().toStdString() );
        EXPECT_TRUE( project->getOcioConfigNote().isEmpty() ) << project->getOcioConfigNote().toStdString();
    }

    // a path in the folder of the project, which a saved project has ([Project])
    setProjectOcioConfig(project, "[" NATRON_PROJECT_ENV_VAR_NAME "]/in/config.ocio");
    EXPECT_TRUE( Settings::isSameOcioConfig( configs.inProject(), currentOcioConfig() ) ) << currentOcioConfig().toStdString();
}

// A project saved by Natron 2.5 has no configuration: it gets the configuration of new projects, which it saves from
// now on. With an OpenColorIO node, a note says that Natron 2.5 used blender by default, and how to install it.
TEST(ProjectOcioConfig, Natron25ProjectGetsConfigOfNewProjects)
{
    TwoConfigs configs;
    ASSERT_TRUE( configs.isValid() );
    OcioConfigScope scope;
    ASSERT_TRUE( scope.setPreference( configs.a() ) );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();

#ifdef NATRON_TESTS_DATA_DIR
    // the committed 2.5.0 project: no OpenColorIO node, no note
    const QString data = QString::fromUtf8(NATRON_TESTS_DATA_DIR "/ProjectFileFormat-2.5.ntp");
    if ( QFile::exists(data) ) {
        ASSERT_TRUE( QFile::copy( data, configs.dir() + QString::fromUtf8("ProjectFileFormat-2.5.ntp") ) );
        setProjectOcioConfig( project, configs.b().toStdString() ); // what the project had before: not kept
        ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8("ProjectFileFormat-2.5.ntp") ) );
        EXPECT_EQ( configs.a().toStdString(), projectOcioConfig(project) );
        EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
        EXPECT_TRUE( project->getOcioConfigNote().isEmpty() ) << project->getOcioConfigNote().toStdString();
        project->resetProject();
    } else {
        NatronTest::skipPart("Tests/data not found");
    }
#endif

    // a project with an OpenColorIO node, saved without its configuration by Natron 2.5
    createOcioNode( appPTR->getTopLevelInstance() );
    setProjectOcioConfig( project, configs.b().toStdString() );
    ASSERT_NO_FATAL_FAILURE( saveAsNatron25( project, configs.dir(), QString::fromUtf8("natron25.ntp") ) );
    project->resetProject();

    ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8("natron25.ntp") ) );
    EXPECT_EQ( configs.a().toStdString(), projectOcioConfig(project) );
    EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
    const QString note = project->getOcioConfigNote();
    EXPECT_TRUE( note.contains( QString::fromUtf8("2.5") ) ) << note.toStdString();
    EXPECT_TRUE( note.contains( QString::fromUtf8("blender") ) ) << note.toStdString();
    EXPECT_TRUE( note.contains( Settings::getBlenderOcioConfigUrl() ) ) << note.toStdString();
    EXPECT_TRUE( note.contains( configs.a() ) ) << note.toStdString();

    // with the OCIO environment variable at startup, which Natron 2.5 used too: no note, and the project, which uses
    // it, doesn't save it (the variable overrides the configuration of the project)
    appPTR->getCurrentSettings()->setOcioEnvAtStartupForTesting( configs.b() );
    appPTR->getCurrentSettings()->setCurrentOcioConfig( configs.b() );
    project->resetProject();
    ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8("natron25.ntp") ) );
    EXPECT_EQ( std::string(), projectOcioConfig(project) );
    EXPECT_EQ( configs.b().toStdString(), currentOcioConfig().toStdString() );
    EXPECT_TRUE( project->getOcioConfigNote().isEmpty() ) << project->getOcioConfigNote().toStdString();
    ASSERT_TRUE( saveCopy( project, configs.dir(), QString::fromUtf8("overridden.ntp"), eProjectFileFormatText ) );
    EXPECT_FALSE( savesOcioConfig( NatronTest::readFile( configs.dir() + QString::fromUtf8("overridden.ntp") ), eProjectFileFormatText ) );
    appPTR->getCurrentSettings()->setOcioEnvAtStartupForTesting( QString() );
    appPTR->getCurrentSettings()->setCurrentOcioConfig( configs.a() );
    project->resetProject();
    ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8("natron25.ntp") ) );

    // saved again, it has its configuration
    ASSERT_TRUE( saveCopy( project, configs.dir(), QString::fromUtf8("resaved.ntp"), eProjectFileFormatText ) );
    project->resetProject();
    ASSERT_TRUE( scope.setPreference( configs.b() ) );
    project->resetProject();
    ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8("resaved.ntp") ) );
    EXPECT_EQ( configs.a().toStdString(), projectOcioConfig(project) );
    EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
    EXPECT_TRUE( project->getOcioConfigNote().isEmpty() ) << project->getOcioConfigNote().toStdString();
}

// A Natron 2.5 project with a Read: no note while its colorspaces keep their defaults, which it takes from the
// configuration it gets, and the OpenColorIO plug-ins hide and disable a colorspace parameter whose value is valid,
// which the project then saves; a note once a colorspace was set (the input colorspace of a reader, whose plug-in
// follows the file type unless the user set it, or the output one), or with a colorspace that the configuration
// doesn't have. The colorspaces of the readers of openfx-io have a declared default, or none (since its commit
// cbb7bcfb: a new node gets one, and the default of its menu).
TEST(ProjectOcioConfig, Natron25ProjectWithRead)
{
    // ReadOIIO is the placeholder decoder of a Read node without a file (READ_NODE_DEFAULT_READER)
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READOIIO }, "openfx-io") || !NatronTest::requireOcioConfig() ) {
        return;
    }
    // The OpenColorIO plug-ins keep the configuration of their first description in this process: describe them with
    // the configuration of the process, not with the empty one of the test, which the later tests would get
    createReadWithoutFile()->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);

    TwoConfigs configs;
    ASSERT_TRUE( configs.isValid() );
    OcioConfigScope scope;
    ASSERT_TRUE( scope.setPreference( configs.a() ) );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();

    NodePtr read = createReadWithoutFile();
    ASSERT_TRUE(read);
    const char* const spaces[2] = { "ocioInputSpace", "ocioOutputSpace" };
    for (const char* name : spaces) {
        KnobIPtr knob = read->getKnobByName(name);
        ASSERT_TRUE( knob && dynamic_cast<KnobStringBase*>( knob.get() ) ) << name;
        knob->setSecret(true);
        knob->setAllDimensionsEnabled(false);
    }
    ASSERT_NO_FATAL_FAILURE( saveAsNatron25( project, configs.dir(), QString::fromUtf8("defaults.ntp") ) );
    const QString defaults = QString::fromUtf8( NatronTest::readFile( configs.dir() + QString::fromUtf8("defaults.ntp") ) );
    EXPECT_TRUE( defaults.contains( QString::fromUtf8("<Name>ocioOutputSpace</Name>") ) );
    EXPECT_FALSE( defaults.contains( QString::fromUtf8("<Default></Default>") ) ); // (none of the colorspaces)
    ASSERT_NO_FATAL_FAILURE( setOtherOcioColorspace(read, "ocioOutputSpace") );
    ASSERT_NO_FATAL_FAILURE( saveAsNatron25( project, configs.dir(), QString::fromUtf8("set.ntp") ) );
    project->resetProject();
    read = createReadWithoutFile();
    ASSERT_TRUE(read);
    ASSERT_NO_FATAL_FAILURE( setOtherOcioColorspace(read, "ocioInputSpace") );
    // as a choice in the menu of the panel does (Tests/data/OcioRoles-2.5.py)
    const KnobBoolPtr inputSpaceSet = std::dynamic_pointer_cast<KnobBool>( read->getKnobByName("ocioInputSpaceSet") );
    ASSERT_TRUE(inputSpaceSet);
    inputSpaceSet->setValue(true);
    ASSERT_NO_FATAL_FAILURE( saveAsNatron25( project, configs.dir(), QString::fromUtf8("inputset.ntp") ) );
    project->resetProject();

    // a colorspace that the configuration doesn't have, as a project made with another one saved it
    QString missing = defaults;
    ASSERT_NO_FATAL_FAILURE( replaceSavedValues(&missing, "ocioOutputSpace", "not a colorspace of the configuration") );
    ASSERT_TRUE( NatronTest::writeFile( configs.dir() + QString::fromUtf8("missing.ntp"), missing.toUtf8() ) );

    ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8("defaults.ntp") ) );
    EXPECT_EQ( configs.a().toStdString(), projectOcioConfig(project) );
    EXPECT_TRUE( project->getOcioConfigNote().isEmpty() ) << project->getOcioConfigNote().toStdString();
    for (const char* file : { "set.ntp", "inputset.ntp", "missing.ntp" }) {
        SCOPED_TRACE(file);
        project->resetProject();
        ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8(file) ) );
        EXPECT_TRUE( project->getOcioConfigNote().contains( QString::fromUtf8("2.5") ) ) << project->getOcioConfigNote().toStdString();
    }
}

// Tests/data/DecoderChoice-2.5.ntp, saved by Natron 2.5.0 with its Read and Write nodes at their defaults: their
// colorspaces are those that the plug-ins give the type of their file (sRGB for the output of a Write of a PNG file,
// whose declared default was scene_linear), which are not set by the project: no note
TEST(ProjectOcioConfig, Natron25ProjectWithReadAndWriteAtTheirDefaults)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_READOIIO, PLUGINID_OFX_WRITEOIIO }, "openfx-io") ) {
        return;
    }
#ifdef NATRON_TESTS_DATA_DIR
    // ReadOIIO and WriteOIIO (the placeholder encoder) described with the configuration of the process (see
    // Natron25ProjectWithRead)
    for (const char* id : { PLUGINID_NATRON_READ, PLUGINID_NATRON_WRITE }) {
        NodePtr node = createNodeSilently(id);
        ASSERT_TRUE(node) << id;
        node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    }

    TwoConfigs configs;
    ASSERT_TRUE( configs.isValid() );
    OcioConfigScope scope;
    ASSERT_TRUE( scope.setPreference( configs.a() ) );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    const QString name = QString::fromUtf8("DecoderChoice-2.5.ntp");
    ASSERT_TRUE( QFile::copy(QString::fromUtf8(NATRON_TESTS_DATA_DIR "/") + name, configs.dir() + name) );
    ASSERT_TRUE( project->loadProject(configs.dir(), name) );
    ASSERT_TRUE( project->getNodeByName("Read1") && project->getNodeByName("Write1") );
    EXPECT_TRUE( project->getOcioConfigNote().isEmpty() ) << project->getOcioConfigNote().toStdString();
    project->resetProject();
#else
    NatronTest::skipPart("Tests/data not found");
#endif
}

// A Natron 2.5 project with the OpenColorIO plug-ins OCIOColorSpace and OCIODisplay, whose names have no declared
// default since openfx-io's #720 (a new node gets them, and the defaults of their menus): no note while they keep them,
// a note once a colorspace was set, or with a colorspace that the configuration doesn't have
TEST(ProjectOcioConfig, Natron25ProjectWithOcioPlugins)
{
    const char* const colorspace = "fr.inria.openfx.OCIOColorSpace";
    const char* const display = "fr.inria.openfx.OCIODisplay";
    if ( !NatronTest::requirePlugins({ colorspace, display }, "openfx-io") || !NatronTest::requireOcioConfig() ) {
        return;
    }
    // described with the configuration of the process (see Natron25ProjectWithRead)
    for (const char* id : { colorspace, display }) {
        NodePtr node = createNodeSilently(id);
        ASSERT_TRUE(node) << id;
        node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    }

    TwoConfigs configs;
    ASSERT_TRUE( configs.isValid() );
    OcioConfigScope scope;
    ASSERT_TRUE( scope.setPreference( configs.a() ) );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();

    NodePtr node = createNodeSilently(colorspace);
    ASSERT_TRUE(node);
    ASSERT_TRUE( createNodeSilently(display) );
    ASSERT_NO_FATAL_FAILURE( saveAsNatron25( project, configs.dir(), QString::fromUtf8("defaults.ntp") ) );
    ASSERT_NO_FATAL_FAILURE( setOtherOcioColorspace(node, "ocioOutputSpace") );
    ASSERT_NO_FATAL_FAILURE( saveAsNatron25( project, configs.dir(), QString::fromUtf8("set.ntp") ) );
    project->resetProject();
    QString missing = QString::fromUtf8( NatronTest::readFile( configs.dir() + QString::fromUtf8("defaults.ntp") ) );
    ASSERT_NO_FATAL_FAILURE( replaceSavedValues(&missing, "ocioInputSpace", "not a colorspace of the configuration") );
    ASSERT_TRUE( NatronTest::writeFile( configs.dir() + QString::fromUtf8("missing.ntp"), missing.toUtf8() ) );

    ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8("defaults.ntp") ) );
    EXPECT_TRUE( project->getOcioConfigNote().isEmpty() ) << project->getOcioConfigNote().toStdString();
    for (const char* file : { "set.ntp", "missing.ntp" }) {
        SCOPED_TRACE(file);
        project->resetProject();
        ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8(file) ) );
        EXPECT_TRUE( project->getOcioConfigNote().contains( QString::fromUtf8("2.5") ) ) << project->getOcioConfigNote().toStdString();
    }
    project->resetProject();
}

// A Natron 2.5 project whose OpenColorIO node set a display, a view, a look combination or a look of the Single Look
// menu (OCIODisplay's display and view, OCIOLookTransform's lookCombination and lookChoice) gets the note; a node
// without an OCIO Config File, or a look menu at its default, doesn't
TEST(ProjectOcioConfig, Natron25ProjectWithDisplayViewOrLook)
{
    TwoConfigs configs;
    ASSERT_TRUE( configs.isValid() );
    OcioConfigScope scope;
    ASSERT_TRUE( scope.setPreference( configs.a() ) );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const std::string a = appPTR->getTopLevelInstance()->getAppIDString();
    struct Case
    {
        const char* name;
        bool ocioNode; // with an OCIO Config File
        const char* param; // the Python lines that make the parameter p of the Group g and set it
        bool note;
    };
    const Case cases[] = {
        { "display", true, "p = g.createStringParam('display', 'Display')\np.setValue('sRGB')\n", true },
        { "view", true, "p = g.createStringParam('view', 'View')\np.setValue('Film')\n", true },
        { "lookCombination", true, "p = g.createStringParam('lookCombination', 'Look Combination')\np.setValue('di')\n", true },
        { "lookChoice", true, "p = g.createChoiceParam('lookChoice', 'Look')\np.addOption('a', '')\np.addOption('b', '')\np.setValue(1)\n", true },
        { "lookChoice at its default", true, "p = g.createChoiceParam('lookChoice', 'Look')\np.addOption('a', '')\np.addOption('b', '')\n", false },
        { "display of a node without OCIO Config File", false, "p = g.createStringParam('display', 'Display')\np.setValue('sRGB')\n", false },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        project->resetProject();
        const std::string script =
            "g = " + a + ".createNode('fr.inria.built-in.Group')\n" +
            ( c.ocioNode ? "g.createStringParam('ocioConfigFile', 'OCIO Config File')\n" : "" ) +
            c.param +
            "g.refreshUserParamsGUI()\n";
        std::string error, output;
        ASSERT_TRUE( ::Natron::Python::interpretPythonScript(script, &error, &output) ) << error << output;
        ASSERT_NO_FATAL_FAILURE( saveAsNatron25( project, configs.dir(), QString::fromUtf8("natron25.ntp") ) );
        project->resetProject();
        ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8("natron25.ntp") ) );
        const QString note = project->getOcioConfigNote();
        EXPECT_EQ( c.note, note.contains( QString::fromUtf8("2.5") ) ) << note.toStdString();
    }
}

// The OpenColorIO plug-ins without an ocio... parameter (OCIOCDLTransform, OCIOFileTransform) read the configuration
// too (OCIO::GetCurrentConfig()): their first description records it, after which a project can't change it. Natron
// describes a plug-in once per process, so the description is checked only if it is the first one;
// TestsOcioPluginRecord (Tests/CMakeLists.txt) runs this test alone, where it is.
TEST(ProjectOcioConfig, OcioPluginWithoutOcioParamsReadsTheConfig)
{
    EXPECT_TRUE( AppManager::isOCIOPluginID("fr.inria.openfx.OCIOCDLTransform") );
    EXPECT_TRUE( AppManager::isOCIOPluginID("fr.inria.openfx.OCIOFileTransform") );
    EXPECT_FALSE( AppManager::isOCIOPluginID("fr.inria.openfx.ReadOIIO") ); // its ocio... parameters say it
    EXPECT_FALSE( AppManager::isOCIOPluginID("fr.inria.openfx.OCI") );

    const char* const cdl = "fr.inria.openfx.OCIOCDLTransform";
    if ( !NatronTest::requirePlugins({ cdl }, "openfx-io") ) {
        return;
    }
    const Plugin* const plugin = appPTR->getPluginBinary(QString::fromUtf8(cdl), -1, -1, false);
    ASSERT_TRUE(plugin);
    ContextEnum ctx;
    if ( plugin->getOfxDesc(&ctx) ) {
        ASSERT_FALSE( qEnvironmentVariableIsSet("NATRON_TESTS_OCIO_PLUGIN_RECORD") )
            << "TestsOcioPluginRecord: OCIOCDLTransform was described before this test";
        NatronTest::skipPart("OCIOCDLTransform was described earlier in this process: TestsOcioPluginRecord checks "
                             "its first description");

        return;
    }
    // with the configuration of the process (see Natron25ProjectWithRead), which the scope keeps
    OcioConfigScope scope;
    QString config;
    ASSERT_FALSE( appPTR->isOCIOConfigUsedByPlugins(&config) );
    NatronTest::NodeScope nodes;
    ASSERT_TRUE( nodes.create(cdl) );
    EXPECT_TRUE( appPTR->isOCIOConfigUsedByPlugins(&config) );
}

// The OCIO environment variable, set when Natron started, overrides the project's configuration, which the project
// keeps (and saves); a note says so. The project doesn't save the variable: a new project has no configuration, and
// saves none, unless one is set in it, so that a project opened and saved again is the same file, in the three formats.
// Opened without the variable, such a project gets the configuration of new projects, with a note that says why.
TEST(ProjectOcioConfig, EnvironmentAtStartupOverrides)
{
    TwoConfigs configs;
    ASSERT_TRUE( configs.isValid() );
    OcioConfigScope scope;
    ASSERT_TRUE( scope.setPreference( configs.b() ) );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();

    // Project Settings shows the variable of this process, and the configuration can't be edited then
    const KnobStringPtr overrideKnob = project->getKnobByNameAndType<KnobString>("ocioConfigOverride");
    ASSERT_TRUE( bool(overrideKnob) );
    EXPECT_EQ( scope.envAtStartup().toStdString(), overrideKnob->getValue() );
    EXPECT_EQ( scope.envAtStartup().isEmpty(), overrideKnob->getIsSecret() );
    EXPECT_FALSE( overrideKnob->getIsPersistent() );
    const KnobFilePtr configKnob = project->getKnobByNameAndType<KnobFile>("ocioConfig");
    ASSERT_TRUE( bool(configKnob) );
    EXPECT_EQ( scope.envAtStartup().isEmpty(), configKnob->isEnabled(0) );

    // OCIO=a when Natron started
    appPTR->getCurrentSettings()->setOcioEnvAtStartupForTesting( configs.a() );
    appPTR->getCurrentSettings()->setCurrentOcioConfig( configs.a() );
    project->resetProject();
    EXPECT_EQ( std::string(), projectOcioConfig(project) );
    EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );

    createOcioNode( appPTR->getTopLevelInstance() );
    const struct
    {
        ProjectFileFormatEnum format;
        const char* file;
        const char* again;
    } formats[] = {
        { eProjectFileFormatText, "new.ntp", "again.ntp" },
        { eProjectFileFormatBinary, "new-binary.ntp", "again-binary.ntp" },
        { eProjectFileFormatPython, "new.py", "again.py" },
    };
    for (const auto& f : formats) {
        SCOPED_TRACE(f.file);
        const QString file = QString::fromUtf8(f.file);
        const QString again = QString::fromUtf8(f.again);
        ASSERT_TRUE( saveCopy(project, configs.dir(), file, f.format) );
        EXPECT_FALSE( savesOcioConfig( NatronTest::readFile( configs.dir() + file ), f.format ) );
        project->resetProject();
        ASSERT_TRUE( project->loadProject(configs.dir(), file) );
        EXPECT_EQ( std::string(), projectOcioConfig(project) );
        EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
        EXPECT_TRUE( project->getOcioConfigNote().isEmpty() ) << project->getOcioConfigNote().toStdString();
        ASSERT_TRUE( saveCopy(project, configs.dir(), again, f.format) );
        EXPECT_FALSE( savesOcioConfig( NatronTest::readFile( configs.dir() + again ), f.format ) );
    }

    // a configuration set in the project is saved, and kept when it is loaded
    setProjectOcioConfig( project, configs.b().toStdString() );
    EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
    ASSERT_TRUE( saveCopy( project, configs.dir(), QString::fromUtf8("saved.ntp"), eProjectFileFormatText ) );
    project->resetProject();
    ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8("saved.ntp") ) );
    EXPECT_EQ( configs.b().toStdString(), projectOcioConfig(project) );
    EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
    const QString note = project->getOcioConfigNote();
    EXPECT_TRUE( note.contains( configs.a() ) ) << note.toStdString();
    EXPECT_TRUE( note.contains( configs.b() ) ) << note.toStdString();
    EXPECT_TRUE( note.contains( QString::fromUtf8("OCIO environment variable") ) ) << note.toStdString();

    // in a process that Natron started, other than a render process (NatronRenderer started by a Python script), the
    // variable is the one of the first process: the note says to start that one without it
    appPTR->getCurrentSettings()->setOcioEnvAtStartupForTesting(configs.a(), true /*inherited*/);
    project->resetProject();
    ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8("saved.ntp") ) );
    EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
    const QString inheritedNote = project->getOcioConfigNote();
    EXPECT_TRUE( inheritedNote.contains( QString::fromUtf8("OCIO environment variable") ) ) << inheritedNote.toStdString();
    EXPECT_TRUE( inheritedNote.contains( QString::fromUtf8("first") ) ) << inheritedNote.toStdString();

    // the projects saved under the variable, without a configuration, opened without it: the configuration of new
    // projects, and a note that tells why it has none (not the advice for a project of Natron 2.5)
    appPTR->getCurrentSettings()->setOcioEnvAtStartupForTesting( QString() );
    for (const auto& f : formats) {
        SCOPED_TRACE(f.file);
        project->resetProject();
        ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8(f.file) ) );
        EXPECT_EQ( configs.b().toStdString(), projectOcioConfig(project) );
        EXPECT_EQ( configs.b().toStdString(), currentOcioConfig().toStdString() );
        const QString withoutNote = project->getOcioConfigNote();
        EXPECT_TRUE( withoutNote.contains( QString::fromUtf8("OCIO environment variable") ) ) << withoutNote.toStdString();
        EXPECT_TRUE( withoutNote.contains( configs.b() ) ) << withoutNote.toStdString();
        EXPECT_FALSE( withoutNote.contains( QString::fromUtf8("2.5") ) ) << withoutNote.toStdString();
        EXPECT_FALSE( withoutNote.contains( QString::fromUtf8("blender") ) ) << withoutNote.toStdString();
    }

    // the same note in a session whose new projects use blender, the configuration of Natron 2.5 (which gets no note
    // for a project of Natron 2.5)
    const QString blender = configs.configsDir() + QString::fromUtf8("blender/config.ocio");
    ASSERT_TRUE( QDir( configs.configsDir() ).mkpath( QString::fromUtf8("blender") ) );
    ASSERT_TRUE( NatronTest::writeFile( blender, QByteArray("ocio_profile_version: 2\n") ) );
    ASSERT_TRUE( appPTR->getCurrentSettings()->isBlenderOcioConfig(blender) );
    ASSERT_TRUE( scope.setPreference(blender) );
    project->resetProject();
    ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8("new.ntp") ) );
    EXPECT_EQ( blender.toStdString(), projectOcioConfig(project) );
    const QString blenderNote = project->getOcioConfigNote();
    EXPECT_TRUE( blenderNote.contains( QString::fromUtf8("OCIO environment variable") ) ) << blenderNote.toStdString();
    EXPECT_FALSE( blenderNote.contains( QString::fromUtf8("2.5") ) ) << blenderNote.toStdString();
}

namespace {
const struct
{
    ProjectFileFormatEnum format;
    const char* file;
    const char* again;
} kProjectFormats[] = {
    { eProjectFileFormatText, "text.ntp", "again.ntp" },
    { eProjectFileFormatBinary, "binary.ntp", "again-binary.ntp" },
    { eProjectFileFormatPython, "python.py", "again.py" },
};
const char* const kInProjectConfig = "[" NATRON_PROJECT_ENV_VAR_NAME "]/in/config.ocio";

// Saves the project in dir as the user does (Save As: [Project] becomes dir), and checks that the file has the
// configuration as [Project]/in/config.ocio (the binary format is checked by its load), without the folder
void
saveInProjectFolder(const ProjectPtr& project,
                    const TwoConfigs& configs,
                    ProjectFileFormatEnum format,
                    const QString& file,
                    QByteArray* saved)
{
    ASSERT_TRUE( project->saveProject_imp(configs.dir(), file, false /*autoSave*/, true /*updateProjectProperties*/, 0, 0, format) );
    *saved = NatronTest::readFile( configs.dir() + file );
    ASSERT_FALSE( saved->isEmpty() );
    if (format != eProjectFileFormatBinary) {
        EXPECT_TRUE( saved->contains(kInProjectConfig) ) << saved->constData();
        EXPECT_FALSE( saved->contains( QDir::cleanPath( configs.dir() ).toUtf8() ) ) << saved->constData();
    }
}

// Loads file from the folder of the saved projects: it has [Project]/in/config.ocio and its nodes use it, without a
// note; saved again, it is the same file
void
loadAndSaveAgain(const ProjectPtr& project,
                 const TwoConfigs& configs,
                 ProjectFileFormatEnum format,
                 const QString& file,
                 const QString& again,
                 const QByteArray& saved)
{
    project->resetProject();
    ASSERT_TRUE( project->loadProject(configs.dir(), file) );
    EXPECT_TRUE( project->hasNodes() );
    EXPECT_EQ( std::string(kInProjectConfig), projectOcioConfig(project) );
    EXPECT_TRUE( Settings::isSameOcioConfig( configs.inProject(), currentOcioConfig() ) ) << currentOcioConfig().toStdString();
    EXPECT_TRUE( project->getOcioConfigNote().isEmpty() ) << project->getOcioConfigNote().toStdString();
    ASSERT_TRUE( saveCopy(project, configs.dir(), again, format) );
    EXPECT_EQ( saved, NatronTest::readFile( configs.dir() + again ) );
}
} // anonymous namespace

// The OCIO environment variable at startup, when its file is in the project's folder, is saved as [Project]/...: the
// project, also moved with its folder, opens with that configuration without the variable. A variable outside the
// folder (EnvironmentAtStartupOverrides), with "..", or a built-in configuration of OpenColorIO is not saved.
TEST(ProjectOcioConfig, OcioAtStartupInProjectFolderIsSavedRelative)
{
    TwoConfigs configs;
    ASSERT_TRUE( configs.isValid() );
    OcioConfigScope scope;
    ASSERT_TRUE( scope.setPreference( configs.b() ) );
    const AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    const SettingsPtr settings = appPTR->getCurrentSettings();

    // written with "." and a doubled separator
    const QString env = configs.dir() + QString::fromUtf8("./in//config.ocio");
    settings->setOcioEnvAtStartupForTesting(env);
    settings->setCurrentOcioConfig(env);
    QByteArray saved[3];
    for (int i = 0; i < 3; ++i) {
        const auto& f = kProjectFormats[i];
        SCOPED_TRACE(f.file);
        project->resetProject();
        EXPECT_EQ( std::string(), projectOcioConfig(project) );
        createOcioNode(app);
        ASSERT_NO_FATAL_FAILURE( saveInProjectFolder( project, configs, f.format, QString::fromUtf8(f.file), &saved[i] ) );
        // with the variable, which the project's configuration is then
        ASSERT_NO_FATAL_FAILURE( loadAndSaveAgain( project, configs, f.format, QString::fromUtf8(f.file), QString::fromUtf8(f.again), saved[i] ) );
    }

    // without the variable
    settings->setOcioEnvAtStartupForTesting( QString() );
    for (int i = 0; i < 3; ++i) {
        const auto& f = kProjectFormats[i];
        SCOPED_TRACE(f.file);
        ASSERT_NO_FATAL_FAILURE( loadAndSaveAgain( project, configs, f.format, QString::fromUtf8(f.file), QString::fromUtf8(f.again), saved[i] ) );
    }

    // moved with its folder
    QTemporaryDir moved;
    ASSERT_TRUE( moved.isValid() );
    ASSERT_TRUE( QDir( moved.path() ).mkpath( QString::fromUtf8("in") ) );
    ASSERT_TRUE( QFile::copy( configs.inProject(), moved.path() + QString::fromUtf8("/in/config.ocio") ) );
    ASSERT_TRUE( QFile::copy( configs.dir() + QString::fromUtf8("text.ntp"), moved.path() + QString::fromUtf8("/text.ntp") ) );
    project->resetProject();
    ASSERT_TRUE( project->loadProject( moved.path() + QLatin1Char('/'), QString::fromUtf8("text.ntp") ) );
    EXPECT_TRUE( Settings::isSameOcioConfig( moved.path() + QString::fromUtf8("/in/config.ocio"), currentOcioConfig() ) ) << currentOcioConfig().toStdString();
    EXPECT_TRUE( project->getOcioConfigNote().isEmpty() ) << project->getOcioConfigNote().toStdString();

    // not saved: outside the project's folder, through "..", or not a file
    for ( const QString& other : { configs.a(), configs.dir() + QString::fromUtf8("in/../in/config.ocio"), QString::fromUtf8("ocio://default") } ) {
        SCOPED_TRACE( other.toStdString() );
        settings->setOcioEnvAtStartupForTesting(other);
        settings->setCurrentOcioConfig(other);
        project->resetProject();
        createOcioNode(app);
        ASSERT_TRUE( project->saveProject_imp(configs.dir(), QString::fromUtf8("other.ntp"), false, true, 0, 0, eProjectFileFormatText) );
        const QByteArray contents = NatronTest::readFile( configs.dir() + QString::fromUtf8("other.ntp") );
        EXPECT_FALSE( savesOcioConfig(contents, eProjectFileFormatText) ) << contents.constData();
    }
}

// A configuration set in the project (in Project Settings, or by a script) by the path of a file in the project's
// folder is saved as [Project]/...; one outside the folder is saved by its path (SavedAndLoaded).
TEST(ProjectOcioConfig, ConfigInProjectFolderIsSavedRelative)
{
    TwoConfigs configs;
    ASSERT_TRUE( configs.isValid() );
    OcioConfigScope scope;
    ASSERT_TRUE( scope.setPreference( configs.a() ) );
    const AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();

    for (const auto& f : kProjectFormats) {
        SCOPED_TRACE(f.file);
        project->resetProject();
        setProjectOcioConfig( project, configs.inProject().toStdString() );
        EXPECT_TRUE( Settings::isSameOcioConfig( configs.inProject(), currentOcioConfig() ) ) << currentOcioConfig().toStdString();
        createOcioNode(app);
        QByteArray saved;
        ASSERT_NO_FATAL_FAILURE( saveInProjectFolder( project, configs, f.format, QString::fromUtf8(f.file), &saved ) );
        // the parameter keeps its value until the project is loaded again
        EXPECT_EQ( configs.inProject().toStdString(), projectOcioConfig(project) );
        ASSERT_NO_FATAL_FAILURE( loadAndSaveAgain( project, configs, f.format, QString::fromUtf8(f.file), QString::fromUtf8(f.again), saved ) );
    }
}

// A copy saved in another folder (App.saveProjectCopy()) of a project whose configuration is in the project's folder,
// set by its path or loaded as [Project]/...: [Project] is the folder of the copy when it is loaded, so the copy saves
// the configuration by its path, and opens with it.
TEST(ProjectOcioConfig, CopySavedElsewhereKeepsTheConfig)
{
    TwoConfigs configs;
    ASSERT_TRUE( configs.isValid() );
    OcioConfigScope scope;
    ASSERT_TRUE( scope.setPreference( configs.a() ) );
    const AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    QTemporaryDir copies;
    ASSERT_TRUE( copies.isValid() );
    const QString copyDir = copies.path() + QLatin1Char('/');

    for (const auto& f : kProjectFormats) {
        SCOPED_TRACE(f.file);
        // set by its path, then loaded as [Project]/in/config.ocio
        project->resetProject();
        setProjectOcioConfig( project, configs.inProject().toStdString() );
        createOcioNode(app);
        QByteArray saved;
        ASSERT_NO_FATAL_FAILURE( saveInProjectFolder( project, configs, f.format, QString::fromUtf8(f.file), &saved ) );
        for (int loaded = 0; loaded < 2; ++loaded) {
            SCOPED_TRACE(loaded ? "loaded" : "set by its path");
            if (loaded) {
                project->resetProject();
                ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8(f.file) ) );
                EXPECT_EQ( std::string(kInProjectConfig), projectOcioConfig(project) );
            }
            ASSERT_TRUE( saveCopy( project, copyDir, QString::fromUtf8(f.again), f.format ) );
            if (f.format != eProjectFileFormatBinary) {
                const QByteArray copy = NatronTest::readFile( copyDir + QString::fromUtf8(f.again) );
                EXPECT_FALSE( copy.contains(kInProjectConfig) ) << copy.constData();
                EXPECT_TRUE( copy.contains( configs.inProject().toUtf8() ) ) << copy.constData();
            }
            // the project is unchanged
            EXPECT_EQ( loaded ? std::string(kInProjectConfig) : configs.inProject().toStdString(), projectOcioConfig(project) );
        }
        project->resetProject();
        ASSERT_TRUE( project->loadProject( copyDir, QString::fromUtf8(f.again) ) );
        EXPECT_TRUE( Settings::isSameOcioConfig( configs.inProject(), currentOcioConfig() ) ) << currentOcioConfig().toStdString();
        EXPECT_TRUE( project->getOcioConfigNote().isEmpty() ) << project->getOcioConfigNote().toStdString();
    }
}

// After the OpenColorIO plug-ins have described their parameters with a configuration, a project can't change it in
// this process: it keeps its own, and a note says to restart Natron. A new project then gets the configuration that
// the plug-ins use, not the one of the preferences.
TEST(ProjectOcioConfig, PluginsKeepTheirConfig)
{
    TwoConfigs configs;
    ASSERT_TRUE( configs.isValid() );
    OcioConfigScope scope;
    ASSERT_TRUE( scope.setPreference( configs.a() ) );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    ASSERT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
    QString ignored;
    appPTR->setOCIOConfigUsedByPluginsForTesting(true, configs.a(), &ignored);

    createOcioNode( appPTR->getTopLevelInstance() );
    setProjectOcioConfig( project, configs.b().toStdString() );
    EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
    EXPECT_TRUE( project->getOcioConfigNote().contains( QString::fromUtf8("restart") ) ) << project->getOcioConfigNote().toStdString();
    ASSERT_TRUE( saveCopy( project, configs.dir(), QString::fromUtf8("saved.ntp"), eProjectFileFormatText ) );
    project->resetProject();
    EXPECT_EQ( configs.a().toStdString(), projectOcioConfig(project) );

    ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8("saved.ntp") ) );
    EXPECT_EQ( configs.b().toStdString(), projectOcioConfig(project) ); // kept, and saved again
    EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
    const QString note = project->getOcioConfigNote();
    EXPECT_TRUE( note.contains( configs.b() ) ) << note.toStdString();
    EXPECT_TRUE( note.contains( QString::fromUtf8("restart") ) ) << note.toStdString();

    // the preference changes: a new project gets the configuration of the plug-ins
    project->resetProject();
    ASSERT_TRUE( scope.setPreference( configs.b() ) );
    EXPECT_EQ( configs.a().toStdString(), projectOcioConfig(project) );
    project->resetProject();
    EXPECT_EQ( configs.a().toStdString(), projectOcioConfig(project) );
    EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
}

// A project whose configuration is not installed keeps it (it is used again once installed), and a note names it.
TEST(ProjectOcioConfig, MissingConfigIsKeptAndReported)
{
    TwoConfigs configs;
    ASSERT_TRUE( configs.isValid() );
    OcioConfigScope scope;
    ASSERT_TRUE( scope.setPreference( configs.a() ) );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();

    createOcioNode( appPTR->getTopLevelInstance() );
    const std::string missing("NatronTestNoSuchConfig"); // a name, as the bundled configurations have
    setProjectOcioConfig(project, missing);
    EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
    ASSERT_TRUE( saveCopy( project, configs.dir(), QString::fromUtf8("saved.ntp"), eProjectFileFormatText ) );
    project->resetProject();
    ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8("saved.ntp") ) );
    EXPECT_EQ( missing, projectOcioConfig(project) );
    EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
    const QString note = project->getOcioConfigNote();
    EXPECT_TRUE( note.contains( QString::fromUtf8( missing.c_str() ) ) ) << note.toStdString();
    EXPECT_TRUE( note.contains( configs.a() ) ) << note.toStdString();
}

// The configurations of the projects: a built-in one of OpenColorIO by its URI, a missing one by its name (the bundled
// configurations are found next to an installed Natron, not in the build tree of the tests), blender by its path
TEST(ProjectOcioConfig, ResolveNamesAndUris)
{
    const SettingsPtr settings = appPTR->getCurrentSettings();
    QString error;

    EXPECT_EQ( QString::fromUtf8("ocio://default"), settings->resolveOcioConfig("ocio://default", NULL, &error) );
    EXPECT_TRUE( error.isEmpty() ) << error.toStdString();
    EXPECT_EQ( std::string("ocio://default"), settings->ocioConfigName( QString::fromUtf8("ocio://default") ) );
    EXPECT_TRUE( settings->resolveOcioConfig("NatronTestNoSuchConfig", NULL, &error).isEmpty() );
    EXPECT_TRUE( settings->resolveOcioConfig("/NatronTest/no/such/config.ocio", NULL, &error).isEmpty() );
    EXPECT_TRUE( error.contains( QString::fromUtf8("/NatronTest/no/such/config.ocio") ) ) << error.toStdString();
    EXPECT_TRUE( settings->isBlenderOcioConfig( QString::fromUtf8("/elsewhere/blender/config.ocio") ) );
    EXPECT_FALSE( settings->isBlenderOcioConfig( QString::fromUtf8("/elsewhere/natron/config.ocio") ) );
    EXPECT_TRUE( Settings::isSameOcioConfig( QString::fromUtf8("ocio://default"), QString::fromUtf8("ocio://default") ) );
    EXPECT_FALSE( Settings::isSameOcioConfig( QString::fromUtf8("ocio://default"), QString() ) );
}

// A Python project without its configuration (a script written by hand or by another program) gets the configuration
// of new projects, and a note when it has an OpenColorIO node, as a project saved by Natron 2.5; a script that sets
// its configuration after its first node gets it too, or a note if its nodes can't use it.
TEST(ProjectOcioConfig, PythonProjectWithoutConfig)
{
    TwoConfigs configs;
    ASSERT_TRUE( configs.isValid() );
    OcioConfigScope scope;
    ASSERT_TRUE( scope.setPreference( configs.a() ) );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    createOcioNode( appPTR->getTopLevelInstance() );
    setProjectOcioConfig( project, configs.b().toStdString() );
    ASSERT_TRUE( saveCopy( project, configs.dir(), QString::fromUtf8("saved.py"), eProjectFileFormatPython ) );
    QByteArray contents = NatronTest::readFile( configs.dir() + QString::fromUtf8("saved.py") );
    ASSERT_TRUE( stripOcioConfigFromPython(&contents) ) << contents.constData();
    ASSERT_TRUE( NatronTest::writeFile(configs.dir() + QString::fromUtf8("noconfig.py"), contents) );
    project->resetProject();
    setProjectOcioConfig( project, configs.b().toStdString() ); // what the project had before: not kept

    ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8("noconfig.py") ) );
    EXPECT_TRUE( project->hasNodes() );
    EXPECT_EQ( configs.a().toStdString(), projectOcioConfig(project) );
    EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
    const QString note = project->getOcioConfigNote();
    EXPECT_TRUE( note.contains( QString::fromUtf8("script") ) ) << note.toStdString();
    EXPECT_TRUE( note.contains( configs.a() ) ) << note.toStdString();

    // the configuration after the first node: the plug-ins use it if no OpenColorIO plug-in was described...
    const QByteArray setLater = "\napp.getProjectParam('ocioConfig').setValue('" + configs.b().toUtf8() + "')\n";
    ASSERT_TRUE( NatronTest::writeFile(configs.dir() + QString::fromUtf8("later.py"), contents + setLater) );
    project->resetProject();
    ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8("later.py") ) );
    EXPECT_EQ( configs.b().toStdString(), projectOcioConfig(project) );
    EXPECT_EQ( configs.b().toStdString(), currentOcioConfig().toStdString() );
    EXPECT_TRUE( project->getOcioConfigNote().isEmpty() ) << project->getOcioConfigNote().toStdString();

    // ... else the project keeps it, and the note says that its nodes don't use it
    project->resetProject();
    ASSERT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
    QString ignored;
    appPTR->setOCIOConfigUsedByPluginsForTesting(true, configs.a(), &ignored);
    ASSERT_TRUE( project->loadProject( configs.dir(), QString::fromUtf8("later.py") ) );
    EXPECT_EQ( configs.b().toStdString(), projectOcioConfig(project) );
    EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
    const QString laterNote = project->getOcioConfigNote();
    EXPECT_TRUE( laterNote.contains( configs.b() ) ) << laterNote.toStdString();
    EXPECT_TRUE( laterNote.contains( QString::fromUtf8("restart") ) ) << laterNote.toStdString();
}

// A load that fails (not a project file, or a Python project whose script fails) leaves a project whose configuration
// is set and can be changed; File > New gives the configuration of new projects.
TEST(ProjectOcioConfig, FailedLoadKeepsAConfig)
{
    TwoConfigs configs;
    ASSERT_TRUE( configs.isValid() );
    OcioConfigScope scope;
    ASSERT_TRUE( scope.setPreference( configs.a() ) );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();

    ASSERT_TRUE( NatronTest::writeFile( configs.dir() + QString::fromUtf8("garbage.ntp"), QByteArray("not a project\n") ) );
    ASSERT_TRUE( NatronTest::writeFile( configs.dir() + QString::fromUtf8("failing.py"),
                                        QByteArray(NATRON_PROJECT_PYTHON_MAGIC "\nraise RuntimeError('NatronTest: the script fails')\n") ) );
    for (const char* file : { "garbage.ntp", "failing.py", "nosuchfile.ntp" }) {
        SCOPED_TRACE(file);
        project->resetProject();
        setProjectOcioConfig( project, configs.b().toStdString() );
        EXPECT_FALSE( project->loadProject( configs.dir(), QString::fromUtf8(file) ) );
        EXPECT_FALSE( projectOcioConfig(project).empty() );
        setProjectOcioConfig( project, configs.a().toStdString() );
        EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
        setProjectOcioConfig( project, configs.b().toStdString() );
        EXPECT_EQ( configs.b().toStdString(), currentOcioConfig().toStdString() );
        project->resetProject(); // File > New
        EXPECT_EQ( configs.a().toStdString(), projectOcioConfig(project) );
        setProjectOcioConfig( project, configs.b().toStdString() );
        EXPECT_EQ( configs.b().toStdString(), currentOcioConfig().toStdString() );
    }
}

// The new project that is still empty follows the preference (with the Viewer of the GUI's new project:
// Tests/gui/test_ocio_new_project_follows_preference.py), a built-in configuration of
// OpenColorIO included, whose URI becomes $OCIO (it has no folder: [OCIO] keeps its value); a project with a node
// keeps its configuration.
TEST(ProjectOcioConfig, NewEmptyProjectFollowsPreference)
{
    TwoConfigs configs;
    ASSERT_TRUE( configs.isValid() );
    OcioConfigScope scope;
    ASSERT_TRUE( scope.setPreference( configs.a() ) );
    const AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    project->resetProject();
    EXPECT_TRUE( project->isNewAndEmpty() );

    ASSERT_TRUE( scope.setPreference( configs.b() ) );
    EXPECT_EQ( configs.b().toStdString(), projectOcioConfig(project) );
    EXPECT_EQ( configs.b().toStdString(), currentOcioConfig().toStdString() );

    const std::string ocioPath = ocioProjectPath(project);
    ASSERT_TRUE( scope.setPreference( QString::fromUtf8("ocio://default") ) );
    EXPECT_EQ( std::string("ocio://default"), projectOcioConfig(project) );
    EXPECT_EQ( std::string("ocio://default"), currentOcioConfig().toStdString() );
    EXPECT_EQ( ocioPath, ocioProjectPath(project) );

    createOcioNode(app);
    EXPECT_FALSE( project->isNewAndEmpty() );
    ASSERT_TRUE( scope.setPreference( configs.a() ) );
    EXPECT_EQ( std::string("ocio://default"), projectOcioConfig(project) );
    EXPECT_EQ( std::string("ocio://default"), currentOcioConfig().toStdString() );
}

// #1261: the menu of the preferences lists the configurations built into OpenColorIO. A new project gets the one that
// is selected, by its URI, which becomes $OCIO, and saves it: a text, binary or Python project loads with it, whatever
// the preference is then.
TEST(ProjectOcioConfig, BuiltinConfigOfMenuIsSavedAndLoaded)
{
    TwoConfigs configs;
    ASSERT_TRUE( configs.isValid() );
    OcioConfigScope scope;
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    // each entry gives new projects its URI; saving doesn't depend on which one
    for ( const char* uri : { "ocio://default", "ocio://studio-config-latest", "ocio://cg-config-latest" } ) {
        SCOPED_TRACE(uri);
        ASSERT_TRUE( scope.selectMenuEntry(uri) );
        project->resetProject();
        EXPECT_EQ( std::string(uri), projectOcioConfig(project) );
        EXPECT_EQ( std::string(uri), currentOcioConfig().toStdString() );
    }
    const char* const uri = "ocio://studio-config-latest";
    ASSERT_TRUE( scope.selectMenuEntry(uri) );
    project->resetProject();
    createOcioNode( appPTR->getTopLevelInstance() );

    for (const auto& f : kProjectFormats) {
        SCOPED_TRACE(f.file);
        const QString file = QString::fromUtf8(f.file);
        ASSERT_TRUE( saveCopy(project, configs.dir(), file, f.format) );
        if (f.format != eProjectFileFormatBinary) {
            const QByteArray contents = NatronTest::readFile( configs.dir() + file );
            EXPECT_TRUE( savesOcioConfig(contents, f.format) ) << contents.constData();
            EXPECT_TRUE( contents.contains(uri) ) << contents.constData();
        }
        // another preference: the project loads with its own configuration
        ASSERT_TRUE( scope.setPreference( configs.a() ) );
        project->resetProject();
        EXPECT_EQ( configs.a().toStdString(), currentOcioConfig().toStdString() );
        ASSERT_TRUE( project->loadProject(configs.dir(), file) );
        EXPECT_TRUE( project->hasNodes() );
        EXPECT_EQ( std::string(uri), projectOcioConfig(project) );
        EXPECT_EQ( std::string(uri), currentOcioConfig().toStdString() );
        EXPECT_TRUE( project->getOcioConfigNote().isEmpty() ) << project->getOcioConfigNote().toStdString();
        ASSERT_TRUE( scope.selectMenuEntry(uri) );
    }
}

// A process that Natron starts (a render) inherits the OCIO that Natron set for its project: that is not an override.
// The first process records the variable at its startup (NATRON_OCIO_AT_STARTUP), which the processes it starts use.
TEST(ProjectOcioConfig, ProcessStartedByNatronInheritsOcioAtStartup)
{
    const char* const names[] = { "NATRON_OCIO_AT_STARTUP", "NATRON_OCIO_SET_BY_NATRON", NATRON_OCIO_ENV_VAR_NAME };
    const char* const marker = names[0];
    const char* const setByNatron = names[1];
    bool had[3];
    QByteArray saved[3];
    for (int i = 0; i < 3; ++i) {
        had[i] = qEnvironmentVariableIsSet(names[i]);
        saved[i] = qgetenv(names[i]);
    }
    // this process recorded its own
    EXPECT_TRUE( saved[0].startsWith('=') ) << saved[0].constData();

    // a process that Natron started (NatronRenderer started by a Python script of Natron), with the OCIO that Natron
    // set
    qputenv(NATRON_OCIO_ENV_VAR_NAME, "/NatronTest/set/by/natron/config.ocio");
    qputenv(setByNatron, "=/NatronTest/set/by/natron/config.ocio");
    qputenv(marker, "=");
    EXPECT_TRUE( std::make_shared<Settings>()->getOcioEnvAtStartup().isEmpty() );
    qputenv(marker, "=/NatronTest/studio/config.ocio");
    {
        const SettingsPtr settings = std::make_shared<Settings>();
        EXPECT_EQ( std::string("/NatronTest/studio/config.ocio"), settings->getOcioEnvAtStartup().toStdString() );
        EXPECT_TRUE( settings->isOcioEnvAtStartupInherited() );
    }
    // a render process that ProcessHandler starts gets the configuration of the nodes of its parent, as an override
    QProcessEnvironment env;
    env.insert( QString::fromUtf8(NATRON_OCIO_ENV_VAR_NAME), QString::fromUtf8("/NatronTest/nodes/config.ocio") );
    env.insert( QString::fromUtf8(marker), QString::fromUtf8("=") );
    Settings::setOcioOfRenderProcess(&env);
    for (const char* name : names) {
        qputenv( name, env.value( QString::fromUtf8(name) ).toUtf8() );
    }
    {
        const SettingsPtr settings = std::make_shared<Settings>();
        EXPECT_EQ( std::string("/NatronTest/nodes/config.ocio"), settings->getOcioEnvAtStartup().toStdString() );
        EXPECT_TRUE( settings->isOcioEnvAtStartupInherited() );
    }
    // a script that sets OCIO for the process it starts: an override, which that process records
    qputenv(marker, "=");
    qputenv(NATRON_OCIO_ENV_VAR_NAME, "/NatronTest/farm/config.ocio");
    {
        const SettingsPtr settings = std::make_shared<Settings>();
        EXPECT_EQ( std::string("/NatronTest/farm/config.ocio"), settings->getOcioEnvAtStartup().toStdString() );
        EXPECT_FALSE( settings->isOcioEnvAtStartupInherited() );
    }
    EXPECT_EQ( QByteArray("=/NatronTest/farm/config.ocio"), qgetenv(marker) );
    // a process that no Natron started
    qunsetenv(marker);
    qunsetenv(setByNatron);
    qputenv(NATRON_OCIO_ENV_VAR_NAME, "/NatronTest/studio/config.ocio");
    {
        const SettingsPtr settings = std::make_shared<Settings>();
        EXPECT_EQ( std::string("/NatronTest/studio/config.ocio"), settings->getOcioEnvAtStartup().toStdString() );
        EXPECT_FALSE( settings->isOcioEnvAtStartupInherited() );
    }
    EXPECT_EQ( QByteArray("=/NatronTest/studio/config.ocio"), qgetenv(marker) );

    for (int i = 0; i < 3; ++i) {
        if (had[i]) {
            qputenv(names[i], saved[i]);
        } else {
            qunsetenv(names[i]);
        }
    }
}

// A configuration in a folder whose name is not ASCII (e.g. under a user folder named with an accent) keeps its
// characters in OCIO and in the variables that the processes that Natron starts read (#1081): on Windows, Natron set
// them in the ANSI code page, and OpenColorIO, which reads the wide environment, got other characters
TEST(ProjectOcioConfig, ConfigInNonAsciiFolderKeepsItsCharacters)
{
    OcioConfigScope scope;
    QTemporaryDir tmp;

    ASSERT_TRUE( tmp.isValid() );
    // "OCIO \xc3\xa9\xe6\x97\xa5\xe6\x9c\xac": "OCIO é日本" in UTF-8 (not a u8 literal: char8_t in C++20)
    const QString dir = tmp.path() + QString::fromUtf8("/OCIO \xc3\xa9\xe6\x97\xa5\xe6\x9c\xac");
    const QString file = dir + QString::fromUtf8("/config.ocio");
    ASSERT_TRUE( QDir().mkpath(dir) );
    ASSERT_TRUE( NatronTest::writeFile( file, QByteArray("ocio_profile_version: 2\n") ) );
    const QString marked = QString::fromUtf8("=") + file;
    const char* const names[] = { "NATRON_OCIO_AT_STARTUP", "NATRON_OCIO_SET_BY_NATRON" };
    // each variable as it was, restored on every path out of the test, a failed ASSERT included (OCIO: scope)
    class RestoreVariable
    {
    public:
        explicit RestoreVariable(const char* name)
            : _name(name)
            , _had( qEnvironmentVariableIsSet(name) )
            , _value( qEnvironmentVariable(name) )
        {
        }

        ~RestoreVariable()
        {
            if (_had) {
                ProcInfo::putenv_wrapper( _name, _value.toStdString() );
            } else {
                qunsetenv(_name);
            }
        }

        RestoreVariable(const RestoreVariable&) = delete;
        RestoreVariable& operator=(const RestoreVariable&) = delete;

    private:
        const char* const _name;
        const bool _had;
        const QString _value;
    };
    const RestoreVariable atStartup(names[0]);
    const RestoreVariable setByNatron(names[1]);

    appPTR->getCurrentSettings()->setCurrentOcioConfig(file);
    EXPECT_EQ( file.toStdString(), currentOcioConfig().toStdString() );
    EXPECT_EQ( marked.toStdString(), qEnvironmentVariable(names[1]).toStdString() );
#ifdef __NATRON_WIN32__
    // what OpenColorIO and the child processes read
    const wchar_t* wide = _wgetenv(L"OCIO");
    ASSERT_NE( nullptr, wide );
    EXPECT_TRUE( file.toStdWString() == wide );
#endif
    // a process that Natron started, whose first process had that configuration at its startup, reads it back
    ProcInfo::putenv_wrapper( names[0], marked.toStdString() );
    {
        const SettingsPtr settings = std::make_shared<Settings>();
        EXPECT_EQ( file.toStdString(), settings->getOcioEnvAtStartup().toStdString() );
        EXPECT_TRUE( settings->isOcioEnvAtStartupInherited() );
    }
}

// A configuration in a root folder: [OCIO] is the root, with its separator (the final "/" was removed, which left
// [OCIO] "", so that the project kept the [OCIO] of the previous configuration, or "D:" for the root of drive D); the
// final "/" of another folder still goes. The file needn't exist: Settings::setCurrentOcioConfig() only sets $OCIO and
// the [OCIO] project path.
TEST(ProjectOcioConfig, ConfigInARootFolder)
{
    OcioConfigScope scope;
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    for (const QString& root : { QDir::rootPath(), QString::fromUtf8("D:/") }) {
        appPTR->getCurrentSettings()->setCurrentOcioConfig( root + QString::fromUtf8("config.ocio") );
        EXPECT_EQ( root.toStdString(), ocioProjectPath(project) );
    }
    // another folder loses its final "/" only, as in 2.5: on Windows, a final backslash stays, which the values that
    // 2.5 saved in that folder need ([OCIO]luts/a.cube)
    appPTR->getCurrentSettings()->setCurrentOcioConfig( QString::fromUtf8("/NatronTest/ocio/config.ocio") );
    EXPECT_EQ( std::string("/NatronTest/ocio"), ocioProjectPath(project) );
#ifdef __NATRON_WIN32__
    appPTR->getCurrentSettings()->setCurrentOcioConfig( QString::fromUtf8("C:\\ocio\\config.ocio") );
    EXPECT_EQ( std::string("C:\\ocio\\"), ocioProjectPath(project) );
#endif
}
