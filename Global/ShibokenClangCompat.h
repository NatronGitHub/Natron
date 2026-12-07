/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2023 The Natron developers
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

#ifndef NATRON_GLOBAL_SHIBOKENCLANGCOMPAT_H
#define NATRON_GLOBAL_SHIBOKENCLANGCOMPAT_H

/**
 * @brief Lets an older libclang parse a newer libc++ when shiboken generates the bindings.
 *
 * shiboken parses the headers with its own libclang (MacPorts' shiboken2 uses libclang 18),
 * but with the libc++ headers of the SDK. The libc++ of LLVM 22 (macOS SDK 27) uses compiler
 * features that clang 18 lacks: the __builtin_clzg, __builtin_ctzg and __builtin_popcountg
 * builtins (clang 19), and the __GCC_DESTRUCTIVE_SIZE and __GCC_CONSTRUCTIVE_SIZE macros
 * (clang 19). This header provides parse-only stand-ins for them, and does nothing when the
 * parser has them. The stand-ins are exact for unsigned types of at most 64 bits (libc++ passes
 * only unsigned types; wider ones are truncated, which doesn't matter for a parse).
 *
 * Only the shiboken global headers (*_Python.h) include it, before any other header.
 * It includes nothing, so it can come before <Python.h>. Do not include it when compiling Natron.
 **/

#if defined(__clang__) && defined(__has_builtin)
#if !__has_builtin(__builtin_clzg) || !__has_builtin(__builtin_ctzg) || !__has_builtin(__builtin_popcountg)
namespace NatronShibokenClangCompat
{
template <class T>
constexpr int
clzg(T x)
{
    return __builtin_clzll(static_cast<unsigned long long>(x)) - static_cast<int>(64 - __CHAR_BIT__ * sizeof(T));
}

template <class T>
constexpr int
clzg(T x,
     int fallback)
{
    return x ? clzg(x) : fallback;
}

template <class T>
constexpr int
ctzg(T x)
{
    return __builtin_ctzll(static_cast<unsigned long long>(x));
}

template <class T>
constexpr int
ctzg(T x,
     int fallback)
{
    return x ? ctzg(x) : fallback;
}

template <class T>
constexpr int
popcountg(T x)
{
    return __builtin_popcountll(static_cast<unsigned long long>(x));
}
} // namespace NatronShibokenClangCompat
#if !__has_builtin(__builtin_clzg)
#define __builtin_clzg(...) ::NatronShibokenClangCompat::clzg(__VA_ARGS__)
#endif
#if !__has_builtin(__builtin_ctzg)
#define __builtin_ctzg(...) ::NatronShibokenClangCompat::ctzg(__VA_ARGS__)
#endif
#if !__has_builtin(__builtin_popcountg)
#define __builtin_popcountg(...) ::NatronShibokenClangCompat::popcountg(__VA_ARGS__)
#endif
#endif // !__has_builtin(...)
#endif // defined(__clang__) && defined(__has_builtin)

// The values don't matter for a parse (Apple clang on arm64 uses 256 for the destructive size).
#if defined(__clang__) && !defined(__GCC_DESTRUCTIVE_SIZE)
#define __GCC_DESTRUCTIVE_SIZE 64
#endif
#if defined(__clang__) && !defined(__GCC_CONSTRUCTIVE_SIZE)
#define __GCC_CONSTRUCTIVE_SIZE 64
#endif

#endif // NATRON_GLOBAL_SHIBOKENCLANGCOMPAT_H
