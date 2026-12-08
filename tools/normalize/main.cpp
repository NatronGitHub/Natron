/****************************************************************************
**
** Copyright (C) 2015 The Qt Company Ltd.
** Copyright (C) 2018-2027 The Natron developers
** Contact: http://www.qt.io/licensing/
**
** This file is part of the utils of the Qt Toolkit.
**
** $QT_BEGIN_LICENSE:LGPL$
** Commercial License Usage
** Licensees holding valid commercial Qt licenses may use this file in
** accordance with the commercial license agreement provided with the
** Software or, alternatively, in accordance with the terms contained in
** a written agreement between you and The Qt Company. For licensing terms
** and conditions see http://www.qt.io/terms-conditions. For further
** information use the contact form at http://www.qt.io/contact-us.
**
** GNU Lesser General Public License Usage
** Alternatively, this file may be used under the terms of the GNU Lesser
** General Public License version 2.1 or version 3 as published by the Free
** Software Foundation and appearing in the file LICENSE.LGPLv21 and
** LICENSE.LGPLv3 included in the packaging of this file. Please review the
** following information to ensure the GNU Lesser General Public License
** requirements will be met: https://www.gnu.org/licenses/lgpl.html and
** http://www.gnu.org/licenses/old-licenses/lgpl-2.1.html.
**
** As a special exception, The Qt Company gives you certain additional
** rights. These rights are described in The Qt Company LGPL Exception
** version 1.1, included in the file LGPL_EXCEPTION.txt in this package.
**
** GNU General Public License Usage
** Alternatively, this file may be used under the terms of the GNU
** General Public License version 3.0 as published by the Free Software
** Foundation and appearing in the file LICENSE.GPL included in the
** packaging of this file.  Please review the following information to
** ensure the GNU General Public License version 3.0 requirements will be
** met: http://www.gnu.org/copyleft/gpl.html.
**
** $QT_END_LICENSE$
**
****************************************************************************/

// normalize: list (or, with --modify, rewrite) the C++ files whose SIGNAL() and SLOT()
// strings are not in the form QMetaObject::normalizedSignature() gives. See README.md.
// Based on Qt 4's util/normalize, ported to Qt 5 and Qt 6. The files are processed as bytes,
// so their encoding and line endings are kept. On RB-2.6 the reference is a Qt 5 build; the CI
// and the pre-commit hook run normalize.py, which follows Qt 5's rules and is tested against this
// program (the normalize_tool test).

#include <QtCore/QByteArray>
#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaObject>
#include <QtCore/QSaveFile>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include <algorithm>
#include <cstdio>

namespace {

bool
isIdentifierChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

// Qt 6 spells some types differently from Qt 5: QVector<T> is QList<T>, QPair is std::pair,
// "> >" is ">>", unsigned char is uchar... A Qt 5 build compares the strings with the signatures
// that Qt 5's moc stores, so a Qt 6 build must not introduce these spellings, nor accept ">>",
// which Qt 5 always writes "> >". The list is not exhaustive: the Qt 5 build is the reference.
bool
isQt6OnlyRewrite(const QByteArray &signature,
                 const QByteArray &normalized)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    if ( normalized.contains(">>") ) {
        return true;
    }
    for ( const char* token : { "QList<", "std::pair<", "uchar", "ushort", "qlonglong", "qulonglong" } ) {
        if ( normalized.count(token) > signature.count(token) ) {
            return true;
        }
    }
#else
    Q_UNUSED(signature);
    Q_UNUSED(normalized);
#endif

    return false;
}

struct Counts
{
    int changed = 0; // arguments normalized
    int refused = 0; // arguments a Qt 6 build would spell differently from Qt 5, left alone
};

// Normalizes every SIGNAL(...) and SLOT(...) argument in `text`, in place (`path` is for the messages).
// An argument that spans several lines is left alone.
Counts
normalizeText(QByteArray &text,
              const QString &path)
{
    Counts counts;
    for (const QByteArray &keyword : { QByteArray("SIGNAL"), QByteArray("SLOT") }) {
        qsizetype pos = 0;
        while ( ( pos = text.indexOf(keyword, pos) ) != -1 ) {
            const qsizetype keywordStart = pos;
            pos += keyword.size();
            // a whole word: not Q_SLOTS, Q_SIGNAL, MYSLOT...
            if ( ( keywordStart > 0 && isIdentifierChar( text.at(keywordStart - 1) ) ) ||
                 ( pos < text.size() && isIdentifierChar( text.at(pos) ) ) ) {
                continue;
            }
            qsizetype open = pos;
            while ( open < text.size() && (text.at(open) == ' ' || text.at(open) == '\t') ) {
                ++open;
            }
            if ( open >= text.size() || text.at(open) != '(' ) {
                continue;
            }
            // find the matching closing parenthesis on the same line
            qsizetype close = open + 1;
            int depth = 1;
            for (; close < text.size() && depth > 0; ++close) {
                const char c = text.at(close);
                if (c == '\n') {
                    break;
                } else if (c == '(') {
                    ++depth;
                } else if (c == ')') {
                    --depth;
                }
            }
            if (depth != 0) {
                continue;
            }
            // text[open + 1, close - 1) is the argument
            const qsizetype start = open + 1;
            const qsizetype length = close - 1 - start;
            const QByteArray signature = text.mid(start, length);
            const QByteArray normalized = QMetaObject::normalizedSignature( signature.constData() );
            if ( isQt6OnlyRewrite(signature, normalized) ) {
                std::fprintf( stderr, "normalize: %s:%d: Qt 6 normalizes %s as %s, which Qt 5 spells differently: "
                                      "use a Qt 5 build\n",
                              qPrintable(path), int( text.left(start).count('\n') ) + 1, signature.constData(),
                              normalized.constData() );
                ++counts.refused;
                pos = start + length;
            } else if (normalized == signature) {
                pos = start + length;
            } else {
                text.replace(start, length, normalized);
                ++counts.changed;
                pos = start + normalized.size();
            }
        }
    }

    return counts;
}

bool
isSourceFile(const QString &path)
{
    static const char* const suffixes[] = { ".cpp", ".cxx", ".cc", ".h", ".hpp", ".mm" };

    for (const char* suffix : suffixes) {
        if ( path.endsWith( QLatin1String(suffix) ) ) {
            return true;
        }
    }

    return false;
}

void
printUsage()
{
    std::printf("usage: normalize [--modify] <path>...\n"
                "  Lists the files that contain SIGNAL() or SLOT() strings that are not normalized\n"
                "  (QMetaObject::normalizedSignature()), and exits with status 1 if there are any.\n"
                "  A <path> is a file, or a directory searched recursively for C++ files\n"
                "  (*.cpp, *.cxx, *.cc, *.h, *.hpp, *.mm).\n"
                "  --modify: normalize them in place and list the files changed.\n");
}

enum class Result { Clean, NeedsChanges, Error };

Result
processFile(const QString &path,
            bool modify,
            int *totalChanged)
{
    QFile file(path);

    if ( !file.open(QIODevice::ReadOnly) ) {
        std::fprintf( stderr, "normalize: cannot read %s: %s\n", qPrintable(path), qPrintable( file.errorString() ) );

        return Result::Error;
    }
    QByteArray text = file.readAll();
    file.close();
    const Counts counts = normalizeText(text, path);
    const Result unchanged = counts.refused > 0 ? Result::Error : Result::Clean;
    if (counts.changed == 0) {
        return unchanged;
    }
    *totalChanged += counts.changed;
    std::printf( "%s\n", qPrintable(path) );
    if (!modify) {
        return counts.refused > 0 ? Result::Error : Result::NeedsChanges;
    }
    // QSaveFile: the file is replaced only once it is completely written
    QSaveFile out(path);
    if ( !out.open(QIODevice::WriteOnly) || (out.write(text) != text.size()) || !out.commit() ) {
        std::fprintf( stderr, "normalize: cannot write %s: %s\n", qPrintable(path), qPrintable( out.errorString() ) );

        return Result::Error;
    }

    return unchanged;
}
} // anon namespace

int
main(int argc,
     char *argv[])
{
    QCoreApplication app(argc, argv);
    QStringList args = QCoreApplication::arguments();

    args.removeFirst();
    bool modify = false;
    if ( !args.isEmpty() && ( args.first() == QLatin1String("--modify") ) ) {
        modify = true;
        args.removeFirst();
    }
    if ( args.isEmpty() ) {
        printUsage();

        return 2;
    }

    QStringList files;
    for (const QString &arg : args) {
        const QFileInfo info(arg);
        if ( arg.startsWith( QLatin1Char('-') ) ) {
            std::fprintf( stderr, "normalize: unknown option %s\n", qPrintable(arg) );
            printUsage();

            return 2;
        } else if ( info.isFile() ) {
            files << arg;
        } else if ( info.isDir() ) {
            QStringList found;
            QDirIterator it(arg, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
            while ( it.hasNext() ) {
                const QString path = it.next();
                if ( isSourceFile(path) ) {
                    found << path;
                }
            }
            std::sort( found.begin(), found.end() );
            files << found;
        } else {
            std::fprintf( stderr, "normalize: no such file or directory: %s\n", qPrintable(arg) );

            return 2;
        }
    }

    bool needsChanges = false;
    bool error = false;
    int totalChanged = 0;
    for (const QString &path : files) {
        switch ( processFile(path, modify, &totalChanged) ) {
        case Result::Clean:
            break;
        case Result::NeedsChanges:
            needsChanges = true;
            break;
        case Result::Error:
            error = true;
            break;
        }
    }
    if (totalChanged > 0) {
        std::fprintf(stderr, "normalize: %d SIGNAL()/SLOT() string(s) %s\n", totalChanged,
                     modify ? "normalized" : "to normalize; run normalize --modify on the files listed");
    }

    return error ? 2 : (needsChanges ? 1 : 0);
}
