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

// Command-line parsing tests (CLArgs).
// Regression test for https://github.com/NatronGitHub/Natron/issues/1263: a frame range with a step
// (e.g. 30-50:2) given right after "-w <writer>" was taken as the output file name of the writer.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <limits>
#include <list>
#include <string>
#include <utility>

#include <gtest/gtest.h>

#include <QtCore/QByteArray>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QTemporaryDir>

#include "Engine/CLArgs.h"

NATRON_NAMESPACE_USING

namespace {
typedef std::list<std::pair<int, std::pair<int, int> > > FrameRanges;

QStringList
makeArgs(const char* const* args)
{
    QStringList ret;

    ret << QString::fromUtf8("NatronRenderer"); // argv[0]
    for (; *args; ++args) {
        ret << QString::fromUtf8(*args);
    }

    return ret;
}

// The frame ranges of "1-10,20,30-50:2": (step, (first, last)), with no step stored as INT_MIN.
void
checkSteppedRanges(const FrameRanges& ranges)
{
    const int noStep = std::numeric_limits<int>::min();

    ASSERT_EQ( 3u, ranges.size() );
    FrameRanges::const_iterator it = ranges.begin();
    EXPECT_EQ(noStep, it->first);
    EXPECT_EQ(1, it->second.first);
    EXPECT_EQ(10, it->second.second);
    ++it;
    EXPECT_EQ(noStep, it->first);
    EXPECT_EQ(20, it->second.first);
    EXPECT_EQ(20, it->second.second);
    ++it;
    EXPECT_EQ(2, it->first);
    EXPECT_EQ(30, it->second.first);
    EXPECT_EQ(50, it->second.second);
}
} // anonymous namespace

// A frame range with a step right after the writer name is a frame range, not a file name (#1263).
TEST(CLArgs, WriterFollowedBySteppedFrameRange)
{
    const char* const args[] = { "-w", "Write1", "1-10,20,30-50:2", "project.ntp", 0 };
    CLArgs cl(makeArgs(args), true);

    EXPECT_FALSE( bool( cl.getError() ) );
    const std::list<CLArgs::WriterArg>& writers = cl.getWriterArgs();
    ASSERT_EQ( 1u, writers.size() );
    EXPECT_EQ( QString::fromUtf8("Write1"), writers.front().name );
    EXPECT_TRUE( writers.front().filename.isEmpty() ) << "the frame range was taken as a file name: " << writers.front().filename.toStdString();
    EXPECT_TRUE( cl.getScriptFilename().endsWith( QString::fromUtf8("project.ntp") ) );
    EXPECT_TRUE( cl.hasFrameRange() );
    checkSteppedRanges( cl.getFrameRanges() );
}

// The same ranges after the project file (the documented workaround) give the same result.
TEST(CLArgs, SteppedFrameRangeAfterProject)
{
    const char* const args[] = { "-w", "Write1", "project.ntp", "1-10,20,30-50:2", 0 };
    CLArgs cl(makeArgs(args), true);

    EXPECT_FALSE( bool( cl.getError() ) );
    ASSERT_EQ( 1u, cl.getWriterArgs().size() );
    EXPECT_TRUE( cl.getWriterArgs().front().filename.isEmpty() );
    EXPECT_TRUE( cl.hasFrameRange() );
    checkSteppedRanges( cl.getFrameRanges() );
}

// An output file name after the writer name is still recognized.
TEST(CLArgs, WriterFollowedByFileName)
{
    const char* const args[] = { "-w", "Write1", "/tmp/out_####.exr", "project.ntp", "30-50:2", 0 };
    CLArgs cl(makeArgs(args), true);

    EXPECT_FALSE( bool( cl.getError() ) );
    const std::list<CLArgs::WriterArg>& writers = cl.getWriterArgs();
    ASSERT_EQ( 1u, writers.size() );
    EXPECT_EQ( QString::fromUtf8("/tmp/out_####.exr"), writers.front().filename );
    ASSERT_EQ( 1u, cl.getFrameRanges().size() );
    EXPECT_EQ( 2, cl.getFrameRanges().front().first );
    EXPECT_EQ( 30, cl.getFrameRanges().front().second.first );
    EXPECT_EQ( 50, cl.getFrameRanges().front().second.second );
}

// --missing-plugins: what a project load does with the nodes whose plug-in is missing (#2134); none without it, an
// error for an unknown choice or a missing one.
TEST(CLArgs, MissingPluginsOption)
{
    {
        const char* const args[] = { "--missing-plugins", "placeholder", "project.ntp", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_FALSE( bool( cl.getError() ) );
        ASSERT_TRUE( bool( cl.getMissingPluginsAction() ) );
        EXPECT_EQ( eMissingPluginsActionPlaceholder, *cl.getMissingPluginsAction() );
        EXPECT_TRUE( cl.getScriptFilename().endsWith( QString::fromUtf8("project.ntp") ) );
    }
    {
        const char* const args[] = { "--missing-plugins", "delete", "project.ntp", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_FALSE( bool( cl.getError() ) );
        ASSERT_TRUE( bool( cl.getMissingPluginsAction() ) );
        EXPECT_EQ( eMissingPluginsActionDelete, *cl.getMissingPluginsAction() );
    }
    {
        const char* const args[] = { "--missing-plugins", "fail", "project.ntp", 0 };
        CLArgs cl(makeArgs(args), true);
        ASSERT_TRUE( bool( cl.getMissingPluginsAction() ) );
        EXPECT_EQ( eMissingPluginsActionFail, *cl.getMissingPluginsAction() );
    }
    {
        const char* const args[] = { "project.ntp", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_FALSE( bool( cl.getError() ) );
        EXPECT_FALSE( bool( cl.getMissingPluginsAction() ) );
    }
    for (const char* choice : { "keep", "project.ntp" }) {
        const char* const args[] = { "--missing-plugins", choice, "project.ntp", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_TRUE( bool( cl.getError() ) ) << choice;
    }
}

// --render-scale: the render scale of the renders of the command line (#2413), one of the viewer's proxy scales, 1 to
// 1/32 (mipmap levels 0 to 5); full size without it; an error for another scale or a missing one, and outside background
// mode. The scale is not taken for a frame range, which follows it here.
TEST(CLArgs, RenderScaleOption)
{
    const struct
    {
        const char* scale;
        unsigned int level;
    } scales[] = { { "1", 0 }, { "0.5", 1 }, { "0.25", 2 }, { "0.125", 3 }, { "0.0625", 4 }, { "0.03125", 5 } };
    for (const auto& scale : scales) {
        const char* const args[] = { "-w", "Write1", "--render-scale", scale.scale, "1-10", "project.ntp", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_FALSE( bool( cl.getError() ) ) << scale.scale;
        EXPECT_EQ(scale.level, cl.getRenderMipmapLevel()) << scale.scale;
        ASSERT_EQ( 1u, cl.getFrameRanges().size() ) << scale.scale;
        EXPECT_EQ( 1, cl.getFrameRanges().front().second.first );
        EXPECT_EQ( 10, cl.getFrameRanges().front().second.second );
        EXPECT_TRUE( cl.getScriptFilename().endsWith( QString::fromUtf8("project.ntp") ) );
    }
    {
        const char* const args[] = { "-w", "Write1", "project.ntp", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_FALSE( bool( cl.getError() ) );
        EXPECT_EQ(0u, cl.getRenderMipmapLevel());
    }
    for (const char * scale : { "0.3", "2", "0", "-0.5", "0.015625", "half", "project.ntp" }) {
        const char* const args[] = { "--render-scale", scale, "project.ntp", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_TRUE( bool( cl.getError() ) ) << scale;
    }
    {
        const char* const args[] = { "project.ntp", "--render-scale", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_TRUE( bool( cl.getError() ) );
    }
    // accepted by Natron in background mode: the render processes of App.render() (ProcessHandler::processArguments(),
    // with the frames of the render after the project)
    {
        const char* const args[] = { "-b", "-w", "Write1", "--render-scale", "0.25", "project.ntp", "3-250:2", 0 };
        CLArgs cl(makeArgs(args), false);
        EXPECT_FALSE( bool( cl.getError() ) );
        EXPECT_EQ(2u, cl.getRenderMipmapLevel());
        ASSERT_EQ( 1u, cl.getFrameRanges().size() );
        EXPECT_EQ( 2, cl.getFrameRanges().front().first );
        EXPECT_EQ( 3, cl.getFrameRanges().front().second.first );
        EXPECT_EQ( 250, cl.getFrameRanges().front().second.second );
    }
    // refused, as -w, where there are no renders of the command line: in interactive mode (Natron, not
    // NatronRenderer) and in interpreter mode
    {
        const char* const args[] = { "--render-scale", "0.5", "project.ntp", 0 };
        CLArgs cl(makeArgs(args), false);
        EXPECT_TRUE( bool( cl.getError() ) );
    }
    {
        const char* const args[] = { "-t", "--render-scale", "0.5", "script.py", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_TRUE( bool( cl.getError() ) );
    }
    // the Write nodes that -o creates have no Proxy File: -o renders only at scale 1, and -o with another scale is an
    // error of the command line, before the script is run
    for (const char * scale : { "1", "0.5" }) {
        const char* const args[] = { "-o", "/tmp/out.exr", "-o2", "/tmp/out2.exr", "--render-scale", scale, "1-10", "script.py", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_EQ( std::string(scale) != "1", bool( cl.getError() ) ) << scale;
    }
}

// --proxy-file <Write node> <filename>: the Proxy File of a Write node, which its renders at a render scale other than
// 1 write to; several of them, for several Write nodes, with names inside groups as -w. An error without the node or
// the file name, for a relative path, and outside background mode, as -w. The file name is not taken for a frame range
// or the project, which follow it here.
TEST(CLArgs, ProxyFileOption)
{
    // an absolute path on every platform
    const QByteArray half = QDir( QDir::tempPath() ).absoluteFilePath( QString::fromUtf8("half###.exr") ).toUtf8();
    const QByteArray quarter = QDir( QDir::tempPath() ).absoluteFilePath( QString::fromUtf8("quarter.exr") ).toUtf8();
    {
        const char* const args[] = {
            "-w", "Write1", "--proxy-file", "Write1", half.constData(), "--proxy-file", "Group1.Write2",
            quarter.constData(), "--render-scale", "0.5", "1-10", "project.ntp", 0
        };
        CLArgs cl(makeArgs(args), true);
        EXPECT_FALSE( bool( cl.getError() ) );
        const std::list<CLArgs::ProxyFileArg>& proxies = cl.getProxyFileArgs();
        ASSERT_EQ( 2u, proxies.size() );
        EXPECT_EQ( QString::fromUtf8("Write1"), proxies.front().name );
        EXPECT_EQ( QString::fromUtf8( half.constData() ), proxies.front().filename );
        EXPECT_EQ( QString::fromUtf8("Group1.Write2"), proxies.back().name );
        EXPECT_EQ( QString::fromUtf8( quarter.constData() ), proxies.back().filename );
        ASSERT_EQ( 1u, cl.getWriterArgs().size() );
        EXPECT_TRUE( cl.getWriterArgs().front().filename.isEmpty() );
        EXPECT_EQ(1u, cl.getRenderMipmapLevel());
        ASSERT_EQ( 1u, cl.getFrameRanges().size() );
        EXPECT_TRUE( cl.getScriptFilename().endsWith( QString::fromUtf8("project.ntp") ) );
    }
    {
        const char* const args[] = { "-w", "Write1", "project.ntp", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_TRUE( cl.getProxyFileArgs().empty() );
    }
    // a missing node or file name, a node name that isn't a script name, a relative path
    {
        const char* const args[] = { "project.ntp", "--proxy-file", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_TRUE( bool( cl.getError() ) );
    }
    {
        const char* const args[] = { "project.ntp", "--proxy-file", "Write1", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_TRUE( bool( cl.getError() ) );
    }
    {
        const char* const args[] = { "--proxy-file", "1Write", half.constData(), "project.ntp", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_TRUE( bool( cl.getError() ) );
    }
    {
        const char* const args[] = { "--proxy-file", "Write1", "half###.exr", "project.ntp", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_TRUE( bool( cl.getError() ) );
    }
    // refused in interactive and interpreter mode
    {
        const char* const args[] = { "--proxy-file", "Write1", half.constData(), "project.ntp", 0 };
        CLArgs cl(makeArgs(args), false);
        EXPECT_TRUE( bool( cl.getError() ) );
    }
    {
        const char* const args[] = { "-t", "--proxy-file", "Write1", half.constData(), "script.py", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_TRUE( bool( cl.getError() ) );
    }
}

// -w and -i take the fully qualified name of a node inside a group (Group1.Read1): -i refused the dot
// (https://github.com/NatronGitHub/Natron/issues/2246), -w accepts it since #840. A name with another invalid
// character, or starting with a digit, is still refused.
TEST(CLArgs, NodeInsideGroupNames)
{
    {
        const char* const args[] = { "-i", "Group1.Read1", "/tmp/plate.####.exr", "-w", "Group1.Write1", "project.ntp", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_FALSE( bool( cl.getError() ) );
        const std::list<CLArgs::ReaderArg>& readers = cl.getReaderArgs();
        ASSERT_EQ( 1u, readers.size() );
        EXPECT_EQ( QString::fromUtf8("Group1.Read1"), readers.front().name );
        EXPECT_EQ( QString::fromUtf8("/tmp/plate.####.exr"), readers.front().filename );
        const std::list<CLArgs::WriterArg>& writers = cl.getWriterArgs();
        ASSERT_EQ( 1u, writers.size() );
        EXPECT_EQ( QString::fromUtf8("Group1.Write1"), writers.front().name );
    }
    for (const char* option : { "-i", "-w" }) {
        for (const char* name : { "Group1-Read1", "1Read" }) {
            const char* const args[] = { option, name, "/tmp/plate.####.exr", "project.ntp", 0 };
            CLArgs cl(makeArgs(args), true);
            EXPECT_TRUE( bool( cl.getError() ) ) << option << ' ' << name;
        }
    }
}

// -t: arguments after the script were refused (#3096). The script reads them in sys.argv, which stays the command line
// of Natron, as in 2.5.0. Natron's options there stay Natron's, unless a "--" ends them. The command lines that 2.5.0
// accepted keep their meaning.
TEST(CLArgs, InterpreterScriptArguments)
{
    {
        const char* const args[] = { "-t", "script.py", "out", "1-10", "a.ntp", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_FALSE( bool( cl.getError() ) );
        EXPECT_TRUE( cl.isInterpreterMode() );
        EXPECT_TRUE( cl.getScriptFilename().endsWith( QString::fromUtf8("script.py") ) );
        EXPECT_FALSE( cl.hasFrameRange() ) << "a frame range of the script";
    }
    {
        // options of Natron before and after the script; "-c" after the "--" is the script's (the --onload script
        // must exist)
        QTemporaryDir dir;
        ASSERT_TRUE( dir.isValid() );
        const QString onload = dir.path() + QString::fromUtf8("/cb.py");
        QFile file(onload);
        ASSERT_TRUE( file.open(QIODevice::WriteOnly) );
        file.close();
        const QByteArray onloadUtf8 = onload.toUtf8();
        const char* const args[] = { "--no-settings", "-t", "script.py", "--onload", onloadUtf8.constData(), "x", "--", "-c", "y", "--", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_FALSE( bool( cl.getError() ) );
        EXPECT_TRUE( cl.isLoadedUsingDefaultSettings() );
        EXPECT_TRUE( cl.getDefaultOnProjectLoadedScript().endsWith( QString::fromUtf8("cb.py") ) );
        EXPECT_TRUE( cl.getPythonCommands().empty() );
        EXPECT_TRUE( cl.getScriptFilename().endsWith( QString::fromUtf8("script.py") ) );
    }
    {
        // a "--" before the script
        const char* const args[] = { "-t", "--", "script.py", "-c", "y", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_FALSE( bool( cl.getError() ) );
        EXPECT_TRUE( cl.getPythonCommands().empty() );
    }
    {
        // an argument that contains -o is not the -o option: it was refused ("Wrong formatting for the -o option")
        const char* const args[] = { "-t", "script.py", "2026-out", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_FALSE( bool( cl.getError() ) );
        EXPECT_TRUE( cl.getWriterArgs().empty() );
    }
    {
        // the forms that 2.5.0 accepted: -c before the script, a project, no script, -o with a frame range
        const char* const args[] = { "-t", "-c", "print(1)", "script.py", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_FALSE( bool( cl.getError() ) );
        ASSERT_EQ( 1u, cl.getPythonCommands().size() );
    }
    {
        const char* const args[] = { "-t", "project.ntp", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_FALSE( bool( cl.getError() ) );
        EXPECT_TRUE( cl.getScriptFilename().endsWith( QString::fromUtf8("project.ntp") ) );
    }
    {
        const char* const args[] = { "-t", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_FALSE( bool( cl.getError() ) );
        EXPECT_TRUE( cl.getScriptFilename().isEmpty() );
    }
    {
        const char* const args[] = { "-t", "script.py", "-o", "out.exr", "1-10", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_FALSE( bool( cl.getError() ) ) << "accepted by 2.5.0";
        EXPECT_FALSE( cl.hasFrameRange() ) << "a frame range of the script";
    }
    {
        // not in interpreter mode: a frame range after the project, and nothing else
        const char* const args[] = { "-w", "Write1", "project.ntp", "1-10", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_FALSE( bool( cl.getError() ) );
        EXPECT_TRUE( cl.hasFrameRange() );
    }
    {
        const char* const args[] = { "-w", "Write1", "project.ntp", "1-10", "out", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_TRUE( bool( cl.getError() ) );
    }
    {
        // an earlier argument that contains -o followed by a non-digit stopped the search of the -o option, which then
        // could not be parsed
        const char* const args[] = { "/shots/cut-one.ntp", "-o", "out.exr", "1-10", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_FALSE( bool( cl.getError() ) );
        ASSERT_EQ( 1u, cl.getWriterArgs().size() );
        EXPECT_EQ( QString::fromUtf8("out.exr"), cl.getWriterArgs().front().filename );
    }
    {
        // the -o option, numbered or not, before a script argument that contains -o
        const char* const args[] = { "-o1", "/tmp/a-o2.exr", "1-10", "script.py", 0 };
        CLArgs cl(makeArgs(args), true);
        EXPECT_FALSE( bool( cl.getError() ) );
        ASSERT_EQ( 1u, cl.getWriterArgs().size() );
        EXPECT_EQ( QString::fromUtf8("Output1"), cl.getWriterArgs().front().name );
        EXPECT_EQ( QString::fromUtf8("/tmp/a-o2.exr"), cl.getWriterArgs().front().filename );
    }
}
