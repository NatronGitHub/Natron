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

#ifndef Gui_AboutInfo_h
#define Gui_AboutInfo_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <utility>
#include <vector>

#include <QtCore/QString>
#include <QtCore/QUrl>

NATRON_NAMESPACE_ENTER

/**
 * @brief The texts of the About window that need no widget (Qt Core only, so that the Tests program checks them):
 * the version information that "Copy version info" puts in the clipboard, the URL of a new bug report on GitHub
 * with that information filled in, and the Markdown of the Changelog tab. AboutWindow gathers the information.
 **/
namespace AboutInfo {
/// The longest bug report URL that bugReportUrl() makes, in bytes: GitHub refuses much longer ones (414 URI Too Long).
const int kBugReportUrlMaxLength = 6000;

struct VersionInfo
{
    /// Natron: version, development status, commit, branch (one line)
    QString natron;
    /// the operating system: name, version, CPU architecture (one line)
    QString os;
    /// the rest (Qt, Python, OpenGL, plug-ins, OCIO...), as (label, value)
    std::vector<std::pair<QString, QString> > details;
};

/**
 * @brief The information as a Markdown list, one "- label: value" line per item, Natron and the OS first.
 **/
QString toMarkdown(const VersionInfo& info);

/**
 * @brief The URL of a new issue with the bug report form of the repository (.github/ISSUE_TEMPLATE/bug.yml, whose
 * field ids are the query parameters), its fields natron-version, os-version and system-specs
 * filled in with info. Every value is percent-encoded (UTF-8). When the URL would be longer than maxLength bytes,
 * the last details are left out (a last line says so), then the two one-line fields are shortened.
 **/
QUrl bugReportUrl(const VersionInfo& info, int maxLength = kBugReportUrlMaxLength);

/**
 * @brief markdown without its HTML comments (<!-- ... -->), which a Markdown viewer would show as text.
 **/
QString stripHtmlComments(const QString& markdown);

/**
 * @brief markdown with its issue and pull request references (#123, openfx-misc#45) made links to GitHub, as on
 * GitHub (where #123 is a Natron issue). Headings (a # followed by a space) and anchors in URLs are left alone.
 **/
QString linkIssueReferences(const QString& markdown);

/**
 * @brief The Markdown that the Changelog tab shows for CHANGELOG.md: without its comments, with its references as links.
 **/
QString changelogMarkdown(const QString& changelog);
} // namespace AboutInfo

NATRON_NAMESPACE_EXIT

#endif // Gui_AboutInfo_h
