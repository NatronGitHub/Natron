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

#ifndef NATRON_ENGINE_PROJECTLOADREPORT_H
#define NATRON_ENGINE_PROJECTLOADREPORT_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <cstddef>
#include <list>
#include <string>

#include <QString>
#include <QStringList>

#include "Engine/EngineFwd.h"

// The parts of the report of a project load that the GUI shows (GuiAppInstance::showPluginVersionsReport(), #2951,
// #3164) and that name the nodes for the user: Project::getPluginVersionsReport() uses them, with the nodes whose
// OpenColorIO names are not in their configuration.

NATRON_NAMESPACE_ENTER

struct NewerMajorNode; // Engine/Project.h

// The OpenColorIO parameters of the openfx-io plug-ins (IOSupport/GenericOCIO.cpp and OCIO/OCIODisplay.cpp of
// https://github.com/NatronGitHub/openfx-io): the configuration file, and the names of the configuration, each a
// string parameter (saved) and the menu of the names of the configuration of the node (a choice parameter, not saved):
// the input and output color spaces, which GenericOCIO checks, then the display and the view, which OCIODisplay checks
// in that order (a change of the display may change the view)
constexpr const char* kOcioParamConfigFile = "ocioConfigFile";
constexpr std::size_t kOcioColorspaceParamCount = 2; // the first ones of kOcioNameParams
constexpr const char* kOcioNameParams[][2] = {
    { "ocioInputSpace", "ocioInputSpaceIndex" },
    { "ocioOutputSpace", "ocioOutputSpaceIndex" },
    { "display", "displayIndex" },
    { "view", "viewIndex" },
};

// The menu of name, a name (a string) of kOcioNameParams; NULL if name is not one of them
inline const char*
ocioNameMenu(const std::string& name)
{
    for (const auto& names : kOcioNameParams) {
        if (name == names[0]) {
            return names[1];
        }
    }

    return nullptr;
}

// Whether name is the configuration file or a name (a string) of kOcioNameParams
inline bool
isOcioKnobName(const std::string& name)
{
    return (name == kOcioParamConfigFile) || ocioNameMenu(name);
}

/**
 * @brief Whether the plug-in shows the name of str, a string of kOcioNameParams, as text, and not its menu, menu:
 * the configuration of the node doesn't have the name (see missingOcioNamesReport()).
 **/
bool isOcioNameShownAsText(const KnobI& str, const KnobI& menu);

/**
 * @brief The decoder (encoder) of a Read (Write) node, which is not one of the nodes of the project; NULL for another
 * node.
 **/
NodePtr embeddedReaderOrWriter(const Node& node);

/**
 * @brief The name of the node fullName (fully qualified) of project for the user, as Find in the Node Graph finds it
 * (it matches the labels of the nodes of the graph that is shown): its label, followed by the labels of the groups
 * whose graph has it, from the project's ("Blur1 in Group1 > Group2"), then its fully qualified script name when it
 * is not the same as these labels (a node or a group whose label is not its script name: "Soft blur in Group1, script
 * name Group1.Blur1"). A node inside a PyPlug, whose graph the user doesn't edit, is named after the PyPlug, by its
 * label and groups ("Blur1 in the PyPlug My plug in Group1, script name Group1.MyPlug1.Blur1"). fullName if there is
 * no such node.
 **/
QString searchableNodeName(const NodeCollection& project, const std::string& fullName);

/**
 * @brief A plug-in or PyPlug for the user: the label of its version major (-1: the newest) and its ID, or its ID if
 * it is not installed.
 **/
QString pluginForUser(const std::string& pluginID, int major);

/**
 * @brief The line of the report of a project load for node, named nodeName, whose plug-in is plugin: its version and
 * the newest one.
 **/
QString describeNewerMajorNode(const NewerMajorNode& node, const QString& nodeName, const QString& plugin);

/**
 * @brief The line of the report of a project load for node, named nodeName, whose PyPlug is pyPlug: its version, the
 * installed one, and the one used.
 **/
QString describePyPlugVersionNode(const PyPlugVersionNode& node, const QString& nodeName, const QString& pyPlug);

/**
 * @brief The lines of the report of a project load on the nodes of project, also in its Groups and PyPlugs, whose
 * OpenColorIO color space, display or view is not in their OpenColorIO configuration, one parameter per line, and
 * those that have no configuration (their configuration doesn't load), one node per line, in the order of the
 * nodes, named by searchableNodeName() (#3164): e.g. a project made with the blender configuration of Natron 2.5,
 * loaded with another one. These are the parameters of the OpenColorIO plug-ins of openfx-io (OCIOColorSpace,
 * OCIODisplay, OCIOLookTransform, the readers and writers, of Read and Write nodes too): a name (ocioInputSpace,
 * ocioOutputSpace, display, view), which the plug-in shows instead of its menu of the names of the configuration
 * (ocioInputSpaceIndex...) when the menu doesn't have it. Empty if none.
 **/
QStringList missingOcioNamesReport(const NodeCollection& project);

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_PROJECTLOADREPORT_H
