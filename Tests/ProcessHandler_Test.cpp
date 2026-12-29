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

// A render in a separate process ends (ProcessHandler::processFinished()) when its process fails to start:
// QProcess emits finished() only for a process that started, so the render stayed in the render queue
// forever (app.waitForRenders(), hasRenderInProgress(), the renders queued behind it, #1596).
// The output pipe of a background render process (ProcessInputChannel) is written by the render threads: the
// messages must all arrive, without Qt warnings about sockets used from another thread (#1887).
// An unknown message on its input pipe must not terminate the background render process (#2095).
// The abort message that the main process writes to the input pipe must arrive (#2055; on Windows with Qt 5 it never
// did while the input pipe was created on another thread than the one that reads it, fixed by #2031).
// The background render process uses the disk cache folder of the main process (#2276).
// The pipes between the main process and a render process were named after temporary files, in the current folder on
// Unix, whose creation was not checked: where no file could be created there, a server got an empty name and did not
// listen, unnoticed, and the render process started anyway, which could then neither report its progress nor be
// cancelled. The servers are now in QDir::tempPath() on Unix, whatever the current folder, and a server that can't
// listen is reported: the main process ends the render without starting its process, and the render process renders
// without its input pipe.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <future>
#include <iostream>
#include <iterator>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

#include <fcntl.h> // open()
#ifdef _WIN32
#include <io.h> // dup(), dup2(), close()
#else
#include <unistd.h> // dup(), dup2(), close()
#endif

#include <gtest/gtest.h>

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QObject>
#include <QtCore/QTemporaryDir>
#include <QtCore/QString>
#include <QtCore/QThread>
#include <QtCore/QtGlobal> // qInstallMessageHandler
#include <QtNetwork/QLocalServer>
#include <QtNetwork/QLocalSocket>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Node.h"
#include "Engine/OutputEffectInstance.h"
#include "Engine/ProcessHandler.h"
#include "Engine/Project.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING
using NatronTest::JoiningThread;
using NatronTest::NodeScope;
using NatronTest::ScopedEnv;
using NatronTest::Watchdog;

namespace {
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

    static std::atomic<QtMessageRecorder*> s_instance;
    QtMessageHandler _previous = nullptr;
    mutable std::mutex _mutex; // guards _messages
    std::vector<std::string> _messages;
};

std::atomic<QtMessageRecorder*> QtMessageRecorder::s_instance(nullptr);

// Sends what any thread writes to stderr (file descriptor 2) to a file while it exists, so that the test can read it
// while the threads still run (testing::internal::CaptureStderr() can only be read once, at the end).
class StderrToFile
{
public:
    explicit StderrToFile(const std::string& path)
        : _path(path)
    {
        std::cerr.flush();
        std::fflush(stderr);
        const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);
        if (fd >= 0) {
            _saved = ::dup(2);
            if ( (_saved >= 0) && (::dup2(fd, 2) < 0) ) {
                ::close(_saved);
                _saved = -1;
            }
            ::close(fd);
        }
    }

    ~StderrToFile()
    {
        if (_saved >= 0) {
            std::cerr.flush();
            std::fflush(stderr);
            ::dup2(_saved, 2);
            ::close(_saved);
        }
    }

    StderrToFile(const StderrToFile&) = delete;
    StderrToFile& operator=(const StderrToFile&) = delete;

    bool redirected() const
    {
        return _saved >= 0;
    }

    // what was written so far
    std::string contents() const
    {
        std::ifstream file(_path);

        return std::string( std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() );
    }

private:
    std::string _path;
    int _saved = -1; // the stderr of the process
};

// A QThread (the socket notifiers of a QLocalSocket need one: "QSocketNotifier: Can only be used with threads
// started with QThread") that runs f, and is waited for when destroyed, also when the test exits early (CP.25).
class JoiningQThread
{
    std::unique_ptr<QThread> _thread;

public:
    explicit JoiningQThread(const std::function<void()>& f)
        : _thread( QThread::create(f) )
    {
        _thread->start();
    }

    ~JoiningQThread()
    {
        _thread->wait();
    }

    JoiningQThread(const JoiningQThread&) = delete;
    JoiningQThread& operator=(const JoiningQThread&) = delete;
};

// The current folder of the process for the lifetime of the object
class ScopedCurrentFolder
{
public:
    explicit ScopedCurrentFolder(const QString& path)
        : _previous( QDir::currentPath() )
        , _ok( QDir::setCurrent(path) )
    {
    }

    ~ScopedCurrentFolder()
    {
        QDir::setCurrent(_previous);
    }

    ScopedCurrentFolder(const ScopedCurrentFolder&) = delete;
    ScopedCurrentFolder& operator=(const ScopedCurrentFolder&) = delete;

    bool ok() const
    {
        return _ok;
    }

private:
    const QString _previous;
    const bool _ok;
};

// What the main process saw of the pipes of a background render process (mainProcessPipes())
struct MainProcessPipes
{
    bool gotServerName = false; // the channel named its input server
    bool inputConnected = false; // and the main process could connect to it
    bool gotLast = false; // the last message arrived
};

// What the main process (ProcessHandler) does with the pipes of a background render process, on a QThread
// (JoiningQThread): listen on serverName (listening is set), accept the output pipe of the ProcessInputChannel,
// connect to its input server when it names it, and read the messages until last arrives, the channel closes its
// pipe, or 30 s.
void
mainProcessPipes(const QString& serverName,
                 const std::string& last,
                 std::promise<bool>* listening,
                 MainProcessPipes* pipes)
{
    QLocalServer::removeServer(serverName); // left by a crashed run (Unix)
    QLocalServer server;
    const bool ok = server.listen(serverName);
    listening->set_value(ok);
    if ( !ok || !server.waitForNewConnection(10000) ) {
        return;
    }
    QLocalSocket* output = server.nextPendingConnection(); // a child of server
    QLocalSocket input;
    QElapsedTimer timer;
    timer.start();
    while ( !pipes->gotLast && timer.elapsed() < 30000 ) {
        if ( !output->canReadLine() && !output->waitForReadyRead(100) ) {
            if ( (output->state() != QLocalSocket::ConnectedState) && !output->canReadLine() ) {
                break;
            }
            continue;
        }
        while ( output->canReadLine() ) {
            const std::string line = QString::fromUtf8( output->readLine() ).trimmed().toStdString();
            if (line.compare(0, std::strlen(kBgProcessServerCreatedShort), kBgProcessServerCreatedShort) == 0) {
                pipes->gotServerName = true;
                input.connectToServer( QString::fromStdString( line.substr( std::strlen(kBgProcessServerCreatedShort) ) ) );
                pipes->inputConnected = input.waitForConnected(5000);
            } else if (line == last) {
                pipes->gotLast = true;
            }
        }
    }
}
} // anonymous namespace

TEST(ProcessHandler, FailedToStartFinishesTheRender)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    CreateNodeArgs args( PLUGINID_NATRON_DISKCACHE, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
    NodePtr node = app->createNode(args);
    ASSERT_TRUE( bool(node) );
    OutputEffectInstance* writer = dynamic_cast<OutputEffectInstance*>( node->getEffectInstance().get() );
    ASSERT_TRUE(writer);

    std::vector<int> returnCodes;
    {
        ProcessHandler handler(QString::fromUtf8("unused.ntp"), writer, 1, 1, 1);
        QObject::connect( &handler, &ProcessHandler::processFinished, [&returnCodes](int retCode) {
            returnCodes.push_back(retCode);
        } );

        // what QProcess::errorOccurred() calls when the process can't be started; the render ends from the
        // event loop, after QProcess has returned
        handler.onProcessError(QProcess::FailedToStart);
        EXPECT_TRUE( returnCodes.empty() );
        QCoreApplication::processEvents();
        ASSERT_EQ( returnCodes.size(), 1u );
        EXPECT_EQ(returnCodes[0], 1);

        // the other errors happen while the process runs: finished() follows (or the process keeps running)
        handler.onProcessError(QProcess::Crashed);
        handler.onProcessError(QProcess::ReadError);
        QCoreApplication::processEvents();
        EXPECT_EQ( returnCodes.size(), 1u );
    }

    node->destroyNode(true, false);
}

// Without a pipe to the render process (here: TMPDIR, where the pipe is created on Unix, is missing), the render
// is reported and ended (processFinished(1)) without starting its process, which could neither report its progress
// nor be cancelled
TEST(ProcessHandler, NoPipeNoRender)
{
#ifdef Q_OS_WIN
    GTEST_SKIP() << "Windows: the named pipes are in no folder";
#endif
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    NodeScope nodes;
    NodePtr node = nodes.create(PLUGINID_NATRON_DISKCACHE);
    ASSERT_TRUE( bool(node) );
    OutputEffectInstance* writer = dynamic_cast<OutputEffectInstance*>( node->getEffectInstance().get() );
    ASSERT_TRUE(writer);

    std::vector<int> returnCodes;
    ScopedEnv tmpdir( "TMPDIR", tmpDir.filePath( QString::fromUtf8("missing") ).toUtf8().constData() );
    ProcessHandler handler(QString::fromUtf8("unused.ntp"), writer, 1, 1, 1);
    QObject::connect( &handler, &ProcessHandler::processFinished, [&returnCodes](int retCode) {
        returnCodes.push_back(retCode);
    } );
    // else startProcess() would start a render process (here: this test program)
    ASSERT_TRUE( handler.getProcessLog().contains( QString::fromUtf8("Cannot create the pipe") ) ) << handler.getProcessLog().toStdString();
    handler.startProcess();
    EXPECT_TRUE( returnCodes.empty() ); // from the event loop
    QCoreApplication::processEvents();
    ASSERT_EQ( returnCodes.size(), 1u );
    EXPECT_EQ(returnCodes[0], 1);
}

// #2276: the background render gets the disk cache folder of this process with --cache-dir, before the project: it
// would otherwise choose its own (NATRON_DISK_CACHE_PATH, the saved "Disk cache path" preference or the default)
TEST(ProcessHandler, RenderUsesTheCacheFolder)
{
    const QString project = QString::fromUtf8("project.ntp");
    const QStringList args = ProcessHandler::processArguments("Write1", QString::fromUtf8("pipe"), project, false);
    const int i = args.indexOf( QString::fromUtf8("--cache-dir") );
    ASSERT_GE(i, 0);
    ASSERT_LT(i + 1, args.size());
    EXPECT_EQ( appPTR->getDiskCacheLocation(), args[i + 1] );
    // #2134: the nodes loaded as placeholders by this session are loaded as placeholders by the render too
    const int j = args.indexOf( QString::fromUtf8("--missing-plugins") );
    ASSERT_GE(j, 0);
    ASSERT_LT(j + 1, args.size());
    EXPECT_EQ( QString::fromUtf8("placeholder"), args[j + 1] );
    EXPECT_EQ( project, args.back() );
    // outside a GUI test, the render reads the user's settings
    EXPECT_FALSE( args.contains( QString::fromUtf8("--no-settings") ) );
}

// #2974: the render processes of a GUI test (Natron --test, which implies --no-settings) get --no-settings, before
// the project, so that they neither read nor write the user's settings, as the test's own process
TEST(ProcessHandler, GuiTestRenderUsesNoSettings)
{
    const QString project = QString::fromUtf8("project.ntp");
    const QStringList args = ProcessHandler::processArguments("Write1", QString::fromUtf8("pipe"), project, true);
    const int i = args.indexOf( QString::fromUtf8("--no-settings") );
    ASSERT_GE(i, 0);
    EXPECT_LT( i, args.size() - 1 );
    EXPECT_EQ( project, args.back() );
}

// #2413: the background render of an App.render() at a render scale gets it with --render-scale, before the project;
// a full-size render gets no --render-scale
TEST(ProcessHandler, RenderUsesTheRenderScale)
{
    const QString project = QString::fromUtf8("project.ntp");
    const QStringList args = ProcessHandler::processArguments("Write1", QString::fromUtf8("pipe"), project, false, 1);
    const int i = args.indexOf( QString::fromUtf8("--render-scale") );
    ASSERT_GE(i, 0);
    ASSERT_LT( i + 1, args.size() - 1 );
    EXPECT_EQ( QString::fromUtf8("0.5"), args[i + 1] );
    EXPECT_EQ( project, args.back() );
    EXPECT_EQ( QString::fromUtf8("0.03125"), ProcessHandler::processArguments("Write1", QString::fromUtf8("pipe"), project, false, 5).value(i + 1) );
    EXPECT_FALSE( ProcessHandler::processArguments("Write1", QString::fromUtf8("pipe"), project, false).contains( QString::fromUtf8("--render-scale") ) );
}

// The background render of an App.render() renders its frames, not the frame range of the writer: they come after the
// project, as "first-last:step"; none for a negative frame, which the command line can't give
TEST(ProcessHandler, RenderUsesTheFrameRange)
{
    const QString project = QString::fromUtf8("project.ntp");
    EXPECT_EQ( QString::fromUtf8("1-1:1"), ProcessHandler::frameRangeArgument(1, 1, 1) );
    EXPECT_EQ( QString::fromUtf8("3-250:2"), ProcessHandler::frameRangeArgument(3, 250, 2) );
    EXPECT_TRUE( ProcessHandler::frameRangeArgument(-5, 10, 1).isEmpty() );
    EXPECT_TRUE( ProcessHandler::frameRangeArgument(10, 5, 1).isEmpty() );
    EXPECT_TRUE( ProcessHandler::frameRangeArgument(1, 10, 0).isEmpty() );
    const QStringList args = ProcessHandler::processArguments("Write1", QString::fromUtf8("pipe"), project, false, 0,
                                                              QString::fromUtf8("3-250:2") );
    ASSERT_GE( args.size(), 2 );
    EXPECT_EQ( project, args[args.size() - 2] );
    EXPECT_EQ( QString::fromUtf8("3-250:2"), args.back() );
}

// What the main process (ProcessHandler) does with the pipes of a background render process, on another thread:
// accept the output pipe of the ProcessInputChannel, connect to its input server when it gives its name, and read
// the messages. The render threads of the background process write them with writeToOutputChannel().
TEST(ProcessInputChannel, MessagesFromRenderThreads)
{
    const int nThreads = 4;
    const int nMessages = 50;
    const QString serverName = QString::fromUtf8("NatronProcessInputChannelTest_%1").arg( QCoreApplication::applicationPid() );
    QtMessageRecorder recorder;

    // written by the main process thread, read after it has been joined
    bool gotServerName = false;
    bool inputConnected = false;
    std::vector<std::string> received;
    std::promise<bool> listening;
    std::future<bool> isListening = listening.get_future();
    {
        // a hang (on Windows, destroying the sockets of the channel waited forever for a read that Qt 5 completes
        // only on the thread that started it) aborts the Tests binary after 60 s, naming this test, instead of
        // running until the ctest timeout
        Watchdog watchdog("ProcessInputChannel.MessagesFromRenderThreads");
        JoiningQThread mainProcess([&]() {
            QLocalServer::removeServer(serverName); // left by a crashed run (Unix)
            QLocalServer server;
            const bool ok = server.listen(serverName);
            listening.set_value(ok);
            if ( !ok || !server.waitForNewConnection(10000) ) {
                return;
            }
            QLocalSocket* output = server.nextPendingConnection(); // a child of server
            QLocalSocket input;
            QElapsedTimer timer;
            timer.start();
            // until all the messages arrived, the channel closed its pipe, or 30 s
            while ( (int)received.size() < nThreads * nMessages && timer.elapsed() < 30000 ) {
                if ( !output->canReadLine() && !output->waitForReadyRead(100) ) {
                    if ( (output->state() != QLocalSocket::ConnectedState) && !output->canReadLine() ) {
                        break;
                    }
                    continue;
                }
                while ( output->canReadLine() ) {
                    std::string line = QString::fromUtf8( output->readLine() ).trimmed().toStdString();
                    if (line.compare(0, std::strlen(kBgProcessServerCreatedShort), kBgProcessServerCreatedShort) == 0) {
                        gotServerName = true;
                        input.connectToServer( QString::fromStdString( line.substr( std::strlen(kBgProcessServerCreatedShort) ) ) );
                        inputConnected = input.waitForConnected(5000);
                    } else {
                        received.push_back(line);
                    }
                }
            }
        });
        ASSERT_TRUE( isListening.get() ) << "QLocalServer::listen(" << serverName.toStdString() << ") failed";

        {
            // connects its output pipe and waits (at most 5 s) for the main process to connect to its input server
            ProcessInputChannel channel(serverName);
            std::vector<std::unique_ptr<JoiningThread> > writers;
            for (int t = 0; t < nThreads; ++t) {
                writers.emplace_back( new JoiningThread([&, t]() {
                    for (int i = 0; i < nMessages; ++i) {
                        channel.writeToOutputChannel( QString::fromUtf8("message %1 %2").arg(t).arg(i) );
                    }
                }) );
            }
            writers.clear(); // join
        } // the destructor sends the pending messages and closes the pipes
    } // join

    EXPECT_TRUE(gotServerName) << "the channel did not send the name of its input server";
    EXPECT_TRUE(inputConnected) << "could not connect to the input server of the channel";
    std::set<std::string> unique( received.begin(), received.end() );
    EXPECT_EQ( (std::size_t)(nThreads * nMessages), received.size() );
    EXPECT_EQ( received.size(), unique.size() ) << "a message arrived twice";
    for (int t = 0; t < nThreads; ++t) {
        for (int i = 0; i < nMessages; ++i) {
            EXPECT_EQ( 1u, unique.count( "message " + std::to_string(t) + ' ' + std::to_string(i) ) ) << "message " << t << ' ' << i;
        }
    }
    for (const std::string& message : recorder.messages()) {
        EXPECT_EQ(std::string::npos, message.find("another thread")) << message;
        EXPECT_EQ(std::string::npos, message.find("Cannot queue arguments")) << message;
        EXPECT_EQ(std::string::npos, message.find("QSocketNotifier")) << message;
    }
}

// Regression test for #2095 (https://github.com/NatronGitHub/Natron/issues/2095): an unknown message on the input
// pipe of a background render process threw an exception that nothing caught, on the thread of the channel, which
// terminated the process. It is logged and ignored, and the channel goes on: two unknown messages sent in one write
// are both logged (the channel reads every line that arrived), then a message written to the output pipe arrives.
TEST(ProcessInputChannel, UnknownMessageIsIgnored)
{
    const QString serverName = QString::fromUtf8("NatronProcessInputChannelUnknownTest_%1").arg( QCoreApplication::applicationPid() );
    const char* const unknownMessages[] = { "an unknown message 1", "an unknown message 2" };
    const std::string afterMessage = "after the unknown message";

    // written by the main process thread, read after it has been joined (or when written is ready)
    bool inputConnected = false;
    bool gotAfterMessage = false;
    std::promise<bool> listening;
    std::future<bool> isListening = listening.get_future();
    std::promise<bool> written; // the main process wrote the unknown messages
    std::future<bool> isWritten = written.get_future();
    bool sent = false; // the main process wrote the unknown messages
    std::string logged; // what the channel wrote to stderr
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    {
        Watchdog watchdog("ProcessInputChannel.UnknownMessageIsIgnored");
        JoiningQThread mainProcess([&]() {
            QLocalServer::removeServer(serverName); // left by a crashed run (Unix)
            QLocalServer server;
            const bool ok = server.listen(serverName);
            listening.set_value(ok);
            if ( !ok || !server.waitForNewConnection(10000) ) {
                written.set_value(false);

                return;
            }
            QLocalSocket* output = server.nextPendingConnection(); // a child of server
            QLocalSocket input;
            bool reported = false; // written is set once
            QElapsedTimer timer;
            timer.start();
            // until the message written after the unknown one arrived, the channel closed its pipe, or 30 s
            while ( !gotAfterMessage && timer.elapsed() < 30000 ) {
                if ( !output->canReadLine() && !output->waitForReadyRead(100) ) {
                    if ( (output->state() != QLocalSocket::ConnectedState) && !output->canReadLine() ) {
                        break;
                    }
                    continue;
                }
                while ( output->canReadLine() ) {
                    std::string line = QString::fromUtf8( output->readLine() ).trimmed().toStdString();
                    if (line.compare(0, std::strlen(kBgProcessServerCreatedShort), kBgProcessServerCreatedShort) == 0) {
                        input.connectToServer( QString::fromStdString( line.substr( std::strlen(kBgProcessServerCreatedShort) ) ) );
                        inputConnected = input.waitForConnected(5000);
                        bool wrote = false;
                        if (inputConnected) {
                            // in one write: the channel must read both lines
                            input.write( QByteArray(unknownMessages[0]) + '\n' + unknownMessages[1] + '\n' );
                            wrote = input.waitForBytesWritten(5000);
                        }
                        if (!reported) {
                            written.set_value(wrote);
                            reported = true;
                        }
                    } else if (line == afterMessage) {
                        gotAfterMessage = true;
                    }
                }
            }
            if (!reported) {
                written.set_value(false); // no name of the input server
            }
        });
        ASSERT_TRUE( isListening.get() ) << "QLocalServer::listen(" << serverName.toStdString() << ") failed";

        {
            StderrToFile stderrFile( tmpDir.filePath( QString::fromUtf8("stderr.txt") ).toStdString() );
            ASSERT_TRUE( stderrFile.redirected() );
            // connects its output pipe and waits (at most 5 s) for the main process to connect to its input server
            ProcessInputChannel channel(serverName);
            sent = isWritten.wait_for( std::chrono::seconds(15) ) == std::future_status::ready && isWritten.get();
            // until the channel logged both messages (before the fix, the process terminated at the first), at most 10 s
            const std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            for (;; ) {
                logged = stderrFile.contents();
                const bool both = (logged.find(unknownMessages[0]) != std::string::npos) &&
                                  (logged.find(unknownMessages[1]) != std::string::npos);
                if ( both || !sent || (std::chrono::steady_clock::now() >= end) ) {
                    break;
                }
                std::this_thread::sleep_for( std::chrono::milliseconds(10) );
            }
            channel.writeToOutputChannel( QString::fromStdString(afterMessage) );
        } // the destructor sends the pending messages and closes the pipes; then stderr is restored
    } // join

    EXPECT_TRUE(inputConnected) << "could not connect to the input server of the channel";
    EXPECT_TRUE(sent) << "could not write the unknown messages to the input pipe of the channel";
    for (const char* message : unknownMessages) {
        EXPECT_NE( std::string::npos, logged.find(message) ) << "the channel did not log \"" << message << "\": " << logged;
    }
    EXPECT_TRUE(gotAfterMessage) << "the message written after the unknown one did not arrive";
}

// Regression test for #2055 (https://github.com/NatronGitHub/Natron/issues/2055): the abort message that the main
// process writes to the input pipe of a background render process (ProcessHandler::onProcessCanceled()) must reach
// the channel, which aborts the render. On Windows with Qt 5, a pipe read completes only on the thread that started
// it: with the input pipe accepted on another thread than the one of the channel, the message never arrived, and
// the abort from the GUI was ignored (fixed by af290a333, #2031).
TEST(ProcessInputChannel, AbortMessageArrives)
{
    const QString serverName = QString::fromUtf8("NatronProcessInputChannelAbortTest_%1").arg( QCoreApplication::applicationPid() );

    // written by the main process thread, read after it has been joined (or when written is ready)
    bool inputConnected = false;
    std::promise<bool> listening;
    std::future<bool> isListening = listening.get_future();
    std::promise<bool> written; // the main process wrote the abort message
    std::future<bool> isWritten = written.get_future();
    std::promise<void> received; // the channel got the message (or the test gave up): the main process may return
    std::shared_future<void> isReceived = received.get_future().share();
    bool sent = false;
    bool aborted = false;
    {
        Watchdog watchdog("ProcessInputChannel.AbortMessageArrives");
        JoiningQThread mainProcess([&]() {
            QLocalServer::removeServer(serverName); // left by a crashed run (Unix)
            QLocalServer server;
            const bool ok = server.listen(serverName);
            listening.set_value(ok);
            if ( !ok || !server.waitForNewConnection(10000) ) {
                written.set_value(false);

                return;
            }
            QLocalSocket* output = server.nextPendingConnection(); // a child of server
            QLocalSocket input;
            bool wrote = false;
            QElapsedTimer timer;
            timer.start();
            // until the channel gave the name of its input server, or 30 s
            bool gotServerName = false;
            while ( !gotServerName && timer.elapsed() < 30000 ) {
                if ( !output->canReadLine() && !output->waitForReadyRead(100) ) {
                    if ( (output->state() != QLocalSocket::ConnectedState) && !output->canReadLine() ) {
                        break;
                    }
                    continue;
                }
                while ( !gotServerName && output->canReadLine() ) {
                    std::string line = QString::fromUtf8( output->readLine() ).trimmed().toStdString();
                    if (line.compare(0, std::strlen(kBgProcessServerCreatedShort), kBgProcessServerCreatedShort) == 0) {
                        gotServerName = true;
                        input.connectToServer( QString::fromStdString( line.substr( std::strlen(kBgProcessServerCreatedShort) ) ) );
                        inputConnected = input.waitForConnected(5000);
                        if (inputConnected) {
                            // what ProcessHandler::onProcessCanceled() writes
                            input.write( QByteArray(kAbortRenderingStringShort) + '\n' );
                            wrote = input.waitForBytesWritten(5000);
                        }
                    }
                }
            }
            written.set_value(wrote);
            // the pipes stay open while the render runs, as in the main process: until the channel got the message
            isReceived.wait_for( std::chrono::seconds(15) );
        });
        ASSERT_TRUE( isListening.get() ) << "QLocalServer::listen(" << serverName.toStdString() << ") failed";

        {
            // connects its output pipe and waits (at most 5 s) for the main process to connect to its input server
            ProcessInputChannel channel(serverName);
            sent = isWritten.wait_for( std::chrono::seconds(15) ) == std::future_status::ready && isWritten.get();
            // until the channel got the message, at most 10 s
            const std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            while ( sent && !channel.isAbortReceived() && (std::chrono::steady_clock::now() < end) ) {
                std::this_thread::sleep_for( std::chrono::milliseconds(10) );
            }
            aborted = channel.isAbortReceived();
            received.set_value();
        } // the destructor closes the pipes
    } // join

    EXPECT_TRUE(inputConnected) << "could not connect to the input server of the channel";
    EXPECT_TRUE(sent) << "could not write the abort message to the input pipe of the channel";
    EXPECT_TRUE(aborted) << "the abort message written to the input pipe did not arrive";
}

// The input server of the channel doesn't depend on the current folder, where no file can be created here (it was
// removed): the main process connects to it
TEST(ProcessInputChannel, InputPipeWithoutWritableCurrentFolder)
{
#ifdef Q_OS_WIN
    GTEST_SKIP() << "Windows: the current folder can't be removed, and the named pipes are in no folder";
#endif
    const QString serverName = QString::fromUtf8("NatronProcessInputChannelNoCwdTest_%1").arg( QCoreApplication::applicationPid() );
    const std::string last = "after the input pipe";
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString removed = tmpDir.filePath( QString::fromUtf8("removed") );
    ASSERT_TRUE( QDir().mkdir(removed) );

    MainProcessPipes pipes; // written by the main process thread, read after it has been joined
    std::promise<bool> listening;
    std::future<bool> isListening = listening.get_future();
    {
        Watchdog watchdog("ProcessInputChannel.InputPipeWithoutWritableCurrentFolder");
        ScopedCurrentFolder currentFolder(removed);
        ASSERT_TRUE( currentFolder.ok() );
        ASSERT_TRUE( QDir().rmdir(removed) );
        JoiningQThread mainProcess([&]() {
            mainProcessPipes(serverName, last, &listening, &pipes);
        });
        ASSERT_TRUE( isListening.get() ) << "QLocalServer::listen(" << serverName.toStdString() << ") failed";
        {
            // connects its output pipe and waits (at most 5 s) for the main process to connect to its input server
            ProcessInputChannel channel(serverName);
            channel.writeToOutputChannel( QString::fromStdString(last) );
        } // the destructor sends the pending messages and closes the pipes
    } // join

    EXPECT_TRUE(pipes.gotServerName) << "the channel did not name its input server";
    EXPECT_TRUE(pipes.inputConnected) << "could not connect to the input server of the channel";
    EXPECT_TRUE(pipes.gotLast) << "the message written after the input pipe was created did not arrive";
}

// Without an input server (here: TMPDIR, where it is created on Unix, is missing), the channel says so, names no
// server to the main process, and its output pipe still works
TEST(ProcessInputChannel, NoInputPipeWithoutTempFolder)
{
#ifdef Q_OS_WIN
    GTEST_SKIP() << "Windows: the named pipes are in no folder";
#endif
    const std::string last = "after the missing input pipe";
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    // the server of the main process at an absolute path, which TMPDIR doesn't change
    const QString serverName = tmpDir.filePath( QString::fromUtf8("main") );

    MainProcessPipes pipes; // written by the main process thread, read after it has been joined
    std::promise<bool> listening;
    std::future<bool> isListening = listening.get_future();
    std::string logged; // what the channel wrote to stderr
    {
        Watchdog watchdog("ProcessInputChannel.NoInputPipeWithoutTempFolder");
        JoiningQThread mainProcess([&]() {
            mainProcessPipes(serverName, last, &listening, &pipes);
        });
        ASSERT_TRUE( isListening.get() ) << "QLocalServer::listen(" << serverName.toStdString() << ") failed";
        {
            StderrToFile stderrFile( tmpDir.filePath( QString::fromUtf8("stderr.txt") ).toStdString() );
            ASSERT_TRUE( stderrFile.redirected() );
            {
                ScopedEnv tmpdir( "TMPDIR", tmpDir.filePath( QString::fromUtf8("missing") ).toUtf8().constData() );
                ProcessInputChannel channel(serverName);
                channel.writeToOutputChannel( QString::fromStdString(last) );
            } // the destructor sends the pending messages and closes the pipes
            logged = stderrFile.contents();
        } // stderr is restored
    } // join

    EXPECT_FALSE(pipes.gotServerName) << "the channel named an input server that does not listen";
    EXPECT_TRUE(pipes.gotLast) << "the message written by the channel did not arrive";
    EXPECT_NE( std::string::npos, logged.find("WARNING: cannot create the pipe") ) << "the channel did not say it has no input pipe: " << logged;
}
