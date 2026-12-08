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
  `QMetaObject::normalizedSignature()`, ported from qtbase 5.15.
- `main.cpp`, the `normalize` program, calls Qt's own `QMetaObject::normalizedSignature()`. It is the
  reference that `normalize.py` is tested against. It is built with the tests (`NATRON_BUILD_TESTS`,
  on by default), as `build/tools/normalize/normalize` in a build directory named `build`, and is
  never installed.

Both read each file, find the arguments of `SIGNAL(...)` and `SLOT(...)` and normalize them. An
argument that spans several lines is left alone. Files are processed as bytes: their encoding and
line endings are kept. They have the same command line, print the same files and exit with the same
statuses. The `normalize_tool` test checks this: both tools run on a scratch directory (`tests/`),
then on a generated corpus of signatures (const and references, unsigned types, templates and `> >`,
pointers and const, spaces, malformed strings) and on Natron's own code, where they must agree.

Qt 5 and Qt 6 do not always normalize the same way: Qt 6 writes `QVector<T>` as `QList<T>`, `QPair`
as `std::pair`, `> >` as `>>`, and `unsigned char`, `unsigned short`, `long long` and
`unsigned long long` as `uchar`, `ushort`, `qlonglong` and `qulonglong`, where Qt 5 keeps them (and
writes `>>` as `> >`). In Qt 5, QVector and QList, QPair and std::pair are different types, so a
connection rewritten that way would no longer be found. On RB-2.6 the reference is therefore Qt 5:
`normalize.py`, which follows Qt 5, is what CI checks. A Qt 6 build of the `normalize` program does
not make these rewrites, nor accept a `>>` already written: it reports each one and exits with
status 2. The list it checks is not exhaustive: Qt 6 also writes `short int`, `long int` and
`unsigned long int` as `short`, `long` and `ulong`, and `Foo*const` as `Foo*`, which a Qt 6 build
still rewrites. With a Qt 6 build, the `normalize_tool` test therefore compares the two tools on
Natron's own code only.

## Usage

```
python3 tools/normalize/normalize.py [--modify] <path>...
build/tools/normalize/normalize [--modify] <path>...
```

A `<path>` is a file, or a directory searched recursively for C++ files (`*.cpp`, `*.cxx`, `*.cc`,
`*.h`, `*.hpp`, `*.mm`). Without `--modify`, normalize lists the files that need changes and exits
with status 1 if there are any (0 if there are none, 2 on an error). With `--modify`, it rewrites
them in place (each file is replaced only once it is completely written) and lists them.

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
