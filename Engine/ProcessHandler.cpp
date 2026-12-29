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

#include "ProcessHandler.h"

#include <cassert>
#include <optional>
#include <stdexcept>

#include <QtGlobal> // for Q_OS_*
#include <QProcess>
#include <QLocalServer>
#include <QLocalSocket>
#include <QCoreApplication>
#include <QRandomGenerator>
#include <QWaitCondition>
#include <QMutex>
#include <QDir>
#include <QDebug>

#ifdef DEBUG
#include "Global/FloatingPointExceptions.h"
#endif
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Node.h"
#include "Engine/OutputEffectInstance.h"
#include "Engine/RenderScale.h"
#include "Engine/Settings.h"

NATRON_NAMESPACE_ENTER

namespace {
// why a pipe could not be created
struct PipeError
{
    QString location; // where the pipe would be
    QString reason;
};

// Makes server listen on a new pipe, which no other local server has: on Unix, a socket in QDir::tempPath(), which
// only this user may connect to; on Windows, a named pipe. Returns why it can't, if it can't.
std::optional<PipeError>
listenOnNewPipe(QLocalServer* server)
{
    // 64 random bits: a short name, since a socket path has at most 103 bytes on macOS (107 on Linux)
    const QString name = QString::fromUtf8(NATRON_APPLICATION_NAME) + QLatin1Char('-') +
                         QString::number(QRandomGenerator::system()->generate64(), 16).rightJustified( 16, QLatin1Char('0') );

    server->setSocketOptions(QLocalServer::UserAccessOption);
#if defined(Q_OS_WIN)
    const QString location = QString::fromUtf8("\\\\.\\pipe\\") + name;
    if ( server->listen(name) ) {
        return std::nullopt;
    }
#else
    // QDir::tempPath() is empty when TMPDIR names a missing folder, and QLocalServer would then put a socket of a
    // relative name at the root of the file system: the absolute name keeps the socket in the temporary folder
    const QString folder = QDir::tempPath();
    if ( folder.isEmpty() ) {
        return PipeError{ QString::fromLocal8Bit( qgetenv("TMPDIR") ) + QLatin1Char('/') + name,
                          QCoreApplication::translate("ProcessHandler", "the temporary folder does not exist") };
    }
    const QString location = folder + QLatin1Char('/') + name;
    if ( server->listen(location) ) {
        return std::nullopt;
    }
#endif

    return PipeError{ QDir::toNativeSeparators(location), server->errorString() };
}
} // anonymous namespace

QStringList
ProcessHandler::processArguments(const std::string& writerScriptName,
                                 const QString& ipcPipe,
                                 const QString& projectPath,
                                 bool testMode,
                                 unsigned int mipMapLevel,
                                 const QString& frameRange)
{
    QStringList args;

    args << QString::fromUtf8("-b") << QString::fromUtf8("-w") << QString::fromUtf8( writerScriptName.c_str() );
    args << QString::fromUtf8("--IPCpipe") << ipcPipe;
    // the render uses the disk caches of this process, wherever they come from (--cache-dir, NATRON_DISK_CACHE_PATH,
    // the "Disk cache path" preference, which the render may read with another value, or the default folder) (#2276)
    args << QString::fromUtf8("--cache-dir") << appPTR->getDiskCacheLocation();
    // the project saved for this render has the nodes that this session loaded as placeholders (#2134): load them as
    // placeholders too, so that the nodes that don't need them still render
    args << QString::fromUtf8("--missing-plugins") << QString::fromUtf8("placeholder");
    if (testMode) {
        // a GUI test (Natron --test, which implies --no-settings) renders with the default settings in this process
        // and in its render processes, which neither read nor write the user's settings (#2974)
        args << QString::fromUtf8("--no-settings");
    }
    if (mipMapLevel != 0) {
        // the render scale of App.render() in this process
        args << QString::fromUtf8("--render-scale") << QString::number( RenderScale::fromMipmapLevel(mipMapLevel).toOfxPointD().x );
    }
    args << projectPath;
    if ( !frameRange.isEmpty() ) {
        // the frames of App.render(), or of a restart of the Progress panel, not the frame range of the writer; after
        // the project, where a frame range is never taken as an output file name
        args << frameRange;
    }

    return args;
}

QString
ProcessHandler::frameRangeArgument(int firstFrame,
                                   int lastFrame,
                                   int frameStep)
{
    // "-5-10" is not a frame range of the command line
    if ( (firstFrame < 0) || (lastFrame < firstFrame) || (frameStep < 1) ) {
        return QString();
    }

    return QString::fromUtf8("%1-%2:%3").arg(firstFrame).arg(lastFrame).arg(frameStep);
}

ProcessHandler::ProcessHandler(const QString & projectPath,
                               OutputEffectInstance* writer,
                               int firstFrame,
                               int lastFrame,
                               int frameStep,
                               unsigned int mipMapLevel)
    : _process(new QProcess)
    , _writer(writer)
    , _writerScriptName( writer->getScriptName_mt_safe() )
    , _ipcServer(0)
    , _bgProcessOutputSocket(0)
    , _bgProcessInputSocket(0)
    , _earlyCancel(false)
    , _processLog()
    , _processArgs()
{
    ///setup the server used to listen the output of the background process
    _ipcServer = new QLocalServer();
    QObject::connect( _ipcServer, SIGNAL(newConnection()), this, SLOT(onNewConnectionPending()) );
    if ( const std::optional<PipeError> error = listenOnNewPipe(_ipcServer) ) {
        // the render could neither report its progress nor be cancelled: startProcess() reports it and does not start it
        _ipcError = tr("Cannot create the pipe %1 to communicate with the render process: %2").arg(error->location, error->reason);
        _processLog.append( _ipcError + QLatin1Char('\n') );
    }

    _processArgs = processArguments( _writerScriptName, _ipcServer->fullServerName(), projectPath, appPTR->isTestMode(), mipMapLevel,
                                     frameRangeArgument(firstFrame, lastFrame, frameStep) );

    ///connect the useful slots of the process
    QObject::connect( _process, SIGNAL(readyReadStandardOutput()), this, SLOT(onStandardOutputBytesWritten()) );
    QObject::connect( _process, SIGNAL(readyReadStandardError()), this, SLOT(onStandardErrorBytesWritten()) );
    // errorOccurred(): QProcess::error(QProcess::ProcessError) is obsolete in Qt 5 and removed in Qt 6
    QObject::connect( _process, SIGNAL(errorOccurred(QProcess::ProcessError)), this, SLOT(onProcessError(QProcess::ProcessError)) );
    QObject::connect( _process, SIGNAL(finished(int,QProcess::ExitStatus)), this, SLOT(onProcessEnd(int,QProcess::ExitStatus)) );


    ///start the process
    _processLog.push_back( tr("Starting background rendering: %1 %2")
                           .arg( QCoreApplication::applicationFilePath() )
                           .arg( _processArgs.join( QString::fromUtf8(" ") ) ) );
}

ProcessHandler::~ProcessHandler()
{
    Q_EMIT deleted();

    if (_ipcServer) {
        _ipcServer->close();
        delete _ipcServer;
    }
    if (_bgProcessInputSocket) {
        _bgProcessInputSocket->close();
        delete _bgProcessInputSocket;
    }
    if (_process) {
        // close() kills a process that is still running and emits finished() from here: onProcessEnd() would
        // then emit processFinished() from this destructor, and AppInstance::startNextQueuedRender() would
        // destroy this object a second time (crash when quitting during a render in a separate process).
        QObject::disconnect(_process, 0, this, 0);
        _process->close();
        delete _process;
    }
}

void
ProcessHandler::startProcess()
{
    if ( !_ipcServer->isListening() ) {
        Dialogs::errorDialog( _writerScriptName, _ipcError.toStdString() );
        endRenderNotStarted();

        return;
    }
    // the render process re-opens the saved project: it renders with the configuration of the nodes of this process
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    Settings::setOcioOfRenderProcess(&env);
    _process->setProcessEnvironment(env);
    _process->start(QCoreApplication::applicationFilePath(), _processArgs);
}

const QString &
ProcessHandler::getProcessLog() const
{
    return _processLog;
}

void
ProcessHandler::onNewConnectionPending()
{
    ///accept only 1 connection!
    if (_bgProcessOutputSocket) {
        return;
    }

    _bgProcessOutputSocket = _ipcServer->nextPendingConnection();

    QObject::connect( _bgProcessOutputSocket, SIGNAL(readyRead()), this, SLOT(onDataWrittenToSocket()) );
}

void
ProcessHandler::onDataWrittenToSocket()
{
    ///always running in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    // the background process sends its messages in batches (#1887): one readyRead() may bring several lines, and
    // the end of a line may come with the next readyRead()
    while ( _bgProcessOutputSocket->canReadLine() ) {
        QString str = QString::fromUtf8( _bgProcessOutputSocket->readLine() );
        while ( str.endsWith( QLatin1Char('\n') ) ) {
            str.chop(1);
        }
        onMessageReceived(str);
    }
}

void
ProcessHandler::onMessageReceived(QString str)
{
    _processLog.append( QString::fromUtf8("Message received: ") + str + QLatin1Char('\n') );
    if ( str.startsWith( QString::fromUtf8(kFrameRenderedStringShort) ) ) {
        str = str.remove( QString::fromUtf8(kFrameRenderedStringShort) );

        double progressPercent = 0.;
        int foundProgress = str.lastIndexOf( QString::fromUtf8(kProgressChangedStringShort) );
        if (foundProgress != -1) {
            QString progressStr = str.mid(foundProgress);
            progressStr.remove( QString::fromUtf8(kProgressChangedStringShort) );
            progressPercent = progressStr.toDouble();
            str = str.mid(0, foundProgress);
        }
        if ( !str.isEmpty() ) {
            //The report does not have extended timer infos
            Q_EMIT frameRendered(str.toInt(), progressPercent);
        }
    } else if ( str.startsWith( QString::fromUtf8(kRenderingFinishedStringShort) ) ) {
        ///don't do anything
    } else if ( str.startsWith( QString::fromUtf8(kBgProcessServerCreatedShort) ) ) {
        str = str.remove( QString::fromUtf8(kBgProcessServerCreatedShort) );
        ///the bg process wants us to create the pipe for its input
        if (!_bgProcessInputSocket) {
            _bgProcessInputSocket = new QLocalSocket();
            QObject::connect( _bgProcessInputSocket, SIGNAL(connected()), this, SLOT(onInputPipeConnectionMade()) );
            _bgProcessInputSocket->connectToServer(str, QLocalSocket::ReadWrite);
        }
    } else if ( str.startsWith( QString::fromUtf8(kRenderingStartedShort) ) ) {
        ///if the user pressed cancel prior to the pipe being created, wait for it to be created and send the abort
        ///message right away
        if (_earlyCancel) {
            _bgProcessInputSocket->waitForConnected(5000);
            _earlyCancel = false;
            onProcessCanceled();
        }
    } else {
        _processLog.append( QString::fromUtf8("Error: Unable to interpret message.\n") );
        throw std::runtime_error("ProcessHandler::onDataWrittenToSocket() received erroneous message");
    }
}

void
ProcessHandler::onInputPipeConnectionMade()
{
    ///always running in the main thread
    assert( QThread::currentThread() == qApp->thread() );

    _processLog.append( QString::fromUtf8("The input channel (the one the bg process listens to) was successfully created and connected.\n") );
}

void
ProcessHandler::onStandardOutputBytesWritten()
{
    QString str = QString::fromUtf8( _process->readAllStandardOutput().data() );

#ifdef DEBUG
    qDebug() << "Message(stdout):" << str;
#endif
    _processLog.append(QString::fromUtf8("Message(stdout): ") + str);
}

void
ProcessHandler::onStandardErrorBytesWritten()
{
    QString str = QString::fromUtf8( _process->readAllStandardError().data() );

#ifdef DEBUG
    qDebug() << "Message(stderr):" << str;
#endif
    _processLog.append(QString::fromUtf8("Error(stderr): ") + str);
}

void
ProcessHandler::onProcessCanceled()
{
    Q_EMIT processCanceled();

    if (!_bgProcessInputSocket) {
        _earlyCancel = true;
    } else {
        _bgProcessInputSocket->write( ( QString::fromUtf8(kAbortRenderingStringShort) + QLatin1Char('\n') ).toUtf8() );
        _bgProcessInputSocket->flush();
    }
}

void
ProcessHandler::onProcessError(QProcess::ProcessError err)
{
    if (err == QProcess::FailedToStart) {
        Dialogs::errorDialog( _writerScriptName, tr("The render process failed to start.").toStdString() );
        // QProcess emits finished() only for a process that started
        endRenderNotStarted();
    } else if (err == QProcess::Crashed) {
        //@TODO: find out a way to get the backtrace
    }
}

void
ProcessHandler::endRenderNotStarted()
{
    // Ends the render, else it would stay active forever (app.waitForRenders(), the renders queued behind it, the
    // Progress panel task, #1596). Queued: the slots may destroy this object (and its QProcess, which may still be
    // emitting errorOccurred()), and QProcess::start() may emit it synchronously, from inside AppInstance's render
    // queue, which also calls startProcess().
    QMetaObject::invokeMethod(this, [this]() {
        Q_EMIT processFinished(1);
    }, Qt::QueuedConnection);
}

void
ProcessHandler::onProcessEnd(int exitCode,
                             QProcess::ExitStatus stat)
{
    int returnCode = 0;

    if (stat == QProcess::CrashExit) {
        returnCode = 2;
    } else if (exitCode == 1) {
        returnCode = 1;
    }
    Q_EMIT processFinished(returnCode);
}

ProcessInputChannel::ProcessInputChannel(const QString & mainProcessServerName)
    : QThread()
    , _mainProcessServerName(mainProcessServerName)
    , _backgroundOutputPipe(0)
    , _backgroundIPCServer(0)
    , _backgroundInputPipe(0)
    , _outputMutex()
    , _outputCond()
    , _pendingOutput()
    , _initialized(false)
    , _mustQuit(false)
    , _abortReceived(false)
{
    // The sockets are created, used and destroyed by run() only, on this thread (#1887): a QLocalSocket must only be
    // used from its own thread (writing the output pipe from the render threads made Qt warn, e.g. "QSocketNotifier:
    // Socket notifiers cannot be enabled or disabled from another thread", "Cannot queue arguments of type
    // 'QAbstractSocket::SocketState'", and may crash), and on Windows Qt 5 completes the reads of a pipe only on
    // the thread that started them: a socket created on the main thread and moved to this one never gets its
    // input, and its destruction there waits forever for its pending read.
    start();
    // as before, return once the pipes are connected (or the main process failed to answer in time)
    QMutexLocker l(&_outputMutex);
    while (!_initialized) {
        _outputCond.wait( l.mutex() );
    }
}

ProcessInputChannel::~ProcessInputChannel()
{
    // Tell run() to return, and wait until the thread is finished, so that the QThread can be
    // destroyed (else Qt aborts with "QThread: Destroyed while thread is still running").
    {
        QMutexLocker l(&_outputMutex);
        _mustQuit = true;
    }
    _outputCond.wakeAll();
    wait();

    // already destroyed by run(), unless the thread did not run
    delete _backgroundIPCServer;
    delete _backgroundOutputPipe;
}

void
ProcessInputChannel::writeToOutputChannel(const QString & message)
{
    // run() writes it to the output pipe, on the thread of the socket (#1887)
    {
        QMutexLocker l(&_outputMutex);
        _pendingOutput.append( ( message + QLatin1Char('\n') ).toUtf8() );
    }
    _outputCond.wakeAll();
}

void
ProcessInputChannel::sendPendingOutput()
{
    const int timeoutMs = 5000; // for each part of the output: the main process stopped reading the pipe
    assert(QThread::currentThread() == this);
    QByteArray output;
    {
        QMutexLocker l(&_outputMutex);
        output.swap(_pendingOutput);
    }
    if ( !output.isEmpty() ) {
        _backgroundOutputPipe->write(output);
    }
    // no event loop on this thread: write the buffer to the pipe here (returns at once if it is not connected)
    while ( _backgroundOutputPipe->bytesToWrite() > 0 && _backgroundOutputPipe->waitForBytesWritten(timeoutMs) ) {
    }
}

bool
ProcessInputChannel::onInputChannelMessageReceived()
{
    // every complete line: several messages may arrive at once
    while ( _backgroundInputPipe->canReadLine() ) {
        QString str = QString::fromUtf8( _backgroundInputPipe->readLine() );

        while ( str.endsWith( QChar::fromLatin1('\n') ) ) {
            str.chop(1);
        }
        if ( str.startsWith( QString::fromUtf8(kAbortRenderingStringShort) ) ) {
            qDebug() << "Aborting render!";
            appPTR->abortAnyProcessing();
            _abortReceived = true;

            return true;
        }
        // the main process only sends the abort message: an unknown one must not terminate the render (#2095)
        std::cerr << "Warning: ignoring an unknown message on the input pipe of the background process: "
                  << str.toStdString() << std::endl;
    }

    return false;
}

void
ProcessInputChannel::run()
{
#ifdef DEBUG
    boost_adaptbx::floating_point::exception_trapping trap(boost_adaptbx::floating_point::exception_trapping::division_by_zero |
                                                           boost_adaptbx::floating_point::exception_trapping::invalid |
                                                           boost_adaptbx::floating_point::exception_trapping::overflow);
#endif
    initialize();
    {
        QMutexLocker l(&_outputMutex);
        _initialized = true;
    }
    _outputCond.wakeAll();

    // Without an input pipe (the main process did not connect to the server in time, see initialize()), or once
    // the abort message was received, this thread only writes the output pipe.
    bool listening = _backgroundInputPipe != 0;
    for (;; ) {
        if (listening) {
            // wakes up every 100 ms to write the pending output (the latency of the progress messages)
            if ( _backgroundInputPipe->waitForReadyRead(100) && onInputChannelMessageReceived() ) {
                qDebug() << "Background process now closing the input channel...";
                listening = false;
            } else if (_backgroundInputPipe->state() != QLocalSocket::ConnectedState) {
                // the main process closed the pipe: waitForReadyRead() would return at once, wait for the output.
                // The lines it wrote before closing it are still read (e.g. an abort sent just before).
                onInputChannelMessageReceived();
                listening = false;
            }
        } else {
            QMutexLocker l(&_outputMutex);
            while ( _pendingOutput.isEmpty() && !_mustQuit ) {
                _outputCond.wait( l.mutex() );
            }
        }
        bool mustQuit;
        {
            QMutexLocker l(&_outputMutex);
            mustQuit = _mustQuit;
        }
        // the messages written before the destructor set _mustQuit are sent before run() returns
        sendPendingOutput();
        if (mustQuit) {
            // the sockets belong to this thread: destroy them here, not in the destructor
            delete _backgroundIPCServer; // and _backgroundInputPipe, its child
            _backgroundIPCServer = 0;
            _backgroundInputPipe = 0;
            delete _backgroundOutputPipe;
            _backgroundOutputPipe = 0;

            return;
        }
    }
}

void
ProcessInputChannel::initialize()
{
    _backgroundOutputPipe = new QLocalSocket();
    _backgroundOutputPipe->connectToServer(_mainProcessServerName, QLocalSocket::ReadWrite);
    std::cout << "Attempting connection to " << _mainProcessServerName.toStdString() << std::endl;

    _backgroundIPCServer = new QLocalServer();
    const std::optional<PipeError> error = listenOnNewPipe(_backgroundIPCServer);
    const bool listening = !error;
    if (error) {
        std::cerr << "WARNING: cannot create the pipe " << error->location.toStdString()
                  << " to receive the messages of the GUI application (" << error->reason.toStdString()
                  << "): canceling this process will not be possible unless it finishes or you kill it." << std::endl;
    }

    if ( !_backgroundOutputPipe->waitForConnected(5000) ) { //< blocking, we wait for the server to respond
        std::cout << "WARNING: The GUI application failed to respond, canceling this process will not be possible"
            " unless it finishes or you kill it." << std::endl;
    } else {
        qDebug() << "The output channel was successfully created and connected.";
    }
    if (listening) {
        // sent now: the main process answers it by connecting to the server
        writeToOutputChannel( QString::fromUtf8(kBgProcessServerCreatedShort) + _backgroundIPCServer->fullServerName() );
    }
    sendPendingOutput();

    ///we wait for the GUI app to connect its socket to this server, we let it 5 sec to reply
    // (the input pipe is a child of the server; null if there is no server, or if the main process did not connect)
    if ( listening && _backgroundIPCServer->waitForNewConnection(5000) ) {
        _backgroundInputPipe = _backgroundIPCServer->nextPendingConnection();
    }
} // ProcessInputChannel::initialize

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_ProcessHandler.cpp"
