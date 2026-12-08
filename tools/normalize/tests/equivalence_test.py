#!/usr/bin/env python3
# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <https://natrongithub.github.io/>,
# (C) 2018-2027 The Natron developers
#
# Natron is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# Natron is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****
"""Check that normalize.py gives the same results as the C++ tool.

The C++ tool calls Qt's own QMetaObject::normalizedSignature(). Run by the
normalize_tool test (../CMakeLists.txt):

    equivalence_test.py --cpp NORMALIZE --py normalize.py --qt-major N \
        --work DIR --tree SRC DIR...

normalize.py runs with --qt=N, the rules of the Qt N that the C++ tool is
built with. Both tools run on a generated corpus of signatures (const and
references, integer types, templates and "> >", pointers and const, spaces,
quotes, malformed strings) and must print the same files, exit with the same
status and write the same bytes with --modify. They also run in check mode on
the given directories of the source tree, and on the error cases.
"""

import argparse
import itertools
import os
import random
import shutil
import subprocess
import sys

BASE_TYPES = [
    "int",
    "uint",
    "unsigned",
    "unsigned int",
    "unsigned long",
    "unsigned long int",
    "unsigned long long",
    "unsigned short",
    "unsigned char",
    "unsigned  int",
    "unsignedx",
    "unsigned long long int",
    "signed",
    "signed int",
    "signed char",
    "long",
    "long int",
    "long long",
    "long long int",
    "long double",
    "int long",
    "short",
    "short int",
    "long unsigned int",
    "char",
    "bool",
    "double",
    "qint64",
    "QString",
    "std::string",
    "Foo",
    "ns::Foo",
    "::Foo",
    "ns :: Foo",
    "struct Foo",
    "class Foo",
    "enum E",
    "constant",
    "Foo_const",
    "void",
    "QList<int>",
    "QVector<int>",
    "QVector<QString >",
    "QMap<QString, int>",
    "QMap<QString,QVariant>",
    "QPair<int,int>",
    "QPair<int, QList<int> >",
    "QPair<QVector<int>,unsigned char>",
    "QVector <QPair<int, int>>",
    "class QVector<int>",
    "QList<QList<int>>",
    "QList<QList<int> >",
    "QList<QList<QList<int>>>",
    "std::map<int, std::vector<int> >",
    "QHash<int,QVector<int>>",
    "Foo<const Bar>",
    "Foo<const Bar*>",
    "Foo<Bar const *>",
    "Foo<Bar* const>",
    "Foo<unsigned int>",
    "Foo<const unsigned int &>",
    "std::function<void(int)>",
    "std::function<void (const QString &)>",
    "Foo<(1>2)>",
    "Foo<{1,2}>",
    "Foo<Bar[2]>",
    "Foo<Bar<int>, Baz<int> >",
    "QSharedPointer<const Foo>",
    "Foo<Bar<int> const>",
    "Foo<Bar<int> const*>",
    "Foo<Bar<int>*const>",
    "QList<QList<int> const &>",
    "Foo<'a'>",
    "Foo<','>",
    "Foo<' , '>",
    'Foo<" a , b ">',
    'Foo<"a,b">',
    "Foo<1'000>",
    "Foo<(1,2)>",
]

DECORATIONS = [
    "{t}",
    "const {t}",
    "{t} const",
    "const {t}&",
    "const {t} &",
    "{t} const &",
    "{t} const&",
    "const {t} *",
    "{t} const*",
    "{t} const *",
    "{t}* const",
    "{t} *const",
    "const {t}* const",
    "{t}&",
    "{t} &",
    "{t}*",
    "{t} *",
    "{t}**",
    "{t} * *",
    "const {t}**",
    "{t}*&",
    "const {t}*&",
    "{t} const* const&",
    "volatile {t}",
    "{t}&&",
    "const {t}&&",
]

MALFORMED = [
    "",
    "f",
    "f(",
    "f(int",
    "f(int))",
    "(int)",
    "f<int>(int)",
    "f(int)(int)",
    "f(int) const",
    "f(void)",
    "f( void )",
    "f(void, int)",
    "f(int, void)",
    "f()",
    "f( )",
    "f(,)",
    "f(int,)",
    "f(const)",
    "f(const &)",
    "f(&)",
    "f(*)",
    "f(<)",
    "f(>)",
    "f(QList<)",
    "f(QList<int)",
    "f(QList<int>>)",
    "f(a<b, c>d)",
    "f(int[3])",
    "f(int (*)(int))",
    "f(void (*fn)(const char *))",
    "f(int\tx)",
    "f(int x, const QString & y)",
    "f(unsigned)",
    "f(unsigned, unsigned)",
    "  f ( int , int )  ",
    "f(int)\t",
    "f(Foo::Bar)",
    "f(::Foo)",
    "f(Foo<::Bar>)",
    "f(Foo< ::Bar>)",
    "f(Foo* xonst)",
    "f(Foo* const )",
    "f(int const)",
    "f(const const int)",
    "f(QVector)",
    "f(QPair)",
    "f(void )",
    "f( void)",
    "f(void,)",
    "f(int>)",
    "f('a')",
    "f(\"a\")",
    "f(Foo<'>'>)",
    "f(int) const ",
    "f(unsigned long, long unsigned)",
    "f(Foo const unsigned)",
    "f(Foo<1' 000>)",
    "f(Foo* isconst)",
    "f(int const[>])",
]


def corpus_lines(rng):
    """Lines with SIGNAL()/SLOT() strings.

    Every decoration of every type, random lists of them, and malformed strings.
    """
    lines = []
    types = [
        d.format(t=t) for t, d in itertools.product(BASE_TYPES, DECORATIONS)
    ]
    for i, typ in enumerate(types):
        sig = "f(%s)" % typ
        if i % 3 == 1:
            sig = "f( %s )" % typ
        elif i % 3 == 2:
            sig = sig.replace(" ", "  ")
        lines.append("    connect(a, SIGNAL(%s), b, SLOT(g()));" % sig)
    for _ in range(600):
        args = ", ".join(rng.choice(types) for _ in range(rng.randint(2, 4)))
        sep = rng.choice(["", " ", "\t"])
        lines.append(
            "connect(a, SIGNAL%s(changed(%s)), b, SLOT (on(%s)));"
            % (sep, args, args.replace(", ", ","))
        )
    for m in MALFORMED:
        lines.append("connect(a, SIGNAL(%s), b, SLOT(%s));" % (m, m))
    return lines


def run(cmd, cwd=None, keep_reasons=False):
    """Run a tool; return its exit status, its stdout and its own messages.

    The messages are the stderr lines that start with "normalize:" (a Qt 6
    build may also warn about the locale). Unless keep_reasons is set, the
    system's reason after "cannot read FILE" or "cannot write FILE", which
    the two tools word differently, is removed.
    """
    p = subprocess.run(
        cmd, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.PIPE
    )
    messages = []
    for line in p.stderr.decode("latin-1").splitlines():
        if not line.startswith("normalize:"):
            continue
        if not keep_reasons and (
            " cannot read " in line or " cannot write " in line
        ):
            line = line.rsplit(": ", 1)[0]
        messages.append(line)
    return p.returncode, p.stdout.decode("latin-1"), messages


def compare(what, cpp, py, failures):
    """Record a failure if the two tools' results differ."""
    if cpp != py:
        failures.append(
            "%s: the C++ tool gives %r, normalize.py gives %r" % (what, cpp, py)
        )


def read(path):
    """The bytes of the file path."""
    with open(path, "rb") as f:
        return f.read()


def write(path, text):
    """Write text to the file path."""
    with open(path, "w", newline="") as f:
        f.write(text)


def check_file_writing(name, tool, work, failures):
    """--modify writes through a symbolic link and refuses a read-only file.

    Each case runs only where the system allows it (symbolic links on
    Windows, read-only files for root). Return the tool's messages on the
    read-only file, reasons included, for comparison, or None.
    """
    bad = "connect(a, SIGNAL( f(int) ), b, SLOT(g()));\n"
    good = "connect(a, SIGNAL(f(int)), b, SLOT(g()));\n"
    d = os.path.join(work, "writing-" + name)
    os.makedirs(d)
    real = os.path.join(d, "real.cpp")
    link = os.path.join(d, "link.cpp")
    write(real, bad)
    try:
        os.symlink("real.cpp", link)
    except (OSError, NotImplementedError):
        print("%s: no symbolic links here, link case not run" % name)
    else:
        status = run(tool + ["--modify", link])[0]
        if (
            status != 0
            or not os.path.islink(link)
            or read(real) != good.encode()
        ):
            failures.append(
                "%s: --modify on a symbolic link: status %d, link kept: %s, "
                "target %r" % (name, status, os.path.islink(link), read(real))
            )
    readonly = os.path.join(d, "readonly.cpp")
    write(readonly, bad)
    os.chmod(readonly, 0o444)
    messages = None
    if os.access(readonly, os.W_OK):
        print("%s: read-only files are writable here, case not run" % name)
    else:
        # a relative path, the same for both tools
        status, _, messages = run(
            tool + ["--modify", "readonly.cpp"], cwd=d, keep_reasons=True
        )
        if status != 2 or read(readonly) != bad.encode():
            failures.append(
                "%s: --modify on a read-only file: status %d (expected 2), "
                "file %r" % (name, status, read(readonly))
            )
    os.chmod(readonly, 0o644)
    return messages


def main():
    """Compare the two tools; return 0 if they agree, else 1."""
    parser = argparse.ArgumentParser()
    parser.add_argument("--cpp", required=True)
    parser.add_argument("--py", required=True)
    parser.add_argument("--qt-major", type=int, required=True)
    parser.add_argument("--work", required=True)
    parser.add_argument("--tree", required=True)
    parser.add_argument("dirs", nargs="+")
    args = parser.parse_args()

    py = [sys.executable, os.path.abspath(args.py)]
    cpp = [os.path.abspath(args.cpp)]
    failures = []

    shutil.rmtree(args.work, ignore_errors=True)
    os.makedirs(args.work)

    py += ["--qt=%d" % args.qt_major]
    cpp += ["--qt=%d" % args.qt_major]
    lines = corpus_lines(random.Random(2602))
    for name in ("cpp", "py"):
        d = os.path.join(args.work, name)
        os.makedirs(os.path.join(d, "sub"))
        with open(os.path.join(d, "corpus.cpp"), "wb") as f:
            f.write("\n".join(lines).encode("latin-1") + b"\n")
        with open(os.path.join(d, "sub", "crlf.h"), "wb") as f:
            f.write("\r\n".join(lines[::7]).encode("latin-1") + b"\r\n")
        with open(os.path.join(d, "clean.cpp"), "wb") as f:
            f.write(b"connect(a, SIGNAL(f(int,QString)), b, SLOT(g()));\n")
    cpp_dir = os.path.join(args.work, "cpp")
    py_dir = os.path.join(args.work, "py")
    compare(
        "check mode on the corpus",
        run(cpp + ["."], cpp_dir),
        run(py + ["."], py_dir),
        failures,
    )
    compare(
        "--modify on the corpus",
        run(cpp + ["--modify", "."], cpp_dir),
        run(py + ["--modify", "."], py_dir),
        failures,
    )
    for rel in ("corpus.cpp", os.path.join("sub", "crlf.h"), "clean.cpp"):
        a = read(os.path.join(cpp_dir, rel)).splitlines(True)
        b = read(os.path.join(py_dir, rel)).splitlines(True)
        if a != b:
            diff = [(x, y) for x, y in zip(a, b) if x != y][:5]
            failures.append(
                "--modify on %s: the files differ, e.g. %r" % (rel, diff)
            )
    compare(
        "check mode after --modify",
        run(cpp + ["."], cpp_dir),
        run(py + ["."], py_dir),
        failures,
    )
    print(
        "corpus: %d lines, %d of them changed by --modify"
        % (
            len(lines),
            sum(
                1
                for x, y in zip(
                    lines,
                    read(os.path.join(cpp_dir, "corpus.cpp"))
                    .decode("latin-1")
                    .split("\n"),
                )
                if x != y
            ),
        )
    )

    compare(
        "check mode on the tree",
        run(cpp + args.dirs, args.tree),
        run(py + args.dirs, args.tree),
        failures,
    )
    for case in (
        [],
        ["--modify"],
        ["-x"],
        ["--qt=7", "."],
        [os.path.join(args.work, "missing")],
    ):
        compare(
            "arguments %r" % case, run(cpp + case), run(py + case), failures
        )

    compare(
        "--modify on a read-only file, messages",
        check_file_writing("C++ tool", cpp, args.work, failures),
        check_file_writing("normalize.py", py, args.work, failures),
        failures,
    )

    for f in failures:
        print("FAIL: " + f)
    print(
        "%s: %d difference(s)"
        % ("equivalence (Qt %d)" % args.qt_major, len(failures))
    )
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
