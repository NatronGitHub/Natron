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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "DocumentationPage.h"

NATRON_NAMESPACE_ENTER

namespace DocumentationPage {
QString
header(const QString& root,
       const QString& title,
       const QString& breadcrumbs)
{
    // one arg() call with all the arguments: a "%1" in title or breadcrumbs is not replaced
    return QString::fromUtf8(
               "<!DOCTYPE html>\n"
               "<html lang=\"en\">\n"
               "<head>\n"
               "<meta charset=\"utf-8\">\n"
               "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">\n"
               "<title>%2 &mdash; NATRON_DOCUMENTATION</title>\n"
               "<link rel=\"stylesheet\" href=\"%1_static/pygments.css\" type=\"text/css\" />\n"
               "<link rel=\"stylesheet\" href=\"%1_static/natron.css\" type=\"text/css\" />\n"
               "<link rel=\"icon\" href=\"%1_static/natron-lettermark.svg\" />\n"
               "<link rel=\"index\" title=\"Index\" href=\"%1genindex.html\" />\n"
               "<link rel=\"search\" title=\"Search\" href=\"%1search.html\" />\n"
               "</head>\n"
               "<body class=\"natron-plain\">\n"
               "<header class=\"natron-header\">\n"
               "<a class=\"natron-home\" href=\"%1index.html\"><img class=\"natron-logo\" src=\"%1_static/natron-lettermark.svg\" alt=\"\" />Natron</a>\n"
               "<nav class=\"natron-guides\" aria-label=\"guides\">\n"
               "<a href=\"%1guide/index.html\">User Guide</a>\n"
               "<a href=\"%1_group.html\">Reference Guide</a>\n"
               "<a href=\"%1devel/index.html\">Developers Guide</a>\n"
               "<a href=\"%1maintainers/index.html\">Maintainer Guide</a>\n"
               "</nav>\n"
               "<form class=\"natron-search\" action=\"%1search.html\" method=\"get\" role=\"search\">\n"
               "<input type=\"search\" name=\"q\" placeholder=\"Search docs\" aria-label=\"Search docs\" />\n"
               "<input type=\"hidden\" name=\"check_keywords\" value=\"yes\" />\n"
               "<input type=\"hidden\" name=\"area\" value=\"default\" />\n"
               "</form>\n"
               "</header>\n"
               "<nav class=\"natron-breadcrumbs\" aria-label=\"breadcrumbs\">\n"
               "<a href=\"%1index.html\">Docs</a> &raquo; %3\n"
               "</nav>\n"
               "<main class=\"natron-body\">\n").arg(root, title, breadcrumbs);
}

QString
breadcrumb(const QString& href,
           const QString& label)
{
    return QString::fromUtf8("<a href=\"%1\">%2</a> &raquo; ").arg(href, label);
}

QString
footer()
{
    return QString::fromUtf8(
               "</main>\n"
               "<footer class=\"natron-footer\">\n"
               "&copy; Copyright 2013-2027 The Natron documentation authors, licensed under CC BY-SA 4.0\n"
               "</footer>\n"
               "</body>\n"
               "</html>\n");
}
} // namespace DocumentationPage

NATRON_NAMESPACE_EXIT
