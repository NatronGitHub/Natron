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

#include <algorithm>

#include <QtCore/QByteArray>
#include <QtCore/QRegularExpression>

NATRON_NAMESPACE_ENTER

namespace AboutInfo {
namespace {
// the bug report form; its field ids (natron-version, os-version, system-specs) are the query parameters
const char kBugReportUrl[] = "https://github.com/NatronGitHub/Natron/issues/new?template=bug.yml";

// value on one line: a line break would end the Markdown list item, and the form's input fields have one line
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

QByteArray
makeUrl(const QString& natron,
        const QString& os,
        const QString& specs)
{
    // toPercentEncoding() leaves only the unreserved characters (letters, digits, -._~): '+', '&', '#' and '='
    // are encoded too, so that GitHub reads each value as it is (it would read a '+' as a space).
    QByteArray url(kBugReportUrl);
    url += "&natron-version=";
    url += QUrl::toPercentEncoding(natron);
    url += "&os-version=";
    url += QUrl::toPercentEncoding(os);
    if ( !specs.isEmpty() ) {
        url += "&system-specs=";
        url += QUrl::toPercentEncoding(specs);
    }

    return url;
}

// text without its last n characters at least, and without a lone high surrogate at its end
void
shorten(QString* text,
        qsizetype n)
{
    text->chop( std::max<qsizetype>(1, n) );
    if ( !text->isEmpty() && text->at(text->size() - 1).isHighSurrogate() ) {
        text->chop(1);
    }
}
} // anon namespace

QString
toMarkdown(const VersionInfo& info)
{
    return ( listItem(QString::fromUtf8("Natron"), info.natron) +
             listItem(QString::fromUtf8("OS"), info.os) +
             detailsMarkdown( info, info.details.size() ) );
}

QUrl
bugReportUrl(const VersionInfo& info,
             int maxLength)
{
    QString natron = QString::fromUtf8("Natron ") + oneLine(info.natron);
    QString os = oneLine(info.os);
    const QString omitted = QString::fromUtf8("- (more in the About window: Copy version info)\n");
    std::size_t count = info.details.size();
    bool withSpecs = true;
    for (;;) {
        QString specs;
        if (withSpecs) {
            specs = detailsMarkdown(info, count);
            if ( count < info.details.size() ) {
                specs += omitted;
            }
        }
        const QByteArray url = makeUrl(natron, os, specs);
        const qsizetype excess = url.size() - qsizetype(maxLength);
        if ( (excess <= 0) || ( !withSpecs && natron.isEmpty() && os.isEmpty() ) ) {
            return QUrl::fromEncoded(url, QUrl::StrictMode);
        }
        if (withSpecs) {
            // first leave out the last details, one at a time, then the whole field
            if (count > 0) {
                --count;
            } else {
                withSpecs = false;
            }
        } else {
            // then shorten the longer field (a QChar takes 1 to 9 bytes encoded)
            shorten(natron.size() >= os.size() ? &natron : &os, excess / 9);
        }
    }
}

QString
stripHtmlComments(const QString& markdown)
{
    // (a comment on lines of its own leaves an empty line, which Markdown ignores)
    static const QRegularExpression comment( QString::fromUtf8("<!--.*?-->"),
                                             QRegularExpression::DotMatchesEverythingOption );
    QString text = markdown;

    return text.remove(comment);
}

QString
linkIssueReferences(const QString& markdown)
{
    // #123, Natron#123 and openfx-misc#123 (the repositories of NatronGitHub), not after a letter, a digit, '_', '/',
    // '#', '[' or '&': not in a URL (issues/504#issuecomment-1), a link text ([#5](...)) or an HTML entity (&#35;).
    // A heading has a space after its #s.
    static const QRegularExpression reference( QString::fromUtf8("(?<![\\w/#\\[&])(?:(Natron|openfx(?:-[a-z]+)?)#|#)([0-9]+)\\b") );
    QString text;
    int last = 0;
    QRegularExpressionMatchIterator it = reference.globalMatch(markdown);
    while ( it.hasNext() ) {
        const QRegularExpressionMatch match = it.next();
        const QString repository = match.captured(1).isEmpty() ? QString::fromUtf8("Natron") : match.captured(1);
        text += markdown.mid(last, match.capturedStart() - last);
        text += QString::fromUtf8("[%1](https://github.com/NatronGitHub/%2/issues/%3)")
                .arg( match.captured(0), repository, match.captured(2) );
        last = match.capturedEnd();
    }
    text += markdown.mid(last);

    return text;
}

QString
changelogMarkdown(const QString& changelog)
{
    return linkIssueReferences( stripHtmlComments(changelog) );
}
} // namespace AboutInfo

NATRON_NAMESPACE_EXIT
