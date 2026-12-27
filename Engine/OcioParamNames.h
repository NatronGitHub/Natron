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

#ifndef NATRON_ENGINE_OCIOPARAMNAMES_H
#define NATRON_ENGINE_OCIOPARAMNAMES_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

// The script names of the OpenColorIO parameters, and the identifiers of the OpenColorIO plug-ins, of openfx-io
// (https://github.com/NatronGitHub/openfx-io), which the Engine reads: the Read and Write nodes, the project load and its
// report, the OCIO configuration of the project, and the plug-in documentation. Each name is the one of the openfx-io
// source given above it: a rename there must be made here too.

NATRON_NAMESPACE_ENTER

// IOSupport/GenericOCIO.h (the readers, the writers and the OCIO plug-ins): the configuration file, the input and
// output colorspaces (strings, saved) and their menus (choices of the names of the configuration of the node, not
// saved), the help buttons and the OCIO context
constexpr const char* kOcioParamConfigFile = "ocioConfigFile"; // kOCIOParamConfigFile
constexpr const char* kOcioParamInputSpace = "ocioInputSpace"; // kOCIOParamInputSpace
constexpr const char* kOcioParamInputSpaceChoice = "ocioInputSpaceIndex"; // kOCIOParamInputSpaceChoice
constexpr const char* kOcioParamOutputSpace = "ocioOutputSpace"; // kOCIOParamOutputSpace
constexpr const char* kOcioParamOutputSpaceChoice = "ocioOutputSpaceIndex"; // kOCIOParamOutputSpaceChoice
constexpr const char* kOcioParamHelp = "ocioHelp"; // kOCIOHelpButton
constexpr const char* kOcioParamHelpLooks = "ocioHelpLooks"; // kOCIOHelpLooksButton
constexpr const char* kOcioParamHelpDisplays = "ocioHelpDisplays"; // kOCIOHelpDisplaysButton
constexpr const char* kOcioParamContext = "Context"; // kOCIOParamContext

// OCIO/OCIODisplay.cpp: the display and the view (strings, saved) and their menus
constexpr const char* kOcioDisplayPluginID = "fr.inria.openfx.OCIODisplay"; // kPluginIdentifier
constexpr const char* kOcioParamDisplay = "display"; // kParamDisplay
constexpr const char* kOcioParamDisplayChoice = "displayIndex"; // kParamDisplayChoice
constexpr const char* kOcioParamView = "view"; // kParamView
constexpr const char* kOcioParamViewChoice = "viewIndex"; // kParamViewChoice

// OCIO/OCIOLookTransform.cpp: the looks of the Look Combination (a string), and the menu of the look of its Single Look
// mode (a choice)
constexpr const char* kOcioParamLookCombination = "lookCombination"; // kParamLookCombination
constexpr const char* kOcioParamLookChoice = "lookChoice"; // kParamLookChoice

// OCIO/OCIOFileTransform.cpp: the CCC id (a string, saved) and its menu
constexpr const char* kOcioFileTransformPluginID = "fr.inria.openfx.OCIOFileTransform"; // kPluginIdentifier
constexpr const char* kOcioParamCccId = "cccId"; // kParamCCCID
constexpr const char* kOcioParamCccIdChoice = "cccIdIndex"; // kParamCCCIDChoice

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_OCIOPARAMNAMES_H
