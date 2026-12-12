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

#ifndef Engine_DocumentationPage_h
#define Engine_DocumentationPage_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <QString>

NATRON_NAMESPACE_ENTER

/**
 * @brief The frame of the documentation pages that Natron writes at run time: the plug-in pages
 * (Node::makeDocumentation()), the Preferences page (Settings::makeHTMLDocumentation()) and the
 * node group pages of the documentation server (Gui/DocumentationManager.cpp).
 *
 * A plain HTML page, which depends on no Sphinx theme: a header (the Natron logo, links to the four
 * guides, the search form), the breadcrumbs, the content, and a footer. Its style sheet is
 * _static/natron.css of the documentation (Documentation/source/_static/natron.css), which
 * gives it the colours of the documentation in light and dark mode.
 *
 * The title ends with "NATRON_DOCUMENTATION", which the documentation server replaces with e.g.
 * "Natron 2.6.0 documentation".
 **/
namespace DocumentationPage {
/**
 * @brief The start of a page, up to its content.
 *
 * root is the path from the page to the documentation root ("", "../" or "/"). title is the page
 * title, and breadcrumbs the trail after "Docs": breadcrumb() items, then the page name; both are
 * HTML (escape any plain text with QString::toHtmlEscaped()).
 **/
QString header(const QString& root, const QString& title, const QString& breadcrumbs);

/// @brief One link of the breadcrumbs: "<a href="href">label</a> &raquo; " (label is HTML).
QString breadcrumb(const QString& href, const QString& label);

/// @brief The end of a page started by header().
QString footer();
} // namespace DocumentationPage

NATRON_NAMESPACE_EXIT

#endif // Engine_DocumentationPage_h
