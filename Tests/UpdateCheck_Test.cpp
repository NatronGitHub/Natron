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
// Functional test: the update feeds, LATEST_VERSION.txt (stable releases) and LATEST_WEEKLY-<os>-<arch>.txt (weekly
// builds, read by snapshots of that platform), served by a local server (127.0.0.1 only): the newer of the two is
// offered, none if both are older, and a redirect (as GitHub's releases/latest/download/) is followed.
// VersionFeed.Compare compares builds; VersionFeed.WeeklyPlatform checks the name of the weekly feed of a platform.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <memory>
#include <string>

#include <gtest/gtest.h>

#include <map>

#include <QtCore/QByteArray>
#include <QtCore/QElapsedTimer>
#include <QtCore/QString>
#include <QtCore/QStringList>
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

// a local HTTP server: GET <path> answers the body of files[path], a "302 Found" to redirects[path], else
// "404 Not Found"
class FeedServer
{
public:
    std::map<std::string, QByteArray> files;
    std::map<std::string, std::string> redirects;
    int requests = 0;

    FeedServer()
    {
        // never reachable from another machine
        listening = server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, [this]() {
            while ( server.hasPendingConnections() ) {
                QTcpSocket* socket = server.nextPendingConnection();
                QObject::connect(socket, &QTcpSocket::readyRead, [this, socket]() {
                    if ( !socket->canReadLine() ) {
                        return; // the request line is not all there yet
                    }
                    // "GET /path HTTP/1.1"
                    const QList<QByteArray> request = socket->readLine().trimmed().split(' ');
                    socket->readAll();
                    ++requests;
                    const std::string path = request.size() >= 2 ? request[1].toStdString() : std::string();
                    QByteArray answer;
                    if ( files.count(path) ) {
                        answer = "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: " +
                                 QByteArray::number( files[path].size() ) + "\r\nConnection: close\r\n\r\n" +
                                 files[path];
                    } else if ( redirects.count(path) ) {
                        answer = "HTTP/1.1 302 Found\r\nLocation: " + QByteArray::fromStdString(redirects[path]) +
                                 "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                    } else {
                        answer = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
                    }
                    socket->write(answer);
                    socket->disconnectFromHost();
                });
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
    }

    bool isListening() const { return listening; }

    QString url(const std::string& path) const
    {
        return QString::fromUtf8("http://127.0.0.1:%1%2").arg( server.serverPort() )
               .arg( QString::fromStdString(path) );
    }

private:
    QTcpServer server;
    bool listening = false;
};

// a feed file, as the release and weekly workflows write it (.github/workflows/version_feed.sh)
QByteArray
feed(const char* version,
     const char* status,
     int date,
     const char* commit)
{
    return QByteArray("# Natron update feed\nFile version: 1\nSoftware version: ") + version +
           "\nDevelopment status: " + status + "\nBuild number: 0\nBuild date: " + QByteArray::number(date) +
           "\nGit commit: " + commit + "\n";
}

// a snapshot build of 2.6.0, made on date
VersionFeed
snapshot(int date)
{
    return VersionFeed::parse( feed("2.6.0", "Snapshot", date, "1111111111111111111111111111111111111111") );
}

const char* const stablePath = "/releases/latest/download/LATEST_VERSION.txt";
const char* const weeklyPath = "/releases/download/natron-weekly/LATEST_WEEKLY-Linux-x86_64.txt";

VersionFeed
checkFeeds(const FeedServer& server,
           const VersionFeed& running)
{
    const QStringList urls = { server.url(stablePath), server.url(weeklyPath) };

    return appPTR->getTopLevelInstance()->checkForNewVersion(urls, 20000, running);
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

TEST(VersionFeed, Compare)
{
    const VersionFeed release250 = VersionFeed::parse( feed("2.5.0", "Release", 20230101, "a") );
    const VersionFeed release260 = VersionFeed::parse( feed("2.6.0", "Release", 20261215, "b") );
    ASSERT_TRUE( release250.isValid() );
    ASSERT_TRUE( release260.isValid() );
    EXPECT_EQ(20261215, release260.buildDate);
    EXPECT_EQ( QString::fromUtf8("b"), release260.commit );
    EXPECT_TRUE( release260.isNewerThan(release250) );
    EXPECT_FALSE( release250.isNewerThan(release260) );
    // the feed of a release is the release itself (build number 0, as the release builds)
    EXPECT_EQ(0, release260.buildNumber);
    EXPECT_FALSE( release260.isNewerThan(release260) );
    // RC 2 after RC 1, the release after its RCs
    const VersionFeed rc1 = VersionFeed::parse("File version: 1\nSoftware version: 2.6.0\n"
                                               "Development status: RC\nBuild number: 1\n");
    const VersionFeed rc2 = VersionFeed::parse("File version: 1\nSoftware version: 2.6.0\n"
                                               "Development status: RC\nBuild number: 2\n");
    EXPECT_TRUE( rc2.isNewerThan(rc1) );
    EXPECT_FALSE( rc1.isNewerThan(rc2) );
    EXPECT_TRUE( release260.isNewerThan(rc2) );
    // the release of a snapshot's version, made after it; not one made before it
    EXPECT_TRUE( release260.isNewerThan( snapshot(20261206) ) );
    EXPECT_FALSE( release260.isNewerThan( snapshot(20261220) ) );
    // a snapshot without a date: a release of its version is newer, another snapshot is not
    EXPECT_TRUE( release260.isNewerThan( snapshot(0) ) );
    EXPECT_FALSE( snapshot(20261206).isNewerThan( snapshot(0) ) );
    // the weekly build of the running snapshot (same commit) is not an update
    VersionFeed sameCommit = snapshot(20261213);
    EXPECT_FALSE( sameCommit.isNewerThan( snapshot(20261206) ) );
    sameCommit.commit = QString::fromUtf8("2222222222222222222222222222222222222222");
    EXPECT_TRUE( sameCommit.isNewerThan( snapshot(20261206) ) );
    // not understood
    EXPECT_FALSE( VersionFeed::parse("File version: 1\nSoftware version: 2.6\n").isValid() );
    EXPECT_FALSE( VersionFeed::parse("File version: 0\nSoftware version: 2.6.0\n").isValid() );
    EXPECT_FALSE( VersionFeed::parse("").isValid() );
    EXPECT_FALSE( VersionFeed::parse("File version: 1\nSoftware version: 2.x.0\n"
                                     "Development status: Release\n").isValid() );
    EXPECT_FALSE( VersionFeed::parse("File version: 1\nSoftware version: 2.6.0\nDevelopment status: <b>\n").isValid() );
}

// the stable release is newer than the running snapshot and than the latest weekly build
TEST(UpdateCheck, StableNewer)
{
    FeedServer server;
    ASSERT_TRUE( server.isListening() );
    server.files[stablePath] = feed("2.6.1", "Release", 20270110, "3333333333333333333333333333333333333333");
    server.files[weeklyPath] = feed("2.6.0", "Snapshot", 20261213, "2222222222222222222222222222222222222222");
    const VersionFeed update = checkFeeds( server, snapshot(20261206) );
    ASSERT_TRUE( update.isValid() );
    EXPECT_EQ( QString::fromUtf8("2.6.1"), update.softwareVersion );
    EXPECT_EQ( QString::fromUtf8("Release"), update.devStatus );
    EXPECT_EQ(2, server.requests);
}

// the weekly build is newer than the running snapshot, the stable release is older
TEST(UpdateCheck, WeeklyNewer)
{
    FeedServer server;
    ASSERT_TRUE( server.isListening() );
    server.files[stablePath] = feed("2.5.0", "Release", 20230101, "4444444444444444444444444444444444444444");
    server.files[weeklyPath] = feed("2.6.0", "Snapshot", 20261213, "2222222222222222222222222222222222222222");
    const VersionFeed update = checkFeeds( server, snapshot(20261206) );
    ASSERT_TRUE( update.isValid() );
    EXPECT_EQ( QString::fromUtf8("Snapshot"), update.devStatus );
    EXPECT_EQ(20261213, update.buildDate);
}

// both are older than the running snapshot (or missing): nothing is offered
TEST(UpdateCheck, BothOlder)
{
    FeedServer server;
    ASSERT_TRUE( server.isListening() );
    server.files[stablePath] = feed("2.5.0", "Release", 20230101, "4444444444444444444444444444444444444444");
    server.files[weeklyPath] = feed("2.6.0", "Snapshot", 20261213, "2222222222222222222222222222222222222222");
    EXPECT_FALSE( checkFeeds( server, snapshot(20261220) ).isValid() );
    server.files.clear(); // 404, as LATEST_VERSION.txt before its first release
    EXPECT_FALSE( checkFeeds( server, snapshot(20261220) ).isValid() );
}

// releases/latest/download/ redirects to the asset of the latest release: the check follows it
TEST(UpdateCheck, Redirect)
{
    FeedServer server;
    ASSERT_TRUE( server.isListening() );
    server.redirects[stablePath] = server.url("/releases/download/v2.6.1/LATEST_VERSION.txt").toStdString();
    server.files["/releases/download/v2.6.1/LATEST_VERSION.txt"] =
        feed("2.6.1", "Release", 20270110, "3333333333333333333333333333333333333333");
    const VersionFeed update = checkFeeds( server, snapshot(20261206) );
    ASSERT_TRUE( update.isValid() );
    EXPECT_EQ( QString::fromUtf8("2.6.1"), update.softwareVersion );
    EXPECT_EQ(3, server.requests); // the redirect, the file, the weekly (404)
}

// the weekly feed of a platform has the platform name of its packages (publish_weekly.sh's PLATFORM)
TEST(VersionFeed, WeeklyPlatform)
{
    const struct
    {
        const char* os;
        const char* cpu;
        const char* platform;
    } platforms[] = {
        {"Linux", "x86_64", "Linux-x86_64"},
        {"Linux", "arm64", "Linux-aarch64"},
        {"macOS", "arm64", "macOS-arm64"},
        {"macOS", "x86_64", "macOS-x86_64"},
        {"Windows", "x86_64", "Windows-x86_64"},
        {"Windows", "arm64", "Windows-arm64"},
        {"FreeBSD", "x86_64", ""}, // no weekly package
        {"Linux", "i386", ""},
    };
    for (const auto& p : platforms) {
        EXPECT_EQ( QString::fromUtf8(p.platform),
                   VersionFeed::weeklyPlatform( QString::fromUtf8(p.os), QString::fromUtf8(p.cpu) ) )
                << p.os << " " << p.cpu;
    }
    EXPECT_EQ( QString::fromUtf8("https://github.com/NatronGitHub/Natron/releases/download/natron-weekly/"
                                 "LATEST_WEEKLY-macOS-arm64.txt"),
               VersionFeed::weeklyFeedUrl( QString::fromUtf8("macOS-arm64") ) );
    EXPECT_TRUE( VersionFeed::weeklyFeedUrl( QString() ).isEmpty() );

    // the running build
    const char* expected = "";
#if defined(Q_OS_MACOS) && defined(Q_PROCESSOR_ARM_64)
    expected = "macOS-arm64";
#elif defined(Q_OS_MACOS) && defined(Q_PROCESSOR_X86_64)
    expected = "macOS-x86_64";
#elif defined(Q_OS_WIN) && defined(Q_PROCESSOR_ARM_64)
    expected = "Windows-arm64";
#elif defined(Q_OS_WIN) && defined(Q_PROCESSOR_X86_64)
    expected = "Windows-x86_64";
#elif defined(Q_OS_LINUX) && defined(Q_PROCESSOR_ARM_64)
    expected = "Linux-aarch64";
#elif defined(Q_OS_LINUX) && defined(Q_PROCESSOR_X86_64)
    expected = "Linux-x86_64";
#endif
    EXPECT_EQ( QString::fromUtf8(expected), VersionFeed::weeklyPlatform() );
}
