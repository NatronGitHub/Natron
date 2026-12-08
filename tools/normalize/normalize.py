#!/usr/bin/env python3
# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <https://natrongithub.github.io/>,
# (C) 2018-2027 The Natron developers
#
# It ports code from qtbase 5.15 (src/corelib/kernel/qmetaobject.cpp,
# qmetaobject_p.h and qmetaobject_moc_p.h):
# Copyright (C) 2016 The Qt Company Ltd.
# Copyright (C) 2015 Olivier Goffart <ogoffart@woboq.com> (qmetaobject.cpp)
# Copyright (C) 2014 Olivier Goffart <ogoffart@woboq.com> (qmetaobject_p.h)
#
# Like that code, this file may be used under the terms of the GNU General
# Public License version 2.0 or (at your option) the GNU General Public License
# version 3 or any later version approved by the KDE Free Qt Foundation, as
# published by the Free Software Foundation
# (https://www.gnu.org/licenses/gpl-2.0.html,
# https://www.gnu.org/licenses/gpl-3.0.html). These terms are compatible with
# Natron's licence, the GNU General Public License version 2 or later.
#
# This file is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
# ***** END LICENSE BLOCK *****
"""Check, or fix with --modify, the SIGNAL()/SLOT() strings of C++ files.

This is the check that the Linux CI job and the pre-commit hook run. It needs
only Python 3.8+ and its standard library. It applies the rules of Qt 5.15's
QMetaObject::normalizedSignature(), the reference on RB-2.6, and behaves like
the C++ tool next to it (main.cpp), which calls Qt itself: same command line,
same output, same exit statuses. The normalize_tool test checks that the two
agree. See README.md.

usage: normalize.py [--modify] <path>...
"""

import errno
import os
import sys
import tempfile

# Qt 5.15's normalizedSignature(), ported from qtbase 5.15
# (https://code.qt.io/cgit/qt/qtbase.git/tree/?h=5.15):
# src/corelib/kernel/qmetaobject.cpp (QMetaObject::normalizedSignature,
# qRemoveWhitespace, qNormalizeType), qmetaobject_p.h (is_ident_char,
# is_space) and qmetaobject_moc_p.h (normalizeTypeInternal). The C code reads
# a NUL-terminated buffer, sometimes past the end of the type it normalizes;
# the port keeps the buffer, with a trailing NUL, and the same indices, so
# that it gives the same results.

_IDENT_CHARS = frozenset(
    "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_"
)


def _is_ident_char(c):
    return c in _IDENT_CHARS


def _is_space(c):
    return c in (" ", "\t")


def _normalize_type_internal(buf, t, e, adjust_const=True):
    """normalizeTypeInternal(t, e, fixScope=false, adjustConst) on buf[t:e]."""
    length = e - t
    # Convert 'char const *' into 'const char *'. Start at index 1, not 0,
    # because 'const char *' is already OK.
    for i in range(1, length):
        if (
            buf[t + i] == "c"
            and buf.startswith("onst", t + i + 1)
            and (i + 5 >= length or not _is_ident_char(buf[t + i + 5]))
            and not _is_ident_char(buf[t + i - 1])
        ):
            constbuf = buf[t : t + length]
            if _is_space(buf[t + i - 1]):
                constbuf = constbuf[: i - 1] + constbuf[i - 1 + 6 :]
            else:
                constbuf = constbuf[:i] + constbuf[i + 5 :]
            constbuf = "const " + constbuf
            buf = constbuf + "\0"
            t = 0
            e = len(constbuf)
            break
        # We mustn't convert 'char * const *' into 'const char **'
        # and we must beware of 'Bar<const Bla>'.
        if buf[t + i] in "&*<":
            break
    if adjust_const and e > t + 6 and buf.startswith("const ", t):
        if buf[e - 1] == "&":  # treat const reference as value
            t += 6
            e -= 1
        elif _is_ident_char(buf[e - 1]) or buf[e - 1] == ">":
            t += 6  # treat const value as value

    result = ""
    # consume initial 'const '
    if buf.startswith("const ", t):
        t += 6
        result += "const "

    # some type substitutions for 'unsigned x'
    if buf.startswith("unsigned", t):
        # make sure "unsigned" is an isolated word before making substitutions
        if not _is_ident_char(buf[t + 8]):
            if buf.startswith(" int", t + 8):
                t += 8 + 4
                result += "uint"
            elif buf.startswith(" long", t + 8):
                # preserve '[unsigned] long int' and '[unsigned] long long'
                if not buf.startswith(" int", t + 8 + 5) and not buf.startswith(
                    " long", t + 8 + 5
                ):
                    t += 8 + 5
                    result += "ulong"
            elif not buf.startswith(" short", t + 8) and not buf.startswith(
                " char", t + 8
            ):
                # treat rest (unsigned) as uint
                t += 8
                result += "uint"
    else:
        # discard 'struct', 'class', and 'enum'; they are optional
        # and we don't want them in the normalized signature
        for keyword in ("struct ", "class ", "enum "):
            if buf.startswith(keyword, t):
                t += len(keyword)
                break

    star = False
    while t < e:
        c = buf[t]
        t += 1
        star = star or c == "*"
        result += c
        if c == "<":
            # template recursion
            tt = t
            templdepth = 1
            scope_depth = 0
            while t < e:
                c = buf[t]
                t += 1
                if c in "{([":
                    scope_depth += 1
                if c in "})]":
                    scope_depth -= 1
                if scope_depth == 0:
                    if c == "<":
                        templdepth += 1
                    if c == ">":
                        templdepth -= 1
                    if templdepth == 0 or (templdepth == 1 and c == ","):
                        result += _normalize_type_internal(
                            buf, tt, t - 1, False
                        )
                        result += c
                        if templdepth == 0:
                            if buf[t] == ">":
                                result += " "  # avoid >>
                            break
                        tt = t

        # cv qualifiers can appear after the type as well
        if (
            not _is_ident_char(c)
            and t != e
            and e - t >= 5
            and buf.startswith("const", t)
            and (e - t == 5 or not _is_ident_char(buf[t + 5]))
        ):
            t += 5
            while t != e and _is_space(buf[t]):
                t += 1
            if adjust_const and t != e and buf[t] == "&":
                t += 1  # treat const ref as value
            elif adjust_const and not star:
                pass  # treat const as value
            elif not star:
                result = "const " + result  # move const to the front
            else:
                result += "const"  # keep const after a *

    return result


def _remove_whitespace(s):
    """qRemoveWhitespace(): one space only between identifiers, and in '<:'."""
    d = []
    last = ""
    i = 0
    n = len(s)
    while i < n and _is_space(s[i]):
        i += 1
    while i < n:
        while i < n and not _is_space(s[i]):
            last = s[i]
            d.append(last)
            i += 1
        while i < n and _is_space(s[i]):
            i += 1
        if i < n and (
            (_is_ident_char(s[i]) and _is_ident_char(last))
            or (s[i] == ":" and last == "<")
        ):
            last = " "
            d.append(last)
    return "".join(d)


def normalized_signature(method: str) -> str:
    """QMetaObject::normalizedSignature() of Qt 5.15."""
    method = method.split("\0", 1)[0]  # a C string
    if not method:
        return ""
    buf = _remove_whitespace(method) + "\0"
    result = ""
    argdepth = 0
    templdepth = 0
    d = 0
    while buf[d] != "\0":
        if argdepth == 1:
            # qNormalizeType()
            t = d
            while buf[d] != "\0" and (templdepth or buf[d] not in ",)"):
                if buf[d] == "<":
                    templdepth += 1
                if buf[d] == ">":
                    templdepth -= 1
                d += 1
            # "void" is removed only from an explicit void argument list:
            # "void foo(void)" --> "void foo()"
            if not (d - t == 4 and buf.startswith("void)", t)):
                result += _normalize_type_internal(buf, t, d)
            if buf[d] == "\0":  # most likely an invalid signature
                break
        if buf[d] == "(":
            argdepth += 1
        if buf[d] == ")":
            argdepth -= 1
        result += buf[d]
        d += 1
    return result


# The file scan, as in main.cpp.

_KEYWORDS = ("SIGNAL", "SLOT")
_SUFFIXES = (".cpp", ".cxx", ".cc", ".h", ".hpp", ".mm")


def normalize_text(text: str) -> "tuple[str, int]":
    """Normalize every SIGNAL(...) and SLOT(...) argument of text.

    Returns (new text, number of arguments changed). An argument that spans
    several lines is left alone.
    """
    changed = 0
    for keyword in _KEYWORDS:
        pos = 0
        while True:
            pos = text.find(keyword, pos)
            if pos == -1:
                break
            keyword_start = pos
            pos += len(keyword)
            # a whole word: not Q_SLOTS, Q_SIGNAL, MYSLOT...
            if (
                keyword_start > 0 and _is_ident_char(text[keyword_start - 1])
            ) or (pos < len(text) and _is_ident_char(text[pos])):
                continue
            paren = pos
            while paren < len(text) and text[paren] in (" ", "\t"):
                paren += 1
            if paren >= len(text) or text[paren] != "(":
                continue
            # find the matching closing parenthesis on the same line
            close = paren + 1
            depth = 1
            while close < len(text) and depth > 0:
                c = text[close]
                if c == "\n":
                    break
                if c == "(":
                    depth += 1
                elif c == ")":
                    depth -= 1
                close += 1
            if depth != 0:
                continue
            start = paren + 1
            signature = text[start : close - 1]
            normalized = normalized_signature(signature)
            if normalized == signature:
                pos = close - 1
            else:
                text = text[:start] + normalized + text[close - 1 :]
                changed += 1
                pos = start + len(normalized)
    return text, changed


def _print_usage():
    sys.stdout.write(
        "usage: normalize [--modify] <path>...\n"
        "  Lists the files that contain SIGNAL() or SLOT() strings that are"
        " not normalized\n"
        "  (QMetaObject::normalizedSignature()), and exits with status 1 if"
        " there are any.\n"
        "  A <path> is a file, or a directory searched recursively for C++"
        " files\n"
        "  (*.cpp, *.cxx, *.cc, *.h, *.hpp, *.mm).\n"
        "  --modify: normalize them in place and list the files changed.\n"
    )


def _source_files(directory):
    """The C++ files under directory, sorted, as listed by main.cpp.

    No hidden files or directories, no symbolic links, and "/" as the separator.
    """
    found = []

    def walk(d):
        prefix = d if d.endswith("/") else d + "/"
        with os.scandir(d) as it:
            entries = list(it)
        for entry in entries:
            if entry.name.startswith(".") or entry.is_symlink():
                continue
            path = prefix + entry.name
            if entry.is_dir():
                walk(path)
            elif entry.name.endswith(_SUFFIXES) and entry.is_file():
                found.append(path)

    walk(directory)
    return sorted(found)


def _write_atomically(path, data):
    """Replace path by data once data is completely written; keep its mode.

    Like QSaveFile in main.cpp: a symbolic link is written through to its
    target, and a file that is not writable is refused.
    """
    target = os.path.realpath(path)
    if not os.access(target, os.W_OK):
        # QSaveFile's message, with the path as given
        raise PermissionError(
            errno.EACCES, "Existing file %s is not writable" % path
        )
    directory = os.path.dirname(target)
    fd, tmp = tempfile.mkstemp(dir=directory, prefix=".normalize-")
    try:
        with os.fdopen(fd, "wb") as f:
            f.write(data)
        os.chmod(tmp, os.stat(target).st_mode & 0o7777)
        os.replace(tmp, target)
    except BaseException:
        os.unlink(tmp)
        raise


def main(argv):
    """Run normalize with the command line argv; return the exit status."""
    args = argv[1:]
    modify = False
    if args and args[0] == "--modify":
        modify = True
        args = args[1:]
    if not args:
        _print_usage()
        return 2

    files = []
    for arg in args:
        if arg.startswith("-"):
            sys.stderr.write("normalize: unknown option %s\n" % arg)
            _print_usage()
            return 2
        if os.path.isfile(arg):
            files.append(arg)
        elif os.path.isdir(arg):
            files.extend(_source_files(arg))
        else:
            sys.stderr.write("normalize: no such file or directory: %s\n" % arg)
            return 2

    needs_changes = False
    error = False
    total_changed = 0
    for path in files:
        try:
            with open(path, "rb") as f:
                # latin-1 maps each byte to one character: the encoding and
                # the line endings are kept
                text = f.read().decode("latin-1")
        except OSError as e:
            sys.stderr.write(
                "normalize: cannot read %s: %s\n" % (path, e.strerror)
            )
            error = True
            continue
        text, changed = normalize_text(text)
        if changed == 0:
            continue
        total_changed += changed
        sys.stdout.write(path + "\n")
        sys.stdout.flush()
        if not modify:
            needs_changes = True
            continue
        try:
            _write_atomically(path, text.encode("latin-1"))
        except OSError as e:
            sys.stderr.write(
                "normalize: cannot write %s: %s\n" % (path, e.strerror)
            )
            error = True

    if total_changed > 0:
        sys.stderr.write(
            "normalize: %d SIGNAL()/SLOT() string(s) %s\n"
            % (
                total_changed,
                "normalized"
                if modify
                else "to normalize; run normalize --modify on the files listed",
            )
        )

    return 2 if error else (1 if needs_changes else 0)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
