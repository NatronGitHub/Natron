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

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include <QString>
#include <QUrl>
#include <QUrlQuery>

#include "Gui/AboutInfo.h"

// The texts of the About window that need no widget (Gui/AboutInfo.cpp): the version information of
// "Copy version info", the URL of "Report a bug..." and the Markdown of the Changelog tab. The About window's own test is Tests/gui/test_about_window.py.

NATRON_NAMESPACE_USING

namespace {
AboutInfo::VersionInfo
sampleInfo()
{
    AboutInfo::VersionInfo info;
    info.natron = QString::fromUtf8("2.6.0 Devel (debug), commit 0123456789abcdef0123456789abcdef01234567 on branch RB-2.6");
    info.os = QString::fromUtf8("Rocky Linux 9.5 (Blue Onyx) (linux 5.14.0), x86_64");
    info.details.push_back( std::make_pair( QString::fromUtf8("Qt (compiled / runtime)"), QString::fromUtf8("5.15.16 / 5.15.17") ) );
    info.details.push_back( std::make_pair( QString::fromUtf8("OpenGL"), QString::fromUtf8("llvmpipe (LLVM 19.1.7, 256 bits) from Mesa, OpenGL 4.5, GLSL 4.50") ) );

    return info;
}
} // anon namespace

// one "- label: value" line per item, Natron and the OS first, in the order given
TEST(AboutInfo, VersionInfoMarkdown)
{
    EXPECT_EQ( QString::fromUtf8("- Natron: 2.6.0 Devel (debug), commit 0123456789abcdef0123456789abcdef01234567 on branch RB-2.6\n"
                                 "- OS: Rocky Linux 9.5 (Blue Onyx) (linux 5.14.0), x86_64\n"
                                 "- Qt (compiled / runtime): 5.15.16 / 5.15.17\n"
                                 "- OpenGL: llvmpipe (LLVM 19.1.7, 256 bits) from Mesa, OpenGL 4.5, GLSL 4.50\n"),
               AboutInfo::toMarkdown( sampleInfo() ) );
}

// a value with line breaks (e.g. an OpenGL renderer's name) stays on its line of the list
TEST(AboutInfo, VersionInfoMarkdownOneLinePerItem)
{
    AboutInfo::VersionInfo info;
    info.natron = QString::fromUtf8("2.6.0\nRelease");
    info.os = QString::fromUtf8(" macOS 15.2 ");
    info.details.push_back( std::make_pair( QString::fromUtf8("OpenGL"), QString::fromUtf8("a\r\nb\tc") ) );
    EXPECT_EQ( QString::fromUtf8("- Natron: 2.6.0 Release\n- OS: macOS 15.2\n- OpenGL: a b c\n"), AboutInfo::toMarkdown(info) );
}

namespace {
const char kFormUrl[] = "https://github.com/NatronGitHub/Natron/issues/new?template=bug.yml";

QString
field(const QUrl& url,
      const char* name)
{
    return QUrlQuery(url).queryItemValue(QString::fromUtf8(name), QUrl::FullyDecoded);
}
} // anon namespace

// the form's fields natron-version, os-version and system-specs, filled in with the information
TEST(AboutInfo, BugReportUrlFields)
{
    const QUrl url = AboutInfo::bugReportUrl( sampleInfo() );
    ASSERT_TRUE( url.isValid() );
    EXPECT_TRUE( url.toEncoded().startsWith( QByteArray(kFormUrl) + "&natron-version=" ) );
    EXPECT_EQ( QString::fromUtf8("bug.yml"), field(url, "template") );
    EXPECT_EQ( QString::fromUtf8("Natron 2.6.0 Devel (debug), commit 0123456789abcdef0123456789abcdef01234567 on branch RB-2.6"),
               field(url, "natron-version") );
    EXPECT_EQ( QString::fromUtf8("Rocky Linux 9.5 (Blue Onyx) (linux 5.14.0), x86_64"), field(url, "os-version") );
    EXPECT_EQ( QString::fromUtf8("- Qt (compiled / runtime): 5.15.16 / 5.15.17\n"
                                 "- OpenGL: llvmpipe (LLVM 19.1.7, 256 bits) from Mesa, OpenGL 4.5, GLSL 4.50\n"),
               field(url, "system-specs") );
}

// every character that has a meaning in a URL or a form is percent-encoded, '+' included (GitHub reads it as a
// space), and the text is UTF-8
TEST(AboutInfo, BugReportUrlEncoding)
{
    AboutInfo::VersionInfo info;
    info.natron = QString::fromUtf8("2.6.0 C++ & co #1 = 100%");
    info.os = QString::fromUtf8("Syst\xc3\xa8me \xe2\x9c\x93 \xf0\x9f\x8e\xac/?");
    info.details.push_back( std::make_pair( QString::fromUtf8("a+b"), QString::fromUtf8("x&y=z#w") ) );
    const QUrl url = AboutInfo::bugReportUrl(info);
    const QByteArray encoded = url.toEncoded();
    const QByteArray query = encoded.mid( (int)sizeof(kFormUrl) - 1 );
    EXPECT_EQ( QByteArray("&natron-version=Natron%202.6.0%20C%2B%2B%20%26%20co%20%231%20%3D%20100%25"
                          "&os-version=Syst%C3%A8me%20%E2%9C%93%20%F0%9F%8E%AC%2F%3F"
                          "&system-specs=-%20a%2Bb%3A%20x%26y%3Dz%23w%0A"), query );
    EXPECT_EQ( QString::fromUtf8("Natron ") + info.natron, field(url, "natron-version") );
    EXPECT_EQ( info.os, field(url, "os-version") );
    EXPECT_EQ( QString::fromUtf8("- a+b: x&y=z#w\n"), field(url, "system-specs") );
}

// a URL longer than the limit loses its last details (a last line says so), whole lines only; Natron and the OS stay
TEST(AboutInfo, BugReportUrlLengthCap)
{
    AboutInfo::VersionInfo info = sampleInfo();
    for (int i = 0; i < 200; ++i) {
        info.details.push_back( std::make_pair( QString::fromUtf8("OpenGL"), QString( 40, QChar(0x00e9) ) ) ); // é, 6 bytes encoded
    }
    const QUrl full = AboutInfo::bugReportUrl(info, 1000000);
    EXPECT_GT(full.toEncoded().size(), AboutInfo::kBugReportUrlMaxLength);
    EXPECT_FALSE( field(full, "system-specs").contains( QString::fromUtf8("(more in the About window") ) );

    const QUrl url = AboutInfo::bugReportUrl(info);
    EXPECT_LE(url.toEncoded().size(), AboutInfo::kBugReportUrlMaxLength);
    EXPECT_GT(url.toEncoded().size(), AboutInfo::kBugReportUrlMaxLength - 300); // (one detail line is about 260 bytes)
    EXPECT_EQ( QString::fromUtf8("Natron ") + info.natron, field(url, "natron-version") );
    EXPECT_EQ( info.os, field(url, "os-version") );
    const QString specs = field(url, "system-specs");
    EXPECT_TRUE( specs.startsWith( QString::fromUtf8("- Qt (compiled / runtime): 5.15.16 / 5.15.17\n") ) );
    EXPECT_TRUE( specs.endsWith( QString::fromUtf8("\n- (more in the About window: Copy version info)\n") ) );
    EXPECT_TRUE( AboutInfo::toMarkdown(info).contains( specs.left( specs.lastIndexOf( QString::fromUtf8("\n- (more") ) + 1 ) ) );

    // a tiny limit: no details at all, then shorter one-line fields, never a cut UTF-16 pair
    info.os = QString::fromUtf8("\xf0\x9f\x8e\xac").repeated(100); // a character outside the BMP: a surrogate pair
    const QUrl tiny = AboutInfo::bugReportUrl(info, 200);
    EXPECT_LE(tiny.toEncoded().size(), 200);
    EXPECT_TRUE( field(tiny, "system-specs").isEmpty() );
    const QString os = field(tiny, "os-version");
    EXPECT_TRUE( info.os.startsWith(os) );
    EXPECT_EQ(0, os.size() % 2);
}

// the HTML comments are removed; the rest stays
TEST(AboutInfo, StripHtmlComments)
{
    EXPECT_EQ( QString::fromUtf8("\n# Known Bugs\n\ntext  after\n"),
               AboutInfo::stripHtmlComments( QString::fromUtf8("<!--\nPull requests don't edit this file\n-->\n# Known Bugs\n\n"
                                                               "text <!-- a -- b --> after<!---->\n") ) );
    EXPECT_EQ( QString::fromUtf8("no comment <!- here\n"), AboutInfo::stripHtmlComments( QString::fromUtf8("no comment <!- here\n") ) );
}

// #123 (Natron), Natron#123 and openfx-misc#45 become links to their GitHub issues; headings, URL anchors, link texts and
// HTML entities don't
TEST(AboutInfo, LinkIssueReferences)
{
    EXPECT_EQ( QString::fromUtf8("- Python: new functions. "
                                 "[#1745](https://github.com/NatronGitHub/Natron/issues/1745) "
                                 "([#2](https://github.com/NatronGitHub/Natron/issues/2)), "
                                 "[openfx-misc#45](https://github.com/NatronGitHub/openfx-misc/issues/45) "
                                 "[Natron#7](https://github.com/NatronGitHub/Natron/issues/7) "
                                 "[openfx#8](https://github.com/NatronGitHub/openfx/issues/8)\n"),
               AboutInfo::linkIssueReferences( QString::fromUtf8("- Python: new functions. #1745 (#2), openfx-misc#45 Natron#7 openfx#8\n") ) );
    const char* const unchanged[] = {
        "## Version 2.6.0\n",
        "# 1 heading\n",
        "https://github.com/NatronGitHub/Natron/issues/504#issuecomment-1\n",
        "see [#5](https://example.com/5)\n",
        "&#35; C#2 a#3 _#4 /#5 ##6\n",
        "#abc\n",
    };
    for (const char * text : unchanged) {
        EXPECT_EQ( QString::fromUtf8(text), AboutInfo::linkIssueReferences( QString::fromUtf8(text) ) ) << text;
    }
}

// the changelog: no comment, links to the issues
TEST(AboutInfo, ChangelogMarkdown)
{
    EXPECT_EQ( QString::fromUtf8("\n# History\n\n- A fix. [#9](https://github.com/NatronGitHub/Natron/issues/9)\n"),
               AboutInfo::changelogMarkdown( QString::fromUtf8("<!--\nsee #1\n-->\n# History\n\n- A fix. #9\n") ) );
}
