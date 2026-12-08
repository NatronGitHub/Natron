# normalize

Checks, or fixes with `--modify`, the string-based `SIGNAL()` and `SLOT()` connections of
Natron's own C++ code.

## Why

`QObject::connect(sender, SIGNAL(valueChanged(int)), receiver, SLOT(update(int)))` is the
Qt 4 way of connecting signals and slots. It is not the recommended way with Qt 5 and Qt 6, where
the pointer-to-member form, `QObject::connect(sender, &Sender::valueChanged, receiver,
&Receiver::update)`, is checked at compile time; a string connection only fails at run time, with
a warning. Natron still has many string connections.

The meta-object tables store the signatures in their normalized form, the one
`QMetaObject::normalizedSignature()` gives: no spaces, no `const` and `&` around types passed by
value, `uint` for `unsigned int`, ... `connect()` and `disconnect()` first look a string up as it is
written; when that fails, they normalize it and look it up again, at every call. Writing the strings
normalized avoids that run-time normalization, and keeps one spelling of each signature in the code.

The long-term plan is to port these connections to the pointer-to-member form; normalize keeps the
remaining ones consistent until then.

## Two implementations

- `normalize.py` is the check that the CI and the pre-commit hook run. It needs Python 3.8 or later
  and nothing else, so it needs no build. It applies the rules of Qt 5.15's
  `QMetaObject::normalizedSignature()` by default, or with `--qt=5`, and those of Qt 6 with
  `--qt=6`, ported from qtbase 5.15 and 6.12.
- `main.cpp`, the `normalize` program, calls Qt's own `QMetaObject::normalizedSignature()`, so it
  applies the rules of the Qt it is built with. It is the reference that `normalize.py` is tested
  against. It is built with the tests (`NATRON_BUILD_TESTS`, on by default), as
  `build/tools/normalize/normalize` in a build directory named `build`, and is never installed. It
  accepts `--qt=N` only for the Qt it is built with, and exits with status 2 for the other one.

Both read each file, find the arguments of `SIGNAL(...)` and `SLOT(...)` and normalize them. An
argument that spans several lines is left alone. Files are processed as bytes: their encoding and
line endings are kept. They have the same options, print the same files and exit with the same
statuses; only their default rules differ, on a Qt 6 build (see Usage). The `normalize_tool` test
checks this: both tools run on a scratch directory (`tests/`), then on a generated corpus of
signatures (const and references, unsigned types, templates and `> >`, pointers and const, spaces,
quotes, malformed strings) and on Natron's own code, where they must agree; `normalize.py` runs
there with `--qt=N`, the rules of the Qt N the C++ tool is built with.

Qt 5 and Qt 6 do not always normalize the same way: Qt 6 writes `QVector<T>` as `QList<T>`, `QPair`
as `std::pair`, `> >` as `>>`, `unsigned char`, `unsigned short`, `long long` and
`unsigned long long` as `uchar`, `ushort`, `qlonglong` and `qulonglong`, `short int`, `long int` and
`unsigned long int` as `short`, `long` and `ulong`, and `Foo*const` as `Foo*`, where Qt 5 keeps them
(and writes `>>` as `> >`). In Qt 5, QVector and QList, QPair and std::pair are different types, so
a connection rewritten the Qt 6 way would no longer be found in a Qt 5 build. On RB-2.6, where Qt 5
must keep working, the CI and the hook therefore check the Qt 5 spellings (`normalize.py` without
`--qt`), which a Qt 6 build still finds, after normalizing them again at run time.

## Usage

```
python3 tools/normalize/normalize.py [--modify] [--qt=5|6] <path>...
build/tools/normalize/normalize [--modify] [--qt=5|6] <path>...
```

A `<path>` is a file, or a directory searched recursively for C++ files (`*.cpp`, `*.cxx`, `*.cc`,
`*.h`, `*.hpp`, `*.mm`). Without `--modify`, normalize lists the files that need changes and exits
with status 1 if there are any (0 if there are none, 2 on an error). With `--modify`, it rewrites
them in place (each file is replaced only once it is completely written) and lists them. `--qt=5`
and `--qt=6` select the rules of Qt 5.15 or Qt 6; `normalize.py` uses Qt 5's by default, and the
`normalize` program those of the Qt it is built with.

On RB-2.6, fix the strings only with `normalize.py` without `--qt`. `--modify` with `--qt=6`, or
with a Qt 6 build of the `normalize` program, writes Qt 6 spellings (`QList<int>`, `uchar`,
`std::pair<...>`) that a Qt 5 build does not match, and that the Qt 5 check does not report, since
Qt 5 leaves them as they are.

Run it on Natron's own code only, never on `libs/` or other bundled code. The pre-commit hook defines
the list of these directories, and `.git-hooks/pre-commit --dirs` prints it:

```
python3 tools/normalize/normalize.py $(.git-hooks/pre-commit --dirs)
python3 tools/normalize/normalize.py --modify $(.git-hooks/pre-commit --dirs)
```

## CI check and pre-commit hook

The Linux CI job runs `normalize.py` in check mode on these directories, and fails if a file needs
changes, printing the files and the command that fixes them.

The pre-commit hook (`.git-hooks/pre-commit`) runs `normalize.py` on the staged C++ files. When
strings need normalizing it prints the command to run,
`python3 tools/normalize/normalize.py --modify FILE`; when normalize.py fails, it prints its error.
astyle's `-p` pads the commas in the strings, so the hook normalizes astyle's output before comparing
it with the staged file, and `.git-hooks/pre-commit --fix` runs normalize.py after astyle.
