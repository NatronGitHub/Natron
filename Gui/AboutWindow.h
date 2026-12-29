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

#ifndef ABOUTWINDOW_H
#define ABOUTWINDOW_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QDialog>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Gui/GuiFwd.h"
#include "Gui/AboutInfo.h"

NATRON_NAMESPACE_ENTER

class AboutWindow
    : public QDialog
{
    Q_OBJECT

    QVBoxLayout* _mainLayout;
    Label* _iconLabel;
    QTabWidget* _tabWidget;
    QTextBrowser* _aboutText;
    QTextBrowser* _libsText;
    QTextBrowser* _teamText;
    QTextBrowser* _licenseText;
    QTextBrowser* _changelogText;
    QTextBrowser* _thirdPartyBrowser;
    QWidget* _buttonContainer;
    QHBoxLayout* _buttonLayout;
    Button* _copyVersionButton;
    Button* _reportBugButton;
    Button* _closeButton;
    TableModel* _model;
    TableView* _view;
    qreal _scale;

public:

    AboutWindow(QWidget* parent = 0);

    void updateLibrariesVersions();

    /**
     * @brief The version information for a bug report: Natron's version, commit and build, the OS, the libraries,
     * the OpenGL renderers, the plug-ins and the OCIO configuration. No path, user name or environment value
     * besides a built-in OCIO configuration's name.
     **/
    AboutInfo::VersionInfo versionInfo() const;

    virtual ~AboutWindow()
    {
    }

protected:

    /// on a change of the palette (of the theme), the links of the pages take its link colour
    virtual void changeEvent(QEvent* e) OVERRIDE FINAL;

private:

    void refreshLinkColors();

public:

public Q_SLOTS:

    void onSelectionChanged(const QItemSelection & newSelection,
                            const QItemSelection & oldSelection);

    /// puts versionInfo() in the clipboard, as a Markdown list (AboutInfo::toMarkdown())
    void onCopyVersionInfoClicked();

    /// opens a new GitHub issue with the bug report form, filled in with versionInfo() (AboutInfo::bugReportUrl())
    void onReportBugClicked();
};

NATRON_NAMESPACE_EXIT

#endif // ABOUTWINDOW_H
