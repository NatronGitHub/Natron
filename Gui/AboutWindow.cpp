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
#include <sys/sysctl.h> // sysctlbyname
#endif

CLANG_DIAG_OFF(deprecated)
#include <QSplitter>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextDocument>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QTabWidget>
#include <QFile>
#include <QItemSelectionModel>
#include <QHeaderView>
#include <QDir>
#include <QSysInfo>
#include <QApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QThread>
CLANG_DIAG_ON(deprecated)
#include <qhttpserver.h>

#include "Global/GlobalDefines.h"
#include "Global/GitVersion.h"

#include "Engine/AppManager.h"
#include "Engine/GPUContextPool.h"
#include "Engine/KnobTypes.h"
#include "Engine/MemoryInfo.h" // getSystemTotalRAM, printAsRAM
#include "Engine/OpenGLStartup.h"
#include "Engine/Settings.h"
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

// "debug" in a debug build, "opt" in a release build with assertions, empty in a release build without them
// (the real release)
QString
assertionsFlavour()
{
#ifdef DEBUG
    return QString::fromUtf8("debug");
#elif defined(NDEBUG)
    return QString();
#else
    return QString::fromUtf8("opt");
#endif
}
} // anon namespace

NATRON_NAMESPACE_ENTER

namespace {
#ifdef __NATRON_WIN32__
// Windows: which opengl32.dll Natron.exe chose as it started (e.g. its software renderer, because the system's
// OpenGL can't run the viewer), and how long its check of the system's OpenGL took; "" if it didn't choose
QString
openGLStartupDescription()
{
    const OpenGLStartup::Decision* const d = OpenGLStartup::startupDecision();
    if (!d) {
        return QString();
    }
    QString text = QString::fromStdString(d->reason);
    if (d->probeMilliseconds >= 0) {
        text += QString::fromUtf8(" (checked in %1 ms)").arg(d->probeMilliseconds);
    }

    return text;
}

#endif

// the OCIO configuration that Natron uses, without its path (which may name the user): the name of a built-in
// configuration (ocio://...), else that of the configuration chosen in the Preferences, else where the file comes from
QString
ocioConfigDescription()
{
    const QString ocio = qEnvironmentVariable(NATRON_OCIO_ENV_VAR_NAME);
    if ( ocio.startsWith( QString::fromUtf8("ocio://") ) ) {
        return ocio;
    }
    const SettingsPtr settings = appPTR->getCurrentSettings();
    if (settings && settings->isOcioSetByEnvironment()) {
        return QString::fromUtf8("a file, from the %1 environment variable").arg( QString::fromUtf8(NATRON_OCIO_ENV_VAR_NAME) );
    }
    const KnobChoicePtr config = settings ? std::dynamic_pointer_cast<KnobChoice>( settings->getKnobByName("ocioConfig") ) : KnobChoicePtr();
    if (!config) {
        return QString::fromUtf8("unknown");
    }
    // the custom file's entry is the last one (Settings.cpp)
    if ( config->getValue() == config->getNumEntries() - 1 ) {
        return QString::fromUtf8("a custom file, from the Preferences");
    }

    return QString::fromUtf8( config->getActiveEntry().id.c_str() );
}
} // anon namespace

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

    _copyVersionButton = new Button(tr("Copy version info"), _buttonContainer);
    _copyVersionButton->setToolTip( tr("Copy the versions of %1, of its libraries and of the system to the clipboard, "
                                       "as a list to paste into a bug report.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    QObject::connect( _copyVersionButton, SIGNAL(clicked()), this, SLOT(onCopyVersionInfoClicked()) );
    _buttonLayout->addWidget(_copyVersionButton);

    _reportBugButton = new Button(tr("Report a bug..."), _buttonContainer);
    _reportBugButton->setToolTip( tr("Open a new bug report on GitHub in the web browser, with the versions of %1, of its "
                                     "libraries and of the system filled in.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
    QObject::connect( _reportBugButton, SIGNAL(clicked()), this, SLOT(onReportBugClicked()) );
    _buttonLayout->addWidget(_reportBugButton);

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
                        .arg( assertionsFlavour().isEmpty() ? QString() : QString::fromUtf8("(%1)").arg( assertionsFlavour() ) );
        } else {
            aboutText = QString::fromUtf8("<p>%1 version %2 %3%4.</p>")
                        .arg( QString::fromUtf8(NATRON_APPLICATION_NAME) )
                        .arg( QString::fromUtf8(NATRON_VERSION_STRING) )
                        .arg( QString::fromUtf8(NATRON_DEVELOPMENT_STATUS) )
                        .arg( assertionsFlavour().isEmpty() ? QString() : QString::fromUtf8(" (%1)").arg( assertionsFlavour() ) );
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
            // formatted, with links to the issues (QTextEdit::setMarkdown(), GitHub dialect: links for URLs)
            _changelogText->setMarkdown( AboutInfo::changelogMarkdown( QString::fromUtf8( changelogFile.readAll() ) ) );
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
            // (plain text: setText() would read it as HTML if it started with a tag)
            _teamText->setPlainText( QString::fromUtf8( team_file.readAll() ) );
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
    // the README's URLs are links (setMarkdown()): in the web browser, not in this browser, which can't load them
    _thirdPartyBrowser->setOpenExternalLinks(true);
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
            // the README is Markdown, the licences are plain text
            if ( fileName.endsWith( QString::fromUtf8(".md") ) ) {
                _thirdPartyBrowser->setMarkdown( AboutInfo::stripHtmlComments(content) );
            } else {
                _thirdPartyBrowser->setPlainText(content);
            }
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
#ifdef __NATRON_WIN32__
    const QString opengl32 = openGLStartupDescription();
    if ( !opengl32.isEmpty() ) {
        libsText += QLatin1String("<p>") + tr("OpenGL library: %1").arg( opengl32.toHtmlEscaped() ) + QLatin1String("</p>");
    }
#endif

    _libsText->setText(libsText);
}

AboutInfo::VersionInfo
AboutWindow::versionInfo() const
{
    AboutInfo::VersionInfo info;

    // Natron
    const QString status = QString::fromUtf8(NATRON_DEVELOPMENT_STATUS);
    info.natron = QString::fromUtf8(NATRON_VERSION_STRING) + QLatin1Char(' ') + status;
    // the build number of a pre-release (the splash screen shows it for an RC only, Natron -v never)
    if ( (status == QString::fromUtf8(NATRON_DEVELOPMENT_ALPHA)) ||
         (status == QString::fromUtf8(NATRON_DEVELOPMENT_BETA)) ||
         (status == QString::fromUtf8(NATRON_DEVELOPMENT_RELEASE_CANDIDATE)) ) {
        info.natron += QLatin1Char(' ') + QString::number(NATRON_BUILD_NUMBER);
    }
    const QString customBuild = QString::fromUtf8(NATRON_CUSTOM_BUILD_USER_NAME);
    if ( !customBuild.isEmpty() ) {
        info.natron += QString::fromUtf8(", custom build for ") + customBuild;
    }
    if ( !assertionsFlavour().isEmpty() ) {
        info.natron += QString::fromUtf8(" (%1)").arg( assertionsFlavour() );
    }
    if ( !std::string(GIT_COMMIT).empty() ) {
        info.natron += QString::fromUtf8(", commit " GIT_COMMIT);
    }
    if ( !std::string(GIT_BRANCH).empty() ) {
        info.natron += QString::fromUtf8(" on branch " GIT_BRANCH);
    }
#if defined(NATRON_CONFIG_SNAPSHOT) || defined(DEBUG)
    // The build date is wanted in snapshot and debug builds (-Wdate-time guards the others), as in Natron -v.
    GCC_DIAG_OFF(date-time)
    info.natron += QString::fromUtf8(", built on " __DATE__);
    GCC_DIAG_ON(date-time)
#endif

    // the system
    info.os = QString::fromUtf8("%1 (%2 %3), %4")
              .arg( QSysInfo::prettyProductName(), QSysInfo::kernelType(), QSysInfo::kernelVersion(),
                    QSysInfo::currentCpuArchitecture() );
    if ( QSysInfo::buildCpuArchitecture() != QSysInfo::currentCpuArchitecture() ) {
        // e.g. an i386 build on x86_64
        info.os += QString::fromUtf8(", %1 build").arg( QSysInfo::buildCpuArchitecture() );
    }
#ifdef __APPLE__
    {
        // under Rosetta, the process sees an x86_64 machine (uname): ask the kernel whether it is translated
        int translated = 0;
        size_t size = sizeof(translated);
        if ( (sysctlbyname("sysctl.proc_translated", &translated, &size, nullptr, 0) == 0) && (translated == 1) ) {
            info.os += QString::fromUtf8(", under Rosetta");
        }
    }
#endif

    // the rest, as in the Libraries tab
    typedef std::pair<QString, QString> Item;
    info.details.push_back( Item( QString::fromUtf8("Qt (compiled / runtime)"), appPTR->getQtVersion() ) );
    info.details.push_back( Item( QString::fromUtf8("Python"), QString::fromUtf8(PY_VERSION) ) );
    info.details.push_back( Item( QString::fromUtf8(QT_VERSION >= QT_VERSION_CHECK(6, 0, 0) ? "PySide6" : "PySide2"), appPTR->getPySideVersion() ) );
    info.details.push_back( Item( QString::fromUtf8("Cairo (compiled / runtime)"), appPTR->getCairoVersion() ) );
    info.details.push_back( Item( QString::fromUtf8("Boost"), appPTR->getBoostVersion() ) );
    info.details.push_back( Item( QString::fromUtf8("md4c"), appPTR->getMd4cVersion() ) );
    info.details.push_back( Item( QString::fromUtf8("Ceres"), appPTR->getCeresVersion() ) );
    info.details.push_back( Item( QString::fromUtf8("Compiler"), compilerName() ) );
    info.details.push_back( Item( QString::fromUtf8("RAM"), printAsRAM( getSystemTotalRAM() ) ) );
    info.details.push_back( Item( QString::fromUtf8("CPU threads"), QString::number( QThread::idealThreadCount() ) ) );
    const std::vector<OpenGLRendererInfo>& openGLRenderers = appPTR->getOpenGLRenderers();
    if ( openGLRenderers.empty() ) {
        // (the list has only the usable renderers: say why there is none, e.g. only software renderers)
        QString reason;
        ignore_result( appPTR->hasOpenGLForRequirements(eOpenGLRequirementsTypeRendering, &reason) );
        info.details.push_back( Item( QString::fromUtf8("OpenGL"), reason.isEmpty() ? QString::fromUtf8("no usable renderer") : reason ) );
    }
    for (const OpenGLRendererInfo& r : openGLRenderers) {
        info.details.push_back( Item( QString::fromUtf8("OpenGL"),
                                      QString::fromUtf8("%1 from %2, OpenGL %3, GLSL %4")
                                      .arg( QString::fromUtf8( r.rendererName.c_str() ), QString::fromUtf8( r.vendorName.c_str() ),
                                            QString::fromUtf8( r.glVersionString.c_str() ), QString::fromUtf8( r.glslVersionString.c_str() ) ) ) );
    }
#ifdef __NATRON_WIN32__
    const QString opengl32 = openGLStartupDescription();
    if ( !opengl32.isEmpty() ) {
        info.details.push_back( Item(QString::fromUtf8("opengl32.dll"), opengl32) );
    }
#endif
    info.details.push_back( Item( QString::fromUtf8("Plug-ins"),
                                  QString::fromUtf8("%1 loaded").arg( appPTR->getPluginsList().size() ) ) );
    const char* const bundled[][2] = {
        { "openfx-io", IO_GIT_COMMIT }, { "openfx-misc", MISC_GIT_COMMIT },
        { "openfx-arena", ARENA_GIT_COMMIT }, { "openfx-gmic", GMIC_GIT_COMMIT },
    };
    for (const auto& b : bundled) {
        if (b[1][0] != '\0') {
            info.details.push_back( Item( QString::fromUtf8(b[0]), QString::fromUtf8("commit %1").arg( QString::fromUtf8(b[1]) ) ) );
        }
    }
    info.details.push_back( Item( QString::fromUtf8("OCIO configuration"), ocioConfigDescription() ) );

    return info;
} // AboutWindow::versionInfo

void
AboutWindow::changeEvent(QEvent* e)
{
    if (e->type() == QEvent::PaletteChange) {
        refreshLinkColors();
    }
    QDialog::changeEvent(e);
}

void
AboutWindow::refreshLinkColors()
{
    // a rich text (setText(), setMarkdown()) gives its links the link colour of the palette when it is set, and keeps
    // it: the pages, set once when the window is made, kept the link colour of the theme of that time
    // the window's link colour: the browsers set none of their own, and during the window's PaletteChange their
    // palettes may not have changed yet
    const QColor link = palette().color(QPalette::Link);
    const QList<QTextBrowser*> browsers = findChildren<QTextBrowser*>();

    for (QTextBrowser * browser : browsers) {
        QTextDocument* document = browser->document();
        QTextCursor cursor(document);
        cursor.beginEditBlock();
        for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
            for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
                const QTextFragment fragment = it.fragment();
                if ( !fragment.isValid() || !fragment.charFormat().isAnchor() ||
                     ( fragment.charFormat().foreground().color() == link ) ) {
                    continue;
                }
                cursor.setPosition( fragment.position() );
                cursor.setPosition(fragment.position() + fragment.length(), QTextCursor::KeepAnchor);
                QTextCharFormat format;
                format.setForeground(link);
                cursor.mergeCharFormat(format);
            }
        }
        cursor.endEditBlock();
        document->setModified(false);
    }
}

void
AboutWindow::onCopyVersionInfoClicked()
{
    QApplication::clipboard()->setText( AboutInfo::toMarkdown( versionInfo() ) );
}

void
AboutWindow::onReportBugClicked()
{
    QDesktopServices::openUrl( AboutInfo::bugReportUrl( versionInfo() ) );
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_AboutWindow.cpp"
