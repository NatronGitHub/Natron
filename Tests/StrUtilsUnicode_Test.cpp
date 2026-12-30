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

// StrUtils::utf8_to_utf16() and utf16_to_utf8(): UTF-8 to and from wchar_t (UTF-16 on Windows, UTF-32 elsewhere),
// whatever the C locale is. natron-python converts its Python home and arguments with them before anything sets a
// locale: in the "C" locale, the old conversions (mbtowc(), wctomb()) looped without end on a non-ASCII byte with
// glibc (mbtowc()'s -1 read as a size_t), growing the string until the process ran out of memory, so natron-python of
// a Natron in a folder named with an accent hung, and gave one character per byte on macOS (a wrong Python home). A run
// of this test that ends with exit 137 (killed by the out-of-memory killer) on Linux is that bug. Functional test.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <clocale>
#include <string>

#include <gtest/gtest.h>

#include <QtCore/QString>

#include "Global/StrUtils.h"

NATRON_NAMESPACE_USING

namespace {
// Sets a C locale (LC_CTYPE) for the scope of the object
class CTypeLocale
{
public:
    explicit CTypeLocale(const char* name)
    {
        const char* old = std::setlocale(LC_CTYPE, nullptr);
        _old = old ? old : "C";
        std::setlocale(LC_CTYPE, name);
    }

    ~CTypeLocale()
    {
        std::setlocale( LC_CTYPE, _old.c_str() );
    }

    CTypeLocale(const CTypeLocale&) = delete;
    CTypeLocale& operator=(const CTypeLocale&) = delete;

private:
    std::string _old;
};

// ASCII, a two-byte, two three-byte and a four-byte character (U+1F600, a surrogate pair in UTF-16), in UTF-8 (not a
// u8 literal: char8_t in C++20)
const char kText[] = "C:\\Users\\Natron \xc3\xa9\xe6\x97\xa5\xe6\x9c\xac \xf0\x9f\x98\x80";
}

// The same wide string as Qt's (UTF-16 on Windows, UCS-4 elsewhere), and back, in the "C" locale
TEST(StrUtilsUnicode, RoundTripInTheCLocale)
{
    const CTypeLocale c("C");
    const std::string utf8(kText);
    const std::wstring wide = StrUtils::utf8_to_utf16(utf8);

    EXPECT_TRUE( wide == QString::fromUtf8(kText).toStdWString() );
    EXPECT_EQ( utf8, StrUtils::utf16_to_utf8(wide) );
    EXPECT_EQ( utf8, QString::fromStdWString(wide).toUtf8().toStdString() );
}

// An invalid byte gives U+FFFD, and the text after it is still converted, as on Windows
TEST(StrUtilsUnicode, InvalidByteIsReplaced)
{
    const CTypeLocale c("C");
    const std::wstring wide = StrUtils::utf8_to_utf16("a\xff" "b");

    EXPECT_TRUE( wide == std::wstring(L"a\xfffd" L"b") );
    EXPECT_EQ( std::string("a\xef\xbf\xbd" "b"), StrUtils::utf16_to_utf8(wide) );
}
