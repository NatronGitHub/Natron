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

#include "FileDownloader.h"

#include <cassert>
#include <stdexcept>

#include <QTimer>
#include <QAbstractNetworkCache>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

#define NATRON_FILE_DOWNLOAD_HEARBEAT_TIMEOUT_MS 5000

NATRON_NAMESPACE_ENTER

FileDownloader::FileDownloader(const QUrl& imageUrl,
                               bool useNetworkCache,
                               QObject *parent)
    : QObject(parent)
    , m_reply(0)
    , m_WebCtrl(new QNetworkAccessManager)
    , m_DownloadedData(new QByteArray)
    , m_timer( new QTimer() )
{
    m_timer->setInterval(NATRON_FILE_DOWNLOAD_HEARBEAT_TIMEOUT_MS);
    QObject::connect( m_timer.get(), SIGNAL(timeout()), this, SLOT(onTimerTimeout()) );

    connect( m_WebCtrl.get(), SIGNAL(finished(QNetworkReply*)),
             SLOT(fileDownloaded(QNetworkReply*)) );

    QNetworkRequest request(imageUrl);
    // follow redirects (e.g. GitHub's releases/latest/download/), never from https to http; Qt 6's default, not Qt 5's
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    if (!useNetworkCache) {
        request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    }

    m_reply = m_WebCtrl->get(request);
    m_timer->start();
    QObject::connect( m_reply, SIGNAL(downloadProgress(qint64,qint64)), this, SLOT(onDownloadProgress(qint64,qint64)) );
}

FileDownloader::~FileDownloader()
{
    if (m_reply) {
        m_reply->deleteLater();
    }
}

QNetworkReply*
FileDownloader::getReply() const
{
    return m_reply;
}

void
FileDownloader::onTimerTimeout()
{
    if (m_reply) {
        m_reply->abort();
    }
}

void
FileDownloader::onDownloadProgress(qint64 /*bytesReceived*/,
                                   qint64 /*bytesTotal*/)
{
    assert(m_timer);
    m_timer->stop();
    m_timer->start();
}

void
FileDownloader::fileDownloaded(QNetworkReply* pReply)
{
    // an aborted or failed reply has nothing to read (and reading it warns "device not open")
    if (pReply->error() == QNetworkReply::NoError) {
        *m_DownloadedData = pReply->readAll();
    } else {
        m_DownloadedData->clear();
    }
    Q_EMIT downloaded();
}

const QByteArray&
FileDownloader::downloadedData() const
{
    return *m_DownloadedData;
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_FileDownloader.cpp"
