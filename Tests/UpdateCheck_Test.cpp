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

// Regression test: the update check at launch (AppInstance::checkForNewVersion()) waits a bounded time, whatever the
// server does (before, only 5 s without any data ended the wait). Here a local server accepts the connection and
// never answers; a server that answers at once ends the wait at once, with an error (404, as the update URL gives
// today) or with a version file, which the check reads (an older version: no dialog).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <memory>
#include <string>

#include <gtest/gtest.h>

#include <QtCore/QElapsedTimer>
#include <QtCore/QString>
#include <QtNetwork/QHostAddress>
#include <QtNetwork/QTcpServer>
#include <QtNetwork/QTcpSocket>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"

NATRON_NAMESPACE_USING

namespace {
QString
localUrl(quint16 port)
{
    return QString::fromUtf8("http://127.0.0.1:%1/LATEST_VERSION.txt").arg(port);
}
} // anonymous namespace

// the server accepts the connection (its pending connection is never read) and never answers
TEST(UpdateCheck, NoAnswerStopsWaitingAtTheTimeout)
{
    QTcpServer server;
    ASSERT_TRUE( server.listen(QHostAddress::LocalHost) );
    QElapsedTimer elapsed;
    elapsed.start();
    EXPECT_FALSE( appPTR->getTopLevelInstance()->checkForNewVersion(localUrl( server.serverPort() ), 300) );
    // well before the 5 s without progress after which FileDownloader aborts
    EXPECT_LT(elapsed.elapsed(), 3000);
}

namespace {
// a local server that answers every request with response, once it has read the request, as an HTTP server does:
// closing a connection with data that was not read resets it (on Windows the request is often there when the
// connection is accepted), and the client then sends its request again, on a new connection; counts the connections
class AnsweringServer
{
public:
    explicit AnsweringServer(const QByteArray& response)
    {
        QObject::connect(&_server, &QTcpServer::newConnection, [this, response]() {
            QTcpSocket* socket = _server.nextPendingConnection();
            ++_connections;
            auto request = std::make_shared<QByteArray>();
            auto answer = [socket, request, response]() {
                // a GET ends with its headers
                if ( request->endsWith("\r\n\r\n") ) {
                    return;
                }
                request->append( socket->readAll() );
                if ( request->endsWith("\r\n\r\n") ) {
                    socket->write(response);
                    socket->disconnectFromHost();
                }
            };
            QObject::connect(socket, &QTcpSocket::readyRead, socket, answer);
            answer(); // (the request may already be there)
        });
    }

    bool listen() { return _server.listen(QHostAddress::LocalHost); }
    quint16 port() const { return _server.serverPort(); }
    int connections() const { return _connections; }

private:
    QTcpServer _server;
    int _connections = 0;
};
} // anonymous namespace

// an answer, here "404 Not Found" as the update URL gives today, ends the wait without the timeout
TEST(UpdateCheck, AnswerEndsTheWait)
{
    AnsweringServer server("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
    ASSERT_TRUE( server.listen() );
    QElapsedTimer elapsed;
    elapsed.start();
    EXPECT_TRUE( appPTR->getTopLevelInstance()->checkForNewVersion(localUrl( server.port() ), 20000) );
    EXPECT_LT(elapsed.elapsed(), 3000);
    EXPECT_EQ( 1, server.connections() );
}

namespace {
// the "INFO:" output of a check that gets the version file of version (in the background, the "New version" dialog
// is printed)
std::string
checkOutputForVersion(const char* version)
{
    const QByteArray file = QByteArray("# Natron version file\n"
                                       "File version: 1\n"
                                       "Software version: ") + version + "\n"
                            "Development status: Release\n"
                            "Build number: 1\n";
    AnsweringServer server( "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: " + QByteArray::number( file.size() ) +
                            "\r\nConnection: close\r\n\r\n" + file );
    if ( !server.listen() ) {
        ADD_FAILURE() << "no local server";

        return std::string();
    }
    testing::internal::CaptureStdout();
    const bool answered = appPTR->getTopLevelInstance()->checkForNewVersion(localUrl( server.port() ), 20000);
    const std::string output = testing::internal::GetCapturedStdout();
    EXPECT_TRUE(answered);
    EXPECT_EQ( 1, server.connections() );

    return output;
}
} // anonymous namespace

// the check reads the version file, while its downloader lives: a newer version is announced, an older one is not
TEST(UpdateCheck, VersionFileIsRead)
{
    const std::string newer = checkOutputForVersion("99.0.0");
    EXPECT_NE(std::string::npos, newer.find("New version") ) << newer;
    EXPECT_NE(std::string::npos, newer.find("99.0.0") ) << newer;
    EXPECT_EQ( std::string(), checkOutputForVersion("0.0.1") );
}
