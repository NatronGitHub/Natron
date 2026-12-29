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

#include "PyPlugExport.h"

#include <algorithm> // min
#include <map>
#include <stdexcept>

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QRegularExpression>

#include "Engine/AppManager.h"
#include "Engine/NodeGroup.h"
#include "Engine/Plugin.h"

NATRON_NAMESPACE_ENTER

namespace {
QString
tr(const char* text)
{
    return QCoreApplication::translate("PyPlugExport", text);
}

// The file as UTF-8 text, as Python reads a source file without a coding line; false if it can't be read
bool
readText(const QString& path,
         QString* text)
{
    QFile file(path);

    if ( !file.open(QIODevice::ReadOnly) ) {
        return false;
    }
    *text = QString::fromUtf8( file.readAll() );

    return true;
}

const QByteArray kUtf8Bom("\xEF\xBB\xBF");

// The file as UTF-8 text, without its byte order mark, which *bom tells (QString::fromUtf8() drops it, and Python
// reads such a file as UTF-8), or throws if it can't be read or isn't UTF-8 (it would be changed by a copy)
QString
readUtf8OrThrow(const QString& path,
                bool* bom)
{
    QFile file(path);

    if ( !file.open(QIODevice::ReadOnly) ) {
        throw std::runtime_error( tr("Cannot read %1").arg(path).toStdString() );
    }
    QByteArray bytes = file.readAll();
    *bom = bytes.startsWith(kUtf8Bom);
    if (*bom) {
        bytes.remove( 0, kUtf8Bom.size() );
    }
    const QString text = QString::fromUtf8(bytes);
    if (text.toUtf8() != bytes) {
        throw std::runtime_error( tr("%1 is not UTF-8 text: the export can't copy it for the new version.").arg(path).toStdString() );
    }

    return text;
}

// Writes text to path in UTF-8, after a byte order mark if bom, replacing it, or throws
void
writeText(const QString& path,
          const QString& text,
          bool bom = false)
{
    QFile file(path);

    if ( !file.open(QIODevice::WriteOnly | QIODevice::Truncate) ) {
        throw std::runtime_error( tr("Cannot open %1").arg(path).toStdString() );
    }
    const QByteArray utf8 = ( bom ? kUtf8Bom : QByteArray() ) + text.toUtf8();
    if ( file.write(utf8) != utf8.size() ) {
        throw std::runtime_error( tr("Cannot write %1").arg(path).toStdString() );
    }
}

// the path, with .py
QString
withPyExtension(const QString& path)
{
    return path.endsWith( QString::fromUtf8(".py") ) ? path : path + QString::fromUtf8(".py");
}

// the canonical path of an existing file, else its absolute path
QString
canonicalPath(const QString& path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();

    return canonical.isEmpty() ? info.absoluteFilePath() : canonical;
}

// The activated plug-ins registered from a PyPlug file, by the canonical path of the file: made once per lookup, as
// each canonical path asks the file system
typedef std::map<QString, const Plugin*> RegisteredFiles;

RegisteredFiles
registeredFiles()
{
    RegisteredFiles files;
    const PluginsMap& plugins = appPTR->getPluginsList();

    for (PluginsMap::const_iterator it = plugins.begin(); it != plugins.end(); ++it) {
        for (const Plugin * plugin : it->second) {
            if ( plugin->isActivated() && !plugin->getPythonModule().isEmpty() ) {
                files.insert( std::make_pair( canonicalPath( withPyExtension( plugin->getPythonModule() ) ), plugin ) );
            }
        }
    }

    return files;
}

// The plug-in registered from the PyPlug file filePath, if any
const Plugin*
registeredPlugin(const QString& filePath,
                 const RegisteredFiles& registered)
{
    const RegisteredFiles::const_iterator found = registered.find( canonicalPath(filePath) );

    return ( found == registered.end() ) ? 0 : found->second;
}

int versionOf(const QString& filePath, const RegisteredFiles& registered);
QString pluginIDOf(const QString& filePath, const RegisteredFiles& registered);
} // anonymous namespace

QString
PyPlugExport::versionedModuleName(const QString& label,
                                  int version)
{
    // not <label><version>: the default script names of the nodes of the PyPlug (SoftGlow2), which the expressions of
    // a group see as variables
    return label + QString::fromUtf8("_v") + QString::number(version);
}

std::set<QString>
PyPlugExport::moduleLevelFunctions(const QString& source)
{
    std::set<QString> names;
    static const QRegularExpression def( QString::fromUtf8("^(?:async[ \\t]+)?def[ \\t]+([A-Za-z_][A-Za-z0-9_]*)"),
                                         QRegularExpression::MultilineOption );

    for (QRegularExpressionMatchIterator it = def.globalMatch(source); it.hasNext(); ) {
        names.insert( it.next().captured(1) );
    }

    return names;
}

QString
PyPlugExport::renameModuleInStrings(const QString& source,
                                    const QString& oldModule,
                                    const QString& newModule,
                                    const std::set<QString>& names,
                                    std::set<QString>* renamed)
{
    if ( names.empty() || oldModule.isEmpty() || (oldModule == newModule) ) {
        return source;
    }
    QStringList escapedNames;
    for (const QString& name : names) {
        escapedNames.push_back( QRegularExpression::escape(name) );
    }
    // <oldModule>.<name> or <oldModule>Ext.<name> as whole identifiers: not preceded by an identifier character or a
    // dot (a.SoftGlow.f), and the name not followed by one (SoftGlow.fx when f is defined)
    const QRegularExpression qualified( QString::fromUtf8("(?<![A-Za-z0-9_.])%1(Ext)?\\.(%2)(?![A-Za-z0-9_])")
                                        .arg( QRegularExpression::escape(oldModule), escapedNames.join( QLatin1Char('|') ) ) );
    const QString replacement = newModule + QString::fromUtf8("\\1.\\2");
    QString result;

    result.reserve( source.size() );
    // The string constants of the source, as Python's tokenizer finds them: a quote outside a comment starts one (its
    // prefix, such as r or f, is before the quote), a backslash escapes the next character, also in a raw string, and
    // a single-quoted string ends at its quote or at the end of the line
    const int n = source.size();
    int i = 0;
    while (i < n) {
        const QChar c = source[i];
        if ( c == QLatin1Char('#') ) {
            int end = source.indexOf(QLatin1Char('\n'), i);
            if (end < 0) {
                end = n;
            }
            result += source.mid(i, end - i);
            i = end;
            continue;
        }
        if ( ( c != QLatin1Char('\'') ) && ( c != QLatin1Char('"') ) ) {
            result += c;
            ++i;
            continue;
        }
        const bool triple = (i + 2 < n) && (source[i + 1] == c) && (source[i + 2] == c);
        const int quoteLength = triple ? 3 : 1;
        int j = i + quoteLength;
        while (j < n) {
            if ( source[j] == QLatin1Char('\\') ) {
                j += 2;
                continue;
            }
            if ( triple ? ( (source[j] == c) && (j + 2 < n) && (source[j + 1] == c) && (source[j + 2] == c) )
                 : ( (source[j] == c) || ( source[j] == QLatin1Char('\n') ) ) ) {
                break;
            }
            ++j;
        }
        j = std::min(j, n);
        const QString body = source.mid(i + quoteLength, j - i - quoteLength);
        if (renamed) {
            for (QRegularExpressionMatchIterator it = qualified.globalMatch(body); it.hasNext(); ) {
                const QRegularExpressionMatch match = it.next();
                renamed->insert( QString::fromUtf8("%1 -> %2%3.%4").arg( match.captured(0), newModule, match.captured(1), match.captured(2) ) );
            }
        }
        QString newBody = body;
        newBody.replace(qualified, replacement);
        result += source.mid(i, quoteLength);
        result += newBody;
        const int closeLength = ( (j < n) && (source[j] == c) ) ? quoteLength : 0;
        result += source.mid(j, closeLength);
        i = j + closeLength;
    }

    return result;
} // PyPlugExport::renameModuleInStrings

int
PyPlugExport::fileVersion(const QString& filePath)
{
    return versionOf( filePath, registeredFiles() );
}

QString
PyPlugExport::filePluginID(const QString& filePath)
{
    return pluginIDOf( filePath, registeredFiles() );
}

namespace {
int
versionOf(const QString& filePath,
          const RegisteredFiles& registered)
{
    if ( !QFile::exists(filePath) ) {
        return 0;
    }
    // the version of the plug-in registered from the file, which getVersion() gave at the startup scan
    if ( const Plugin * plugin = registeredPlugin(filePath, registered) ) {
        return plugin->getMajorVersion();
    }

    // a file that isn't registered (e.g. a directory that isn't in the search path): read without running it, as an
    // exported file writes it
    QString source;
    if ( !readText(filePath, &source) ) {
        return -1;
    }
    static const QRegularExpression literal( QString::fromUtf8("^def[ \\t]+getVersion[ \\t]*\\([ \\t]*\\)[ \\t]*:[ \\t]*\\r?\\n[ \\t]+return[ \\t]+([0-9]+)[ \\t]*\\r?$"),
                                             QRegularExpression::MultilineOption );
    const QRegularExpressionMatch match = literal.match(source);
    if ( match.hasMatch() ) {
        return match.captured(1).toInt();
    }
    // without getVersion(), a PyPlug has version 1 (getGroupInfos())
    static const QRegularExpression getVersion( QString::fromUtf8("^def[ \\t]+getVersion\\b"), QRegularExpression::MultilineOption );

    return getVersion.match(source).hasMatch() ? -1 : 1;
} // versionOf

QString
pluginIDOf(const QString& filePath,
           const RegisteredFiles& registered)
{
    if ( !QFile::exists(filePath) ) {
        return QString();
    }
    if ( const Plugin * plugin = registeredPlugin(filePath, registered) ) {
        return plugin->getPluginID();
    }
    QString source;
    if ( !readText(filePath, &source) ) {
        return QString();
    }
    // as an exported file writes it
    static const QRegularExpression literal( QString::fromUtf8("^def[ \\t]+getPluginID[ \\t]*\\([ \\t]*\\)[ \\t]*:[ \\t]*\\r?\\n[ \\t]+return[ \\t]+(['\"])([^'\"\\n]*)\\1"),
                                             QRegularExpression::MultilineOption );
    const QRegularExpressionMatch match = literal.match(source);

    return match.hasMatch() ? match.captured(2) : QString();
} // pluginIDOf
} // anonymous namespace

PyPlugExportTarget
PyPlugExportTarget::get(const QString& dirPath,
                        const QString& pluginID,
                        const QString& label,
                        int version,
                        const QString& fromFilePath,
                        int fromVersion)
{
    const QString dir = canonicalPath(dirPath);
    const QString labelFile = dir + QLatin1Char('/') + label + QString::fromUtf8(".py");
    const QString versionedFile = dir + QLatin1Char('/') + PyPlugExport::versionedModuleName(label, version) + QString::fromUtf8(".py");

    const RegisteredFiles registered = registeredFiles();
    // the PyPlug files of the directory that hold pluginID, by version, the first found of each version kept
    std::map<int, QString> files;
    const auto add = [&](const QString & path, int fileVersion) {
        if ( (fileVersion > 0) && QFile::exists(path) && ( canonicalPath( QFileInfo(path).absolutePath() ) == dir ) &&
             (pluginIDOf(path, registered) == pluginID) ) {
            files.insert( std::make_pair( fileVersion, canonicalPath(path) ) );
        }
    };
    if ( !fromFilePath.isEmpty() ) {
        const QString from = withPyExtension(fromFilePath);
        add( from, versionOf(from, registered) );
    }
    // the registered ones, also when the Group no longer knows its file (a PyPlug converted to a Group in a project
    // that was saved and opened again)
    for (const RegisteredFiles::value_type& file : registered) {
        if (file.second->getPluginID() == pluginID) {
            add( file.first, file.second->getMajorVersion() );
        }
    }
    add( labelFile, versionOf(labelFile, registered) );
    add( versionedFile, versionOf(versionedFile, registered) );
    // and the other PyPlug files of the directory, also when it isn't in the search path
    const QStringList pyFiles = QDir(dir).entryList(QStringList( QString::fromUtf8("*.py") ), QDir::Files, QDir::Name);
    for (const QString& name : pyFiles) {
        const QString path = dir + QLatin1Char('/') + name;
        add( path, versionOf(path, registered) );
    }

    PyPlugExportTarget target;
    const std::map<int, QString>::const_iterator same = files.find(version);
    if ( same != files.end() ) {
        // the file of this version: replaced in place, whatever its name
        target.filePath = same->second;
        target.moduleName = QFileInfo(target.filePath).completeBaseName();

        return target;
    }
    std::map<int, QString>::const_iterator previous = files.find(fromVersion);
    if ( previous == files.end() ) {
        previous = files.lower_bound(version); // the lowest above version
        if ( previous != files.begin() ) {
            --previous; // the highest below
        }
    }
    if ( previous == files.end() ) {
        // no other version: <label>.py, as before
        target.filePath = labelFile;
        target.moduleName = label;

        return target;
    }
    target.previousFilePath = previous->second;
    target.previousModuleName = QFileInfo(target.previousFilePath).completeBaseName();
    target.filePath = versionedFile;
    target.moduleName = PyPlugExport::versionedModuleName(label, version);
    if ( QFile::exists(target.filePath) ) {
        // not the file of this version (it would be the target above): replacing it would lose what it holds
        if (pluginIDOf(target.filePath, registered) != pluginID) {
            throw std::runtime_error( tr("%1 is the file of another plug-in: rename it, or give this PyPlug another label, "
                                         "to export version %2 next to %3.")
                                      .arg( target.filePath, QString::number(version), target.previousFilePath ).toStdString() );
        }
        // (the multi-argument arg(): a "%2" in a path stays as it is)
        const int heldVersion = versionOf(target.filePath, registered);
        if (heldVersion > 0) {
            throw std::runtime_error( tr("%1 holds version %2 of this PyPlug, not version %3: rename it to export version %3.")
                                      .arg( target.filePath, QString::number(heldVersion), QString::number(version) ).toStdString() );
        }
        throw std::runtime_error( tr("%1 holds another version of this PyPlug, whose number can't be read, not version %2: "
                                     "rename it to export version %2.")
                                  .arg( target.filePath, QString::number(version) ).toStdString() );
    }

    return target;
} // PyPlugExportTarget::get

PyPlugExportReport
exportGroupToPyPlugFile(NodeCollection* group,
                        const PyPlugExportTarget& target,
                        const QString& pluginID,
                        const QString& pluginLabel,
                        const QString& pluginDescription,
                        const QString& pluginIconPath,
                        const QString& pluginGrouping,
                        int version)
{
    PyPlugExportReport report;
    // before a file is opened (truncated): the export fails if the group has a placeholder node (#2174)
    QString content;
    group->exportGroupToPython(pluginID, pluginLabel, pluginDescription, pluginIconPath, pluginGrouping, version, content,
                               target.moduleName);

    QString extSource;
    bool extBom = false; // the Ext file to copy starts with a UTF-8 byte order mark, which the copy keeps
    if ( !target.previousFilePath.isEmpty() ) {
        // the callbacks and expressions that name a function of the previous version's module, which the group got
        // from the previous version's script or Ext file, name the new module, as do those of the Ext copy below
        QString previousSource;
        if ( !readText(target.previousFilePath, &previousSource) ) {
            throw std::runtime_error( tr("Cannot read %1").arg(target.previousFilePath).toStdString() );
        }
        std::set<QString> names = PyPlugExport::moduleLevelFunctions(previousSource);
        const QString previousExt = QFileInfo(target.previousFilePath).absolutePath() + QLatin1Char('/') + target.previousModuleName + QString::fromUtf8("Ext.py");
        const QString newExt = QFileInfo(target.filePath).absolutePath() + QLatin1Char('/') + target.moduleName + QString::fromUtf8("Ext.py");
        const bool copyExt = QFile::exists(previousExt) && !QFile::exists(newExt);
        if ( QFile::exists(previousExt) ) {
            QString previousExtSource;
            if ( copyExt ) {
                previousExtSource = readUtf8OrThrow(previousExt, &extBom);
                extSource = previousExtSource;
            } else if ( !readText(previousExt, &previousExtSource) ) {
                throw std::runtime_error( tr("Cannot read %1").arg(previousExt).toStdString() );
            }
            const std::set<QString> extNames = PyPlugExport::moduleLevelFunctions(previousExtSource);
            names.insert( extNames.begin(), extNames.end() );
        }
        std::set<QString> renamed;
        content = PyPlugExport::renameModuleInStrings(content, target.previousModuleName, target.moduleName, names, &renamed);
        for (const QString& r : renamed) {
            report.renamed.push_back( QFileInfo(target.filePath).fileName() + QString::fromUtf8(": ") + r );
        }
        if ( copyExt ) {
            renamed.clear();
            extSource = PyPlugExport::renameModuleInStrings(extSource, target.previousModuleName, target.moduleName, names, &renamed);
            for (const QString& r : renamed) {
                report.renamed.push_back( QFileInfo(newExt).fileName() + QString::fromUtf8(": ") + r );
            }
            report.extCopiedFrom = previousExt;
            report.extCopiedTo = newExt;
        } else if ( QFile::exists(newExt) ) {
            // exported again: its Ext file is the one that its author may have edited since
            report.extKept = newExt;
        }
    }

    // in UTF-8, as the script says (# -*- coding: utf-8 -*-) and as the projects are saved, whatever the locale:
    // a QTextStream writes the locale encoding on Qt 5 (on Windows, the ANSI code page)
    writeText(target.filePath, content);
    if ( !report.extCopiedTo.isEmpty() ) {
        writeText(report.extCopiedTo, extSource, extBom);
    }

    return report;
} // exportGroupToPyPlugFile

NATRON_NAMESPACE_EXIT
