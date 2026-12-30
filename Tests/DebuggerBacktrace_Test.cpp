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

// The backtraces of all the threads that a test run asks for with NATRON_BACKTRACE_COMMAND (DebuggerBacktrace): the
// command that a debugger would be is a shell command here, which writes its process id to a file. A failed assert()
// on Windows ended in a fast fail with no backtrace at all (https://github.com/NatronGitHub/Natron/issues/2189).
// The handlers are installed in death-test children only, so that this test process keeps the default ones.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cstdlib>
#include <initializer_list>
#include <memory>
#include <csignal>
#include <cstdio>
#include <string>
#include <thread>

#include <gtest/gtest.h>

#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QRegularExpression>
#include <QtCore/QStandardPaths>
#include <QtCore/QTemporaryDir>

#include "Engine/DebuggerBacktrace.h"
#include "Global/ProcInfo.h"
#include "Global/PythonUtils.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
using NatronTest::ThreadsafeDeathTests;

// A command that appends "%p" (the process id) as a line to path
std::string
appendPidCommand(const QString& path)
{
#ifdef _WIN32
    // (a space before ">>": cmd.exe would read "4>>" as a redirection of handle 4)
    return "cmd /c echo %p >> \"" + QDir::toNativeSeparators(path).toStdString() + "\"";
#else
    return "echo %p >> '" + path.toStdString() + "'";
#endif
}

// A file that the command of a death test writes, the same in the parent and in the child: a "threadsafe" death test
// runs the test again in the child, up to the death statement, which would make a temporary directory of its own. The
// parent gives the path to the child in the environment variable (on Windows in the wide environment, as the path may
// not be ASCII: qputenv() and qgetenv() go through the narrow one, see CrashReport_Test.cpp).
class SharedFile
{
public:
    SharedFile(const char* variable,
               const char* name)
        : _variable(variable)
    {
        const std::string inherited = ProcInfo::getenv_wrapper(variable);

        if ( !inherited.empty() ) { // the child
            _path = QString::fromStdString(inherited);
        } else {
            _dir.reset(new QTemporaryDir); // in the parent only: the child exits without removing it
            if ( _dir->isValid() ) {
                _path = _dir->filePath( QString::fromUtf8(name) );
                ProcInfo::putenv_wrapper( variable, _path.toStdString() );
            }
        }
    }

    ~SharedFile()
    {
        qunsetenv(_variable);
    }

    SharedFile(const SharedFile&) = delete;
    SharedFile& operator=(const SharedFile&) = delete;

    const QString& path() const
    {
        return _path;
    }

private:
    const char* _variable;
    std::unique_ptr<QTemporaryDir> _dir;
    QString _path;
};

// gdb on PATH, as the CI jobs of Linux and Windows have it, or empty
QString
findGdb()
{
    return QStandardPaths::findExecutable( QString::fromUtf8("gdb") );
}

// The gdb command of run_render_soak_test.py without "info threads", with gdb's output in logPath (a death test only
// reads stderr): a change to one is not tested by the other. Except on Windows, where the command runs with no shell,
// gdb's errors go to logPath.err: a gdb that can't start would only leave an empty log.
std::string
gdbCommand(const QString& gdb,
           const QString& logPath)
{
    const std::string log = QDir::fromNativeSeparators(logPath).toStdString();
    std::string command = "\"" + QDir::toNativeSeparators(gdb).toStdString() + "\" -nx -batch -p %p"
                          " -ex \"set pagination off\" -ex \"set logging file " + log + "\""
                          " -ex \"set logging redirect on\" -ex \"set logging enabled on\""
                          " -ex \"thread apply all bt\" -ex detach";
#ifndef _WIN32
    command += " 2> '" + log + ".err'";
#endif

    return command;
}

// A frame line of gdb ("#3  0x... in __GI_abort () ...") that has function in its name
bool
hasFrameOf(const QString& gdbOutput,
           const char* function)
{
    const QRegularExpression frame( QString::fromUtf8("^#[0-9]+ .*%1").arg( QString::fromUtf8(function) ),
                                    QRegularExpression::MultilineOption );

    return frame.match(gdbOutput).hasMatch();
}

QString
contentsOf(const QString& path)
{
    QFile f(path);

    return f.open(QIODevice::ReadOnly | QIODevice::Text) ? QString::fromUtf8( f.readAll() ) : QString();
}

// What a failed check of gdb's output prints: the output, and gdb's errors (gdbCommand())
std::string
gdbOutputAndErrors(const QString& output,
                   const QString& logPath)
{
    return output.toStdString() + "\ngdb's errors:\n" + contentsOf( logPath + QString::fromUtf8(".err") ).toStdString();
}

// print() more times than allowed, then printFatal() twice; then exits with status 0
void
printTooMuch()
{
    for (int i = 0; i < DebuggerBacktrace::kMaxBacktraces + 2; ++i) {
        DebuggerBacktrace::print("a test");
    }
    DebuggerBacktrace::printFatal("a fatal test");
    DebuggerBacktrace::printFatal("a fatal test");
    std::exit(0);
}

// Aborts on a thread of its own (renders abort on other threads than the main one)
void
abortOnAThread()
{
    std::thread thread([]() {
        std::abort();
    });
    thread.join();
}

#ifdef _WIN32
// Crashes (a write to a null pointer) on a thread of its own, out of gtest's exception handling
void
crashOnAThread()
{
    std::thread thread([]() {
        volatile int* null = nullptr;
        *null = 1;
    });
    thread.join();
}
#endif

QStringList
linesOf(const QString& path)
{
    QFile f(path);

    if ( !f.open(QIODevice::ReadOnly | QIODevice::Text) ) {
        return QStringList();
    }

    return QString::fromUtf8( f.readAll() ).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
}

#ifdef _WIN32
// The lines of a file that "cmd /u" wrote: UTF-16LE, without a byte order mark (read without QIODevice::Text, which
// would change the 0x0d 0x00 of a CR). Its line ends may be UTF-16 (0x0d 0x00 0x0a 0x00) or the two bytes 0x0d 0x0a,
// which a decoding by pairs reads as U+0A0D: both are line ends here.
QStringList
linesOfUtf16(const QString& path)
{
    QFile f(path);

    if ( !f.open(QIODevice::ReadOnly) ) {
        return QStringList();
    }
    const QByteArray bytes = f.readAll();
    QString text;
    for (int i = 0; i + 1 < bytes.size(); i += 2) {
        const ushort low = static_cast<uchar>(bytes[i]);
        const ushort high = static_cast<uchar>(bytes[i + 1]);
        text += QChar( static_cast<ushort>( low | (high << 8) ) );
    }
    text.replace( QChar(0x0a0d), QLatin1Char('\n') );
    text.remove( QLatin1Char('\r') );

    return text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
}
#endif
} // anon namespace

TEST(DebuggerBacktrace, ExpandCommand)
{
    EXPECT_EQ( "gdb -p 1234 -batch", DebuggerBacktrace::expandCommand("gdb -p %p -batch", 1234) );
    EXPECT_EQ( "1234 1234", DebuggerBacktrace::expandCommand("%p %p", 1234) );
    EXPECT_EQ( "%p 100% %", DebuggerBacktrace::expandCommand("%%p 100%% %", 1234) );
    EXPECT_EQ( "", DebuggerBacktrace::expandCommand("", 1234) );
}

namespace {
// The environment block of these variables: each one ended by a null character, the block by another one
std::wstring
environmentBlock(std::initializer_list<const wchar_t*> variables)
{
    std::wstring block;

    for (const wchar_t * v : variables) {
        block.append(v);
        block.push_back(L'\0');
    }
    if ( block.empty() ) {
        block.push_back(L'\0');
    }
    block.push_back(L'\0');

    return block;
}
} // anon namespace

// The environment of the command on Windows (#2766): PYTHONPATH replaced, inserted where the sorted block wants it,
// or removed; the other variables kept, in their order. A pure function, so this runs on every platform.
TEST(DebuggerBacktrace, EnvironmentWithPythonPath)
{
    using DebuggerBacktrace::environmentWithPythonPath;
    const std::wstring path = L"C:\\it's a dir;D:\\x";
    const std::wstring entry = L"PYTHONPATH=" + path;

    // replaced, the name compared without case; the current directories ("=C:=C:\\...") stay first
    EXPECT_EQ( environmentBlock( { L"=C:=C:\\w", L"ALLUSERSPROFILE=a", L"Path=p", entry.c_str(), L"TEMP=t" } ),
               environmentWithPythonPath(environmentBlock( { L"=C:=C:\\w", L"ALLUSERSPROFILE=a", L"Path=p",
                                                             L"PythonPath=old", L"TEMP=t" } ).c_str(), path) );
    // inserted, before the first name that comes after it
    EXPECT_EQ( environmentBlock( { L"=C:=C:\\w", L"PYTHONHOME=h", entry.c_str(), L"TEMP=t" } ),
               environmentWithPythonPath(environmentBlock( { L"=C:=C:\\w", L"PYTHONHOME=h", L"TEMP=t" } ).c_str(),
                                         path) );
    // inserted at the end, or in an empty block
    EXPECT_EQ( environmentBlock( { L"A=1", entry.c_str() } ),
               environmentWithPythonPath(environmentBlock( { L"A=1" } ).c_str(), path) );
    EXPECT_EQ( environmentBlock( { entry.c_str() } ), environmentWithPythonPath(environmentBlock( {} ).c_str(), path) );
    // a longer name comes after it, whatever its next character, and is kept; a shorter one comes before
    EXPECT_EQ( environmentBlock( { L"PYTHON=p", entry.c_str(), L"PYTHONPATH0=0", L"pythonpath_x=x" } ),
               environmentWithPythonPath(environmentBlock( { L"PYTHON=p", L"PYTHONPATH0=0", L"PYTHONPATH=old",
                                                             L"pythonpath_x=x" } ).c_str(), path) );
    // removed, for an empty PYTHONPATH; the block of no variable is two null characters
    EXPECT_EQ( environmentBlock( { L"A=1", L"PYTHONPATH0=0" } ),
               environmentWithPythonPath(environmentBlock( { L"A=1", L"pythonpath=old", L"PYTHONPATH0=0" } ).c_str(),
                                         std::wstring()) );
    EXPECT_EQ( std::wstring(2, L'\0'),
               environmentWithPythonPath(environmentBlock( { L"PYTHONPATH=old" } ).c_str(), std::wstring()) );
}

// print() runs the command between its two lines, at most kMaxBacktraces - 1 times, and printFatal() once more
TEST(DebuggerBacktrace, PrintRunsTheCommand)
{
    const ThreadsafeDeathTests threadsafe;
    const SharedFile pidFile("NATRON_TEST_BACKTRACE_PID_FILE", "pid.txt");
    const QString& path = pidFile.path();
    ASSERT_FALSE( path.isEmpty() );
    const std::string command = appendPidCommand(path);
    EXPECT_EXIT( {
        DebuggerBacktrace::install(command);
        printTooMuch();
    }, testing::ExitedWithCode(0), "NATRON BACKTRACE END .exit status 0." );
    const QStringList lines = linesOf(path);
    ASSERT_EQ( DebuggerBacktrace::kMaxBacktraces, lines.size() ) << lines.join( QString::fromUtf8(", ") ).toStdString();
    bool isNumber = false;
    EXPECT_GT( lines[0].trimmed().toLongLong(&isNumber), 0 ) << lines[0].toStdString(); // the pid of the child
    EXPECT_TRUE(isNumber) << lines[0].toStdString();
}

// An abort (as a failed assert()) runs the command first, then the process aborts
TEST(DebuggerBacktrace, AbortRunsTheCommand)
{
    const ThreadsafeDeathTests threadsafe;
    const SharedFile pidFile("NATRON_TEST_BACKTRACE_PID_FILE", "pid.txt");
    const QString& path = pidFile.path();
    ASSERT_FALSE( path.isEmpty() );
    const std::string command = appendPidCommand(path);
#ifdef _WIN32
    // the UCRT's abort() ends in a fast fail (exit status 0xC0000409), not a signal
    EXPECT_DEATH( {
        DebuggerBacktrace::install(command);
        std::abort();
    }, "NATRON BACKTRACE BEGIN: SIGABRT" );
#else
    EXPECT_EXIT( {
        DebuggerBacktrace::install(command);
        std::abort();
    }, testing::KilledBySignal(SIGABRT), "NATRON BACKTRACE BEGIN: SIGABRT" );
#endif
    EXPECT_EQ( 1, linesOf(path).size() );
}

#ifndef _WIN32
// A SIGABRT sent while a thread is in print() (a corrupted process aborts there too) doesn't deadlock: the command,
// which sends it while print() waits for it, still ends, and print() ends its backtrace. kill sends it to the process,
// and any thread may take it. On the printing thread, the handler returns at once: print() returns, and the process
// aborts later. On another thread, the handler waits until print() has ended its backtrace, then prints its own, whose
// command sends a second SIGABRT, which kills the process: maybe before the printing thread writes another line.
TEST(DebuggerBacktrace, AbortDuringPrintDoesNotDeadlock)
{
    const char* const kExpected = "NATRON BACKTRACE BEGIN: a test(.|\n)*NATRON BACKTRACE END(.|\n)*"
                                  "(print\\(\\) returned|NATRON BACKTRACE BEGIN: SIGABRT)";
    const ThreadsafeDeathTests threadsafe;
    EXPECT_EXIT( {
        DebuggerBacktrace::install("kill -ABRT %p; sleep 1");
        DebuggerBacktrace::print("a test");
        std::fprintf(stderr, "print() returned\n");
        std::abort();
    }, testing::KilledBySignal(SIGABRT), kExpected );
}
#endif

// The command has PYTHONPATH without the directories of the bundled Python, also in a death test, which the parent
// started with the PYTHONPATH that it set up, and with the directories of the user, quoted: the Python of the gdb of
// Rocky Linux 9 (3.9) does not start with the standard library that Natron's Linux packages bundle (3.11), nor a
// Windows gdb whose Python differs from the bundled one (#2766). The user's directory has non-ASCII characters, which
// the command gets unchanged (#1081): on Windows, PYTHONPATH went through the ANSI code page.
TEST(DebuggerBacktrace, TheCommandHasNoBundledPythonPath)
{
    std::string expected;
    if ( !NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::pythonPathWithoutBundledPython(&expected) ) {
        GTEST_SKIP() << "setupPythonEnv() did not change PYTHONPATH";
    }
    const ThreadsafeDeathTests threadsafe;
    const SharedFile pathFile("NATRON_TEST_BACKTRACE_PYTHONPATH_FILE", "pythonpath.txt");
    const QString& path = pathFile.path();
    ASSERT_FALSE( path.isEmpty() );
    // a directory of the user, before the bundled ones of this process (the child drops those)
    // (" \xc3\xa9\xe6\x97\xa5": " é日" in UTF-8, not a u8 literal: char8_t in C++20)
#ifdef _WIN32
    const std::string userDir = "C:\\it's a dir \xc3\xa9\xe6\x97\xa5";
    const char pathSep = ';';
    // (the redirection first: a PYTHONPATH that ends with a digit before ">>" would redirect that handle; cmd.exe
    // prints "%PYTHONPATH%" if it is not set; /u: echo writes UTF-16, which keeps every character)
    const std::string command = "cmd /u /c >> \"" + QDir::toNativeSeparators(path).toStdString() + "\" echo %PYTHONPATH%";
#else
    const std::string userDir = "/tmp/it's a dir \xc3\xa9\xe6\x97\xa5";
    const char pathSep = ':';
    const std::string command = "printf '%s\\n' \"${PYTHONPATH-(unset)}\" >> '" + path.toStdString() + "'";
#endif
    // (UTF-8 and, on Windows, the wide environment, which the child process reads)
    const std::string pythonPath = ProcInfo::getenv_wrapper("PYTHONPATH");
    ProcInfo::putenv_wrapper("PYTHONPATH", userDir + pathSep + pythonPath);
    EXPECT_EXIT( {
        DebuggerBacktrace::install(command);
        DebuggerBacktrace::print("a test");
        std::exit(0);
    }, testing::ExitedWithCode(0), "NATRON BACKTRACE END .exit status 0." );
    ProcInfo::putenv_wrapper("PYTHONPATH", pythonPath);
#ifdef _WIN32
    const QStringList lines = linesOfUtf16(path);
#else
    const QStringList lines = linesOf(path);
#endif
    ASSERT_EQ( 1, lines.size() ) << lines.join( QString::fromUtf8(", ") ).toStdString();
    EXPECT_EQ( expected.empty() ? userDir : userDir + pathSep + expected, lines[0].toStdString() );
}

// With the gdb command of the soak test: gdb attaches to the process that aborts on a thread (on Linux, with ptrace_scope
// 1 too), prints the frames of that thread, and the process still aborts
TEST(DebuggerBacktrace, GdbPrintsTheBacktraceOfAnAbort)
{
    const QString gdb = findGdb();
    if ( gdb.isEmpty() ) {
        GTEST_SKIP() << "no gdb on PATH (the Linux and Windows CI jobs have one)";
    }
    const ThreadsafeDeathTests threadsafe;
    const SharedFile logFile("NATRON_TEST_BACKTRACE_GDB_LOG", "gdb.txt");
    ASSERT_FALSE( logFile.path().isEmpty() );
    const std::string command = gdbCommand( gdb, logFile.path() );
    EXPECT_DEATH( {
        DebuggerBacktrace::install(command);
        abortOnAThread();
    }, "NATRON BACKTRACE BEGIN: SIGABRT" );
    const QString output = contentsOf( logFile.path() );
    EXPECT_TRUE( hasFrameOf(output, "abort") ) << gdbOutputAndErrors( output, logFile.path() );
    EXPECT_TRUE( hasFrameOf(output, "abortOnAThread") || output.contains( QString::fromUtf8("operator()") ) )
            << gdbOutputAndErrors( output, logFile.path() );
}

#ifdef _WIN32
// A crash on a thread other than the one that called install(): the unhandled-exception filter is process-wide (the
// UCRT's SIGSEGV handlers are per thread)
TEST(DebuggerBacktrace, GdbPrintsTheBacktraceOfACrashOnAThread)
{
    const QString gdb = findGdb();
    if ( gdb.isEmpty() ) {
        GTEST_SKIP() << "no gdb on PATH (the Windows CI job has one)";
    }
    const ThreadsafeDeathTests threadsafe;
    const SharedFile logFile("NATRON_TEST_BACKTRACE_GDB_LOG", "gdb.txt");
    ASSERT_FALSE( logFile.path().isEmpty() );
    const std::string command = gdbCommand( gdb, logFile.path() );
    EXPECT_DEATH( {
        DebuggerBacktrace::install(command);
        crashOnAThread();
    }, "NATRON BACKTRACE BEGIN: unhandled exception 0xc0000005" );
    const QString output = contentsOf( logFile.path() );
    EXPECT_TRUE( hasFrameOf(output, "unhandledExceptionFilter") || hasFrameOf(output, "crashOnAThread") ) << output.toStdString();
}
#endif

// Without a command, nothing is printed
TEST(DebuggerBacktrace, NoCommandDoesNothing)
{
    const ThreadsafeDeathTests threadsafe;
    EXPECT_EXIT( {
        DebuggerBacktrace::install("");
        std::exit( (DebuggerBacktrace::print("a test") || DebuggerBacktrace::printFatal("a test")) ? 1 : 0 );
    }, testing::ExitedWithCode(0), "" );
}
