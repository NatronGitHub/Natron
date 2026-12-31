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

#include "StrUtils.h"

#include <utility>
#if defined(_WIN32)
#include <string>
#include <windows.h>
#include <fcntl.h>
#include <sys/stat.h>
#else
#include <climits>
#include <cstdlib>
#endif

#include <vector>
#include <algorithm>
#include <cstdio> // vsnprintf
#include <locale>



static char separator()
{
#if defined (__NATRON_WIN32__)
    return '\\';
#else
    return '/';
#endif
}

static bool
endsWith(const std::string& str,
         const std::string& suffix)
{
    return ( ( str.size() >= suffix.size() ) &&
            (str.compare(str.size() - suffix.size(), suffix.size(), suffix) == 0) );
}

NATRON_NAMESPACE_ENTER

namespace StrUtils {

    bool is_utf8(const char * string)
    {
        if(!string)
            return false;

        const unsigned char * bytes = (const unsigned char *)string;
        while(*bytes)
        {
            if( (// ASCII
                 // use bytes[0] <= 0x7F to allow ASCII control characters
                 bytes[0] == 0x09 ||
                 bytes[0] == 0x0A ||
                 bytes[0] == 0x0D ||
                 (0x20 <= bytes[0] && bytes[0] <= 0x7E)
                 )
               ) {
                bytes += 1;
                continue;
            }

            if( (// non-overlong 2-byte
                 (0xC2 <= bytes[0] && bytes[0] <= 0xDF) &&
                 (0x80 <= bytes[1] && bytes[1] <= 0xBF)
                 )
               ) {
                bytes += 2;
                continue;
            }

            if( (// excluding overlongs
                 bytes[0] == 0xE0 &&
                 (0xA0 <= bytes[1] && bytes[1] <= 0xBF) &&
                 (0x80 <= bytes[2] && bytes[2] <= 0xBF)
                 ) ||
               (// straight 3-byte
                ((0xE1 <= bytes[0] && bytes[0] <= 0xEC) ||
                 bytes[0] == 0xEE ||
                 bytes[0] == 0xEF) &&
                (0x80 <= bytes[1] && bytes[1] <= 0xBF) &&
                (0x80 <= bytes[2] && bytes[2] <= 0xBF)
                ) ||
               (// excluding surrogates
                bytes[0] == 0xED &&
                (0x80 <= bytes[1] && bytes[1] <= 0x9F) &&
                (0x80 <= bytes[2] && bytes[2] <= 0xBF)
                )
               ) {
                bytes += 3;
                continue;
            }

            if( (// planes 1-3
                 bytes[0] == 0xF0 &&
                 (0x90 <= bytes[1] && bytes[1] <= 0xBF) &&
                 (0x80 <= bytes[2] && bytes[2] <= 0xBF) &&
                 (0x80 <= bytes[3] && bytes[3] <= 0xBF)
                 ) ||
               (// planes 4-15
                (0xF1 <= bytes[0] && bytes[0] <= 0xF3) &&
                (0x80 <= bytes[1] && bytes[1] <= 0xBF) &&
                (0x80 <= bytes[2] && bytes[2] <= 0xBF) &&
                (0x80 <= bytes[3] && bytes[3] <= 0xBF)
                ) ||
               (// plane 16
                bytes[0] == 0xF4 &&
                (0x80 <= bytes[1] && bytes[1] <= 0x8F) &&
                (0x80 <= bytes[2] && bytes[2] <= 0xBF) &&
                (0x80 <= bytes[3] && bytes[3] <= 0xBF)
                )
               ) {
                bytes += 4;
                continue;
            }
            
            return false;
        }
        
        return true;
    } // is_utf8
    
    /*Converts a std::string to wide string*/
    // UTF-8 to UTF-16 on Windows, to UTF-32 elsewhere (wchar_t), whatever the C locale is: natron-python converts its
    // Python home and arguments before anything sets a locale. An invalid sequence gives U+FFFD, as on Windows
    // (MultiByteToWideChar without MB_ERR_INVALID_CHARS).
    std::wstring
            utf8_to_utf16(const std::string & str)
    {
#ifdef __NATRON_WIN32__
        std::wstring native;


        native.resize(MultiByteToWideChar (CP_UTF8, 0, str.data(), str.length(), NULL, 0));
        MultiByteToWideChar ( CP_UTF8, 0, str.data(), str.length(), &native[0], (int)native.size() );

        return native;

#else
        static_assert(sizeof(wchar_t) == 4, "wchar_t holds a code point outside Windows");
        std::wstring dest;
        dest.reserve( str.size() );
        const std::size_t n = str.size();
        std::size_t i = 0;
        while (i < n) {
            const unsigned char c = static_cast<unsigned char>(str[i]);
            if (c < 0x80) {
                dest.push_back( static_cast<wchar_t>(c) );
                ++i;
                continue;
            }
            // the length of the sequence, its first bits, and the smallest code point it may encode (no overlong form)
            std::size_t len;
            char32_t cp;
            char32_t min;
            if ( (c >= 0xC2) && (c <= 0xDF) ) {
                len = 2;
                cp = c & 0x1F;
                min = 0x80;
            } else if ( (c >= 0xE0) && (c <= 0xEF) ) {
                len = 3;
                cp = c & 0x0F;
                min = 0x800;
            } else if ( (c >= 0xF0) && (c <= 0xF4) ) {
                len = 4;
                cp = c & 0x07;
                min = 0x10000;
            } else {
                dest.push_back(L'\xFFFD');
                ++i;
                continue;
            }
            std::size_t k = 1;
            while ( (k < len) && (i + k < n) && ( (static_cast<unsigned char>(str[i + k]) & 0xC0) == 0x80 ) ) {
                cp = (cp << 6) | (static_cast<unsigned char>(str[i + k]) & 0x3F);
                ++k;
            }
            if ( (k < len) || (cp < min) || (cp > 0x10FFFF) || ( (cp >= 0xD800) && (cp <= 0xDFFF) ) ) {
                // a truncated, overlong or out-of-range sequence: one U+FFFD for the bytes read
                dest.push_back(L'\xFFFD');
            } else {
                dest.push_back( static_cast<wchar_t>(cp) );
            }
            i += k;
        }

        return dest;
#endif
    } // utf8_to_utf16

    // UTF-16 (Windows) or UTF-32 (elsewhere) to UTF-8, whatever the C locale is; a code point that is not valid
    // (a surrogate, or past U+10FFFF) gives U+FFFD
    std::string
            utf16_to_utf8 (const std::wstring& str)
    {
#ifdef __NATRON_WIN32__
        std::string utf8;

        utf8.resize(WideCharToMultiByte (CP_UTF8, 0, str.data(), str.length(), NULL, 0, NULL, NULL));
        WideCharToMultiByte (CP_UTF8, 0, str.data(), str.length(), &utf8[0], (int)utf8.size(), NULL, NULL);

        return utf8;
#else
        std::string utf8;
        utf8.reserve( str.size() );
        for (const wchar_t w : str) {
            char32_t cp = static_cast<char32_t>(w);
            if ( (cp > 0x10FFFF) || ( (cp >= 0xD800) && (cp <= 0xDFFF) ) ) {
                cp = 0xFFFD;
            }
            if (cp < 0x80) {
                utf8.push_back( static_cast<char>(cp) );
            } else if (cp < 0x800) {
                utf8.push_back( static_cast<char>( 0xC0 | (cp >> 6) ) );
                utf8.push_back( static_cast<char>( 0x80 | (cp & 0x3F) ) );
            } else if (cp < 0x10000) {
                utf8.push_back( static_cast<char>( 0xE0 | (cp >> 12) ) );
                utf8.push_back( static_cast<char>( 0x80 | ( (cp >> 6) & 0x3F ) ) );
                utf8.push_back( static_cast<char>( 0x80 | (cp & 0x3F) ) );
            } else {
                utf8.push_back( static_cast<char>( 0xF0 | (cp >> 18) ) );
                utf8.push_back( static_cast<char>( 0x80 | ( (cp >> 12) & 0x3F ) ) );
                utf8.push_back( static_cast<char>( 0x80 | ( (cp >> 6) & 0x3F ) ) );
                utf8.push_back( static_cast<char>( 0x80 | (cp & 0x3F) ) );
            }
        }

        return utf8;
#endif
    } // utf16_to_utf8

  
#ifdef __NATRON_WIN32__


    //Returns the last Win32 error, in string format. Returns an empty string if there is no error.
    std::string
            GetLastErrorAsString()
    {
        //Get the error message, if any.
        DWORD errorMessageID = ::GetLastError();

        if (errorMessageID == 0) {
            return std::string(); //No error message has been recorded
        }
        LPSTR messageBuffer = 0;
        size_t size = FormatMessageA(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
                                     NULL, errorMessageID, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), (LPSTR)&messageBuffer, 0, NULL);
        std::string message(messageBuffer, size);

        //Free the buffer.
        LocalFree(messageBuffer);

        return message;
    } // GetLastErrorAsString

#endif // __NATRON_WIN32__


    std::string cleanPath(const std::string &path)
    {
        if (path.empty())
            return path;
        std::string name = path;
        char dir_separator = separator();
        if (dir_separator != '/') {
            std::replace( name.begin(), name.end(), dir_separator, '/');
        }

        int used = 0, levels = 0;
        const int len = name.length();
        std::vector<char> outVector(len);
        char *out = &outVector[0];

        const char *p = name.c_str();
        for (int i = 0, last = -1, iwrite = 0; i < len; ++i) {
            if (p[i] == '/') {
                while (i+1 < len && p[i+1] == '/') {
#if defined(__NATRON_WIN32__) //allow unc paths
                    if (!i)
                        break;
#endif
                    i++;
                }
                bool eaten = false;
                if (i+1 < len && p[i+1] == '.') {
                    int dotcount = 1;
                    if (i+2 < len && p[i+2] == '.')
                        dotcount++;
                    if (i == len - dotcount - 1) {
                        if (dotcount == 1) {
                            break;
                        } else if (levels) {
                            if (last == -1) {
                                for (int i2 = iwrite-1; i2 >= 0; i2--) {
                                    if (out[i2] == '/') {
                                        last = i2;
                                        break;
                                    }
                                }
                            }
                            used -= iwrite - last - 1;
                            break;
                        }
                    } else if (p[i+dotcount+1] == '/') {
                        if (dotcount == 2 && levels) {
                            if (last == -1 || iwrite - last == 1) {
                                for (int i2 = (last == -1) ? (iwrite-1) : (last-1); i2 >= 0; i2--) {
                                    if (out[i2] == '/') {
                                        eaten = true;
                                        last = i2;
                                        break;
                                    }
                                }
                            } else {
                                eaten = true;
                            }
                            if (eaten) {
                                levels--;
                                used -= iwrite - last;
                                iwrite = last;
                                last = -1;
                            }
                        } else if (dotcount == 2 && i > 0 && p[i - 1] != '.') {
                            eaten = true;
                            used -= iwrite - std::max(0, last);
                            iwrite = std::max(0, last);
                            last = -1;
                            ++i;
                        } else if (dotcount == 1) {
                            eaten = true;
                        }
                        if (eaten)
                            i += dotcount;
                    } else {
                        levels++;
                    }
                } else if (last != -1 && iwrite - last == 1) {
#if defined(__NATRON_WIN32__)
                    eaten = (iwrite > 2);
#else
                    eaten = true;
#endif
                    last = -1;
                } else if (last != -1 && i == len-1) {
                    eaten = true;
                } else {
                    levels++;
                }
                if (!eaten)
                    last = i - (i - iwrite);
                else
                    continue;
            } else if (!i && p[i] == '.') {
                int dotcount = 1;
                if (len >= 1 && p[1] == '.')
                    dotcount++;
                if (len >= dotcount && p[dotcount] == '/') {
                    if (dotcount == 1) {
                        i++;
                        while (i+1 < len-1 && p[i+1] == '/')
                            i++;
                        continue;
                    }
                }
            }
            out[iwrite++] = p[i];
            used++;
        }

        std::string ret;
        if (used == len) {
            ret = name;
        } else {
            for (int i = 0; i < used; ++i) {
                ret.push_back(out[i]);
            }
        }
        // Strip away last slash except for root directories
        if (ret.length() > 1 && endsWith(ret, std::string("/"))) {
#if defined(__NATRON_WIN32__)
            if (!(ret.length() == 3 && ret.at(1) == ':'))
#endif
                ret.resize(ret.size() - 1);
        }

        return ret;
    } // cleanPath



    std::string toNativeSeparators(const std::string &pathName)
    {
#if defined(__NATRON_WIN32__)
        std::size_t i = pathName.find_first_of("/");
        if (i != std::string::npos) {
            std::string n(pathName);
            n[i++] = '\\';

            for (; i < n.length(); ++i) {
                if (n[i] == '/')
                    n[i] = '\\';
            }
            
            return n;
        }
#endif
        return pathName;
    }

    bool isPathSeparator(char c)
    {
#if defined(__NATRON_WIN32__)
        return (c == '/') || (c == '\\');
#else
        return c == '/'; // a backslash is a character of file names
#endif
    }

    bool isRootFolder(const std::string &path)
    {
        const std::size_t n = path.size();

        return n && isPathSeparator(path[n - 1]) && ( (n == 1) || ( (n == 3) && (path[1] == ':') ) );
    }

    std::string withoutTrailingSeparators(const std::string &folder)
    {
        std::string result = folder;

        while ( (result.size() > 1) && isPathSeparator(result[result.size() - 1]) && !isRootFolder(result) ) {
            result.erase(result.size() - 1);
        }

        return result;
    }

    std::string fromNativeSeparators(const std::string &pathName)
    {
#if defined(__NATRON_WIN32__)
        std::size_t i = pathName.find_first_of("\\");
        if (i != std::string::npos) {
            std::string n(pathName);
            n[i++] = '/';

            for (; i < n.length(); ++i) {
                if (n[i] == '\\')
                    n[i] = '/';
            }

            return n;
        }
#endif
        return pathName;
    }

    std::vector<std::string> split(const std::string &text, char sep) {
        std::vector<std::string> tokens;
        std::size_t start = 0, end = 0;
        while ((end = text.find(sep, start)) != std::string::npos) {
            if (end != start) {
                tokens.push_back(text.substr(start, end - start));
            }
            start = end + 1;
        }
        if (end != start) {
            tokens.push_back(text.substr(start));
        }
        return tokens;
    }

    std::string join(const std::vector<std::string> &text, char sep)
    {
        std::string ret;
        for (std::size_t i = 0; i < text.size(); ++i) {
            ret += text[i];
            if (i < text.size() - 1) {
                ret += sep;
            }
        }
        return ret;
    }

    bool iequals(const std::string& lhs, const std::string& rhs)
    {
        return std::equal(
            lhs.begin(),
            lhs.end(),
            rhs.begin(),
            rhs.end(),
            [](char l, char r) { return std::tolower(l, std::locale()) == std::tolower(r, std::locale()); });
    }

    void replace_first(std::string& inout, const std::string& search, const std::string& fmt)
    {
        std::string::size_type occur = inout.find(search);
        if (occur == std::string::npos) {
            return;
        }

        inout.replace(occur, search.size(), fmt);
    }

    std::string trim_copy(const std::string& input)
    {
        std::string::size_type leading = input.find_first_not_of(" \t\r\n\v\f");
        if (leading == std::string::npos) {
            return std::string();
        }

        std::string::size_type trailing = input.find_last_not_of(" \t\r\n\v\f");

        return input.substr(leading, trailing - leading + 1);
    }

    std::string vformat(const char* fmt, va_list args)
    {
        if (!fmt) {
            return std::string();
        }
        va_list ap;
        va_copy(ap, args);
        int n = std::vsnprintf(NULL, 0, fmt, ap);
        va_end(ap);
        if (n <= 0) {
            return std::string();
        }
        std::string str( (std::size_t)n + 1, '\0' );
        va_copy(ap, args);
        std::vsnprintf(&str[0], str.size(), fmt, ap);
        va_end(ap);
        str.resize(n);

        return str;
    }

} // StrUtils

NATRON_NAMESPACE_EXIT
