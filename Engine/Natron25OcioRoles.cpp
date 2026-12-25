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

#include "Natron25OcioRoles.h"

#include <cctype>
#include <vector>

#include <QtCore/QFile>

#include "Global/StrUtils.h"

NATRON_NAMESPACE_ENTER

NATRON_NAMESPACE_ANONYMOUS_ENTER

// The roles of the blender configuration that Natron 2.0 to 2.5 used by default: OpenColorIO-Configs
// (https://github.com/NatronGitHub/OpenColorIO-Configs), tag Natron-v2.5 (3fd16e03481e), blender/config.ocio, which
// the packages of Natron 2.5.0 bundled (tools/jenkins/build-natron.sh of v2.5.0 downloads the tag
// Natron-v<major.minor>). The tags Natron-v2.0 to Natron-v2.4 give these roles the same colorspaces (Natron-v2.0 to
// v2.2 have no rendering and data roles). openfx-io 2.2 to 2.5 saved only scene_linear, data, color_picking,
// compositing_log and color_timing under blender (canonicalizeColorSpace() checks scene_linear, default, reference,
// data, color_picking, compositing_log, color_timing, texture_paint and matte_paint, in that order, and the first
// role of a colorspace wins): the other entries are the rest of blender's roles, which no project has.
const struct
{
    const char* role;
    const char* colorspace;
} kBlenderRoles[] = {
    { "reference", "Linear" },
    { "scene_linear", "Linear" },
    { "rendering", "Linear" },
    { "default_byte", "sRGB" },
    { "default_float", "Linear" },
    { "default_sequencer", "sRGB" },
    { "color_picking", "Raw" },
    { "texture_paint", "Raw" },
    { "color_timing", "lg10" },
    { "compositing_log", "lgf" },
    { "data", "Non-Color" },
};

std::string
toLower(std::string s)
{
    for (char& c : s) {
        c = static_cast<char>( std::tolower( static_cast<unsigned char>(c) ) );
    }

    return s;
}

std::size_t
indentOf(const std::string& line)
{
    std::size_t i = 0;
    while ( (i < line.size()) && (line[i] == ' ') ) {
        ++i;
    }

    return i;
}

bool
startsWithItem(const std::string& text)
{
    return (text == "-") || (text.compare(0, 2, "- ") == 0);
}

// a YAML scalar: the text between its quotes, or the text without its comment and its spaces
std::string
scalar(const std::string& text)
{
    const std::string s = StrUtils::trim_copy(text);
    if ( !s.empty() && ( (s[0] == '"') || (s[0] == '\'') ) ) {
        const std::size_t close = s.find(s[0], 1);

        return (close == std::string::npos) ? std::string() : s.substr(1, close - 1);
    }
    if ( !s.empty() && (s[0] == '#') ) {
        return std::string();
    }
    std::string v = s;
    const std::size_t comment = v.find(" #");
    if (comment != std::string::npos) {
        v.erase(comment);
    }

    return StrUtils::trim_copy(v);
}

// the items of a YAML flow sequence or mapping, "[a, b]" or "{name: a, aliases: [b, c]}", split at its top-level commas
std::vector<std::string>
flowItems(const std::string& text)
{
    std::vector<std::string> items;
    const std::string s = StrUtils::trim_copy(text);
    if ( (s.size() < 2) || ( (s[0] != '[') && (s[0] != '{') ) ) {
        return items;
    }
    int depth = 0;
    char quote = 0;
    std::string item;
    for (std::size_t i = 1; i < s.size(); ++i) {
        const char c = s[i];
        if (quote) {
            if (c == quote) {
                quote = 0;
            }
        } else if ( (c == '"') || (c == '\'') ) {
            quote = c;
        } else if ( (c == '[') || (c == '{') ) {
            ++depth;
        } else if ( (c == ']') || (c == '}') ) {
            if (depth == 0) {
                break;
            }
            --depth;
        } else if ( (c == ',') && (depth == 0) ) {
            items.push_back( StrUtils::trim_copy(item) );
            item.clear();
            continue;
        }
        item.push_back(c);
    }
    item = StrUtils::trim_copy(item);
    if ( !item.empty() ) {
        items.push_back(item);
    }

    return items;
}

// "key: value" -> key, value; false if text has no ": " (or ends with ':')
bool
keyValue(const std::string& text,
         std::string* key,
         std::string* value)
{
    std::size_t colon = text.find(": ");
    if (colon == std::string::npos) {
        if ( text.empty() || (text[text.size() - 1] != ':') ) {
            return false;
        }
        colon = text.size() - 1;
    }
    *key = scalar( text.substr(0, colon) );
    *value = (colon + 1 < text.size()) ? text.substr(colon + 1) : std::string();

    return !key->empty();
}

// the colorspace being read: its name and its aliases, in any order
class ColorSpaceReader
{
public:
    explicit ColorSpaceReader(std::map<std::string, std::string>* colorspaces)
        : _colorspaces(colorspaces)
    {
    }

    // a key of the colorspace; true if it is "aliases:" followed by a block sequence
    bool addKey(const std::string& key,
                const std::string& value)
    {
        if (key == "name") {
            _name = toLower( scalar(value) );
        } else if (key == "aliases") {
            if ( scalar(value).empty() ) {
                return true;
            }
            for (const std::string& alias : flowItems(value)) {
                addAlias(alias);
            }
        }

        return false;
    }

    void addAlias(const std::string& alias)
    {
        const std::string name = toLower( scalar(alias) );
        if ( !name.empty() ) {
            _aliases.push_back(name);
        }
    }

    // the end of the colorspace: its names are recorded (the first colorspace of a name wins, as in OpenColorIO)
    void end()
    {
        if ( !_name.empty() ) {
            _colorspaces->emplace(_name, _name);
            for (const std::string& alias : _aliases) {
                _colorspaces->emplace(alias, _name);
            }
        }
        _name.clear();
        _aliases.clear();
    }

private:
    std::map<std::string, std::string>* _colorspaces;
    std::string _name;
    std::vector<std::string> _aliases;
};

NATRON_NAMESPACE_ANONYMOUS_EXIT

std::string
Natron25OcioRoles::ConfigNames::colorSpaceOf(const std::string& name) const
{
    const std::map<std::string, std::string>::const_iterator found = colorspaces.find( toLower(name) );

    return ( found == colorspaces.end() ) ? std::string() : found->second;
}

bool
Natron25OcioRoles::ConfigNames::hasColorSpaceOrRole(const std::string& name) const
{
    return hasColorSpace(name) || ( roles.find( toLower(name) ) != roles.end() );
}

Natron25OcioRoles::ConfigNames
Natron25OcioRoles::readConfigNames(const QString& file)
{
    ConfigNames names;
    QFile f(file);

    if ( file.isEmpty() || !f.open(QIODevice::ReadOnly) ) {
        return names;
    }
    enum SectionEnum
    {
        eSectionOther,
        eSectionRoles,
        eSectionColorSpaces,
    };
    SectionEnum section = eSectionOther;
    ColorSpaceReader colorspace(&names.colorspaces);
    std::size_t itemIndent = std::string::npos; // the column of the "- " of the colorspaces
    std::size_t keyIndent = std::string::npos; // the column of the keys of the current colorspace
    bool inAliases = false; // in the block sequence of the aliases of the current colorspace
    while ( !f.atEnd() ) {
        std::string line = f.readLine().toStdString();
        while ( !line.empty() && ( (line[line.size() - 1] == '\n') || (line[line.size() - 1] == '\r') ) ) {
            line.erase(line.size() - 1);
        }
        const std::size_t indent = indentOf(line);
        if ( (indent == line.size()) || (line[indent] == '#') ) {
            continue;
        }
        const std::string text = line.substr(indent);
        std::string key, value;
        if (inAliases) {
            if ( startsWithItem(text) && (indent >= keyIndent) ) {
                colorspace.addAlias( text.substr(1) );
                continue;
            }
            inAliases = false;
        }
        const bool colorspaceItem = (section == eSectionColorSpaces) && startsWithItem(text) &&
                                    ( (itemIndent == std::string::npos) || (indent == itemIndent) );
        if ( (indent == 0) && !colorspaceItem ) {
            // a section (a colorspaces sequence may start at column 0)
            colorspace.end();
            section = eSectionOther;
            if ( keyValue(text, &key, &value) ) {
                if (key == "roles") {
                    section = eSectionRoles;
                    for (const std::string& item : flowItems(value)) {
                        std::string role, name;
                        if ( keyValue(item, &role, &name) && !scalar(name).empty() ) {
                            names.roles[toLower(role)] = scalar(name);
                        }
                    }
                } else if ( (key == "colorspaces") || (key == "display_colorspaces") ) {
                    section = eSectionColorSpaces;
                    itemIndent = keyIndent = std::string::npos;
                }
            }
            continue;
        }
        if (section == eSectionRoles) {
            if ( keyValue(text, &key, &value) && !scalar(value).empty() ) {
                names.roles[toLower(key)] = scalar(value);
            }
        } else if (colorspaceItem) {
            // a colorspace: "- !<ColorSpace>", maybe followed by a flow mapping or its first key
            colorspace.end();
            itemIndent = indent;
            keyIndent = indent + 2;
            std::string rest = StrUtils::trim_copy( text.substr(1) );
            if (rest.compare(0, 2, "!<") == 0) {
                const std::size_t tagEnd = rest.find('>');
                rest = (tagEnd == std::string::npos) ? std::string() : StrUtils::trim_copy( rest.substr(tagEnd + 1) );
            }
            if ( !rest.empty() && (rest[0] == '{') ) {
                for (const std::string& item : flowItems(rest)) {
                    if ( keyValue(item, &key, &value) ) {
                        colorspace.addKey(key, value);
                    }
                }
            } else if ( keyValue(rest, &key, &value) ) {
                inAliases = colorspace.addKey(key, value);
            }
        } else if ( (section == eSectionColorSpaces) && (indent == keyIndent) && keyValue(text, &key, &value) ) {
            inAliases = colorspace.addKey(key, value);
        }
    }
    colorspace.end();
    names.read = !names.roles.empty() && !names.colorspaces.empty();

    return names;
} // Natron25OcioRoles::readConfigNames

const char*
Natron25OcioRoles::blenderRoleColorSpace(const std::string& name)
{
    for (const auto& role : kBlenderRoles) {
        if ( StrUtils::iequals(name, role.role) ) {
            return role.colorspace;
        }
    }

    return nullptr;
}

bool
Natron25OcioRoles::isColorSpaceParam(const std::string& knobName)
{
    // kOCIOParamInputSpace and kOCIOParamOutputSpace of openfx-io's IOSupport/GenericOCIO.h
    return (knobName == "ocioInputSpace") || (knobName == "ocioOutputSpace");
}

bool
Natron25OcioRoles::isConfigFileParam(const std::string& knobName)
{
    // kOCIOParamConfigFile of openfx-io's IOSupport/GenericOCIO.h
    return knobName == "ocioConfigFile";
}

bool
Natron25OcioRoles::isBlenderConfigFolder(const std::string& folder)
{
    std::string f = folder;
    while ( !f.empty() && ( (f[f.size() - 1] == '/') || (f[f.size() - 1] == '\\') ) ) {
        f.erase(f.size() - 1);
    }
    const std::size_t sep = f.find_last_of("/\\");

    return f.substr( (sep == std::string::npos) ? 0 : sep + 1 ) == "blender";
}

Natron25OcioRoles::Natron25OcioRoles(const QString& configFile)
    : _configFile(configFile)
{
    const QString lower = configFile.toLower();
    if ( !lower.startsWith( QString::fromUtf8("ocio://") ) && !lower.endsWith( QString::fromUtf8(".ocioz") ) ) {
        _names = readConfigNames(configFile);
    }
}

std::optional<Natron25OcioRoles::Rewrite>
Natron25OcioRoles::rewrite(const std::string& value) const
{
    const char* blender = blenderRoleColorSpace(value);
    if ( !blender || !_names.read ) {
        return std::nullopt;
    }
    const std::map<std::string, std::string>::const_iterator role = _names.roles.find( toLower(value) );
    if ( ( role != _names.roles.end() ) && StrUtils::iequals(value, "data") ) {
        // OpenColorIO defines the data role in every configuration: non-color data, which no conversion changes, as
        // blender's Non-Color (e.g. raw in nuke-default, which has no Non-Color)
        return std::nullopt;
    }
    const std::string target = _names.colorSpaceOf(blender);
    if ( ( role != _names.roles.end() ) &&
         ( StrUtils::iequals(role->second, blender) || ( !target.empty() && (_names.colorSpaceOf(role->second) == target) ) ) ) {
        // the role names the same colorspace as in blender (the blender configuration, or an alias)
        return std::nullopt;
    }
    Rewrite r;
    r.colorspace = blender;
    r.inConfig = !target.empty();

    return r;
}

NATRON_NAMESPACE_EXIT
