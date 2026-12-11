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

#include "AboutWindow.h"

#include <stdexcept>

#ifdef __APPLE__
#include <AvailabilityMacros.h> // MAC_OS_X_VERSION_MIN_REQUIRED
#endif

CLANG_DIAG_OFF(deprecated)
#include <QSplitter>
#include <QTextBrowser>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QTabWidget>
#include <QFile>
#include <QItemSelectionModel>
#include <QHeaderView>
#include <QDir>
#include <QSysInfo>
CLANG_DIAG_ON(deprecated)
#include <qhttpserver.h>

#include "Global/GlobalDefines.h"
#include "Global/GitVersion.h"

#include "Engine/AppManager.h"
#include "Engine/GPUContextPool.h"
#include "Engine/Utils.h" // convertFromPlainText

#include "Gui/Button.h"
#include "Gui/Gui.h"
#include "Gui/Label.h"
#include "Gui/TableModelView.h"

#define THIRD_PARTY_LICENSE_DIR_PATH ":"

namespace {
// The compiler and its version, from the compiler's own macros
QString
compilerName()
{
#if defined(__clang__) // before __GNUC__, which clang defines too
    return QString::fromUtf8("Clang version " __clang_version__);
#elif defined(__GNUC__)
    return QString::fromUtf8("GNU C++ version " __VERSION__);
#elif defined(_MSC_FULL_VER)
    return QString::fromUtf8("Microsoft Visual C++ version %1.%2.%3")
           .arg(_MSC_FULL_VER / 10000000)
           .arg( (_MSC_FULL_VER / 100000) % 100, 2, 10, QLatin1Char('0') )
           .arg(_MSC_FULL_VER % 100000);
#else
    return QString::fromUtf8("unknown compiler");
#endif
}
} // anon namespace

NATRON_NAMESPACE_ENTER

AboutWindow::AboutWindow(QWidget* parent)
    : QDialog(parent)
{
    _scale = 1.;

    setWindowTitle( tr("About %1").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    _mainLayout = new QVBoxLayout(this);
    setLayout(_mainLayout);

    _iconLabel = new Label(this);
    _iconLabel->setPixmap( QPixmap( QString::fromUtf8(NATRON_APPLICATION_ICON_PATH) ).scaled(128 * _scale, 128 * _scale) );
    _mainLayout->addWidget(_iconLabel);

    _tabWidget = new QTabWidget(this);
    _mainLayout->addWidget(_tabWidget);

    _buttonContainer = new QWidget(this);
    _buttonLayout = new QHBoxLayout(_buttonContainer);
    _buttonLayout->addStretch();

    _closeButton = new Button(tr("Close"), _buttonContainer);
    QObject::connect( _closeButton, SIGNAL(clicked()), this, SLOT(accept()) );
    _buttonLayout->addWidget(_closeButton);

    _mainLayout->addWidget(_buttonContainer);

    ///filling tabs now

    _aboutText = new QTextBrowser(_tabWidget);
    _aboutText->setOpenExternalLinks(true);
    QString aboutText;
    {
        QString customBuild( QString::fromUtf8(NATRON_CUSTOM_BUILD_USER_NAME) );
        if ( !customBuild.isEmpty() ) {
            aboutText = QString::fromUtf8("<p>%1 custom build for %2 %3.</p>")
                        .arg( QString::fromUtf8(NATRON_APPLICATION_NAME) )
                        .arg(customBuild)
#ifdef DEBUG
                        .arg( QString::fromUtf8("(debug)") );
#else
#ifdef NDEBUG
                        // release with asserts disabled (should be the *real* release)
                        .arg( QString() );
#else
                        // release with asserts enabled
                        .arg( QString::fromUtf8("(opt)") );
#endif
#endif
        } else {
            aboutText = QString::fromUtf8("<p>%1 version %2 %3%4.</p>")
                        .arg( QString::fromUtf8(NATRON_APPLICATION_NAME) )
                        .arg( QString::fromUtf8(NATRON_VERSION_STRING) )
                        .arg( QString::fromUtf8(NATRON_DEVELOPMENT_STATUS) )
#ifdef DEBUG
                        .arg( QString::fromUtf8(" (debug)") );
#else
#ifdef NDEBUG
                        // release with asserts disabled (should be the *real* release)
                        .arg( QString() );
#else
                        // release with asserts enabled
                        .arg( QString::fromUtf8(" (opt)") );
#endif
#endif
        }
    }
    {
        QString licenseStr;
        QFile license( QString::fromUtf8(":LICENSE_SHORT.txt") );
        if ( license.open(QIODevice::ReadOnly | QIODevice::Text) ) {
            licenseStr = NATRON_NAMESPACE::convertFromPlainText(QString::fromUtf8( license.readAll() ), NATRON_NAMESPACE::WhiteSpaceNormal);
            aboutText.append(licenseStr);
        }
    }
    {
        QString endAbout = QString::fromUtf8("<p>%1</p>").arg( tr("See the <a href=\"%2\">%1 website</a> "
                                                                  "for more information on this software.")
                             .arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) // %1
                             .arg( QString::fromUtf8(NATRON_WEBSITE_URL) ) ); // %2
        aboutText.append(endAbout);
    }
    {
        QString argStr = ( QString::fromUtf8("<a href=\"https://github.com/NatronGitHub/Natron/tree/" GIT_COMMIT "\">")
                           + QString::fromUtf8(GIT_COMMIT).mid(0, 7)
                           + QString::fromUtf8("</a>") );
        // The system that the binary was compiled for
#if defined(Q_OS_MACOS)
        // with the oldest macOS version that it runs on (the deployment target)
        QString osVer = QString::fromUtf8("macOS %1").arg(MAC_OS_X_VERSION_MIN_REQUIRED / 10000);
        const unsigned minor = (MAC_OS_X_VERSION_MIN_REQUIRED % 10000) / 100;
        const unsigned patch = MAC_OS_X_VERSION_MIN_REQUIRED % 100;
        if (minor > 0 || patch > 0) {
            osVer += QString::fromUtf8(".%1").arg(minor);
            if (patch > 0) {
                osVer += QString::fromUtf8(".%1").arg(patch);
            }
        }
#elif defined(Q_OS_WIN)
        const QString osVer = QString::fromUtf8("Windows");
#elif defined(Q_OS_LINUX)
        const QString osVer = QString::fromUtf8("Linux");
#elif defined(Q_OS_FREEBSD)
        const QString osVer = QString::fromUtf8("FreeBSD");
#elif defined(Q_OS_NETBSD)
        const QString osVer = QString::fromUtf8("NetBSD");
#elif defined(Q_OS_OPENBSD)
        const QString osVer = QString::fromUtf8("OpenBSD");
#elif defined(Q_OS_UNIX)
        const QString osVer = QString::fromUtf8("Unix");
#else
        const QString osVer = QString::fromUtf8("unknown OS");
#endif
        QString gitStr = QString::fromUtf8("<p>%1</p>").arg(tr("This software was compiled from the source "
                                                               "code branch %1 at version %2 using %3 targeting %4 for %5.")
                                                            .arg( QString::fromUtf8("<a href=\"https://github.com/NatronGitHub/Natron/tree/" GIT_BRANCH "\">" GIT_BRANCH "</a>") ) // %1
                                                            .arg(argStr) // %2
                                                            .arg( compilerName() ) // %3
                                                            .arg( QSysInfo::buildCpuArchitecture() ) // %4
                                                            .arg(osVer) );// %5

        aboutText.append(gitStr);
    }
    if ( !std::string(IO_GIT_COMMIT).empty() ) {
        QString argStr = ( QString::fromUtf8("<a href=\"https://github.com/NatronGitHub/openfx-io/tree/" IO_GIT_COMMIT "\">")
                           + QString::fromUtf8(IO_GIT_COMMIT).mid(0, 7)
                           + QString::fromUtf8("</a>") );
        QString gitStr = QString::fromUtf8("<p>%1</p>").arg(tr("The bundled %1 "
                                                               "plugins were compiled from version %2.")
                                                            .arg(QString::fromUtf8("<a href=\"https://github.com/NatronGitHub/openfx-io\">openfx-io</a>")) //%1
                                                            .arg(argStr));  // %2
        aboutText.append(gitStr);
    }
    if ( !std::string(MISC_GIT_COMMIT).empty() ) {
        QString argStr = ( QString::fromUtf8("<a href=\"https://github.com/NatronGitHub/openfx-misc/tree/" MISC_GIT_COMMIT "\">")
                           + QString::fromUtf8(MISC_GIT_COMMIT).mid(0, 7)
                           + QString::fromUtf8("</a>") );
        QString gitStr = QString::fromUtf8("<p>%1</p>").arg(tr("The bundled %1 "
                                                               "plugins were compiled from version %2.")
                                                            .arg(QString::fromUtf8("<a href=\"https://github.com/NatronGitHub/openfx-misc\">openfx-misc</a>")) //%1
                                                            .arg(argStr));  // %2
        aboutText.append(gitStr);
    }
    if ( !std::string(ARENA_GIT_COMMIT).empty() ) {
        QString argStr = ( QString::fromUtf8("<a href=\"https://github.com/NatronGitHub/openfx-arena/tree/" ARENA_GIT_COMMIT "\">")
                           + QString::fromUtf8(ARENA_GIT_COMMIT).mid(0, 7)
                          + QString::fromUtf8("</a>") );
        QString gitStr = QString::fromUtf8("<p>%1</p>").arg(tr("The bundled %1 "
                                                               "plugins were compiled from version %2.")
                                                            .arg(QString::fromUtf8("<a href=\"https://github.com/NatronGitHub/openfx-arena\">openfx-arena</a>")) //%1
                                                            .arg(argStr));  // %2
        aboutText.append(gitStr);
    }
    if ( !std::string(GMIC_GIT_COMMIT).empty() ) {
        QString argStr = ( QString::fromUtf8("<a href=\"https://github.com/NatronGitHub/openfx-gmic/tree/" GMIC_GIT_COMMIT "\">")
                           + QString::fromUtf8(GMIC_GIT_COMMIT).mid(0, 7)
                          + QString::fromUtf8("</a>") );
        QString gitStr = QString::fromUtf8("<p>%1</p>").arg(tr("The bundled %1 "
                                                               "plugins were compiled from version %2.")
                                                            .arg(QString::fromUtf8("<a href=\"https://github.com/NatronGitHub/openfx-gmic\">openfx-gmic</a>")) //%1
                                                            .arg(argStr));  // %2
        aboutText.append(gitStr);
    }
    const QString status( QString::fromUtf8(NATRON_DEVELOPMENT_STATUS) );
    if ( status == QString::fromUtf8(NATRON_DEVELOPMENT_DEVEL) ) {
        QString toAppend = QString::fromUtf8("<p>%1</p>").arg(tr("Note: This is a development version, which probably contains bugs. "
                                                                 "If you feel like reporting a bug, please do so "
                                                                 "on the %1.")
                                                              .arg( QString::fromUtf8("<a href=\"%1\">%2</a>").arg(QString::fromUtf8(NATRON_ISSUE_TRACKER_URL)).arg(tr("issue tracker")) )); // %1
        aboutText.append(toAppend);
    } else if ( status == QString::fromUtf8(NATRON_DEVELOPMENT_SNAPSHOT) ) {
        QString toAppend = QString::fromUtf8("<p>%1</p>").arg(tr("Note: This is an official snapshot version, compiled on the Natron build "
                                                                 "farm, and it may still contain bugs. If you feel like reporting a bug, please do so "
                                                                 "on the %1.")
                                                              .arg( QString::fromUtf8("<a href=\"%1\">%2</a>").arg(QString::fromUtf8(NATRON_ISSUE_TRACKER_URL)).arg(tr("issue tracker")) )); // %1
        aboutText.append(toAppend);
    } else if ( status == QString::fromUtf8(NATRON_DEVELOPMENT_ALPHA) ) {
        QString toAppend = QString::fromUtf8("<p>%1</p>").arg(tr("Note: This software is currently in alpha version, meaning there are missing features,"
                                                                 " bugs and untested stuffs. If you feel like reporting a bug, please do so "
                                                                 "on the %1.")
                                                              .arg( QString::fromUtf8("<a href=\"%1\">%2</a>").arg(QString::fromUtf8(NATRON_ISSUE_TRACKER_URL)).arg(tr("issue tracker")) )); // %1
        aboutText.append(toAppend);
    } else if ( status == QString::fromUtf8(NATRON_DEVELOPMENT_BETA) ) {
        QString toAppend = QString::fromUtf8("<p>%1</p>").arg(tr("Note: This software is currently under beta testing, meaning there are "
                                                                 " bugs and untested stuffs. If you feel like reporting a bug, please do so "
                                                                 "on the %1.")
                                                              .arg( QString::fromUtf8("<a href=\"%1\">%2</a>").arg(QString::fromUtf8(NATRON_ISSUE_TRACKER_URL)).arg(tr("issue tracker")) )); // %1
        aboutText.append(toAppend);
    } else if ( status == QString::fromUtf8(NATRON_DEVELOPMENT_RELEASE_CANDIDATE) ) {
        QString toAppend = tr("The version of this software is a release candidate, which means it has the potential of becoming "
                                             "the future stable release but might still have some bugs.");
        aboutText.append(toAppend);
    }

    _aboutText->setText(aboutText);
    _tabWidget->addTab( _aboutText, tr("About") );

    _changelogText =  new QTextBrowser(_tabWidget);
    _changelogText->setOpenExternalLinks(true);
    {
        QFile changelogFile( QString::fromUtf8(":CHANGELOG.md") );
        if ( changelogFile.open(QIODevice::ReadOnly | QIODevice::Text) ) {
            _changelogText->setText( QString::fromUtf8( changelogFile.readAll() ) );
        }
    }
    _tabWidget->addTab( _changelogText, tr("Changelog") );

    _libsText = new QTextBrowser(_tabWidget);
    _libsText->setOpenExternalLinks(true);
    updateLibrariesVersions();

    _tabWidget->addTab( _libsText, tr("Libraries") );

    _teamText = new QTextBrowser(_tabWidget);
    _teamText->setOpenExternalLinks(false);
    {
        QFile team_file( QString::fromUtf8(":CONTRIBUTORS.txt") );
        if ( team_file.open(QIODevice::ReadOnly | QIODevice::Text) ) {
            _teamText->setText( QString::fromUtf8( team_file.readAll() ) );
        }
    }
    _tabWidget->addTab( _teamText, tr("Contributors") );

    _licenseText = new QTextBrowser(_tabWidget);
    _licenseText->setOpenExternalLinks(false);
    {
        // The source code is GPL 2.0 or later, the binary packages GPL 3.0 as a whole: show both texts.
        // The same notice is on the licence page of the Windows installer
        // (tools/jenkins/build-Windows-installer.sh) and in README.md: keep them in step.
        QString licenseStr = tr("Natron's source code is licensed under the GNU General Public License, "
                                "version 2 or (at your option) any later version. The binary packages "
                                "distributed by the Natron developers also contain components under the "
                                "GPL 3.0, the LGPL 3.0 and the Apache 2.0 licence, so they are distributed "
                                "under the GPL 3.0 as a whole. Both licences follow: version 2, then version 3.");
        const char* const files[] = { ":LICENSE.txt", ":LICENSE-GPL-3.0.txt" };
        for (const char* fileName : files) {
            QFile license( QString::fromUtf8(fileName) );
            if ( license.open(QIODevice::ReadOnly | QIODevice::Text) ) {
                licenseStr += QString::fromUtf8("\n\n\n") + QString::fromUtf8( license.readAll() );
            }
        }
        _licenseText->setPlainText(licenseStr);
    }
    _tabWidget->addTab( _licenseText, tr("License") );

    QWidget* thirdPartyContainer = new QWidget(_tabWidget);
    QVBoxLayout* thidPartyLayout = new QVBoxLayout(thirdPartyContainer);
    thidPartyLayout->setContentsMargins(0, 0, 0, 0);
    QSplitter *splitter = new QSplitter();

    _view = new TableView(thirdPartyContainer);
    _model = new TableModel(0, 0, _view);
    _view->setTableModel(_model);

    QItemSelectionModel *selectionModel = _view->selectionModel();
    _view->setColumnCount(1);

    _view->setAttribute(Qt::WA_MacShowFocusRect, 0);
    _view->setUniformRowHeights(true);
    _view->setSelectionMode(QAbstractItemView::SingleSelection);
    _view->header()->close();
    _view->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    _view->header()->setStretchLastSection(true);
    splitter->addWidget(_view);

    _thirdPartyBrowser = new QTextBrowser(thirdPartyContainer);
    _thirdPartyBrowser->setOpenExternalLinks(false);
    splitter->addWidget(_thirdPartyBrowser);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 4);
    thidPartyLayout->addWidget(splitter);

    QString thirdPartyLicenseDir = QString::fromUtf8(THIRD_PARTY_LICENSE_DIR_PATH);
    QDir thirdPartyDir(thirdPartyLicenseDir);
    QStringList rowsTmp;
    {
        QStringList rows = thirdPartyDir.entryList(QDir::NoDotAndDotDot | QDir::Files);
        for (int i = 0; i < rows.size(); ++i) {
            if ( !rows[i].startsWith( QString::fromUtf8("LICENSE-") ) ) {
                continue;
            }
            if ( rows[i] == QString::fromUtf8("LICENSE-README.md") ) {
                rowsTmp.prepend(rows[i]);
            } else {
                rowsTmp.push_back(rows[i]);
            }
        }
    }
    _view->setRowCount( rowsTmp.size() );

    TableItem* readmeIndex = 0;
    for (int i = 0; i < rowsTmp.size(); ++i) {
        if ( !rowsTmp[i].startsWith( QString::fromUtf8("LICENSE-") ) ) {
            continue;
        }
        TableItem* item = new TableItem;
        item->setText( rowsTmp[i].remove( QString::fromUtf8("LICENSE-") ).remove( QString::fromUtf8(".txt") ).remove( QString::fromUtf8(".md") ) );
        item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
        _view->setItem(i, 0, item);
        if ( rowsTmp[i] == QString::fromUtf8("README") ) {
            readmeIndex = item;
        }
    }

    QObject::connect( selectionModel, SIGNAL(selectionChanged(QItemSelection,QItemSelection)), this,
                      SLOT(onSelectionChanged(QItemSelection,QItemSelection)) );
    if (readmeIndex) {
        readmeIndex->setSelected(true);
    }
    _tabWidget->addTab( thirdPartyContainer, QString::fromUtf8("Third-Party components") );
    resize(560 * _scale, 460 * _scale);
}

void
AboutWindow::onSelectionChanged(const QItemSelection & newSelection,
                                const QItemSelection & /*oldSelection*/)
{
    QModelIndexList indexes = newSelection.indexes();

    assert(indexes.size() <= 1);
    if ( indexes.empty() ) {
        _thirdPartyBrowser->clear();
    } else {
        TableItem* item = _view->item(indexes.front().row(), 0);
        assert(item);
        if (!item) {
            return;
        }
        QString fileName = QString::fromUtf8(THIRD_PARTY_LICENSE_DIR_PATH);
        fileName += QChar::fromLatin1('/');
        fileName += QString::fromUtf8("LICENSE-");
        fileName += item->text();
        fileName += ( item->text() == QString::fromUtf8("README") ) ? QString::fromUtf8(".md") : QString::fromUtf8(".txt");
        QFile file(fileName);
        if ( file.open(QIODevice::ReadOnly | QIODevice::Text) ) {
            QString content = QString::fromUtf8( file.readAll() );
            _thirdPartyBrowser->setText(content);
        }
    }
}

void
AboutWindow::updateLibrariesVersions()
{
    QString libsText = QString::fromUtf8("<p>Python %1</p>"
                                         "<p>Qt %2</p>"
                                         "<p>Boost %3</p>"
                                         "<p>Cairo %4</p>"
                                         "<p>md4c %5</p>"
                                         "<p>Ceres %6</p>"
                                         )
                       .arg( QString::fromUtf8(PY_VERSION) )
                       .arg( appPTR->getQtVersion() )
                       .arg( appPTR->getBoostVersion() )
                       .arg( appPTR->getCairoVersion() )
                       .arg( appPTR->getMd4cVersion() )
                       .arg( appPTR->getCeresVersion() );
    const std::vector<OpenGLRendererInfo>& openGLRenderers = appPTR->getOpenGLRenderers();
    if ( !openGLRenderers.empty() ) {
        libsText += (QLatin1String("<h3>") +
                     tr("OpenGL renderers:") +
                     QLatin1String("</h3>"));
        for (std::vector<OpenGLRendererInfo>::const_iterator it = openGLRenderers.begin(); it != openGLRenderers.end(); ++it) {
            libsText += (QLatin1String("<p>") +
                         tr("%1 from %2").arg( QString::fromUtf8( it->rendererName.c_str() ) )
                                        .arg( QString::fromUtf8( it->vendorName.c_str() ) ) +
                         QLatin1String("<br />") +
                         tr("OpenGL version %1 with GLSL version %2")
                         .arg( QString::fromUtf8( it->glVersionString.c_str() ) )
                         .arg( QString::fromUtf8( it->glslVersionString.c_str() ) ) +
                         QLatin1String("</p>") );
        }
    }

    _libsText->setText(libsText);
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_AboutWindow.cpp"
