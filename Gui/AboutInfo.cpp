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

#include "AboutInfo.h"

NATRON_NAMESPACE_ENTER

namespace AboutInfo {
namespace {
// value on one line: a line break would end the Markdown list item
QString
oneLine(const QString& value)
{
    return value.simplified();
}

QString
listItem(const QString& label,
         const QString& value)
{
    return QString::fromUtf8("- ") + label + QString::fromUtf8(": ") + oneLine(value) + QLatin1Char('\n');
}

// the first count details, as Markdown list items
QString
detailsMarkdown(const VersionInfo& info,
                std::size_t count)
{
    QString text;
    for (std::size_t i = 0; i < count && i < info.details.size(); ++i) {
        text += listItem(info.details[i].first, info.details[i].second);
    }

    return text;
}
} // anon namespace

QString
toMarkdown(const VersionInfo& info)
{
    return ( listItem(QString::fromUtf8("Natron"), info.natron) +
             listItem(QString::fromUtf8("OS"), info.os) +
             detailsMarkdown( info, info.details.size() ) );
}
} // namespace AboutInfo

NATRON_NAMESPACE_EXIT
