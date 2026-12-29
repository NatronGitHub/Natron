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

#ifndef Engine_Natron25OcioRoles_h
#define Engine_Natron25OcioRoles_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <map>
#include <optional>
#include <string>

#include <QtCore/QString>

#include "Engine/EngineFwd.h"

NATRON_NAMESPACE_ENTER

/*
 * The OpenColorIO role names in the colorspace parameters of the projects saved by Natron 2.5 and earlier under the
 * blender configuration.
 *
 * Natron 2.0 to 2.5 used the blender configuration by default. The OpenColorIO plug-ins of openfx-io (2.2 and later)
 * saved a role name instead of the colorspace that the user chose when that colorspace was the one of a role
 * (canonicalizeColorSpace() in openfx-io's IOSupport/GenericOCIO.cpp): "color_picking" for Raw, "compositing_log" for
 * lgf, "color_timing" for lg10, "scene_linear" for Linear, "data" for Non-Color. In another configuration, such as
 * Natron's default one, some of these roles name other colorspaces, and the project would render differently without
 * an error. While such a project loads, the role names are replaced by the colorspaces that they meant in blender
 * (Project::restoreNatron25OcioColorSpace()), unless the configuration in use gives the role the same colorspace (the
 * blender configuration itself, or a role whose colorspace has the blender name as an alias).
 */
class Natron25OcioRoles
{
public:
    /// The roles and the colorspace names of an OpenColorIO configuration file, read without OpenColorIO
    struct ConfigNames
    {
        bool read{false}; //!< the file is a configuration: it has roles and colorspace names
        std::map<std::string, std::string> roles; //!< lower-case role name -> colorspace name
        std::map<std::string, std::string> colorspaces; //!< lower-case name or alias -> lower-case name of its colorspace

        /// The lower-case name of the colorspace whose name or alias is name (compared without case), or an empty string
        std::string colorSpaceOf(const std::string& name) const;

        bool hasColorSpace(const std::string& name) const
        {
            return !colorSpaceOf(name).empty();
        }

        /// Whether name (compared without case) is a colorspace, an alias or a role of the configuration. Unlike the
        /// menus of the plug-ins, the names include the inactive colorspaces, and not the named transforms.
        bool hasColorSpaceOrRole(const std::string& name) const;
    };

    /// Reads the roles, the colorspace names and their aliases of an OpenColorIO configuration file (config.ocio): the
    /// roles section, and the name and aliases keys of the items of the colorspaces and display_colorspaces sections.
    static ConfigNames readConfigNames(const QString& file);

    /// The colorspace that a role of the blender configuration of Natron 2.5 names (OpenColorIO-Configs, tag
    /// Natron-v2.5, blender/config.ocio), or nullptr if name (compared without case) is not one of its roles
    static const char* blenderRoleColorSpace(const std::string& name);

    /// Whether knobName is the name of a colorspace parameter of the openfx-io plug-ins (and of the plug-ins that use
    /// its IOSupport): ocioInputSpace and ocioOutputSpace
    static bool isColorSpaceParam(const std::string& knobName);

    /// Whether knobName is the name of the configuration file parameter of these plug-ins: ocioConfigFile
    static bool isConfigFileParam(const std::string& knobName);

    /// Whether folder, the [OCIO] project path that Natron 2.5 saved (the folder of the configuration of the session),
    /// is the folder of a blender configuration: its last component is "blender"
    static bool isBlenderConfigFolder(const std::string& folder);

    /// configFile: the OpenColorIO configuration of the nodes (the OCIO environment variable). An OpenColorIO URI (e.g.
    /// ocio://default) or archive (.ocioz) is not read: its names are unknown.
    explicit Natron25OcioRoles(const QString& configFile);

    /// Whether the names of the configuration are known: a configuration file that was read
    bool isConfigKnown() const
    {
        return _names.read;
    }

    const QString& getConfigFile() const
    {
        return _configFile;
    }

    struct Rewrite
    {
        std::string colorspace; //!< the colorspace that the role named in blender
        bool inConfig{false}; //!< the configuration in use has a colorspace of that name or alias
    };

    /**
     * @brief If value is a role of the blender configuration of Natron 2.5 that the configuration in use, whose names
     * are known, doesn't give the same colorspace, the colorspace that it named in blender.
     **/
    std::optional<Rewrite> rewrite(const std::string& value) const;

private:
    QString _configFile;
    ConfigNames _names;
};

NATRON_NAMESPACE_EXIT

#endif // Engine_Natron25OcioRoles_h
