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

#ifndef Engine_PixelAspectReformat_h
#define Engine_PixelAspectReformat_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <QtCore/QString>

#include "Engine/EngineFwd.h"
#include "Engine/RectI.h"

// openfx-misc's Reformat plug-in
#define PLUGINID_OFX_REFORMAT "net.sf.openfx.Reformat"

NATRON_NAMESPACE_ENTER

/**
 * @brief A node that does not support inputs with different pixel aspect ratios
 * (kOfxImageEffectPropSupportsMultipleClipPARs is 0) gets them resampled by a Reformat node inserted
 * before the input whose PAR differs: OFX lets the host resample them, Natron proposes the Reformat when the
 * user connects such an input in the Node Graph, and Python's Effect.connectInputWithReformat() inserts it.
 **/
namespace PixelAspectReformat {
/**
 * @brief Whether connecting input to the input inputNumber of node would give node, an OpenFX effect that doesn't
 * support multiple clip PARs, inputs with different PARs (main thread only). The input currently connected to inputNumber is not counted.
 * If so, *inputPAR is the output PAR of input and *targetPAR the PAR of the other connected inputs (the smallest
 * one if they differ already): the new input is the one that is adapted, as the maintainers decided. This differs
 * from the common PAR of the OFX specification ("the smallest on all the inputs", the new one included) when the
 * new input has the smallest PAR.
 **/
bool getMismatch(const Node& node, const NodePtr& input, int inputNumber, double* inputPAR, double* targetPAR);

/**
 * @brief The message of a connection with different PARs, naming both nodes and their PARs.
 **/
QString mismatchMessage(const Node& node, const Node& input, double inputPAR, double targetPAR);

/**
 * @brief Logs mismatchMessage() in the error log (the Python and project load connections, which connect anyway).
 **/
void logMismatch(const Node& node, const Node& input, double inputPAR, double targetPAR);

/**
 * @brief Whether the Reformat plug-in was loaded.
 **/
bool isAvailable();

/**
 * @brief The box of the Reformat that resamples an image of format inputFormat (in pixels) and pixel aspect
 * ratio inputPAR to targetPAR, keeping its displayed size: the width scales by inputPAR / targetPAR (rounded
 * to whole pixels), the height stays.
 **/
struct Box
{
    int width;
    int height;
    double par;
};

Box computeBox(const RectI& inputFormat, double inputPAR, double targetPAR);

/**
 * @brief Sets the parameters of a Reformat node to resample its input, of format inputFormat and pixel aspect
 * ratio inputPAR, to targetPAR: type "To Box", box = computeBox(), "Force This Shape" on, Resize Type "Distort"
 * (the box has the displayed size of the input, so the image keeps its place; "None" would be an identity,
 * which passes the input image with its own PAR), not centred, and "Preserve BBox" on (if the plug-in has it), so
 * that what lies outside of the format is kept, and "Keep Origin" on (if the plug-in has it: openfx-misc's Reformat
 * since openfx-misc#807; an earlier build of Reformat 3 doesn't), so that the box starts at the lower-left corner of
 * the input format, rounded to the output pixels: the image keeps its place, within half an output pixel, also when
 * its format doesn't start at (0, 0). Without it, Reformat maps the input format onto a box at (0, 0), and the image
 * moves by the origin of its format. Returns false if a parameter is missing.
 **/
bool configure(const NodePtr& reformat, const RectI& inputFormat, double inputPAR, double targetPAR);

/**
 * @brief Creates a Reformat node in the group of output (without undo/redo command, connections or settings
 * panel), configured to resample input (its format and PAR) to targetPAR, between input and output in the node
 * graph, with a label that says what it does. Returns a null pointer if Reformat is not available, or input has no
 * format.
 * It does not connect it.
 **/
NodePtr create(const NodePtr& input, const NodePtr& output, double targetPAR);

/**
 * @brief Connects input to the input inputNumber of output, through a Reformat created by create() if their
 * PARs differ (getMismatch()). Returns the Reformat, or a null pointer if no Reformat was needed (input is then
 * connected directly). *ok is false if a connection or the creation failed (the Reformat is then removed).
 **/
NodePtr connectWithReformat(const NodePtr& output, int inputNumber, const NodePtr& input, bool* ok);
} // namespace PixelAspectReformat

NATRON_NAMESPACE_EXIT

#endif // Engine_PixelAspectReformat_h
