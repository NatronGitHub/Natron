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

// The colorspace parameters of the projects saved by Natron 2.5 and earlier under the blender configuration, whose
// OpenColorIO plug-ins saved role names of that configuration (Engine/Natron25OcioRoles.h): opened under another
// configuration, they get the colorspaces that these roles named in blender, unless the role names the same colorspace
// there, and a warning names those that the configuration lacks. A project saved by Natron 2.6, one saved under another
// configuration, a node with its own configuration file, or a project opened under the blender configuration keeps them.
// Tests/data/OcioRoles-2.5.ntp was saved by the official Natron 2.5.0 (Tests/data/OcioRoles-2.5.py); the
// configurations of Tests/data/ocio-natron25-roles have the roles of Natron's default configuration and of blender.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <exception>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QByteArray>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Natron25OcioRoles.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/ReadNode.h"
#include "Engine/Settings.h"
#include "Engine/WriteNode.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
const char kNatronConfig[] = NATRON_TESTS_DATA_DIR "/ocio-natron25-roles/natron/config.ocio";
const char kBlenderConfig[] = NATRON_TESTS_DATA_DIR "/ocio-natron25-roles/blender/config.ocio";
// the [OCIO] project path that Natron 2.5.0 saved in the project: the folder of its blender configuration
const char kSavedOcio[] = "&lt;Name&gt;OCIO&lt;/Name&gt;&lt;Value&gt;/tmp/natron250/natron/Resources/OpenColorIO-Configs/blender&lt;/Value&gt;";

typedef std::vector<std::pair<QByteArray, QByteArray> > Replacements;

// Copies Tests/data/OcioRoles-2.5.ntp and the image of its Read to dir, with the version of Natron that saved it set
// to 2.minor and the replacements made in its text
bool
copyProject(const QString& dir,
            const QString& name,
            int minor,
            Replacements replacements)
{
    QFile in( QString::fromUtf8(NATRON_TESTS_DATA_DIR "/OcioRoles-2.5.ntp") );
    QFile out(dir + name);
    if ( !in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly) ||
         !QFile::copy( QString::fromUtf8(NATRON_TESTS_DATA_DIR "/OcioRoles-2.5.pfm"), dir + QString::fromUtf8("OcioRoles-2.5.pfm") ) ) {
        return false;
    }
    QByteArray text = in.readAll();
    replacements.push_back( { "<VersionMinor>5</VersionMinor>", QString::fromUtf8("<VersionMinor>%1</VersionMinor>").arg(minor).toUtf8() } );
    for (const auto& r : replacements) {
        if ( !text.contains(r.first) ) {
            return false;
        }
        text.replace(r.first, r.second);
    }

    return out.write(text) == text.size();
}

// The node of the project that has the colorspace parameters of the node name: the decoder of a Read node, the encoder
// of a Write node
NodePtr
ocioNode(const ProjectPtr& project,
         const std::string& name)
{
    NodePtr node = project->getNodeByName(name);
    if (!node) {
        return node;
    }
    if ( ReadNode * read = dynamic_cast<ReadNode * >( node->getEffectInstance().get() ) ) {
        return read->getEmbeddedReader();
    }
    if ( WriteNode * write = dynamic_cast<WriteNode * >( node->getEffectInstance().get() ) ) {
        return write->getEmbeddedWriter();
    }

    return node;
}

// The value of the colorspace parameter knobName of the node name of the project
std::string
colorspace(const ProjectPtr& project,
           const std::string& name,
           const char* knobName)
{
    const NodePtr node = ocioNode(project, name);
    if (!node) {
        return "<no node>";
    }
    KnobStringPtr knob = std::dynamic_pointer_cast<KnobString>( node->getKnobByName(knobName) );

    return knob ? knob->getValue() : std::string("<no knob>");
}

// The colorspace parameters of the project and the values that Natron 2.5.0 saved in them (OcioRoles-2.5.py)
typedef std::map<std::pair<std::string, std::string>, std::string> ColorSpaces;
const ColorSpaces kSaved = {
    { { "OCIOColorSpace1", "ocioInputSpace" }, "color_picking" },
    { { "OCIOColorSpace1", "ocioOutputSpace" }, "scene_linear" },
    { { "Write1", "ocioInputSpace" }, "scene_linear" },
    { { "Write1", "ocioOutputSpace" }, "scene_linear" },
    { { "Read1", "ocioInputSpace" }, "color_picking" },
    { { "Read1", "ocioOutputSpace" }, "scene_linear" },
    { { "Write2", "ocioInputSpace" }, "scene_linear" },
    { { "Write2", "ocioOutputSpace" }, "scene_linear" },
    { { "OCIOColorSpace2", "ocioInputSpace" }, "color_timing" },
    { { "OCIOColorSpace2", "ocioOutputSpace" }, "compositing_log" },
    { { "OCIODisplay1", "ocioInputSpace" }, "data" },
    { { "OCIOColorSpace3", "ocioInputSpace" }, "color_picking" },
    { { "OCIOColorSpace3", "ocioOutputSpace" }, "scene_linear" },
};

// Under (the roles of) Natron's default configuration: the roles that name other colorspaces than in blender get the
// blender ones. scene_linear (Linear) and data (Non-Color) name the same colorspaces through aliases. OCIOColorSpace3
// has its own configuration file.
ColorSpaces
natronColorSpaces()
{
    ColorSpaces c = kSaved;
    c[ { "OCIOColorSpace1", "ocioInputSpace" }] = "Raw";
    c[ { "Read1", "ocioInputSpace" }] = "Raw";
    c[ { "OCIOColorSpace2", "ocioInputSpace" }] = "lg10";
    c[ { "OCIOColorSpace2", "ocioOutputSpace" }] = "lgf";

    return c;
}

const char* const kRewritten[] = {
    "OCIOColorSpace1.ocioInputSpace: color_picking -> Raw", "Read1.ocioInputSpace: color_picking -> Raw",
    "OCIOColorSpace2.ocioInputSpace: color_timing -> lg10", "OCIOColorSpace2.ocioOutputSpace: compositing_log -> lgf",
};
const char kReport[] = "saved as roles of its";
const char kWarning[] = "have no equivalent in the configuration in use";
// the note of a project saved without its configuration (ProjectPrivate::reportOcioConfigOfLoadedProject())
const char kNoConfigNote[] = "or earlier, without its OpenColorIO configuration";

bool
havePlugins()
{
    return NatronTest::requirePlugins({ "net.sf.openfx.ConstantPlugin" }, "openfx-misc") &&
           NatronTest::requirePlugins({ "fr.inria.openfx.OCIOColorSpace", "fr.inria.openfx.OCIODisplay", "fr.inria.openfx.ReadPFM",
                                        "fr.inria.openfx.WriteOIIO" }, "openfx-io");
}

std::string
loadCaptured(const ProjectPtr& project,
             const QString& dir,
             const QString& name,
             bool* loaded)
{
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    *loaded = project->loadProject(dir, name);

    return testing::internal::GetCapturedStdout() + testing::internal::GetCapturedStderr();
}

// The preference of the configuration of new projects set to "Custom config" (the last entry of its menu) with a file,
// restored when the scope ends. A project saved without its configuration, as by Natron 2.5, gets that one when no OCIO
// environment variable at startup overrides it (Project::applyOcioConfigOfLoadedProject()): without it, the project
// would get the default of the preference, the bundled natron configuration, wherever the bundled configurations are
// installed next to the test binary, as in the packages, whose builds run the tests.
class ScopedOcioPreference
{
public:
    explicit ScopedOcioPreference(const char* file)
        : _menu( appPTR->getCurrentSettings()->getKnobByNameAndType<KnobChoice>("ocioConfig") )
        , _customFile( appPTR->getCurrentSettings()->getKnobByNameAndType<KnobFile>("ocioCustomConfigFile") )
        , _menuValue( _menu ? _menu->getValue() : 0 )
        , _customFileValue( _customFile ? _customFile->getValue() : std::string() )
    {
        if (!_menu || !_customFile) {
            ADD_FAILURE() << "the preferences have no ocioConfig or ocioCustomConfigFile";

            return;
        }
        // the file first: selecting the entry gives the new, empty project the configuration of the preference
        _customFile->setValue(file);
        _menu->setValue(_menu->getNumEntries() - 1);
        if ( appPTR->getCurrentSettings()->getOcioEnvAtStartup().isEmpty() ) {
            EXPECT_EQ( std::string(file), appPTR->getCurrentSettings()->getOcioConfigForNewProjects() );
        }
    }

    ScopedOcioPreference(const ScopedOcioPreference&) = delete;
    ScopedOcioPreference& operator=(const ScopedOcioPreference&) = delete;

    // a destructor must not throw (C.36, C.37): a failure, whatever its type, is reported as a test failure
    ~ScopedOcioPreference()
    {
        if (!_menu || !_customFile) {
            return;
        }
        try {
            _menu->setValue(_menuValue);
            _customFile->setValue(_customFileValue);
        } catch (const std::exception& e) {
            ADD_FAILURE() << "restoring the OpenColorIO preference: " << e.what();
        } catch (...) {
            ADD_FAILURE() << "restoring the OpenColorIO preference: unknown exception";
        }
    }

private:
    KnobChoicePtr _menu;
    KnobFilePtr _customFile;
    int _menuValue;
    std::string _customFileValue;
};

// Loads the copy of the project saved by 2.minor (with the replacements) under the configuration config, from
// tmpDir: the output of the load
std::string
loadProject(const QTemporaryDir& tmpDir,
            const char* config,
            int minor,
            const Replacements& replacements,
            ProjectPtr* project)
{
    EXPECT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("OcioRoles-2.%1.ntp").arg(minor);
    EXPECT_TRUE( copyProject(dir, name, minor, replacements) );
    // the OCIO environment variable, the configuration of the nodes, and the configuration of new projects, which the
    // project gets since Natron 2.5 saved none (ScopedOcioPreference), unless the variable at startup overrides it
    const NatronTest::ScopedEnv ocio(NATRON_OCIO_ENV_VAR_NAME, config);
    const ScopedOcioPreference preference(config);
    *project = appPTR->getTopLevelInstance()->getProject();
    bool loaded = false;
    const std::string output = loadCaptured(*project, dir, name, &loaded);
    EXPECT_TRUE(loaded) << output;

    return output;
}

void
expectColorSpaces(const ProjectPtr& project,
                  const ColorSpaces& expected)
{
    for (const ColorSpaces::value_type& param : expected) {
        EXPECT_EQ( param.second, colorspace(project, param.first.first, param.first.second.c_str()) )
                << param.first.first << '.' << param.first.second;
    }
}

// Loaded under natron: the rewritten values, one report of each, and one warning, with lg10 and lgf
void
expectRewritten(const ProjectPtr& project,
                const std::string& output)
{
    expectColorSpaces( project, natronColorSpaces() );
    EXPECT_FALSE( project->isSaveUpToDate() );
    // the report: one line, which lists each replacement once (a Read's decoder loads its values once)
    const std::string::size_type reportStart = output.find("Project load (");
    ASSERT_NE(std::string::npos, reportStart) << output;
    const std::string report = output.substr(reportStart, output.find('\n', reportStart) - reportStart);
    EXPECT_NE( std::string::npos, report.find(kReport) ) << report;
    for (const char * line : kRewritten) {
        const std::string::size_type found = report.find(line);
        EXPECT_NE(std::string::npos, found) << line << " in:\n" << report;
        EXPECT_EQ( std::string::npos, report.find(line, found + 1) ) << line << " in:\n" << report;
    }
    // neither the roles that name the same colorspace nor the node with its own configuration
    for ( const char * line : { "scene_linear ->", "data ->", "OCIOColorSpace3.ocio" } ) {
        EXPECT_EQ( std::string::npos, output.find(line) ) << line << " in:\n" << output;
    }
    const std::string::size_type warning = output.find(kWarning);
    ASSERT_NE(std::string::npos, warning) << output;
    EXPECT_EQ( std::string::npos, output.find(kWarning, warning + 1) ) << output;
    const std::string missing = output.substr(warning, output.find('\n', warning) - warning);
    EXPECT_NE( std::string::npos, missing.find("color_timing -> lg10") ) << missing;
    EXPECT_NE( std::string::npos, missing.find("compositing_log -> lgf") ) << missing;
    EXPECT_EQ( std::string::npos, missing.find("-> Raw") ) << missing;
    // the warning names the project file and tells where to get blender, and that Natron restarts
    const std::string::size_type start = output.rfind("The project ", warning);
    ASSERT_NE(std::string::npos, start) << output;
    const std::string text = output.substr(start);
    EXPECT_NE( std::string::npos, text.find("OcioRoles-2.") ) << text;
    EXPECT_NE( std::string::npos, text.find("OpenColorIO-Configs-blender-") ) << text;
    EXPECT_NE( std::string::npos, text.find("restart") ) << text;
    // the only warning: the note about a project of Natron 2.5 without its configuration, which says the same, is
    // kept but not shown. Its remedy is the project's own configuration (ProjectOcioConfig), or, when the OCIO
    // environment variable at startup overrides it (and there is no note), that variable.
    EXPECT_EQ( std::string::npos, output.find(kNoConfigNote) ) << output;
    if ( appPTR->getCurrentSettings()->getOcioEnvAtStartup().isEmpty() ) {
        EXPECT_NE( std::string::npos, text.find("of the LUT page of the Project Settings") ) << text;
        EXPECT_NE( std::string::npos, project->getOcioConfigNote().toStdString().find(kNoConfigNote) ) << project->getOcioConfigNote().toStdString();
    } else {
        EXPECT_NE( std::string::npos, text.find("with the OCIO environment variable") ) << text;
    }
}

void
expectKept(const ProjectPtr& project,
           const std::string& output)
{
    expectColorSpaces(project, kSaved);
    EXPECT_EQ( std::string::npos, output.find(kReport) ) << output;
    EXPECT_EQ( std::string::npos, output.find(kWarning) ) << output;
}
} // anonymous namespace

// The roles, colorspace names and aliases of a configuration file, in the block and flow styles of YAML
TEST(Natron25OcioRoles, ReadsTheNamesOfAConfiguration)
{
    const Natron25OcioRoles::ConfigNames natron = Natron25OcioRoles::readConfigNames( QString::fromUtf8(kNatronConfig) );
    ASSERT_TRUE(natron.read);
    EXPECT_EQ( 13u, natron.roles.size() );
    EXPECT_EQ( std::string("sRGB Curve"), natron.roles.at("color_picking") );
    EXPECT_EQ( std::string("Linear sRGB / REC.709 D65"), natron.roles.at("scene_linear") );
    EXPECT_EQ( std::string("Cineon Log Curve"), natron.roles.at("compositing_log") );
    for ( const char * name : {
              "Utility - Raw Data", "raw", "Non-Color", "Linear", "linear srgb / rec.709 d65", "sRGB D65", "sRGB",
              "Cineon Log Curve", "Cineon"
          } ) {
        EXPECT_TRUE( natron.hasColorSpace(name) ) << name;
    }
    // the colorspace of a name or an alias
    EXPECT_EQ( std::string("linear srgb / rec.709 d65"), natron.colorSpaceOf("Linear") );
    EXPECT_EQ( std::string("utility - raw data"), natron.colorSpaceOf("NON-COLOR") );
    EXPECT_EQ( std::string("srgb d65"), natron.colorSpaceOf("sRGBf") );
    // neither displays, views, roles nor the colorspaces of blender
    for ( const char * name : { "Standard", "color_picking", "lg10", "lgf" } ) {
        EXPECT_FALSE( natron.hasColorSpace(name) ) << name;
    }

    const Natron25OcioRoles::ConfigNames blender = Natron25OcioRoles::readConfigNames( QString::fromUtf8(kBlenderConfig) );
    ASSERT_TRUE(blender.read);
    EXPECT_EQ( 11u, blender.roles.size() );
    EXPECT_EQ( std::string("Raw"), blender.roles.at("color_picking") );
    EXPECT_EQ( std::string("lgf"), blender.roles.at("compositing_log") );
    EXPECT_TRUE( blender.hasColorSpace("lg10") );

    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const auto write = [&tmpDir](const char* name,
    const char* text) {
        const QString file = tmpDir.path() + QLatin1Char('/') + QString::fromUtf8(name);
        QFile f(file);
        EXPECT_TRUE( f.open(QIODevice::WriteOnly) );
        f.write(text);

        return file;
    };
    const Natron25OcioRoles::ConfigNames flow = Natron25OcioRoles::readConfigNames( write("flow.ocio",
                                                                                          "ocio_profile_version: 2\n"
                                                                                          "roles:\n"
                                                                                          "  color_picking: \"A b\"  # a comment\n"
                                                                                          "  data: \"Look #2\"\n"
                                                                                          "colorspaces:\n"
                                                                                          "  - !<ColorSpace> {name: \"A b\", aliases: [c, 'D, e'], to_scene_reference: !<MatrixTransform> {matrix: [1, 0]}}\n"
                                                                                          "  - !<ColorSpace>\n"
                                                                                          "    name: F\n"
                                                                                          "    to_scene_reference: !<GroupTransform>\n"
                                                                                          "      children:\n"
                                                                                          "        - !<ColorSpaceTransform> {src: A b, dst: F}\n"
                                                                                          "display_colorspaces:\n"
                                                                                          "  - !<ColorSpace>\n"
                                                                                          "    name: G\n"
                                                                                          "looks:\n"
                                                                                          "  - !<Look>\n"
                                                                                          "    name: H\n") );
    ASSERT_TRUE(flow.read);
    EXPECT_EQ( std::string("A b"), flow.roles.at("color_picking") );
    EXPECT_EQ( std::string("Look #2"), flow.roles.at("data") );
    for ( const char * name : { "a b", "C", "d, e", "F", "G" } ) {
        EXPECT_TRUE( flow.hasColorSpace(name) ) << name;
    }
    EXPECT_EQ( std::string("a b"), flow.colorSpaceOf("c") );
    EXPECT_FALSE( flow.hasColorSpace("H") );
    EXPECT_FALSE( flow.hasColorSpace("src") );

    // other layouts of valid YAML: roles as a flow mapping, the colorspaces at column 0, block aliases before the name
    const Natron25OcioRoles::ConfigNames layouts = Natron25OcioRoles::readConfigNames( write("layouts.ocio",
                                                                                             "roles: {color_picking: A, data: B}\r\n"
                                                                                             "colorspaces:\r\n"
                                                                                             "- !<ColorSpace>\r\n"
                                                                                             "  aliases:\r\n"
                                                                                             "    - a1\r\n"
                                                                                             "    - \"a 2\"\r\n"
                                                                                             "  name: A\r\n"
                                                                                             "- !<ColorSpace>\r\n"
                                                                                             "  name: B\r\n"
                                                                                             "  aliases:\r\n"
                                                                                             "  - b1\r\n"
                                                                                             "  family: x\r\n") );
    ASSERT_TRUE(layouts.read);
    EXPECT_EQ( std::string("A"), layouts.roles.at("color_picking") );
    EXPECT_EQ( std::string("B"), layouts.roles.at("data") );
    EXPECT_EQ( std::string("a"), layouts.colorSpaceOf("a1") );
    EXPECT_EQ( std::string("a"), layouts.colorSpaceOf("A 2") );
    EXPECT_EQ( std::string("b"), layouts.colorSpaceOf("b1") );
    EXPECT_FALSE( layouts.hasColorSpace("x") );

    // not a configuration: no file, a file without roles or without colorspaces, another kind of file
    EXPECT_FALSE( Natron25OcioRoles::readConfigNames( tmpDir.path() + QString::fromUtf8("/none.ocio") ).read );
    EXPECT_FALSE( Natron25OcioRoles::readConfigNames( write("noroles.ocio", "colorspaces:\n  - !<ColorSpace>\n    name: A\n") ).read );
    EXPECT_FALSE( Natron25OcioRoles::readConfigNames( write("nospaces.ocio", "roles:\n  data: A\n") ).read );
    EXPECT_FALSE( Natron25OcioRoles::readConfigNames( write("binary.ocio", "PK\x03\x04\x14\0\0\0") ).read );
}

// Which values are rewritten, and to what, under each configuration
TEST(Natron25OcioRoles, RewritesTheRolesThatAConfigurationGivesOtherColorSpaces)
{
    const Natron25OcioRoles natron( QString::fromUtf8(kNatronConfig) );
    ASSERT_TRUE( natron.isConfigKnown() );
    const struct
    {
        const char* role;
        const char* colorspace;
        bool inConfig;
    } natronCases[] = {
        { "color_picking", "Raw", true },
        { "texture_paint", "Raw", true },
        { "reference", "Linear", true }, // natron's is Utility - Linear Color
        { "rendering", "Linear", true }, // not a role of natron
        { "default_sequencer", "sRGB", true }, // not a role of natron
        { "color_timing", "lg10", false },
        { "compositing_log", "lgf", false },
    };
    for (const auto& c : natronCases) {
        const std::optional<Natron25OcioRoles::Rewrite> r = natron.rewrite(c.role);
        ASSERT_TRUE( r.has_value() ) << c.role;
        EXPECT_EQ( std::string(c.colorspace), r->colorspace ) << c.role;
        EXPECT_EQ( c.inConfig, r->inConfig ) << c.role;
    }
    // roles that name the same colorspace in natron, through an alias: scene_linear and default_float (Linear), data
    // (Non-Color), default_byte (sRGB); and values that are not roles of blender
    for ( const char * value : {
              "scene_linear", "SCENE_LINEAR", "default_float", "data", "default_byte", "sRGB D65", "Raw", "matte_paint",
              "default", ""
          } ) {
        EXPECT_FALSE( natron.rewrite(value).has_value() ) << value;
    }

    // blender itself: its roles name the same colorspaces
    const Natron25OcioRoles blender( QString::fromUtf8(kBlenderConfig) );
    for ( const char * role : {
              "color_picking", "texture_paint", "reference", "rendering", "default_sequencer", "color_timing",
              "compositing_log", "scene_linear", "data", "default_byte"
          } ) {
        EXPECT_FALSE( blender.rewrite(role).has_value() ) << role;
    }

    // nuke-default: the roles of OpenColorIO-Configs tag Natron-v2.6_r2, nuke-default/config.ocio, as they are, and some
    // of its colorspaces. data names its raw: the data role is the same everywhere, and stays. color_picking gets raw
    // (names are compared without case), the log roles blender's lg10 and lgf, which nuke-default lacks.
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString nukeFile = tmpDir.path() + QString::fromUtf8("/config.ocio");
    {
        QFile f(nukeFile);
        ASSERT_TRUE( f.open(QIODevice::WriteOnly) );
        f.write("ocio_profile_version: 1\n"
                "roles:\n"
                "  aces_interchange: ACES2065-1\n"
                "  color_picking: sRGB\n"
                "  color_timing: Cineon\n"
                "  compositing_log: Cineon\n"
                "  data: raw\n"
                "  default: raw\n"
                "  matte_paint: sRGB\n"
                "  reference: linear\n"
                "  scene_linear: linear\n"
                "  texture_paint: sRGB\n"
                "colorspaces:\n"
                "  - !<ColorSpace>\n"
                "    name: linear\n"
                "  - !<ColorSpace>\n"
                "    name: ACES2065-1\n"
                "  - !<ColorSpace>\n"
                "    name: sRGB\n"
                "  - !<ColorSpace>\n"
                "    name: sRGBf\n"
                "  - !<ColorSpace>\n"
                "    name: rec709\n"
                "  - !<ColorSpace>\n"
                "    name: Cineon\n"
                "  - !<ColorSpace>\n"
                "    name: raw\n");
    }
    const Natron25OcioRoles nuke(nukeFile);
    ASSERT_TRUE( nuke.isConfigKnown() );
    const struct
    {
        const char* role;
        const char* colorspace;
        bool inConfig;
    } nukeCases[] = {
        { "color_picking", "Raw", true },
        { "texture_paint", "Raw", true },
        { "rendering", "Linear", true }, // not a role of nuke-default
        { "default_float", "Linear", true }, // not a role of nuke-default
        { "default_byte", "sRGB", true }, // not a role of nuke-default
        { "default_sequencer", "sRGB", true }, // not a role of nuke-default
        { "color_timing", "lg10", false },
        { "compositing_log", "lgf", false },
    };
    for (const auto& c : nukeCases) {
        const std::optional<Natron25OcioRoles::Rewrite> r = nuke.rewrite(c.role);
        ASSERT_TRUE( r.has_value() ) << c.role;
        EXPECT_EQ( std::string(c.colorspace), r->colorspace ) << c.role;
        EXPECT_EQ( c.inConfig, r->inConfig ) << c.role;
    }
    for ( const char * role : { "data", "DATA", "scene_linear", "reference" } ) {
        EXPECT_FALSE( nuke.rewrite(role).has_value() ) << role;
    }

    // configurations whose names are unknown are left alone: an OpenColorIO URI or archive, a file that doesn't exist,
    // none
    for ( const char * config : { "ocio://default", "/a/config.OCIOZ", NATRON_TESTS_DATA_DIR "/no-such-config.ocio", "" } ) {
        const Natron25OcioRoles unknown( QString::fromUtf8(config) );
        EXPECT_FALSE( unknown.isConfigKnown() ) << config;
        EXPECT_FALSE( unknown.rewrite("color_picking").has_value() ) << config;
    }

    // the [OCIO] project path of a project saved by Natron 2.5 under blender
    for ( const char * folder : { "/opt/Natron-2.5.0/Resources/OpenColorIO-Configs/blender", "/a/blender/", "C:\\Natron\\blender", "blender" } ) {
        EXPECT_TRUE( Natron25OcioRoles::isBlenderConfigFolder(folder) ) << folder;
    }
    for ( const char * folder : { "/a/natron", "/a/nuke-default", "/a/blender-cycles", "/a/blender/config.ocio", "" } ) {
        EXPECT_FALSE( Natron25OcioRoles::isBlenderConfigFolder(folder) ) << folder;
    }
}

// A project saved by Natron 2.5.0 under blender opened under (the roles of) Natron's default configuration: its
// colorspace parameters name the blender colorspaces of their roles, the load lists them and warns about those that
// the configuration lacks, and the project is modified. Saved again without an edit, it keeps these strings.
TEST(Natron25OcioRoles, Natron25ProjectGetsTheBlenderColorSpaces)
{
    if ( !havePlugins() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ProjectPtr project;
    const std::string output = loadProject(tmpDir, kNatronConfig, 5, Replacements(), &project);
    expectRewritten(project, output);

    QTemporaryDir saveDir;
    ASSERT_TRUE( saveDir.isValid() );
    const QString dir = saveDir.path() + QLatin1Char('/');
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("saved.ntp"), false, false, 0, 0, eProjectFileFormatText) );
    QFile saved( dir + QString::fromUtf8("saved.ntp") );
    ASSERT_TRUE( saved.open(QIODevice::ReadOnly) );
    const QByteArray text = saved.readAll();
    // the strings of the load: Raw twice, lg10, lgf; color_picking only in the node with its own configuration
    EXPECT_EQ( 2, text.count("<Value>Raw</Value>") );
    EXPECT_EQ( 1, text.count("<Value>lg10</Value>") );
    EXPECT_EQ( 1, text.count("<Value>lgf</Value>") );
    EXPECT_EQ( 1, text.count("<Value>color_picking</Value>") );
    const NatronTest::ScopedEnv ocio(NATRON_OCIO_ENV_VAR_NAME, kNatronConfig);
    bool loaded = false;
    const std::string reloadOutput = loadCaptured(project, dir, QString::fromUtf8("saved.ntp"), &loaded);
    ASSERT_TRUE(loaded) << reloadOutput;
    expectColorSpaces( project, natronColorSpaces() );
    EXPECT_TRUE( project->isSaveUpToDate() );
    EXPECT_EQ( std::string::npos, reloadOutput.find(kReport) ) << reloadOutput;
}

// Every version before 2.6 (here 2.4), and a project that saved no [OCIO] project path (the blender of then)
TEST(Natron25OcioRoles, OlderProjectsUnderBlenderGetTheBlenderColorSpaces)
{
    if ( !havePlugins() ) {
        return;
    }
    {
        QTemporaryDir tmpDir;
        ProjectPtr project;
        const std::string output = loadProject(tmpDir, kNatronConfig, 4, Replacements(), &project);
        expectRewritten(project, output);
    }
    {
        QTemporaryDir tmpDir;
        ProjectPtr project;
        const std::string output = loadProject(tmpDir, kNatronConfig, 5, { { kSavedOcio, "" } }, &project);
        expectRewritten(project, output);
    }
}

// The same file saved by Natron 2.6 (a development version): its role names are those that the user chose in 2.6
TEST(Natron25OcioRoles, Natron26ProjectKeepsTheRoles)
{
    if ( !havePlugins() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ProjectPtr project;
    const std::string output = loadProject(tmpDir, kNatronConfig, 6, Replacements(), &project);
    expectKept(project, output);
}

// The project saved by Natron 2.5.0 opened under the blender configuration: its roles mean what they meant
TEST(Natron25OcioRoles, Natron25ProjectUnderBlenderKeepsTheRoles)
{
    if ( !havePlugins() ) {
        return;
    }
    QTemporaryDir tmpDir;
    ProjectPtr project;
    const std::string output = loadProject(tmpDir, kBlenderConfig, 5, Replacements(), &project);
    expectKept(project, output);
}

// A project saved by Natron 2.5 under another configuration (its [OCIO] project path): its roles are those of that
// configuration, which Natron 2.6 still has (natron, nuke-default), and stay as they are
TEST(Natron25OcioRoles, Natron25ProjectUnderAnotherConfigurationKeepsTheRoles)
{
    if ( !havePlugins() ) {
        return;
    }
    for ( const char * config : { "natron", "nuke-default" } ) {
        QTemporaryDir tmpDir;
        ProjectPtr project;
        QByteArray other(kSavedOcio);
        other.replace("/blender&lt;", QByteArray("/") + config + "&lt;");
        const std::string output = loadProject(tmpDir, kNatronConfig, 5, { { kSavedOcio, other } }, &project);
        SCOPED_TRACE(config);
        expectKept(project, output);
    }
}
