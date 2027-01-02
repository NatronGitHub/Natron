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

#include "GPUApiOrder.h"

#include <algorithm>
#include <cassert>
#include <map>
#include <utility>

#include <QtCore/QString>
#include <QtCore/QStringList>

NATRON_NAMESPACE_ENTER

const char*
gpuApiName(GPUApi api)
{
    switch (api) {
    case GPUApi::Metal:
        return "Metal";
    case GPUApi::CUDA:
        return "CUDA";
    case GPUApi::OpenCL:
        return "OpenCL";
    case GPUApi::OpenGL:
        return "OpenGL";
    }

    return "";
}

const std::array<GPUApi, kGPUApiCount>&
gpuApis()
{
    static const std::array<GPUApi, kGPUApiCount> apis = { { GPUApi::Metal, GPUApi::CUDA, GPUApi::OpenCL, GPUApi::OpenGL } };

    return apis;
}

std::string
gpuApiNames(GPUApiSet apis)
{
    std::vector<std::string> names;
    for (GPUApi api : gpuApis()) {
        if ( apis & gpuApiBit(api) ) {
            names.push_back( gpuApiName(api) );
        }
    }
    std::string ret;
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (i > 0) {
            ret += (i + 1 == names.size()) ? " or " : ", ";
        }
        ret += names[i];
    }

    return ret;
}

bool
GPUApiOrder::allows(GPUApi api) const
{
    const auto end = apis.begin() + used;

    return std::find(apis.begin(), end, api) != end;
}

namespace GPUApiList {
const char* const kCPU = "CPU";

namespace {
/// the usual case of a known entry (an API or the CPU), "" if it isn't known
std::string
knownEntry(const std::string& entry)
{
    const QString e = QString::fromStdString(entry);
    if (e.compare( QLatin1String(kCPU), Qt::CaseInsensitive ) == 0) {
        return kCPU;
    }
    for (GPUApi api : gpuApis()) {
        if (e.compare( QLatin1String( gpuApiName(api) ), Qt::CaseInsensitive ) == 0) {
            return gpuApiName(api);
        }
    }

    return std::string();
}

/// the entries as they are written, without the spaces around them
std::vector<std::string>
split(const std::string& list)
{
    std::vector<std::string> ret;
    if ( QString::fromStdString(list).trimmed().isEmpty() ) {
        return ret;
    }
    for ( const QString& e : QString::fromStdString(list).split( QLatin1Char(',') ) ) {
        ret.push_back( e.trimmed().toStdString() );
    }

    return ret;
}

bool
contains(const std::vector<std::string>& entries,
         const std::string& entry)
{
    return std::find(entries.begin(), entries.end(), entry) != entries.end();
}

/// the lines of pluginGPUAPIOrder: the plug-in ID and its list (an ID has no '=')
std::vector<std::pair<std::string, std::string> >
splitLines(const std::string& lines)
{
    std::vector<std::pair<std::string, std::string> > ret;
    for ( const QString& l : QString::fromStdString(lines).split(QLatin1Char('\n'), Qt::SkipEmptyParts) ) {
        const QString line = l.trimmed();
        if ( !line.isEmpty() ) {
            const int equal = line.indexOf( QLatin1Char('=') );
            ret.push_back( std::make_pair( line.left(equal).trimmed().toStdString(),
                                           (equal < 0) ? std::string() : line.mid(equal + 1).trimmed().toStdString() ) );
        }
    }

    return ret;
}
} // anonymous namespace

std::string
defaultList()
{
    return join( entries( std::string() ) );
}

std::string
join(const std::vector<std::string>& entries)
{
    std::string ret;
    for (const std::string& e : entries) {
        ret += ( ret.empty() ? "" : "," ) + e;
    }

    return ret;
}

std::vector<std::string>
entries(const std::string& list)
{
    std::vector<std::string> ret;
    for ( const std::string& e : split(list) ) {
        const std::string known = knownEntry(e);
        const std::string& entry = known.empty() ? e : known;
        if ( !entry.empty() && !contains(ret, entry) ) {
            ret.push_back(entry);
        }
    }
    if ( ret.empty() ) {
        for (GPUApi api : gpuApis()) {
            ret.push_back( gpuApiName(api) );
        }
    }
    if ( !contains(ret, kCPU) ) {
        ret.push_back(kCPU);
    }
    for (GPUApi api : gpuApis()) {
        if ( !contains( ret, gpuApiName(api) ) ) {
            ret.push_back( gpuApiName(api) );
        }
    }

    return ret;
}

GPUApiOrder
order(const std::string& list,
      bool canRenderOnCPU)
{
    GPUApiOrder ret;
    int n = 0;
    if (!canRenderOnCPU) {
        // the named APIs: entries() puts the others last
        std::vector<std::string> named = split(list);
        named.erase( std::remove( named.begin(), named.end(), std::string() ), named.end() );
        ret.used = named.empty() ? kGPUApiCount :
                   std::count_if(gpuApis().begin(), gpuApis().end(), [&named](GPUApi api) {
            return std::any_of(named.begin(), named.end(), [api](const std::string & e) { return knownEntry(e) == gpuApiName(api); });
        });
    }
    for ( const std::string& e : entries(list) ) {
        if (e == kCPU) {
            if (canRenderOnCPU) {
                ret.used = n;
            }
            continue;
        }
        for (GPUApi api : gpuApis()) {
            if (e == gpuApiName(api)) {
                ret.apis[n++] = api;
            }
        }
    }
    assert(n == kGPUApiCount); // entries() has each API once

    return ret;
}

std::string
error(const std::string& list)
{
    const std::vector<std::string> given = split(list);
    if ( list.empty() ) {
        return std::string();
    }
    const std::string expected = " (expected a list such as \"" + defaultList() + "\")";
    if ( given.empty() ) {
        return "a list of spaces is not a GPU API order" + expected;
    }
    std::vector<std::string> seen;
    for (const std::string& e : given) {
        const std::string known = knownEntry(e);
        if ( known.empty() ) {
            return "\"" + e + "\" is not a GPU API" + expected;
        }
        if ( contains(seen, known) ) {
            return known + " is repeated" + expected;
        }
        seen.push_back(known);
    }

    return contains(seen, kCPU) ? std::string() : "CPU is missing" + expected;
}

std::string
ofPlugin(const std::string& lines,
         const std::string& pluginID)
{
    for ( const std::pair<std::string, std::string>& line : splitLines(lines) ) {
        if (line.first == pluginID) {
            return line.second;
        }
    }

    return std::string();
}

std::string
withPlugin(const std::string& lines,
           const std::string& pluginID,
           const std::string& list)
{
    std::map<std::string, std::string> lists;
    for ( const std::pair<std::string, std::string>& line : splitLines(lines) ) {
        lists.insert(line);
    }
    lists[pluginID] = list;
    std::string ret;
    for (const std::pair<const std::string, std::string>& line : lists) {
        if ( !line.second.empty() ) {
            ret += line.first + '=' + line.second + '\n';
        }
    }

    return ret;
}

std::string
pluginsError(const std::string& lines)
{
    for ( const std::pair<std::string, std::string>& line : splitLines(lines) ) {
        if ( line.first.empty() || line.second.empty() ) {
            return "\"" + line.first + "\": expected lines <plug-in ID>=<list>, such as net.sf.cImg.CImgBlur=" + defaultList();
        }
        const std::string e = error(line.second);
        if ( !e.empty() ) {
            return line.first + ": " + e;
        }
    }

    return std::string();
}
} // namespace GPUApiList

NATRON_NAMESPACE_EXIT
