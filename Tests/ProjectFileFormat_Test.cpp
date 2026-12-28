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

// Tests of the text (XML) and binary project formats (#1056): the portable binary archive, the
// detection of the format, the round trips between the formats, and the error messages.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <fstream>
#include <functional>
#include <vector>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTemporaryDir>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

#if !defined(Q_MOC_RUN) && !defined(SBK_RUN)
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_OFF
GCC_DIAG_OFF(unused-parameter)
#include <boost/archive/binary_oarchive.hpp>
#include <boost/archive/xml_iarchive.hpp>
#include <boost/archive/xml_oarchive.hpp>
#include <boost/serialization/vector.hpp>
GCC_DIAG_ON(unused-parameter)
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_ON
#endif

#include "Global/FStreamsSupport.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CLArgs.h"
#include "Engine/Curve.h"
#include "Engine/CurveSerialization.h"
#include "Engine/KnobTypes.h"
#include "Engine/LogEntry.h"
#include "Engine/Node.h"
#include "Engine/PortableBinaryArchive.h"
#include "Engine/Project.h"
#include "Engine/ProjectSerialization.h"
#include "Engine/Settings.h"
#include "Engine/TimeLine.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
std::string
toHex(const std::string& s)
{
    static const char digits[] = "0123456789abcdef";
    std::string ret;

    for (std::size_t i = 0; i < s.size(); ++i) {
        unsigned char c = (unsigned char)s[i];
        if (i) {
            ret += ' ';
        }
        ret += digits[c >> 4];
        ret += digits[c & 0xf];
    }

    return ret;
}

using NatronTest::readFile;

// NatronTest::writeFile(), a test failure if the file could not be written
void
writeFileOrFail(const QString& path,
                const QByteArray& data)
{
    ASSERT_TRUE( NatronTest::writeFile(path, data) ) << "writing " << path.toStdString();
}

// Saves the project to dir/name in the given format, without changing the project (as saveTemp()):
// the save date is not updated, so that two saves of the same project are identical.
bool
saveCopy(const ProjectPtr& project,
         const QString& dir,
         const QString& name,
         ProjectFileFormatEnum format)
{
    return project->saveProject_imp(dir, name, false /*autoSave*/, false /*updateProjectProperties*/, 0, 0, format);
}

// The directory of the committed project files (Tests/data), or an empty string if it isn't there
// (e.g. Tests run from an installed bundle).
QString
dataDir()
{
#ifdef NATRON_TESTS_DATA_DIR
    QString d = QString::fromUtf8(NATRON_TESTS_DATA_DIR) + QLatin1Char('/');
    if ( QFile::exists( d + QString::fromUtf8("ProjectFileFormat-2.5.ntp") ) ) {
        return d;
    }
#endif

    return QString();
}

// Copies a committed project file to dir, so that the paths saved in the project (the [Project] variable) are those of dir.
bool
copyData(const QString& name,
         const QString& dir)
{
    return QFile::copy( dataDir() + name, dir + name );
}
// A project with built-in nodes only (no OpenFX plug-in is needed), with knobs of most types,
// animation, links, and strings that need escaping in XML.
void
createTestProject(const AppInstancePtr& app)
{
    const std::string a = app->getAppIDString();
    std::string script =
        "g = " + a + ".createNode('fr.inria.built-in.Group')\n"
        "g.setLabel('Group <&> \\xc3\\xa9')\n"
        "d = " + a + ".createNode('fr.inria.built-in.Dot')\n"
        "d.connectInput(0, g)\n"
        "b = " + a + ".createNode('fr.inria.built-in.BackDrop')\n"
        "b.setPosition(-1234.5, 678.25)\n"
        "p = g.createDoubleParam('myDouble', 'My double')\n"
        "p.setValueAtTime(0.1, 1)\n"
        "p.setValueAtTime(-1e300, 2)\n"
        "p.setValueAtTime(3.141592653589793, 30)\n"
        "i = g.createIntParam('myInt', 'My int')\n"
        "i.setValue(-2147483647)\n"
        "s = g.createStringParam('myString', 'My string')\n"
        "s.setValue('line 1\\nline 2 <tag> & \"quotes\" \\xe2\\x82\\xac')\n"
        "c = g.createColorParam('myColor', 'My color', True)\n"
        "c.setValue(0.25, 0)\n"
        "c.setValue(1e-30, 3)\n"
        "e = g.createBooleanParam('myBool', 'My bool')\n"
        "e.setValue(True)\n"
        "c.setExpression('thisNode.myDouble.get() * 2', False, 1)\n"
        "g.refreshUserParamsGUI()\n"
        + a + ".getProjectParam('frameRange').set(-5, 123)\n"
        // an additional project format: a Format is serialized (see SerializedTypeVersions)
        + a + ".addFormat('PR1056Format 1234x567 1.5')\n";
    std::string error, output;
    EXPECT_TRUE( ::Natron::Python::interpretPythonScript(script, &error, &output) ) << error << output;
}

// Loads the project file, and returns what loadProject() printed (headless, the error dialogs are printed).
bool
loadAndCaptureOutput(const ProjectPtr& project,
                     const QString& dir,
                     const QString& name,
                     std::string* output)
{
    testing::internal::CaptureStdout();
    testing::internal::CaptureStderr();
    bool ok = project->loadProject(dir, name);
    *output = testing::internal::GetCapturedStdout();
    *output += testing::internal::GetCapturedStderr();

    return ok;
}
} // anonymous namespace

// The encoding doesn't depend on the platform (type sizes, endianness): these bytes are the same
// on every OS and CPU, so a file written on one loads on all the others. Integers are a signed
// byte count followed by the little-endian magnitude, floating point numbers their IEEE 754 bits.
TEST(PortableBinaryArchive, EncodingIsFixed)
{
    std::ostringstream ss;
    {
        PortableBinaryOArchive oa(ss, boost::archive::no_header);
        int zero = 0;
        int one = 1;
        int minusOne = -1;
        unsigned short u16 = 0xBEEF;
        long l = 0x12345678L;
        long long ll = -0x123456789AB;
        unsigned long long ull = 0xFFFFFFFFFFFFFFFFULL; // larger than INTMAX_MAX
        bool t = true;
        double d = 1.5;
        float f = -2.f;
        std::string s("ab");
        oa << zero << one << minusOne << u16 << l << ll << ull << t << d << f << s;
    }
    const std::string expected =
        "80 "                         // flags: little-endian (written even without the header)
        "00 "                         // 0
        "01 01 "                      // 1
        "ff 01 "                      // -1
        "02 ef be "                   // 0xBEEF
        "04 78 56 34 12 "             // 0x12345678, also if long is 64-bit
        "fa ab 89 67 45 23 01 "       // -0x123456789AB
        "ff 01 "                      // 0xFFFFFFFFFFFFFFFF is stored as -1
        "01 01 "                      // true
        "00 00 00 00 00 00 f8 3f "    // 1.5
        "00 00 00 c0 "                // -2.f
        "01 02 61 62";                // "ab": size, then the characters
    EXPECT_EQ( expected, toHex( ss.str() ) );

    // read back, also into types of other sizes
    std::istringstream is( ss.str() );
    PortableBinaryIArchive ia(is, boost::archive::no_header);
    long long zero, one, minusOne, u16, l, ll;
    unsigned long long ull;
    bool t;
    double d;
    float f;
    std::string s;
    ia >> zero >> one >> minusOne >> u16 >> l >> ll >> ull >> t >> d >> f >> s;
    EXPECT_EQ(0, zero);
    EXPECT_EQ(1, one);
    EXPECT_EQ(-1, minusOne);
    EXPECT_EQ(0xBEEF, u16);
    EXPECT_EQ(0x12345678L, l);
    EXPECT_EQ(-0x123456789AB, ll);
    EXPECT_EQ(0xFFFFFFFFFFFFFFFFULL, ull);
    EXPECT_TRUE(t);
    EXPECT_EQ(1.5, d);
    EXPECT_EQ(-2.f, f);
    EXPECT_EQ(std::string("ab"), s);
}

// A value that doesn't fit in the type it is read into is an error, not a truncated value.
TEST(PortableBinaryArchive, IntegerTooLargeIsAnError)
{
    std::ostringstream ss;
    {
        PortableBinaryOArchive oa(ss, boost::archive::no_header);
        long long big = 0x10000000000LL;
        oa << big;
    }
    std::istringstream is( ss.str() );
    PortableBinaryIArchive ia(is, boost::archive::no_header);
    int small;
    EXPECT_THROW(ia >> small, boost::archive::archive_exception);
}

// The header: the Boost signature, the version of the Boost archive library, then the flags.
// Project::detectFileFormat() relies on NATRON_PORTABLE_BINARY_ARCHIVE_MAGIC.
TEST(PortableBinaryArchive, Header)
{
    std::ostringstream ss;
    {
        PortableBinaryOArchive oa(ss);
    }
    const std::string data = ss.str();
    ASSERT_EQ( (std::size_t)NATRON_PORTABLE_BINARY_ARCHIVE_MAGIC_SIZE + 3, data.size() );
    EXPECT_EQ( 0, std::memcmp(data.data(), NATRON_PORTABLE_BINARY_ARCHIVE_MAGIC, NATRON_PORTABLE_BINARY_ARCHIVE_MAGIC_SIZE) );
    EXPECT_EQ( 0x01, (unsigned char)data[NATRON_PORTABLE_BINARY_ARCHIVE_MAGIC_SIZE] );     // 1 byte
    EXPECT_GE( (unsigned char)data[NATRON_PORTABLE_BINARY_ARCHIVE_MAGIC_SIZE + 1], 17 ); // Boost >= 1.68
    EXPECT_EQ( 0x80, (unsigned char)data[NATRON_PORTABLE_BINARY_ARCHIVE_MAGIC_SIZE + 2] );

    // A file written by a more recent Boost (a higher archive version) is accepted, as by xml_iarchive:
    // the same Natron version is built with different Boost versions on different platforms.
    std::string newer = data;
    newer[NATRON_PORTABLE_BINARY_ARCHIVE_MAGIC_SIZE + 1] = 100;
    std::istringstream is(newer);
    EXPECT_NO_THROW( PortableBinaryIArchive ia(is) );

    // Another encoding (e.g. big-endian, which this archive never writes) is refused.
    std::string bigEndian = data;
    bigEndian[NATRON_PORTABLE_BINARY_ARCHIVE_MAGIC_SIZE + 2] = 0x40;
    std::istringstream is2(bigEndian);
    EXPECT_THROW(PortableBinaryIArchive ia2(is2), boost::archive::archive_exception);
}

// Every type serialized in a project has the same class version in every translation unit that
// instantiates its (de)serializer, i.e. its BOOST_CLASS_VERSION is seen through the serialization header of
// its owner. This file only includes ProjectSerialization.h: without FormatSerialization.h there, Format had
// version 0 here and 3 in Project.cpp, and the MinGW linker kept this file's iserializer, which refused
// the Formats saved by Project.cpp ("Unrecognized or damaged binary project file: class version N6Natron6FormatE").
TEST(ProjectFileFormat, SerializedTypeVersions)
{
#ifdef FORMAT_SERIALIZATION_VERSION
    EXPECT_EQ( (unsigned int)FORMAT_SERIALIZATION_VERSION, (unsigned int)boost::serialization::version<Format>::value );
    EXPECT_NE( 0u, (unsigned int)boost::serialization::version<Format>::value );
#else
    ADD_FAILURE() << "ProjectSerialization.h serializes Format but doesn't include FormatSerialization.h (BOOST_CLASS_VERSION)";
#endif
}

// The format is detected from the content of the file, not from its extension.
TEST(ProjectFileFormat, Detection)
{
    const std::string xml("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\" ?>\n<!DOCTYPE boost_serialization>");
    EXPECT_EQ( eProjectFileFormatText, Project::detectFileFormat( xml.data(), xml.size() ) );
    const std::string xmlWithBOM = "\xEF\xBB\xBF \r\n\t" + xml;
    EXPECT_EQ( eProjectFileFormatText, Project::detectFileFormat( xmlWithBOM.data(), xmlWithBOM.size() ) );

    std::ostringstream ss;
    {
        PortableBinaryOArchive oa(ss);
        int i = 3;
        oa << i;
    }
    EXPECT_EQ( eProjectFileFormatBinary, Project::detectFileFormat( ss.str().data(), ss.str().size() ) );

    // the non-portable boost::archive::binary_oarchive is not a project format
    std::ostringstream native;
    {
        boost::archive::binary_oarchive oa(native);
        int i = 3;
        oa << i;
    }
    EXPECT_EQ( eProjectFileFormatNone, Project::detectFileFormat( native.str().data(), native.str().size() ) );

    const std::string garbage("Natron project?");
    EXPECT_EQ( eProjectFileFormatNone, Project::detectFileFormat( garbage.data(), garbage.size() ) );
    EXPECT_EQ( eProjectFileFormatNone, Project::detectFileFormat( garbage.data(), 0 ) );
    EXPECT_EQ( eProjectFileFormatNone, Project::detectFileFormat( xml.data(), 4 ) ); // "<?xm"
    EXPECT_EQ( eProjectFileFormatNone, Project::detectFileFormat( QString::fromUtf8("/nonexistent/project.ntp") ) );
}

// The command line, the macOS file-open event and drops all use Project::isProjectFile(): a
// .ntp file, or a .py file that starts with NATRON_PROJECT_PYTHON_MAGIC; suffixes are case-insensitive.
TEST(ProjectFileFormat, IsProjectFile)
{
    QTemporaryDir tmpDir;

    ASSERT_TRUE( tmpDir.isValid() );
    const auto write = [&tmpDir](const char* name, const char* contents) {
        const QString path = tmpDir.path() + QLatin1Char('/') + QString::fromUtf8(name);
        QFile f(path);
        EXPECT_TRUE( f.open(QIODevice::WriteOnly) );
        f.write(contents);

        return path;
    };
    const char* const pythonProject = "# -*- coding: utf-8 -*-\n" NATRON_PROJECT_PYTHON_MAGIC "\n";
    const char* const script = "# -*- coding: utf-8 -*-\nprint(1)\n";

    EXPECT_TRUE( Project::isProjectFile( write("a.ntp", "") ) );
    EXPECT_TRUE( Project::isProjectFile( write("b.NTP", "") ) );
    EXPECT_TRUE( Project::isProjectFile( write("c.py", pythonProject) ) );
    EXPECT_TRUE( Project::isProjectFile( write("d.PY", pythonProject) ) );
    EXPECT_FALSE( Project::isProjectFile( write("e.py", script) ) );
    EXPECT_FALSE( Project::isProjectFile( write("f.txt", pythonProject) ) );
    EXPECT_TRUE( Project::hasPythonFileExtension( QString::fromUtf8("/x/d.PY") ) );
    EXPECT_FALSE( Project::hasPythonFileExtension( QString::fromUtf8("/x/c.py.binautosave") ) );
}

// Text -> binary -> text: the binary file goes through the same serialize() functions (and class
// versions) as the text one, so the project saved again as text after loading the binary file is
// identical to the original text file. Each project also keeps the format of its file.
TEST(ProjectFileFormat, RoundTrip)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    project->resetProject();
    EXPECT_EQ( eProjectFileFormatNone, project->getFileFormat() );

    createTestProject(app);
    // A new project is saved in the format of the preference, which becomes its format.
    ASSERT_TRUE( appPTR->getCurrentSettings()->saveAsBinary() ) << "binary is the default";
    EXPECT_EQ( eProjectFileFormatBinary, project->getFileFormatForSave() );
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("new.ntp"), 0 ) );
    EXPECT_EQ( eProjectFileFormatBinary, Project::detectFileFormat(dir + QString::fromUtf8("new.ntp")) );
    EXPECT_EQ( eProjectFileFormatBinary, project->getFileFormat() );

    ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8("original.ntp"), eProjectFileFormatText) );
    const QByteArray original = readFile( dir + QString::fromUtf8("original.ntp") );
    ASSERT_EQ( eProjectFileFormatText, Project::detectFileFormat(dir + QString::fromUtf8("original.ntp")) );
    ASSERT_TRUE( original.contains("myDouble") );

    // load the text file: it is saved as text
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("original.ntp") ) );
    EXPECT_EQ( eProjectFileFormatText, project->getFileFormat() );
    ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8("binary.ntp"), eProjectFileFormatBinary) );
    const QByteArray binary = readFile( dir + QString::fromUtf8("binary.ntp") );
    ASSERT_EQ( eProjectFileFormatBinary, Project::detectFileFormat(dir + QString::fromUtf8("binary.ntp")) );
    std::cout << "text: " << original.size() << " bytes, binary: " << binary.size() << " bytes" << std::endl;
    EXPECT_LT( binary.size(), original.size() );

    // load the binary file: it is saved as binary, and it is the same project
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("binary.ntp") ) );
    EXPECT_EQ( eProjectFileFormatBinary, project->getFileFormat() );
    ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8("roundtrip.ntp"), eProjectFileFormatText) );
    const QByteArray roundTrip = readFile( dir + QString::fromUtf8("roundtrip.ntp") );
    EXPECT_TRUE( original == roundTrip ) << "the text file saved after loading the binary file differs from the original";

    // the binary file of a project loaded from a binary file is identical too
    ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8("binary2.ntp"), eProjectFileFormatBinary) );
    EXPECT_TRUE( binary == readFile( dir + QString::fromUtf8("binary2.ntp") ) );

    // "Save" keeps the format of the project, whatever the preference
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("original.ntp") ) );
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("original.ntp"), 0 ) );
    EXPECT_EQ( eProjectFileFormatText, Project::detectFileFormat(dir + QString::fromUtf8("original.ntp")) );

    project->resetProject();
    EXPECT_EQ( eProjectFileFormatNone, project->getFileFormat() );
}

// A reset (App.resetProject(), and the reset at the start of every load) puts the timeline back at the first frame of
// the new project: it stayed where the closed project left it, and a later project, or test, started there (#2355).
TEST(ProjectFileFormat, ResetMovesTheTimelineToTheFirstFrame)
{
    const NatronTest::ProjectResetScope resetProject;
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    const TimeLinePtr timeline = app->getTimeLine();
    project->resetProject();
    double first = 0., last = 0.;
    project->getFrameRange(&first, &last);
    ASSERT_EQ(1., first) << "the first frame of a new project";

    timeline->seekFrame(51, false, NULL, eTimelineChangeReasonOtherSeek);
    ASSERT_EQ( 51, timeline->currentFrame() );
    project->resetProject();
    EXPECT_EQ( 1, timeline->currentFrame() );

    // also when the closed project had another frame range
    project->setFrameRange(100, 200);
    timeline->seekFrame(151, false, NULL, eTimelineChangeReasonOtherSeek);
    project->resetProject();
    EXPECT_EQ( 1, timeline->currentFrame() );
}

// A loaded project starts at the frame saved with it, in every format, whatever the frame of the project it replaces;
// a Python project that sets no frame starts at the first frame.
TEST(ProjectFileFormat, LoadStartsAtTheSavedFrame)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    const TimeLinePtr timeline = app->getTimeLine();
    project->resetProject();

    timeline->seekFrame(51, false, NULL, eTimelineChangeReasonOtherSeek);
    struct SavedProject
    {
        const char* name;
        ProjectFileFormatEnum format;
    };
    const SavedProject saved[] = {
        { "text.ntp", eProjectFileFormatText }, { "binary.ntp", eProjectFileFormatBinary }, { "python.py", eProjectFileFormatPython }
    };
    for (const SavedProject& s : saved) {
        ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8(s.name), s.format) ) << s.name;
    }
    for (const SavedProject& s : saved) {
        const char* name = s.name;
        timeline->seekFrame(7, false, NULL, eTimelineChangeReasonOtherSeek);
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(name) ) ) << name;
        EXPECT_EQ( 51, timeline->currentFrame() ) << name;
        project->resetProject();
        EXPECT_EQ( 1, timeline->currentFrame() ) << name << ", reset";
    }

    // a Python project without app.timelineSetTime(), e.g. written by hand
    writeFileOrFail( dir + QString::fromUtf8("noframe.py"),
                     "# -*- coding: utf-8 -*-\n" NATRON_PROJECT_PYTHON_MAGIC "\n"
                     "def createProject(app):\n"
                     "    pass\n"
                     "if __name__ == \"__main__\":\n"
                     "    createProject(app)\n" );
    timeline->seekFrame(51, false, NULL, eTimelineChangeReasonOtherSeek);
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("noframe.py") ) );
    EXPECT_EQ( 1, timeline->currentFrame() );
}

// Auto-saves are always binary, and record the format of the project: a text project restored
// from its auto-save is saved as text.
TEST(ProjectFileFormat, AutoSaveKeepsTheFormatOfTheProject)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    project->resetProject();
    createTestProject(app);

    for (int i = 0; i < 2; ++i) {
        const ProjectFileFormatEnum format = (i == 0) ? eProjectFileFormatText : eProjectFileFormatBinary;
        const QString name = QString::fromUtf8( (i == 0) ? "text.ntp" : "binary.ntp" );
        project->setFileFormat(format);
        ASSERT_TRUE( project->saveProject(dir, name, 0) );
        ASSERT_EQ( format, Project::detectFileFormat(dir + name) );

        // the auto-save, as written by Project::autoSave()
        QString autoSavePath;
        ASSERT_TRUE( project->saveProject_imp(dir, name, true /*autoSave*/, true /*updateProjectProperties*/, &autoSavePath) );
        // not "*.ntp.autosave", which Natron 2.5 would offer to restore (and fail to load, then delete)
        ASSERT_EQ( name + QString::fromUtf8(".binautosave"), QFileInfo(autoSavePath).fileName() );
        EXPECT_EQ( eProjectFileFormatBinary, Project::detectFileFormat(autoSavePath) );

        // Restore it, as loadProject() does in GUI mode when the user chooses to use it: it is the project
        // that was auto-saved, with its name and its format, and "Save" writes that format.
        project->resetProject();
        ASSERT_TRUE( project->restoreAutoSave( dir, name + QString::fromUtf8(".binautosave") ) );
        EXPECT_EQ( format, project->getFileFormat() ) << "the format of the project was not restored from its auto-save";
        EXPECT_EQ( name, project->getProjectFilename() );
        EXPECT_TRUE( project->hasProjectBeenSavedByUser() );
        ASSERT_TRUE( project->saveProject( project->getProjectPath(), project->getProjectFilename(), 0 ) );
        EXPECT_EQ( format, Project::detectFileFormat(dir + name) );

        // the save removed the auto-save: write it again
        EXPECT_FALSE( QFile::exists(autoSavePath) );
        ASSERT_TRUE( project->saveProject_imp(dir, name, true /*autoSave*/, true /*updateProjectProperties*/, &autoSavePath) );

        // loaded directly (File > Open), it is a binary project
        project->resetProject();
        ASSERT_TRUE( project->loadProject( dir, name + QString::fromUtf8(".binautosave") ) );
        EXPECT_EQ( eProjectFileFormatBinary, project->getFileFormat() );
        project->resetProject();
        createTestProject(app);
    }

    // the auto-save of a new project, never saved: it has no format yet, the first save will choose it
    project->resetProject();
    createTestProject(app);
    ASSERT_EQ( eProjectFileFormatNone, project->getFileFormat() );
    QString autoSavePath;
    ASSERT_TRUE( project->saveProject_imp(dir, QString::fromUtf8("untitled.ntp"), true /*autoSave*/, true /*updateProjectProperties*/, &autoSavePath) );
    EXPECT_EQ( eProjectFileFormatBinary, Project::detectFileFormat(autoSavePath) );
    project->resetProject();
    ASSERT_TRUE( project->loadProject( dir, QFileInfo(autoSavePath).fileName(), true /*isUntitledAutosave*/ ) );
    EXPECT_EQ( eProjectFileFormatNone, project->getFileFormat() );
    project->resetProject();
}

// Binary auto-saves end with .ntp.binautosave: Natron 2.5 and earlier look for ".ntp.autosave" (RB-2.5
// Project::findAutoSaveForProject() and GuiAppInstance::findAndTryLoadUntitledAutoSave()), so they never
// offer to restore a binary auto-save, which they couldn't load. (2.5's Project::clearAutoSavesDir() still
// removes the untitled ones of the Autosaves directory.) 2.6 finds both.
TEST(ProjectFileFormat, AutoSaveNames)
{
    const QString natron25Pattern = QString::fromUtf8(".ntp.autosave");
    const char* binaryNames[] = { "foo.ntp.binautosave", "Untitled.ntp.binautosave.123456789" };
    for (const char* n : binaryNames) {
        const QString name = QString::fromUtf8(n);
        EXPECT_EQ( -1, name.indexOf(natron25Pattern) ) << n;
        int suffixSize = 0;
        EXPECT_EQ( name.indexOf( QString::fromUtf8(".ntp") ), Project::findAutoSaveSuffix(name, &suffixSize) ) << n;
        EXPECT_EQ( 12, suffixSize ) << n;
    }
    const char* textNames[] = { "foo.ntp.autosave", "Untitled.ntp.autosave.123456789" };
    for (const char* n : textNames) {
        const QString name = QString::fromUtf8(n);
        int suffixSize = 0;
        EXPECT_EQ( name.indexOf( QString::fromUtf8(".ntp") ), Project::findAutoSaveSuffix(name, &suffixSize) ) << n;
        EXPECT_EQ( 9, suffixSize ) << n;
    }
    // the auto-save of a Python project (eProjectFileFormatPython), always binary
    {
        const QString name = QString::fromUtf8("foo.py.binautosave");
        int suffixSize = 0;
        int projectNameSize = 0;
        EXPECT_EQ( 3, Project::findAutoSaveSuffix(name, &suffixSize, &projectNameSize) );
        EXPECT_EQ( 12, suffixSize );
        EXPECT_EQ( 6, projectNameSize ); // "foo.py"
        EXPECT_EQ( -1, Project::findAutoSaveSuffix( QString::fromUtf8("foo.py.autosave") ) );
        EXPECT_EQ( -1, Project::findAutoSaveSuffix( QString::fromUtf8("foo.py") ) );
    }
    EXPECT_EQ( -1, Project::findAutoSaveSuffix( QString::fromUtf8("foo.ntp") ) );
    EXPECT_EQ( -1, Project::findAutoSaveSuffix( QString::fromUtf8("foo.ntp.~1~") ) );
    // the temporary files of a save (QSaveFile: <name>.XXXXXX), e.g. left by a crash, are not auto-saves (#1590)
    const char* notAutoSaves[] = { "foo.ntp.binautosave.Ab3xYz", "Untitled.ntp.binautosave.123456789.Ab3xYz", "foo.ntp.autosave.Ab3xYz", "foo.ntp.binautosave." };
    for (const char* n : notAutoSaves) {
        EXPECT_EQ( -1, Project::findAutoSaveSuffix( QString::fromUtf8(n) ) ) << n;
    }

    // findAutoSaveForProject() finds the binary auto-save of a project, and also a text one by 2.5
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    writeFileOrFail( dir + QString::fromUtf8("a.ntp"), QByteArray("<?xml") );
    writeFileOrFail( dir + QString::fromUtf8("a.ntp.binautosave"), QByteArray("x") );
    writeFileOrFail( dir + QString::fromUtf8("b.ntp"), QByteArray("<?xml") );
    writeFileOrFail( dir + QString::fromUtf8("b.ntp.autosave"), QByteArray("x") );
    QString found;
    EXPECT_TRUE( project->findAutoSaveForProject( dir, QString::fromUtf8("a.ntp"), &found ) );
    EXPECT_EQ( QString::fromUtf8("a.ntp.binautosave"), found );
    EXPECT_TRUE( project->findAutoSaveForProject( dir, QString::fromUtf8("b.ntp"), &found ) );
    EXPECT_EQ( QString::fromUtf8("b.ntp.autosave"), found );

    // Both: the most recent one is offered, the other one is returned too (No removes both).
    const QDateTime now = QDateTime::currentDateTime();
    auto setTime = [](const QString& path, const QDateTime& t) {
        QFile f(path);
        return f.open(QIODevice::ReadWrite) && f.setFileTime(t, QFileDevice::FileModificationTime);
    };
    writeFileOrFail( dir + QString::fromUtf8("c.ntp"), QByteArray("<?xml") );
    writeFileOrFail( dir + QString::fromUtf8("c.ntp.autosave"), QByteArray("x") );
    writeFileOrFail( dir + QString::fromUtf8("c.ntp.binautosave"), QByteArray("x") );
    ASSERT_TRUE( setTime(dir + QString::fromUtf8("c.ntp"), now.addSecs(-100)) );
    ASSERT_TRUE( setTime(dir + QString::fromUtf8("c.ntp.binautosave"), now.addSecs(-50)) );
    ASSERT_TRUE( setTime(dir + QString::fromUtf8("c.ntp.autosave"), now.addSecs(-10)) ); // by 2.5, after 2.6 crashed
    QStringList others;
    EXPECT_TRUE( project->findAutoSaveForProject( dir, QString::fromUtf8("c.ntp"), &found, false, &others ) );
    EXPECT_EQ( QString::fromUtf8("c.ntp.autosave"), found );
    EXPECT_EQ( QStringList() << QString::fromUtf8("c.ntp.binautosave"), others );

    // An auto-save older than the project (left by a crash of 2.6, then the project was saved by 2.5, which
    // ignores the binary auto-saves) is not offered, and not removed by findAutoSaveForProject() (the next save or
    // auto-save of the project removes it, see removeLastAutosave()). It still counts for --no-dialogs.
    ASSERT_TRUE( setTime(dir + QString::fromUtf8("c.ntp.autosave"), now.addSecs(-200)) );
    ASSERT_TRUE( setTime(dir + QString::fromUtf8("c.ntp.binautosave"), now.addSecs(-150)) );
    EXPECT_FALSE( project->findAutoSaveForProject( dir, QString::fromUtf8("c.ntp"), &found ) );
    EXPECT_TRUE( QFile::exists( dir + QString::fromUtf8("c.ntp.binautosave") ) );
    EXPECT_TRUE( project->findAutoSaveForProject( dir, QString::fromUtf8("c.ntp"), &found, true /*includeOlderThanProject*/ ) );

    // the actual temporary file of an auto-save, while it is written (none on Linux, which has unnamed temporary files)
    for (const char* n : { "d.ntp.binautosave", "Untitled.ntp.binautosave.123456789" }) {
        const QString autoSave = QString::fromUtf8(n);
        QDir d(dir + QString::fromUtf8("d"));
        ASSERT_TRUE( d.mkpath( d.path() ) );
        QSaveFile f( d.filePath(autoSave) );
        ASSERT_TRUE( f.open(QIODevice::WriteOnly) );
        ASSERT_EQ( (qint64)1, f.write("x", 1) );
        ASSERT_TRUE( f.flush() );
        Q_FOREACH(const QString &entry, d.entryList(QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot)) {
            EXPECT_EQ( -1, Project::findAutoSaveSuffix(entry) ) << entry.toStdString();
        }
        f.cancelWriting();
    }
}

// The text auto-save of a project, written by Natron 2.5, is restored as a text project, which shows "Natron 2.5 Alpha
// to Color" in the Project Settings panel as the project would (#2792).
TEST(ProjectFileFormat, RestoreNatron25AutoSave)
{
    if ( dataDir().isEmpty() ) {
        NatronTest::skip("Tests/data not found");

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ASSERT_TRUE( QFile::copy( dataDir() + QString::fromUtf8("ProjectFileFormat-2.5.ntp"), dir + QString::fromUtf8("p.ntp") ) );
    ASSERT_TRUE( QFile::copy( dataDir() + QString::fromUtf8("ProjectFileFormat-2.5.ntp"), dir + QString::fromUtf8("p.ntp.autosave") ) );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    ASSERT_TRUE( project->restoreAutoSave( dir, QString::fromUtf8("p.ntp.autosave") ) );
    EXPECT_EQ( eProjectFileFormatText, project->getFileFormat() );
    EXPECT_EQ( QString::fromUtf8("p.ntp"), project->getProjectFilename() );
    EXPECT_TRUE( bool( project->getNodeByName("Group1") ) );
    EXPECT_FALSE( project->getKnobByName("natron25AlphaToColor")->getIsSecret() );
    ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8("p.ntp"), 0 ) );
    EXPECT_EQ( eProjectFileFormatText, Project::detectFileFormat( dir + QString::fromUtf8("p.ntp") ) );
    EXPECT_FALSE( QFile::exists( dir + QString::fromUtf8("p.ntp.autosave") ) ) << "the save removes the restored auto-save";
    project->resetProject();
}

// Damaged files: the error says which format the file has, and what is wrong with it.
TEST(ProjectFileFormat, DamagedFiles)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    project->resetProject();
    createTestProject(app);
    ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8("text.ntp"), eProjectFileFormatText) );
    ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8("binary.ntp"), eProjectFileFormatBinary) );
    const QByteArray text = readFile( dir + QString::fromUtf8("text.ntp") );
    const QByteArray binary = readFile( dir + QString::fromUtf8("binary.ntp") );
    std::string output;

    writeFileOrFail( dir + QString::fromUtf8("damaged-text.ntp"), text.left(text.size() / 2) );
    EXPECT_FALSE( loadAndCaptureOutput(project, dir, QString::fromUtf8("damaged-text.ntp"), &output) );
    EXPECT_NE( std::string::npos, output.find("Unrecognized or damaged text (XML) project file") ) << output;

    writeFileOrFail( dir + QString::fromUtf8("damaged-binary.ntp"), binary.left(binary.size() / 2) );
    EXPECT_FALSE( loadAndCaptureOutput(project, dir, QString::fromUtf8("damaged-binary.ntp"), &output) );
    EXPECT_NE( std::string::npos, output.find("Unrecognized or damaged binary project file") ) << output;

    writeFileOrFail( dir + QString::fromUtf8("garbage.ntp"), QByteArray("this is not a project") );
    EXPECT_FALSE( loadAndCaptureOutput(project, dir, QString::fromUtf8("garbage.ntp"), &output) );
    EXPECT_NE( std::string::npos, output.find("it is neither a text (XML) nor a binary project") ) << output;

#ifndef Q_OS_WIN
    // a file that can't be opened (#1956): the load fails and says why (Windows has no unreadable files)
    {
        const QString unreadable = dir + QString::fromUtf8("unreadable.ntp");
        writeFileOrFail(unreadable, binary);
        ASSERT_TRUE( QFile::setPermissions(unreadable, QFileDevice::WriteOwner | QFileDevice::WriteUser) );
        QFile probe(unreadable);
        if ( probe.open(QIODevice::ReadOnly) ) {
            probe.close();
            NatronTest::skipPart("the unreadable file is readable (root?)");
        } else {
            EXPECT_FALSE( loadAndCaptureOutput(project, dir, QString::fromUtf8("unreadable.ntp"), &output) );
            EXPECT_NE( std::string::npos, output.find("Failed to open") ) << output;
        }
        ASSERT_TRUE( QFile::setPermissions(unreadable, QFileDevice::ReadOwner | QFileDevice::WriteOwner) );
    }
#else
    NatronTest::skipPart("unreadable project file: Windows has no unreadable files");
#endif

    // What Natron 2.5 and earlier do when they open a binary project: their xml_iarchive fails on
    // the first byte. They report "Unrecognized or damaged project file: " followed by this message.
    {
        FStreamsSupport::ifstream ifile;
        FStreamsSupport::open( &ifile, ( dir + QString::fromUtf8("binary.ntp") ).toStdString() );
        ASSERT_TRUE( bool(ifile) );
        try {
            boost::archive::xml_iarchive ia(ifile);
            ADD_FAILURE() << "xml_iarchive read a binary project";
        } catch (const std::exception& e) {
            // Checked with the official Natron 2.5.0 (macOS): "Error while loading project: Unrecognized or
            // damaged project file: unrecognized XML syntax"
            EXPECT_EQ( std::string("unrecognized XML syntax"), std::string( e.what() ) );
        }
    }

    // A binary project by a later version, with a more recent layout: said as is, not as a damaged file.
    {
        std::ofstream ofile( ( dir + QString::fromUtf8("future.ntp") ).toStdString().c_str(), std::ios_base::out | std::ios_base::binary );
        PortableBinaryOArchive oa(ofile);
        unsigned int version = 1000;
        int format = eProjectFileFormatBinary;
        oa << version << format;
    }
    EXPECT_FALSE( loadAndCaptureOutput(project, dir, QString::fromUtf8("future.ntp"), &output) );
    EXPECT_NE( std::string::npos, output.find("This binary project was saved with a more recent version") ) << output;
    EXPECT_EQ( std::string::npos, output.find("damaged") ) << output;
    project->resetProject();
}

namespace {
// Replaces the first occurrence of a pattern after the anchors (each one after the previous one),
// which must all be there.
QByteArray
replaceAfter(QByteArray data,
             const std::vector<QByteArray>& anchors,
             const QByteArray& before,
             const QByteArray& after)
{
    int a = 0;
    for (const QByteArray& anchor : anchors) {
        a = data.indexOf(anchor, a);
        EXPECT_NE(-1, a) << "not found: " << anchor.toStdString();
        if (a < 0) {
            return data;
        }
        a += anchor.size();
    }
    const int b = data.indexOf(before, a);
    EXPECT_NE(-1, b) << "not found: " << before.toStdString();

    return (b < 0) ? data : data.replace(b, before.size(), after);
}

int
countOccurrences(const std::string& s,
                 const std::string& what)
{
    int n = 0;

    for (std::size_t p = s.find(what); p != std::string::npos; p = s.find(what, p + 1)) {
        ++n;
    }

    return n;
}

// A <Curve> element with a keyframe, as saved after the first Curve of an XML archive (which also
// has the class information as attributes).
QByteArray
xmlCurveAfterTheFirst()
{
    Curve c;
    c.addKeyFrame( KeyFrame(1., 2.) );
    std::ostringstream os;
    {
        boost::archive::xml_oarchive oa(os, boost::archive::no_header);
        oa << boost::serialization::make_nvp("Curve", c);
        oa << boost::serialization::make_nvp("Curve", c);
    }
    const std::string s = os.str();
    const std::size_t start = s.find("<Curve>"), end = s.rfind("</Curve>");
    const bool found = (end != std::string::npos) && (start < end);
    EXPECT_TRUE(found) << s;

    return found ? QByteArray::fromStdString( s.substr(start, end + std::strlen("</Curve>") - start) ) : QByteArray();
}

KnobIPtr
getKnob(const ProjectPtr& project,
        const std::string& node,
        const std::string& knob)
{
    NodePtr n = project->getNodeByName(node);

    return n ? n->getKnobByName(knob) : KnobIPtr();
}
} // anonymous namespace

// Knob data from the file is checked, in Release builds too (#1612): a damaged or hand-edited
// project gives an error, or a warning, instead of crashing or allocating gigabytes. The reading
// code is the same template for both formats, so only the text format is damaged.
TEST(ProjectFileFormat, InvalidKnobData)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    project->resetProject();
    createTestProject(app);
    {
        const std::string a = app->getAppIDString();
        const std::string script =
            "g = " + a + ".Group1\n"
            // negative choice indices: Python can set them
            "ch = g.createChoiceParam('myChoice', 'My choice')\n"
            "for o in 'abc': ch.addOption(o, '')\n"
            "ch.setDefaultValue(1)\n"
            "ch.setValue(-1)\n"
            "ch2 = g.createChoiceParam('myChoice2', 'My choice 2')\n"
            "for o in 'ab': ch2.addOption(o, '')\n"
            "ch2.setDefaultValue(-1)\n"
            "ch2.setValue(-1)\n"
            "g.createButtonParam('myButton', 'My button')\n"
            "i2 = g.createIntParam('myInt2', 'My int 2')\n"
            "i2.slaveTo(g.myInt, 0, 0)\n"
            "g.refreshUserParamsGUI()\n"
            // a choice of a node (not a user knob), restored by Node::loadKnob()
            "dc = " + a + ".createNode('" + std::string(PLUGINID_NATRON_DISKCACHE) + "')\n"
            "fr = dc.getParam('frameRange')\n"
            "fr.setDefaultValue(2)\n"
            "fr.setValue(-1)\n";
        std::string error, output;
        ASSERT_TRUE( ::Natron::Python::interpretPythonScript(script, &error, &output) ) << error << output;
    }
    ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8("text.ntp"), eProjectFileFormatText) );
    const QByteArray text = readFile( dir + QString::fromUtf8("text.ntp") );
    std::string output;

    // A negative choice index is replaced by the default value, or 0 if the default is negative
    // too, with a warning (once, also in the error log). The link is restored.
    appPTR->clearErrorLog_mt_safe();
    EXPECT_TRUE( loadAndCaptureOutput(project, dir, QString::fromUtf8("text.ntp"), &output) ) << output;
    EXPECT_EQ( 1, countOccurrences(output, "myChoice: Warning: invalid choice index -1, using 1") ) << output;
    EXPECT_EQ( 1, countOccurrences(output, "myChoice2: Warning: invalid default choice index -1, using 0") ) << output;
    EXPECT_EQ( 1, countOccurrences(output, "myChoice2: Warning: invalid choice index -1, using 0") ) << output;
    EXPECT_EQ( 1, countOccurrences(output, "frameRange: Warning: invalid choice index -1, using 2") ) << output;
    {
        std::list<LogEntry> log;
        appPTR->getErrorLog_mt_safe(&log);
        EXPECT_EQ( 1, std::count_if( log.begin(), log.end(), [](const LogEntry& e) {
            return e.context == QString::fromUtf8("myChoice") && e.message == QString::fromUtf8("Warning: invalid choice index -1, using 1");
        } ) );
    }
    KnobChoicePtr choice = std::dynamic_pointer_cast<KnobChoice>( getKnob(project, "Group1", "myChoice") );
    KnobChoicePtr choice2 = std::dynamic_pointer_cast<KnobChoice>( getKnob(project, "Group1", "myChoice2") );
    KnobChoicePtr frameRange = std::dynamic_pointer_cast<KnobChoice>( getKnob(project, "DiskCache1", "frameRange") );
    ASSERT_TRUE( bool(choice) );
    ASSERT_TRUE( bool(choice2) );
    ASSERT_TRUE( bool(frameRange) );
    EXPECT_EQ( std::string("b"), choice->getActiveEntry().id );
    EXPECT_EQ( 0, choice2->getValue() );
    EXPECT_EQ( 0, choice2->getDefaultValue(0) );
    EXPECT_EQ( std::string("Manual"), frameRange->getActiveEntry().id );
    KnobIPtr myInt2 = getKnob(project, "Group1", "myInt2");
    ASSERT_TRUE( bool(myInt2) );
    EXPECT_EQ( getKnob(project, "Group1", "myInt"), myInt2->getMaster(0).second );

    // A curve on a knob that can't animate is read, and ignored with a warning.
    writeFileOrFail( dir + QString::fromUtf8("button-curve.ntp"),
                     replaceAfter( text, { QByteArray("<Name>myButton</Name>") }, QByteArray("<HasAnimation>0</HasAnimation>"),
                                   QByteArray("<HasAnimation>1</HasAnimation>\n") + xmlCurveAfterTheFirst() ) );
    EXPECT_TRUE( loadAndCaptureOutput(project, dir, QString::fromUtf8("button-curve.ntp"), &output) ) << output;
    EXPECT_EQ( 1, countOccurrences(output, "myButton: Warning: animation saved for a parameter that can't be animated, ignoring it") ) << output;
    KnobIPtr button = getKnob(project, "Group1", "myButton");
    ASSERT_TRUE( bool(button) );
    EXPECT_FALSE( button->isAnimated(0) );

    // A damaged dimension (too small, too large) or type is an error, with the node and the
    // parameter, for a user knob and for a knob of the node itself.
    struct Damage
    {
        const char* node;
        const char* knob;
        const char* before;
        const char* after;
        const char* error;
    };
    const Damage damages[] = {
        { "Group1", "myInt", "<Dimension>1</Dimension>", "<Dimension>0</Dimension>", "invalid number of dimensions 0" },
        { "Group1", "myInt", "<Dimension>1</Dimension>", "<Dimension>4097</Dimension>", "invalid number of dimensions 4097" },
        { "DiskCache1", "frameRange", "<Type>Choice</Type>", "<Type>NoSuchType</Type>", "unknown parameter type \"NoSuchType\"" },
    };
    for (const Damage& d : damages) {
        SCOPED_TRACE(d.after);
        writeFileOrFail( dir + QString::fromUtf8("damaged.ntp"),
                         replaceAfter( text, { QByteArray("<Plugin_script_name>") + d.node + "</Plugin_script_name>", QByteArray("<Name>") + d.knob + "</Name>" },
                                       d.before, d.after ) );
        EXPECT_FALSE( loadAndCaptureOutput(project, dir, QString::fromUtf8("damaged.ntp"), &output) );
        EXPECT_NE( std::string::npos, output.find(std::string("Unrecognized or damaged text (XML) project file: node \"") + d.node + "\": parameter \"" +
                                                  d.knob + "\": " + d.error) ) << output;
    }

    // A master dimension that the master knob doesn't have: the link isn't restored, and the error says why.
    writeFileOrFail( dir + QString::fromUtf8("link-7.ntp"), replaceAfter( text, { QByteArray("<Name>myInt2</Name>") }, QByteArray("<MasterDimension>0</MasterDimension>"),
                                                                          QByteArray("<MasterDimension>7</MasterDimension>") ) );
    EXPECT_FALSE( loadAndCaptureOutput(project, dir, QString::fromUtf8("link-7.ntp"), &output) );
    EXPECT_NE( std::string::npos, output.find("KnobI::restoreLinks(): Could not restore the link of dimension 0 of Group1/myInt2 (1 dimension(s)) to dimension "
                                              "7 of node/knob/track Group1/myInt/ (1 dimension(s))") ) << output;
    myInt2 = getKnob(project, "Group1", "myInt2");
    ASSERT_TRUE( bool(myInt2) );
    EXPECT_FALSE( bool( myInt2->getMaster(0).second ) );

    // A dimension that a knob no longer has (e.g. a plug-in reduced the number of dimensions of a
    // parameter): the link isn't restored, and it is an error only if throwOnFailure is set.
    {
        EXPECT_TRUE( loadAndCaptureOutput(project, dir, QString::fromUtf8("text.ntp"), &output) ) << output;
        NodesList allNodes;
        project->getNodes_recursive(allNodes, false);
        const std::map<std::string, std::string> noRenames;
        myInt2 = getKnob(project, "Group1", "myInt2");
        ASSERT_TRUE( bool(myInt2) );
        myInt2->unSlave(0, false);
        // without throwing (paste, presets), the error is in the error log
        appPTR->clearErrorLog_mt_safe();
        myInt2->storeLink(1 /*slave dimension*/, "Group1", "Group1", "", "myInt", 0);
        EXPECT_NO_THROW( myInt2->restoreLinks(allNodes, noRenames, false) );
        EXPECT_FALSE( bool( myInt2->getMaster(0).second ) );
        std::list<LogEntry> log;
        appPTR->getErrorLog_mt_safe(&log);
        EXPECT_EQ( 1, std::count_if( log.begin(), log.end(), [](const LogEntry& e) {
            return e.context == QString::fromUtf8("myInt2") && e.message.contains( QString::fromUtf8("Could not restore the link of dimension 1") );
        } ) );
        // a master that doesn't exist is in the error log too (only the dimension errors were)
        appPTR->clearErrorLog_mt_safe();
        myInt2->storeLink(0, "Group1", "Group1", "", "noSuchKnob", 0);
        EXPECT_NO_THROW( myInt2->restoreLinks(allNodes, noRenames, false) );
        log.clear();
        appPTR->getErrorLog_mt_safe(&log);
        EXPECT_EQ( 1, std::count_if( log.begin(), log.end(), [](const LogEntry& e) {
            return e.context == QString::fromUtf8("myInt2") && e.message.contains( QString::fromUtf8("Could not restore the link of Group1/myInt2 to node/knob/track Group1/noSuchKnob/") );
        } ) );
        // with throwOnFailure, the valid links after a bad one are still restored, then it throws
        myInt2->storeLink(0, "Group1", "Group1", "", "myInt", 1 /*master dimension*/);
        myInt2->storeLink(0, "Group1", "Group1", "", "myInt", 0);
        EXPECT_THROW( myInt2->restoreLinks(allNodes, noRenames, true), std::runtime_error );
        EXPECT_EQ( getKnob(project, "Group1", "myInt"), myInt2->getMaster(0).second );
    }

    project->resetProject();
}

// A damaged size (of a string or a collection) is an error, not a huge allocation.
TEST(PortableBinaryArchive, DamagedSizes)
{
    for (int i = 0; i < 2; ++i) {
        std::ostringstream ss;
        {
            PortableBinaryOArchive oa(ss, boost::archive::no_header);
            std::size_t huge = std::size_t(1) << 40; // 1 TB
            oa << huge;
            std::string rest("abc");
            oa << rest;
        }
        std::istringstream is( ss.str() );
        PortableBinaryIArchive ia(is, boost::archive::no_header);
        try {
            if (i == 0) {
                std::string s;
                ia >> s;
            } else {
                std::vector<double> v;
                ia >> v;
            }
            ADD_FAILURE() << "a 1 TB size was accepted";
        } catch (const PortableBinaryArchiveException& e) {
            EXPECT_EQ( std::string("size larger than the rest of the file"), std::string( e.what() ) );
        } catch (const std::exception& e) {
            ADD_FAILURE() << "unexpected error: " << e.what();
        }
    }
}

// A project saved by Natron 2.5.0 (Tests/data/ProjectFileFormat-2.5.ntp, made by ProjectFileFormat-2.5.py):
// it loads, and text -> binary -> text gives the same text as text -> text. The 2.5 class versions
// go through the binary archive.
TEST(ProjectFileFormat, Natron25Project)
{
    if ( dataDir().isEmpty() ) {
        NatronTest::skip("Tests/data not found");

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ASSERT_TRUE( copyData(QString::fromUtf8("ProjectFileFormat-2.5.ntp"), dir) );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();

    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("ProjectFileFormat-2.5.ntp") ) );
    EXPECT_EQ( eProjectFileFormatText, project->getFileFormat() );
    EXPECT_TRUE( bool( project->getNodeByName("Group1") ) );
    EXPECT_TRUE( bool( project->getNodeByName("Dot1") ) );
    EXPECT_TRUE( bool( project->getNodeByName("BackDrop1") ) );
    ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8("text.ntp"), eProjectFileFormatText) );
    ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8("binary.ntp"), eProjectFileFormatBinary) );
    const QByteArray text = readFile( dir + QString::fromUtf8("text.ntp") );
    ASSERT_TRUE( text.contains("myString") );

    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("binary.ntp") ) );
    ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8("roundtrip.ntp"), eProjectFileFormatText) );
    EXPECT_TRUE( text == readFile( dir + QString::fromUtf8("roundtrip.ntp") ) ) << "text -> binary -> text changed the 2.5 project";

    // NATRON_TEST_WRITE_DATA=1 regenerates Tests/data/ProjectFileFormat-2.6.binary.ntp from the 2.5 project (a
    // regenerated twin saves natron25AlphaToColor on: then drop the binary-side checks of CommittedBinaryProject)
    if ( std::getenv("NATRON_TEST_WRITE_DATA") ) {
        const QString path = dataDir() + QString::fromUtf8("ProjectFileFormat-2.6.binary.ntp");
        QFile::remove(path);
        EXPECT_TRUE( QFile::copy(dir + QString::fromUtf8("binary.ntp"), path) );
        std::cout << "wrote " << path.toStdString() << std::endl;
    }
    project->resetProject();
}

// The projects of Natron 2.5 (KnobSerialization 14) save the strings of the keyframes of a String param by integer time
// ("StringsAnimation"; Tests/data/StringAnimation-2.5.ntp is ProjectFileFormat-2.5.ntp with its param myString animated
// by hand in the layout that Natron 2.5 writes, its curve values the stale indices of older versions): they load with
// their strings, the keyframe at 12.5 included, whose string was saved at 12, and the keyframe at 3, inserted between
// the others (#1290: its curve value is wrong in the 2.5 file). Saved again, then loaded, they keep them, at the exact
// times ("KeyframeStrings", KnobSerialization 15).
TEST(ProjectFileFormat, OlderStringAnimation)
{
    if ( dataDir().isEmpty() ) {
        NatronTest::skip("Tests/data not found");

        return;
    }
    const std::pair<double, const char*> values[] = {
        { 0., "a" }, { 1., "a" }, { 2., "a" }, { 3., "d" }, { 4.5, "d" }, { 5., "b" }, { 12., "b" }, { 12.5, "c <&>" },
        { 20., "c <&>" }
    };
    struct Case
    {
        const char* file;
        const char* node;
    };
    const Case cases[] = { { "StringAnimation-2.5.ntp", "Group1" } };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.file);
        QTemporaryDir tmpDir;
        ASSERT_TRUE( tmpDir.isValid() );
        const QString dir = tmpDir.path() + QLatin1Char('/');
        const QString file = QString::fromUtf8(c.file);
        ASSERT_TRUE( copyData(file, dir) );
        ASSERT_TRUE( readFile(dir + file).contains("<StringsAnimation") );
        ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
        for (int pass = 0; pass < 2; ++pass) {
            SCOPED_TRACE(pass ? "saved again" : "as saved");
            ASSERT_TRUE( project->loadProject( dir, pass ? QString::fromUtf8("again.ntp") : file ) );
            NodePtr node = project->getNodeByName(c.node);
            ASSERT_TRUE( bool(node) );
            KnobStringPtr knob = std::dynamic_pointer_cast<KnobString>( node->getKnobByName("myString") );
            ASSERT_TRUE( bool(knob) );
            EXPECT_EQ( 4, knob->getKeyFramesCount(ViewIdx(0), 0) );
            for (const auto& v : values) {
                EXPECT_EQ( std::string(v.second), knob->getValueAtTime(v.first, 0) ) << "frame " << v.first;
            }
            if (!pass) {
                ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8("again.ntp"), eProjectFileFormatText) );
                const QByteArray again = readFile( dir + QString::fromUtf8("again.ntp") );
                EXPECT_FALSE( again.contains("StringsAnimation") );
                EXPECT_TRUE( again.contains("<KeyframeStrings>") );
                // the knobs and the nodes of Natron 2.6 each have one serialization version for all their changes
                // since Natron 2.5, which saved 14 and 15 (#3080): the version of the first knob and of the first
                // node, whose class versions are saved with them
                const QRegularExpressionMatch nodeVersion =
                    QRegularExpression( QString::fromUtf8("version=\"([0-9]+)\">\\s*<Plugin_label>") )
                    .match( QString::fromUtf8(again) );
                ASSERT_TRUE( nodeVersion.hasMatch() );
                EXPECT_EQ( QString::fromUtf8("16"), nodeVersion.captured(1) );
                const QRegularExpressionMatch knobVersion =
                    QRegularExpression( QString::fromUtf8("version=\"([0-9]+)\">\\s*<Name>[^<]*</Name>\\s*<Type>") )
                    .match( QString::fromUtf8(again) );
                ASSERT_TRUE( knobVersion.hasMatch() );
                EXPECT_EQ( QString::fromUtf8("15"), knobVersion.captured(1) );
            }
        }
        project->resetProject();
    }
}

// The enabled state of the GPU Rendering project parameter comes from the GPU rendering preferences of this
// computer (enabled if any GPU API is): it is not saved, and the state that an older Natron saved (the 2.5
// project has it disabled) is not restored (#2005).
TEST(ProjectFileFormat, GPURenderingStateIsNotSaved)
{
    if ( dataDir().isEmpty() ) {
        NatronTest::skip("Tests/data not found");

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ASSERT_TRUE( copyData(QString::fromUtf8("ProjectFileFormat-2.5.ntp"), dir) );
    ASSERT_TRUE( readFile( dir + QString::fromUtf8("ProjectFileFormat-2.5.ntp") ).contains("<Name>gpuRendering</Name>") );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const bool gpuRenderingEnabled = appPTR->getCurrentSettings()->isAnyGPURenderingEnabled();

    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("ProjectFileFormat-2.5.ntp") ) );
    KnobIPtr gpuRendering = project->getKnobByName("gpuRendering");
    ASSERT_TRUE(gpuRendering);
    EXPECT_EQ( gpuRenderingEnabled, gpuRendering->isEnabled(0) );
    EXPECT_FALSE( gpuRendering->hasModificationsForSerialization() );
    ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8("text.ntp"), eProjectFileFormatText) );
    EXPECT_FALSE( readFile( dir + QString::fromUtf8("text.ntp") ).contains("<Name>gpuRendering</Name>") );

    // and in a new project
    project->resetProject();
    EXPECT_EQ( gpuRenderingEnabled, gpuRendering->isEnabled(0) );
    EXPECT_FALSE( gpuRendering->hasModificationsForSerialization() );
}

// A committed binary project (Tests/data/ProjectFileFormat-2.6.binary.ntp, written on macOS arm64 from the
// 2.5 project) loads on every platform of the CI, and in later versions, and is the same project as its text twin.
TEST(ProjectFileFormat, CommittedBinaryProject)
{
    if ( dataDir().isEmpty() ) {
        NatronTest::skip("Tests/data not found");

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ASSERT_TRUE( copyData(QString::fromUtf8("ProjectFileFormat-2.5.ntp"), dir) );
    ASSERT_TRUE( copyData(QString::fromUtf8("ProjectFileFormat-2.6.binary.ntp"), dir) );
    ASSERT_EQ( eProjectFileFormatBinary, Project::detectFileFormat( dir + QString::fromUtf8("ProjectFileFormat-2.6.binary.ntp") ) );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();

    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("ProjectFileFormat-2.5.ntp") ) );
    ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8("from-text.ntp"), eProjectFileFormatText) );
    ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8("ProjectFileFormat-2.6.binary.ntp") ) );
    EXPECT_EQ( eProjectFileFormatBinary, project->getFileFormat() );
    EXPECT_TRUE( bool( project->getNodeByName("Group1") ) );
    // The binary twin has a 2.6 header and was written before the "Natron 2.5 Alpha to Color" project setting
    // existed: it loads with the setting off, where the 2.5 project turns it on and saves it (#2499). The twin is not
    // regenerated, as it stays a file of an older 2.6 (older class versions, which the PyPlug test below loads too),
    // and the setting is not set after the load, as that gives every node a new hash (KnobsAge): the comparison leaves
    // the setting out.
    EXPECT_EQ( eAlphaToColorBlack, project->getAlphaToColor() );
    ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8("from-binary.ntp"), eProjectFileFormatText) );
    const QRegularExpression alphaToColorKnob( QString::fromUtf8("\\r?\\n\\t<item>\\r?\\n\\t\\t<Name>natron25AlphaToColor</Name>.*?\\r?\\n\\t</item>"),
                                               QRegularExpression::DotMatchesEverythingOption );
    const QString fromText = QString::fromUtf8( readFile( dir + QString::fromUtf8("from-text.ntp") ) );
    const QString fromBinary = QString::fromUtf8( readFile( dir + QString::fromUtf8("from-binary.ntp") ) );
    const QRegularExpressionMatch alphaToColorSaved = alphaToColorKnob.match(fromText);
    ASSERT_TRUE( alphaToColorSaved.hasMatch() ) << "the 2.5 project doesn't save natron25AlphaToColor";
    EXPECT_TRUE( alphaToColorSaved.captured().contains( QString::fromUtf8("<Value>1</Value>") ) );
    EXPECT_FALSE( fromBinary.contains( QString::fromUtf8("natron25AlphaToColor") ) );
    // The [OCIO] entry of the project paths is the folder of the OCIO config of the session (Project::
    // onOCIOConfigPathChanged()), or, without a config (OCIO unset or not found), the one that each file has: the two
    // files were saved on different computers (#2388)
    auto comparable = [&alphaToColorKnob](QString contents) {
        contents.replace( QRegularExpression( QString::fromUtf8("(&lt;Name&gt;OCIO&lt;/Name&gt;&lt;Value&gt;).*?(&lt;/Value&gt;)") ),
                          QString::fromUtf8("\\1\\2") );
        contents.replace( alphaToColorKnob, QString() );
        contents.replace( QRegularExpression( QString::fromUtf8("<ProjectKnobsCount>[0-9]+</ProjectKnobsCount>") ), QString() );
        // the nodes saved with a knobs age of 0 get a new age at each load, unique to the session (#3111)
        contents.replace( QRegularExpression( QString::fromUtf8("<KnobsAge>[0-9]+</KnobsAge>") ), QString() );

        return contents;
    };
    EXPECT_TRUE( comparable(fromText) == comparable(fromBinary) ) << "the committed binary project differs from its text twin";
    project->resetProject();
}

// A PyPlug converted to a Group keeps the ID, version, label, grouping, description and icon of its PyPlug in the
// project (NodeSerialization version 16), so that Export as PyPlug proposes them after the project is reopened: it
// proposed version 1 and nothing else (#1754).
// The projects saved before (version 15, Natron 2.5 and the committed binary project) still load, with no PyPlug.
// A Python project keeps them too (#2277).
TEST(ProjectFileFormat, ConvertedPyPlugKeepsItsIDAndVersion)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    NatronTest::ProjectResetScope resetProject;
    project->resetProject();

    const std::string pyPlugID("fr.natron.test.ConvertedPyPlug");
    NodePtr group = NatronTest::createNode(PLUGINID_NATRON_GROUP);
    ASSERT_TRUE( bool(group) );
    const std::string name = group->getScriptName();
    // an instance of version 3 of a PyPlug (as AppInstance::setGroupLabelIDAndVersion()), then Convert to Group
    const std::list<std::string> grouping = { "Other", "Natron Tests" };
    group->setPluginIDAndVersionForGui(grouping, "Converted PyPlug", pyPlugID, "What it does", "/path/to/icon.png", 3);
    group->setPyPlugEdited(true);
    ASSERT_FALSE( group->isPyPlug() );
    group.reset();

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
        const ProjectFileFormatEnum format = f.format;
        SCOPED_TRACE(f.file);
        const QString file = QString::fromUtf8(f.file);
        ASSERT_TRUE( saveCopy(project, dir, file, format) );
        ASSERT_TRUE( project->loadProject(dir, file) );
        NodePtr loaded = project->getNodeByName(name);
        ASSERT_TRUE( bool(loaded) );
        EXPECT_FALSE( loaded->isPyPlug() ) << "the converted Group is loaded as a Group";
        EXPECT_EQ( pyPlugID, loaded->getPyPlugID() );
        EXPECT_EQ( 3, loaded->getPyPlugMajorVersion() );
        // and the other fields that Export as PyPlug pre-fills
        EXPECT_EQ( std::string("Converted PyPlug"), loaded->getPyPlugLabel() );
        EXPECT_EQ( std::string("What it does"), loaded->getPyPlugDescription() );
        EXPECT_EQ( std::string("/path/to/icon.png"), loaded->getPyPlugIconFilePath() );
        std::list<std::string> loadedGrouping;
        loaded->getPyPlugGrouping(&loadedGrouping);
        EXPECT_TRUE( grouping == loadedGrouping );
    }
    EXPECT_TRUE( readFile( dir + QString::fromUtf8("text.ntp") ).contains("<ConvertedPyPlugID>fr.natron.test.ConvertedPyPlug</ConvertedPyPlugID>") );

    // Effect.setConvertedPyPlugInfo() refuses a node that is not a Group, and a PyPlug that was not converted
    {
        NodePtr dot = NatronTest::createNode(PLUGINID_NATRON_DOT);
        NodePtr pyPlugInstance = NatronTest::createNode(PLUGINID_NATRON_GROUP);
        ASSERT_TRUE(dot && pyPlugInstance);
        pyPlugInstance->setPyPlugEdited(false); // as AppInstance::createNodeFromPythonModule() leaves it
        ASSERT_TRUE( pyPlugInstance->isPyPlug() );
        const std::string a = appPTR->getTopLevelInstance()->getAppIDString();
        for (const NodePtr& node : { dot, pyPlugInstance }) {
            SCOPED_TRACE( node->getScriptName() );
            std::string err, output;
            EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(
                             "try:\n"
                             "    " + a + "." + node->getScriptName() + ".setConvertedPyPlugInfo('fr.natron.test.Other', 2)\n"
                             "    raise RuntimeError('not refused')\n"
                             "except ValueError:\n"
                             "    pass\n", &err, &output) ) << err;
            EXPECT_TRUE( node->getPyPlugID().empty() );
        }
        dot->destroyNode(true, false);
        pyPlugInstance->destroyNode(true, false);
    }

    // a Group that was never a PyPlug has no PyPlug ID
    ASSERT_TRUE( bool( NatronTest::createNode(PLUGINID_NATRON_GROUP) ) );
    ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8("plain.ntp"), eProjectFileFormatText) );
    ASSERT_TRUE( readFile( dir + QString::fromUtf8("plain.ntp") ).contains("<ConvertedPyPlugID></ConvertedPyPlugID>") );

    // the projects saved before
    if ( dataDir().isEmpty() ) {
        NatronTest::skip("Tests/data not found");

        return;
    }
    ASSERT_TRUE( copyData(QString::fromUtf8("ProjectFileFormat-2.5.ntp"), dir) );
    ASSERT_TRUE( copyData(QString::fromUtf8("ProjectFileFormat-2.6.binary.ntp"), dir) );
    for (const char* old : { "ProjectFileFormat-2.5.ntp", "ProjectFileFormat-2.6.binary.ntp" }) {
        SCOPED_TRACE(old);
        ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(old) ) );
        NodePtr oldGroup = project->getNodeByName("Group1");
        ASSERT_TRUE( bool(oldGroup) );
        EXPECT_TRUE( oldGroup->getPyPlugID().empty() );
        EXPECT_EQ( 0, oldGroup->getPyPlugMajorVersion() );
    }
}

// The Python API: app.saveProject(), saveProjectAs() and saveProjectCopy() take an optional format,
// and app.getProjectFormat()/setProjectFormat() give the format of the project.
TEST(ProjectFileFormat, PythonAPI)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const std::string dir = ( tmpDir.path() + QLatin1Char('/') ).toStdString();
    AppInstancePtr app = appPTR->getTopLevelInstance();
    app->getProject()->resetProject();
    const std::string a = app->getAppIDString();
    std::string script =
        "import NatronEngine\n"
        "F = NatronEngine.Natron.ProjectFileFormatEnum\n"
        "def fmt(p):\n"
        "    d = open(p, 'rb').read(64)\n"
        "    return 'binary' if d.startswith(b'\\x01\\x16serialization::archive') else ('text' if d.startswith(b'<?xml') else 'unknown')\n"
        "a = " + a + "\n"
        "a.createNode('fr.inria.built-in.Dot')\n"
        "assert a.getProjectFormat() == F.eProjectFileFormatNone\n"
        // the preference (binary) for a new project
        "assert a.saveProjectAs('" + dir + "default.ntp')\n"
        "assert fmt('" + dir + "default.ntp') == 'binary', fmt('" + dir + "default.ntp')\n"
        "assert a.getProjectFormat() == F.eProjectFileFormatBinary\n"
        // an explicit format becomes the format of the project
        "assert a.saveProjectAs('" + dir + "text.ntp', F.eProjectFileFormatText)\n"
        "assert fmt('" + dir + "text.ntp') == 'text'\n"
        "assert a.getProjectFormat() == F.eProjectFileFormatText\n"
        "assert a.saveProject('')\n"
        "assert fmt('" + dir + "text.ntp') == 'text'\n"
        // a copy in another format doesn't change the format of the project
        "assert a.saveProjectCopy('" + dir + "copy.ntp', F.eProjectFileFormatBinary)\n"
        "assert fmt('" + dir + "copy.ntp') == 'binary'\n"
        "assert a.getProjectFormat() == F.eProjectFileFormatText\n"
        "a.setProjectFormat(F.eProjectFileFormatBinary)\n"
        "assert a.saveProject('')\n"
        "assert fmt('" + dir + "text.ntp') == 'binary'\n";
    std::string error, output;
    EXPECT_TRUE( ::Natron::Python::interpretPythonScript(script, &error, &output) ) << error << output;
    app->getProject()->resetProject();
}

// app.saveProjectCopy() and its old name, app.saveTempProject() (Natron 2.5 Python API), write a copy of the
// project and leave the project's file name and path unchanged (#1747).
TEST(ProjectFileFormat, PythonSaveProjectCopy)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const std::string dir = ( tmpDir.path() + QLatin1Char('/') ).toStdString();
    AppInstancePtr app = appPTR->getTopLevelInstance();
    app->getProject()->resetProject();
    const std::string a = app->getAppIDString();
    std::string script =
        "import os\n"
        "a = " + a + "\n"
        "a.createNode('fr.inria.built-in.Dot')\n"
        "assert a.saveProjectAs('" + dir + "main.ntp')\n"
        "def names():\n"
        "    return (a.getProjectParam('projectName').getValue(), a.getProjectParam('projectPath').getValue())\n"
        "before = names()\n"
        "assert before[0] == 'main.ntp', before\n"
        // in another folder, so that a changed project path is noticed
        "os.mkdir('" + dir + "sub')\n"
        "for save, f in ((a.saveProjectCopy, 'sub/copy.ntp'), (a.saveTempProject, 'sub/temp.ntp')):\n"
        "    assert save('" + dir + "' + f), f\n"
        "    assert os.path.getsize('" + dir + "' + f) > 0, f\n"
        "    assert names() == before, (f, names(), before)\n";
    std::string error, output;
    EXPECT_TRUE( ::Natron::Python::interpretPythonScript(script, &error, &output) ) << error << output;
    app->getProject()->resetProject();
}

namespace {
// Waits until n threads reach it (std::barrier is C++20).
class Barrier
{
    std::mutex _mutex;
    std::condition_variable _cond;
    const int _n;
    int _count;
    int _generation;

public:
    explicit Barrier(int n)
        : _n(n)
        , _count(0)
        , _generation(0)
    {
    }

    void wait()
    {
        std::unique_lock<std::mutex> l(_mutex);
        const int generation = _generation;
        if (++_count == _n) {
            _count = 0;
            ++_generation;
            _cond.notify_all();
        } else {
            _cond.wait(l, [&]() { return generation != _generation; });
        }
    }
};

// The files of dir that are neither one of the names nor one of their backups (<name>.~N~):
// the temporary files left by the saves.
QStringList
strayFiles(const QString& dir,
           const QStringList& names)
{
    QStringList ret;
    const QRegularExpression backup( QString::fromUtf8("\\.~\\d+~\\z") );

    Q_FOREACH(const QString &entry, QDir(dir).entryList(QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot)) {
        QString name = entry;
        name.remove(backup);
        if ( !names.contains(name) ) {
            ret.append(entry);
        }
    }

    return ret;
}

// Sets the frame range of the project of the top-level instance, so that its file changes.
void
setFrameRange(int first,
              int last)
{
    std::string error, output;
    EXPECT_TRUE( ::Natron::Python::interpretPythonScript(appPTR->getTopLevelInstance()->getAppIDString()
                                                          + ".getProjectParam('frameRange').set(" + std::to_string(first) + ", " + std::to_string(last) + ")\n",
                                                          &error, &output) ) << error << output;
}

// Sets the "Save versions" preference (the number of backups) while it exists.
class SaveVersions
{
    KnobIntPtr _knob;
    int _old;

public:
    explicit SaveVersions(int n)
        : _knob( std::dynamic_pointer_cast<KnobInt>( appPTR->getCurrentSettings()->getKnobByName("saveVersions") ) )
        , _old(0)
    {
        EXPECT_TRUE( bool(_knob) );
        if (_knob) {
            _old = _knob->getValue();
            _knob->setValue(n);
        }
        EXPECT_EQ( n, appPTR->getCurrentSettings()->saveVersions() );
    }

    ~SaveVersions()
    {
        if (_knob) {
            _knob->setValue(_old);
        }
    }
};

// Sets the save commit hook (see Project::setSaveCommitHookForTesting()) while it exists.
class SaveCommitHook
{
public:
    explicit SaveCommitHook(const std::function<bool()>& hook)
    {
        Project::setSaveCommitHookForTesting(hook);
    }

    ~SaveCommitHook()
    {
        Project::setSaveCommitHookForTesting( std::function<bool()>() );
    }
};

// True if the current user can write to path, although it is read-only (root).
bool
canWriteReadOnly(const QString& path)
{
    if ( QFileInfo(path).isDir() ) {
        QFile probe( path + QString::fromUtf8("/probe") );
        if ( probe.open(QIODevice::WriteOnly) ) {
            probe.close();
            probe.remove();

            return true;
        }

        return false;
    }
    QFile probe(path);

    return probe.open(QIODevice::Append);
}
} // anonymous namespace

// Two projects saved at the same time (two windows, or two processes, e.g. on a render farm) used the same
// temporary file, $TMPDIR/<milliseconds since epoch>, then renamed it to the project file: a save failed, or
// wrote a corrupt file (#1590). The saves start at the same time, one in text while the other is in binary.
TEST(ProjectSave, ConcurrentSaves)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    AppInstancePtr app = appPTR->getTopLevelInstance();
    app->getProject()->resetProject();
    createTestProject(app);
    // a second project: an internal instance, as the one of a Precomp node
    AppInstancePtr app2 = appPTR->newBackgroundInstance(CLArgs(), true);
    ASSERT_TRUE( bool(app2) );

    struct Target
    {
        ProjectPtr project;
        QString name;
        QByteArray reference[2];
        int failures;
        int mismatches;
    };
    const ProjectFileFormatEnum formats[2] = { eProjectFileFormatText, eProjectFileFormatBinary };
    Target targets[2];
    targets[0].project = app->getProject();
    targets[0].name = QString::fromUtf8("a.ntp");
    targets[1].project = app2->getProject();
    targets[1].name = QString::fromUtf8("b.ntp");
    for (Target& t : targets) {
        t.failures = t.mismatches = 0;
        // the contents of the files, saved one at a time
        for (int f = 0; f < 2; ++f) {
            const QString name = QString::fromUtf8("reference-%1-").arg(f) + t.name;
            ASSERT_TRUE( saveCopy(t.project, dir, name, formats[f]) );
            t.reference[f] = readFile(dir + name);
            ASSERT_FALSE( t.reference[f].isEmpty() );
        }
    }
    ASSERT_TRUE( targets[0].reference[0] != targets[1].reference[0] );

    const int n = 100;
    Barrier barrier(2);
    auto run = [&](int index) {
        Target& t = targets[index];
        for (int i = 0; i < n; ++i) {
            const int f = (i + index) % 2;
            barrier.wait();
            if ( !saveCopy(t.project, dir, t.name, formats[f]) ) {
                ++t.failures;
            } else if ( readFile(dir + t.name) != t.reference[f] ) {
                ++t.mismatches;
            }
        }
    };
    std::thread thread0(run, 0);
    std::thread thread1(run, 1);
    thread0.join();
    thread1.join();

    for (const Target& t : targets) {
        EXPECT_EQ( 0, t.failures ) << "saves of " << t.name.toStdString() << " failed, out of " << n;
        EXPECT_EQ( 0, t.mismatches ) << "saves of " << t.name.toStdString() << " wrote a wrong file, out of " << n;
    }
    QStringList names;
    for (const Target& t : targets) {
        names << t.name << QString::fromUtf8("reference-0-") + t.name << QString::fromUtf8("reference-1-") + t.name;
    }
    EXPECT_EQ( QStringList(), strayFiles(dir, names) );

    app2->quitNow();
    app->getProject()->resetProject();
}

// A save that fails leaves the previous project file as it was, and no temporary file, with an error
// that names the file.
TEST(ProjectSave, FailedSaveKeepsThePreviousFile)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("p.ntp");
    const QString path = dir + name;
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    project->resetProject();
    createTestProject(app);
    SaveVersions saveVersions(1);
    ASSERT_TRUE( saveCopy(project, dir, name, eProjectFileFormatBinary) );
    const QByteArray previous = readFile(path);
    ASSERT_FALSE( previous.isEmpty() );
    // change the project, so that a save changes the file
    setFrameRange(7, 89);

    auto failedSave = [&](const char* what) {
        QString errorMessage;
        EXPECT_FALSE( project->saveProject_imp(dir, name, false /*autoSave*/, false /*updateProjectProperties*/, 0, &errorMessage, eProjectFileFormatBinary) ) << what;
        EXPECT_TRUE( errorMessage.contains(path) ) << what << ": " << errorMessage.toStdString();
        EXPECT_TRUE( errorMessage.contains( QString::fromUtf8("Save As") ) ) << what << ": " << errorMessage.toStdString();
        EXPECT_TRUE( readFile(path) == previous ) << what << ": the project file changed";
        EXPECT_EQ( QStringList(), strayFiles( dir, QStringList(name) ) ) << what;
        EXPECT_FALSE( QFile::exists( path + QString::fromUtf8(".~1~") ) ) << what;
    };

    // a read-only file is not replaced
    const QFileDevice::Permissions permissions = QFile::permissions(path);
    ASSERT_TRUE( QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::ReadUser | QFileDevice::ReadGroup | QFileDevice::ReadOther) );
    if ( canWriteReadOnly(path) ) {
        NatronTest::skipPart("the read-only file is writable (root?)");
    } else {
        failedSave("read-only file");
    }
    ASSERT_TRUE( QFile::setPermissions(path, permissions) );

#ifndef Q_OS_WIN
    // a read-only directory: the temporary file can't be created (Windows has no read-only directories)
    const QFileDevice::Permissions dirPermissions = QFile::permissions(tmpDir.path());
    ASSERT_TRUE( QFile::setPermissions(tmpDir.path(), QFileDevice::ReadOwner | QFileDevice::ExeOwner | QFileDevice::ReadUser | QFileDevice::ExeUser) );
    if ( canWriteReadOnly( tmpDir.path() ) ) {
        NatronTest::skipPart("the read-only directory is writable (root?)");
    } else {
        failedSave("read-only directory");
    }
    ASSERT_TRUE( QFile::setPermissions(tmpDir.path(), dirPermissions) );
#endif

    // and then it saves
    ASSERT_TRUE( saveCopy(project, dir, name, eProjectFileFormatBinary) );
    EXPECT_FALSE( readFile(path) == previous );
    EXPECT_TRUE( readFile( path + QString::fromUtf8(".~1~") ) == previous );
    project->resetProject();
}

// The new file is written, the backups are rotated, then the new file can't replace the project file (on Windows,
// another process has it open; or closing the file fails): the save tries again, then puts the project file and
// its backups back.
TEST(ProjectSave, FailedCommitKeepsThePreviousFile)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("p.ntp");
    const QString path = dir + name;
    const QString backup1 = path + QString::fromUtf8(".~1~");
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    project->resetProject();
    createTestProject(app);
    SaveVersions saveVersions(1);
    setFrameRange(1, 10);
    ASSERT_TRUE( saveCopy(project, dir, name, eProjectFileFormatBinary) );
    setFrameRange(1, 20);
    ASSERT_TRUE( saveCopy(project, dir, name, eProjectFileFormatBinary) );
    const QByteArray b = readFile(path);
    ASSERT_FALSE( b == readFile(backup1) );

    // Fails the next count commits.
    std::shared_ptr<int> failures = std::make_shared<int>(0);
    SaveCommitHook hook([failures]() {
        return (*failures)-- <= 0;
    });
    auto failCommits = [failures](int count) {
        *failures = count;
    };

    // one failure: the save tries again
    setFrameRange(1, 30);
    failCommits(1);
    EXPECT_TRUE( saveCopy(project, dir, name, eProjectFileFormatBinary) );
    const QByteArray c = readFile(path);
    EXPECT_FALSE( c == b );
    EXPECT_TRUE( readFile(backup1) == b );
    EXPECT_EQ( QStringList(), strayFiles( dir, QStringList(name) ) );
    EXPECT_FALSE( QFile::exists( path + QString::fromUtf8(".~2~") ) );

    // every attempt fails
    setFrameRange(1, 40);
    failCommits(3);
    QString errorMessage;
    EXPECT_FALSE( project->saveProject_imp(dir, name, false /*autoSave*/, false /*updateProjectProperties*/, 0, &errorMessage, eProjectFileFormatBinary) );
    failCommits(0);
    EXPECT_TRUE( errorMessage.contains(path) ) << errorMessage.toStdString();
    EXPECT_TRUE( readFile(path) == c ) << "the project file was not put back";
    EXPECT_TRUE( readFile(backup1) == b ) << "the backup was not put back";
    EXPECT_FALSE( QFile::exists( path + QString::fromUtf8(".~2~") ) );
    EXPECT_EQ( QStringList(), strayFiles( dir, QStringList(name) ) );
    project->resetProject();
}

#ifndef Q_OS_WIN
// The new file can't replace the project file, and the project file can't be put back either (e.g. a network
// share went away): the error says where the previous version is.
TEST(ProjectSave, FailedRollbackSaysWhereThePreviousVersionIs)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("p.ntp");
    const QString path = dir + name;
    const QString backup1 = path + QString::fromUtf8(".~1~");
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    project->resetProject();
    createTestProject(app);
    SaveVersions saveVersions(1);
    ASSERT_TRUE( saveCopy(project, dir, name, eProjectFileFormatBinary) );
    const QByteArray previous = readFile(path);
    setFrameRange(5, 55);

    const QFileDevice::Permissions readOnly = QFileDevice::ReadOwner | QFileDevice::ExeOwner | QFileDevice::ReadUser | QFileDevice::ExeUser;
    {
        // root can write to a read-only folder: check it in another folder, before the save
        QTemporaryDir scratch;
        ASSERT_TRUE( scratch.isValid() );
        const QFileDevice::Permissions scratchPermissions = QFile::permissions( scratch.path() );
        ASSERT_TRUE( QFile::setPermissions(scratch.path(), readOnly) );
        const bool rootCanWrite = canWriteReadOnly( scratch.path() );
        ASSERT_TRUE( QFile::setPermissions(scratch.path(), scratchPermissions) );
        if (rootCanWrite) {
            NatronTest::skip("a read-only directory is writable (root?)");
            project->resetProject();

            return;
        }
    }

    // the folder becomes read-only after the rotation: the commit and the rollback fail
    const QFileDevice::Permissions dirPermissions = QFile::permissions( tmpDir.path() );
    const QString dirPath = tmpDir.path();
    int calls = 0;
    QString errorMessage;
    bool saved;
    {
        SaveCommitHook hook([&]() {
            ++calls;
            QFile::setPermissions(dirPath, readOnly);

            return false;
        });
        saved = project->saveProject_imp(dir, name, false /*autoSave*/, false /*updateProjectProperties*/, 0, &errorMessage, eProjectFileFormatBinary);
    }
    ASSERT_TRUE( QFile::setPermissions(dirPath, dirPermissions) );
    EXPECT_GE(calls, 1) << "the save failed before the rotation: " << errorMessage.toStdString();
    EXPECT_FALSE(saved);
    EXPECT_EQ(1, calls) << "a save whose rollback failed must not try again";
    EXPECT_TRUE( errorMessage.contains(path) ) << errorMessage.toStdString();
    EXPECT_TRUE( errorMessage.contains( QString::fromUtf8("The previous version of the project is in %1").arg(backup1) ) ) << errorMessage.toStdString();
    EXPECT_FALSE( QFile::exists(path) );
    EXPECT_TRUE( readFile(backup1) == previous );
    project->resetProject();
}
#endif

// The "Save versions" preference: the number of backups (.~1~ is the previous version), none with 0.
TEST(ProjectSave, Backups)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("p.ntp");
    const QString path = dir + name;
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    project->resetProject();
    createTestProject(app);
    {
        // more than 9: .~10~ is older than .~9~ (they were sorted alphabetically)
        SaveVersions saveVersions(11);
        std::vector<QByteArray> versions;
        for (int k = 0; k < 14; ++k) {
            setFrameRange(1, 100 + k);
            ASSERT_TRUE( saveCopy(project, dir, name, eProjectFileFormatBinary) );
            versions.push_back( readFile(path) );
        }
        EXPECT_TRUE( readFile(path) == versions[13] );
        for (int n = 1; n <= 11; ++n) {
            EXPECT_TRUE( readFile( path + QString::fromUtf8(".~%1~").arg(n) ) == versions[13 - n] ) << "backup " << n;
        }
        EXPECT_FALSE( QFile::exists( path + QString::fromUtf8(".~12~") ) );
    }
    {
        // 0: no backups, the old ones are removed
        SaveVersions saveVersions(0);
        setFrameRange(1, 200);
        ASSERT_TRUE( saveCopy(project, dir, name, eProjectFileFormatText) );
        EXPECT_EQ( eProjectFileFormatText, Project::detectFileFormat(path) );
        EXPECT_EQ( QStringList(name), QDir(dir).entryList(QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot) );
    }
    project->resetProject();
}

#ifndef Q_OS_WIN
// A project saved through a symbolic link (latest.ntp -> v012.ntp): the link is kept, its target is saved,
// with its backups next to it. (On Windows, QFile::link() makes a .lnk shortcut.)
TEST(ProjectSave, SymbolicLink)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString target = dir + QString::fromUtf8("v012.ntp");
    const QString link = dir + QString::fromUtf8("latest.ntp");
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    project->resetProject();
    createTestProject(app);
    SaveVersions saveVersions(1);
    ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8("v012.ntp"), eProjectFileFormatBinary) );
    const QByteArray previous = readFile(target);
    // a relative link, and a link to it
    ASSERT_TRUE( QFile::link( QString::fromUtf8("v012.ntp"), link ) );
    ASSERT_TRUE( QFile::link( link, dir + QString::fromUtf8("current.ntp") ) );

    for (const char* n : { "latest.ntp", "current.ntp" }) {
        setFrameRange( 1, (int)std::strlen(n) * 10 );
        const QByteArray before = readFile(target);
        ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8(n), eProjectFileFormatBinary) ) << n;
        EXPECT_TRUE( QFileInfo(link).isSymLink() ) << n;
        EXPECT_EQ( QFileInfo(target).canonicalFilePath(), QFileInfo(link).canonicalFilePath() ) << n;
        EXPECT_FALSE( readFile(target) == before ) << n;
        EXPECT_TRUE( readFile(link) == readFile(target) ) << n;
        EXPECT_TRUE( readFile( target + QString::fromUtf8(".~1~") ) == before ) << n;
        EXPECT_FALSE( QFile::exists( link + QString::fromUtf8(".~1~") ) ) << n;
        EXPECT_FALSE( QFile::exists( dir + QString::fromUtf8("current.ntp.~1~") ) ) << n;
    }
    EXPECT_TRUE( QFileInfo( dir + QString::fromUtf8("current.ntp") ).isSymLink() );
    project->resetProject();
}

// A loop of symbolic links: a clean error, nothing changes on disk.
TEST(ProjectSave, SymbolicLinkLoop)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    project->resetProject();
    createTestProject(app);
    SaveVersions saveVersions(1);
    ASSERT_TRUE( QFile::link( QString::fromUtf8("b.ntp"), dir + QString::fromUtf8("a.ntp") ) );
    ASSERT_TRUE( QFile::link( QString::fromUtf8("a.ntp"), dir + QString::fromUtf8("b.ntp") ) );
    const QStringList before = QDir(dir).entryList(QDir::AllEntries | QDir::System | QDir::Hidden | QDir::NoDotAndDotDot);
    QString errorMessage;
    EXPECT_FALSE( project->saveProject_imp(dir, QString::fromUtf8("a.ntp"), false /*autoSave*/, false /*updateProjectProperties*/, 0, &errorMessage, eProjectFileFormatBinary) );
    EXPECT_TRUE( errorMessage.contains( QString::fromUtf8("too many levels of symbolic links") ) ) << errorMessage.toStdString();
    EXPECT_TRUE( errorMessage.contains( dir + QString::fromUtf8("a.ntp") ) ) << errorMessage.toStdString();
    EXPECT_EQ( before, QDir(dir).entryList(QDir::AllEntries | QDir::System | QDir::Hidden | QDir::NoDotAndDotDot) );
    EXPECT_TRUE( QFileInfo( dir + QString::fromUtf8("a.ntp") ).isSymLink() );
    EXPECT_TRUE( QFileInfo( dir + QString::fromUtf8("b.ntp") ).isSymLink() );
    project->resetProject();
}

// A dangling symbolic link: its target is created. If the folder of the target doesn't exist: a clean error.
TEST(ProjectSave, DanglingSymbolicLink)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString link = dir + QString::fromUtf8("latest.ntp");
    const QString target = dir + QString::fromUtf8("v013.ntp");
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    project->resetProject();
    createTestProject(app);
    SaveVersions saveVersions(1);
    ASSERT_TRUE( QFile::link( QString::fromUtf8("v013.ntp"), link ) );
    ASSERT_FALSE( QFile::exists(target) );
    ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8("latest.ntp"), eProjectFileFormatBinary) );
    EXPECT_TRUE( QFileInfo(link).isSymLink() );
    EXPECT_EQ( eProjectFileFormatBinary, Project::detectFileFormat(target) );
    EXPECT_FALSE( QFile::exists( target + QString::fromUtf8(".~1~") ) );
    EXPECT_FALSE( QFile::exists( link + QString::fromUtf8(".~1~") ) );

    const QString link2 = dir + QString::fromUtf8("missing.ntp");
    ASSERT_TRUE( QFile::link( QString::fromUtf8("no-such-folder/v.ntp"), link2 ) );
    const QStringList before = QDir(dir).entryList(QDir::AllEntries | QDir::System | QDir::Hidden | QDir::NoDotAndDotDot);
    QString errorMessage;
    EXPECT_FALSE( project->saveProject_imp(dir, QString::fromUtf8("missing.ntp"), false /*autoSave*/, false /*updateProjectProperties*/, 0, &errorMessage, eProjectFileFormatBinary) );
    EXPECT_TRUE( errorMessage.contains(link2) ) << errorMessage.toStdString();
    EXPECT_EQ( before, QDir(dir).entryList(QDir::AllEntries | QDir::System | QDir::Hidden | QDir::NoDotAndDotDot) );
    EXPECT_TRUE( QFileInfo(link2).isSymLink() );
    project->resetProject();
}
#endif

#ifdef Q_OS_WIN
// Another process has the project file open without FILE_SHARE_DELETE (a render, an antivirus): it can't
// be replaced. The save fails with an error, and the file is as it was.
TEST(ProjectSave, FileOpenByAnotherProcess)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("p.ntp");
    const QString path = dir + name;
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    project->resetProject();
    createTestProject(app);
    SaveVersions saveVersions(1);
    ASSERT_TRUE( saveCopy(project, dir, name, eProjectFileFormatBinary) );
    const QByteArray previous = readFile(path);
    setFrameRange(3, 33);

    const std::wstring nativePath = QDir::toNativeSeparators(path).toStdWString();
    HANDLE h = CreateFileW(nativePath.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    ASSERT_NE(INVALID_HANDLE_VALUE, h);
    QString errorMessage;
    const bool saved = project->saveProject_imp(dir, name, false /*autoSave*/, false /*updateProjectProperties*/, 0, &errorMessage, eProjectFileFormatBinary);
    CloseHandle(h);
    EXPECT_FALSE(saved);
    EXPECT_TRUE( errorMessage.contains(path) ) << errorMessage.toStdString();
    EXPECT_TRUE( readFile(path) == previous );
    // the copy of the project file to .~1~ (it can't be renamed while open) was removed by the rollback
    EXPECT_FALSE( QFile::exists( path + QString::fromUtf8(".~1~") ) );
    EXPECT_EQ( QStringList(), strayFiles( dir, QStringList(name) ) );

    // then it saves
    ASSERT_TRUE( saveCopy(project, dir, name, eProjectFileFormatBinary) );
    EXPECT_FALSE( readFile(path) == previous );
    EXPECT_TRUE( readFile( path + QString::fromUtf8(".~1~") ) == previous );
    project->resetProject();
}
#endif

#ifndef Q_OS_WIN
// Saving keeps the permissions of the project file (it was replaced by a new file with the default permissions).
TEST(ProjectSave, KeepsPermissions)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("p.ntp");
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    project->resetProject();
    createTestProject(app);
    ASSERT_TRUE( saveCopy(project, dir, name, eProjectFileFormatText) );
    const QFileDevice::Permissions permissions = QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ReadUser | QFileDevice::WriteUser | QFileDevice::ReadGroup;
    ASSERT_TRUE( QFile::setPermissions(dir + name, permissions) );
    for (ProjectFileFormatEnum format : { eProjectFileFormatText, eProjectFileFormatBinary }) {
        ASSERT_TRUE( saveCopy(project, dir, name, format) );
        EXPECT_EQ( format, Project::detectFileFormat(dir + name) );
        EXPECT_EQ( permissions, QFile::permissions(dir + name) ) << "format " << (int)format;
    }
    project->resetProject();
}
#endif

// Sizes and times of a large project in both formats, and the same text -> binary -> text check
// with a real project, which may be saved by an old version and use OpenFX plug-ins. Runs only if
// NATRON_TEST_LARGE_PROJECT is the path of a text project, e.g.
// Natron-Tests/integration/Spaceship/Spaceship_Natron_23.ntp, whose plug-ins are installed
// (openfx-io and openfx-misc for Spaceship): CI sets it in the weekly and manual runs of ci.yml on
// Linux, Windows and macOS, not on pull requests, branch pushes or tags.
// Its reset puts the timeline back at the first frame: the project's frame (51 in Spaceship) made
// MissingPlugins.PlaceholderKeepsParametersLinksAndExpressions fail when it ran later in the same process (ctest
// TestsLargeProjectIsolation runs MissingPlugins after it, whatever the link order).
TEST(ProjectFileFormat, LargeProject)
{
    const char* largeProject = std::getenv("NATRON_TEST_LARGE_PROJECT");
    if (!largeProject) {
        NatronTest::skip("NATRON_TEST_LARGE_PROJECT is not set");

        return;
    }
    // resets the project, and the timeline, on every exit, a failed ASSERT included
    NatronTest::ProjectResetScope resetProject;
    QFileInfo info( QString::fromUtf8(largeProject) );
    ASSERT_TRUE( info.exists() );
    ASSERT_EQ( eProjectFileFormatText, Project::detectFileFormat( info.absoluteFilePath() ) );
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    const int n = 5;
    QElapsedTimer timer;

    // parse only (ProjectSerialization), without creating the nodes
    auto parse = [&](const QString& path, ProjectFileFormatEnum format) {
        qint64 best = -1;
        for (int i = 0; i < n; ++i) {
            timer.start();
            FStreamsSupport::ifstream ifile;
            FStreamsSupport::open( &ifile, path.toStdString(), std::ios_base::in | std::ios_base::binary );
            bool bg;
            ProjectSerialization obj(app);
            if (format == eProjectFileFormatText) {
                boost::archive::xml_iarchive ia(ifile);
                ia >> boost::serialization::make_nvp("Background_project", bg);
                ia >> boost::serialization::make_nvp("Project", obj);
            } else {
                PortableBinaryIArchive ia(ifile);
                unsigned int version;
                int projectFormat;
                ia >> version >> projectFormat;
                ia >> boost::serialization::make_nvp("Background_project", bg);
                ia >> boost::serialization::make_nvp("Project", obj);
            }
            qint64 t = timer.nsecsElapsed() / 1000;
            if ( (best < 0) || (t < best) ) {
                best = t;
            }
        }

        return best;
    };
    auto load = [&](const QString& path) {
        timer.start();
        EXPECT_TRUE( project->loadProject( QFileInfo(path).absolutePath() + QLatin1Char('/'), QFileInfo(path).fileName() ) );

        return timer.nsecsElapsed() / 1000;
    };
    auto save = [&](const QString& name, ProjectFileFormatEnum format) {
        qint64 best = -1;
        for (int i = 0; i < n; ++i) {
            timer.start();
            EXPECT_TRUE( saveCopy(project, dir, name, format) );
            qint64 t = timer.nsecsElapsed() / 1000;
            if ( (best < 0) || (t < best) ) {
                best = t;
            }
        }

        return best;
    };

    const qint64 loadOriginal = load( info.absoluteFilePath() );
    const qint64 saveText = save(QString::fromUtf8("large.ntp"), eProjectFileFormatText);
    const qint64 saveBinary = save(QString::fromUtf8("large-binary.ntp"), eProjectFileFormatBinary);
    const QByteArray text = readFile( dir + QString::fromUtf8("large.ntp") );
    const QByteArray binary = readFile( dir + QString::fromUtf8("large-binary.ntp") );
    const qint64 parseText = parse(dir + QString::fromUtf8("large.ntp"), eProjectFileFormatText);
    const qint64 parseBinary = parse(dir + QString::fromUtf8("large-binary.ntp"), eProjectFileFormatBinary);
    const qint64 loadText = load( dir + QString::fromUtf8("large.ntp") );
    // text -> text, for reference: loading and saving a project may change it (e.g. a plug-in that changes its parameters)
    ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8("large-text2.ntp"), eProjectFileFormatText) );
    const QByteArray text2 = readFile( dir + QString::fromUtf8("large-text2.ntp") );
    const qint64 loadBinary = load( dir + QString::fromUtf8("large-binary.ntp") );
    ASSERT_TRUE( saveCopy(project, dir, QString::fromUtf8("large-roundtrip.ntp"), eProjectFileFormatText) );
    const QByteArray roundTrip = readFile( dir + QString::fromUtf8("large-roundtrip.ntp") );
    EXPECT_TRUE( text2 == roundTrip ) << "text -> binary -> text and text -> text differ";
    std::cout << "text -> text: " << (text == text2 ? "identical" : "different") << std::endl;
    const char* keepDir = std::getenv("NATRON_TEST_KEEP_DIR");
    if (keepDir) {
        const QString keep = QString::fromUtf8(keepDir) + QLatin1Char('/');
        const char* names[] = { "large.ntp", "large-text2.ntp", "large-binary.ntp", "large-roundtrip.ntp" };
        for (const char* n : names) {
            QFile::remove( keep + QString::fromUtf8(n) );
            QFile::copy( dir + QString::fromUtf8(n), keep + QString::fromUtf8(n) );
        }
    }

    std::cout << "project: " << largeProject << " (" << info.size() << " bytes, loaded in " << loadOriginal / 1000 << " ms)\n"
              << "size: text " << text.size() << " bytes, binary " << binary.size() << " bytes\n"
              << "save (best of " << n << "): text " << saveText / 1000. << " ms, binary " << saveBinary / 1000. << " ms\n"
              << "parse (best of " << n << "): text " << parseText / 1000. << " ms, binary " << parseBinary / 1000. << " ms\n"
              << "load (parse and create the nodes): text " << loadText / 1000. << " ms, binary " << loadBinary / 1000. << " ms" << std::endl;
}

// The end of a project load (Project::finishLoad()) processes the events, at the level of the main event loop
// when File > Open runs after startup. A quit (natron.quit(), a termination signal) that comes then must wait
// until the load returns, else it deletes the project under the loading code (#1786): these events run in a
// declared nested event loop, which AppManager::mustDeferQuit() checks.
TEST(ProjectFileFormat, LoadEventsDeferQuit)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const QString name = QString::fromUtf8("LoadEventsDeferQuit.ntp");
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    ASSERT_TRUE( saveCopy(project, dir, name, eProjectFileFormatBinary) );

    // projectNameChanged() is emitted with the loaded file just before finishLoad(): an event posted then runs in
    // its processEvents()
    std::vector<int> nestedLoopsInEvents;
    QObject context; // cancels the posted calls that did not run when the test returns
    QMetaObject::Connection connection =
        QObject::connect( project.get(), &Project::projectNameChanged, &context, [&](const QString& file, bool) {
        if (file != dir + name) {
            return;
        }
        QMetaObject::invokeMethod( &context, [&]() {
            nestedLoopsInEvents.push_back( appPTR->getNestedEventLoopsCount() );
        }, Qt::QueuedConnection );
    } );
    ASSERT_TRUE( project->loadProject(dir, name) );
    QObject::disconnect(connection);

    ASSERT_FALSE( nestedLoopsInEvents.empty() ) << "no event was processed during the load";
    for (std::size_t i = 0; i < nestedLoopsInEvents.size(); ++i) {
        EXPECT_GT( nestedLoopsInEvents[i], 0 ) << "a quit there would not have been deferred";
    }
    EXPECT_EQ( 0, appPTR->getNestedEventLoopsCount() );
    project->resetProject();
}

// The user name saved in the project's author fields (#3003): when the user ID has no entry in the password
// database (getpwuid() returns null, as in a container run with a numeric --user), it comes from the environment,
// then from the numeric user ID, and is never empty. Natron used to crash at startup there.
TEST(ProjectFileFormat, UserNameFallback)
{
    EXPECT_EQ( "alice", Project::chooseUserName( { "alice", "bob", "carol" }, "1000" ) );
    EXPECT_EQ( "bob", Project::chooseUserName( { nullptr, "bob", "carol" }, "1000" ) );
    EXPECT_EQ( "carol", Project::chooseUserName( { "", nullptr, "carol" }, "1000" ) );
    EXPECT_EQ( "1000", Project::chooseUserName( { nullptr, "", nullptr }, "1000" ) );
    EXPECT_EQ( "1000", Project::chooseUserName( {}, "1000" ) );
}

// SOURCE_DATE_EPOCH makes the project files reproducible (#3111): a new project is created at that time (its creation
// date, with which the cache IDs of its nodes start), its "Saved on" date is that time, and the knobs age of every
// node is saved as 0, in a .ntp and in a Python project; a load gives each node an age unique to its session (#1124),
// not 0. Without it, a new project is created now and the ages are saved. Tests/gui/run_reproducible_project_test.py
// checks that the same project built twice gives the same bytes.
TEST(ProjectFileFormat, SourceDateEpoch)
{
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    const qint64 epoch = 1767225600; // 2026-01-01 00:00 UTC
    const QByteArray savedOn = QDateTime::fromSecsSinceEpoch(epoch).toUTC().toString().toUtf8();

    for (const bool set : { true, false }) {
        SCOPED_TRACE(set ? "SOURCE_DATE_EPOCH set" : "SOURCE_DATE_EPOCH not set");
        const NatronTest::ScopedEnv env("SOURCE_DATE_EPOCH", set ? "1767225600" : nullptr);
        EXPECT_EQ( set, Project::getSourceDateEpoch() );
        project->resetProject();
        EXPECT_EQ( set, project->getProjectCreationTime() == epoch * 1000 );
        createTestProject(app);
        for (const char * name : { "project.ntp", "project.py" }) {
            SCOPED_TRACE(name);
            const bool python = QString::fromUtf8(name).endsWith( QString::fromUtf8(".py") );
            ASSERT_TRUE( project->saveProject( dir, QString::fromUtf8(name), 0, python ? eProjectFileFormatPython : eProjectFileFormatText ) );
            const QByteArray contents = readFile( dir + QString::fromUtf8(name) );
            // the ages of the nodes, as each format writes them
            const QRegularExpression ageRe( QString::fromUtf8( python ? "\\(\"[^\"]+\", \"[^\"]+\", (\\d+), \\d+\\)," : "<KnobsAge>(\\d+)</KnobsAge>" ) );
            int ages = 0, zeroAges = 0;
            for (QRegularExpressionMatchIterator it = ageRe.globalMatch( QString::fromUtf8(contents) ); it.hasNext(); ) {
                ++ages;
                zeroAges += ( it.next().captured(1) == QString::fromUtf8("0") ) ? 1 : 0;
            }
            EXPECT_LT(0, ages);
            EXPECT_EQ(set ? ages : 0, zeroAges);
            if (!python) {
                EXPECT_EQ( set, contents.contains( "<CreationDate>" + QByteArray::number(epoch * 1000) + "</CreationDate>" ) );
                EXPECT_EQ( set, contents.contains(savedOn) ) << "Saved on " << savedOn.constData();
            }

            ASSERT_TRUE( project->loadProject( dir, QString::fromUtf8(name) ) );
            NodesList nodes;
            project->getNodes_recursive(nodes, false);
            ASSERT_FALSE( nodes.empty() );
            for (const NodePtr& node : nodes) {
                EXPECT_NE( 0u, node->getKnobsAge() ) << node->getScriptName_mt_safe() << ": the loaded age is 0";
            }
            EXPECT_EQ( set, project->getProjectCreationTime() == epoch * 1000 ) << "the saved creation date";
        }
    }
    project->resetProject();
}
