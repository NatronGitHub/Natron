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

#include "PixelAspectReformat.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <string>

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/LogEntry.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/Plugin.h"

// The parameters of openfx-misc's Reformat (Reformat/Reformat.cpp)
#define kReformatParamType "reformatType"
#define kReformatParamBoxSize "boxSize"
#define kReformatParamBoxFixed "boxFixed"
#define kReformatParamBoxPAR "boxPar"
#define kReformatParamResize "resize"
#define kReformatParamCenter "reformatCentered"
#define kReformatParamPreserveBBox "preserveBB"
#define kReformatParamKeepOrigin "keepOrigin" // Reformat 3 (openfx-misc#807)

NATRON_NAMESPACE_ENTER

namespace PixelAspectReformat {
namespace {
// A PAR as the messages and labels show it: 6 significant digits, without trailing zeros
QString
parString(double par)
{
    return QString::number(par, 'g', 6);
}

// Sets the choice to the first of the options (an ID, or the label for an older plug-in) that it has
bool
setChoice(const KnobChoicePtr& choice,
          std::initializer_list<const char*> options)
{
    if (!choice) {
        return false;
    }
    for (const char * option : options) {
        if ( choice->hasOption_mt_safe(option) ) {
            ignore_result( choice->setValueFromID(option, 0) );

            return true;
        }
    }

    return false;
}
} // anon namespace

bool
getMismatch(const Node& node,
            const NodePtr& input,
            int inputNumber,
            double* inputPAR,
            double* targetPAR)
{
    EffectInstancePtr effect = node.getEffectInstance();

    // an OpenFX property: the built-in nodes with several inputs (Group, JoinViews, RotoPaint...) give them to
    // nodes inside them, or handle them
    if ( !input || !effect || !effect->isOpenFX() || effect->supportsMultipleClipPARs() || !input->getEffectInstance() ) {
        return false;
    }
    const double par = input->getEffectInstance()->getAspectRatio(-1);
    bool found = false;
    bool differ = false;
    double smallest = 0.;
    const std::vector<NodeWPtr>& inputs = node.getGuiInputs();
    for (std::size_t i = 0; i < inputs.size(); ++i) {
        NodePtr other = inputs[i].lock();
        if ( ( (int)i == inputNumber ) || !other || !other->getEffectInstance() ) {
            continue;
        }
        const double otherPAR = other->getEffectInstance()->getAspectRatio(-1);
        if (otherPAR != par) {
            differ = true;
        }
        smallest = found ? std::min(smallest, otherPAR) : otherPAR;
        found = true;
    }
    if (!differ) {
        return false;
    }
    if (inputPAR) {
        *inputPAR = par;
    }
    if (targetPAR) {
        *targetPAR = smallest;
    }

    return true;
}

QString
mismatchMessage(const Node& node,
                const Node& input,
                double inputPAR,
                double targetPAR)
{
    return QCoreApplication::translate("PixelAspectReformat", "%1 has a pixel aspect ratio of %2, but the other inputs of %3 have %4, "
                                       "and %3 does not support inputs with different pixel aspect ratios.")
           .arg( QString::fromUtf8( input.getLabel_mt_safe().c_str() ) )
           .arg( parString(inputPAR) )
           .arg( QString::fromUtf8( node.getLabel_mt_safe().c_str() ) )
           .arg( parString(targetPAR) );
}

void
logMismatch(const Node& node,
            const Node& input,
            double inputPAR,
            double targetPAR)
{
    LogEntry::LogEntryColor c;

    if ( node.getColor(&c.r, &c.g, &c.b) ) {
        c.colorSet = true;
    }
    const QString message = QCoreApplication::translate("PixelAspectReformat", "Warning: %1 This might yield unwanted results: "
                                                        "insert a Reformat that resamples %2 (in Python: "
                                                        "Effect.connectInputWithReformat()).")
                            .arg( mismatchMessage(node, input, inputPAR, targetPAR) )
                            .arg( QString::fromUtf8( input.getLabel_mt_safe().c_str() ) );
    appPTR->writeToErrorLog_mt_safe(QString::fromUtf8( node.getScriptName_mt_safe().c_str() ), QDateTime::currentDateTime(), message, false, c);
}

bool
isAvailable()
{
    try {
        Plugin* plugin = appPTR->getPluginBinary(QString::fromUtf8(PLUGINID_OFX_REFORMAT), -1, -1, false);

        return plugin != 0;
    } catch (const std::exception&) {
        return false;
    }
}

Box
computeBox(const RectI& inputFormat,
           double inputPAR,
           double targetPAR)
{
    Box box;

    box.width = std::max( 1, (int)std::floor(inputFormat.width() * inputPAR / targetPAR + 0.5) );
    box.height = std::max( 1, inputFormat.height() );
    box.par = targetPAR;

    return box;
}

bool
configure(const NodePtr& reformat,
          const RectI& inputFormat,
          double inputPAR,
          double targetPAR)
{
    if (!reformat) {
        return false;
    }
    KnobChoicePtr type = std::dynamic_pointer_cast<KnobChoice>( reformat->getKnobByName(kReformatParamType) );
    KnobChoicePtr resize = std::dynamic_pointer_cast<KnobChoice>( reformat->getKnobByName(kReformatParamResize) );
    KnobIntPtr boxSize = std::dynamic_pointer_cast<KnobInt>( reformat->getKnobByName(kReformatParamBoxSize) );
    KnobDoublePtr boxPAR = std::dynamic_pointer_cast<KnobDouble>( reformat->getKnobByName(kReformatParamBoxPAR) );
    KnobBoolPtr boxFixed = std::dynamic_pointer_cast<KnobBool>( reformat->getKnobByName(kReformatParamBoxFixed) );
    KnobBoolPtr center = std::dynamic_pointer_cast<KnobBool>( reformat->getKnobByName(kReformatParamCenter) );

    if ( !type || !resize || !boxSize || (boxSize->getDimension() != 2) || !boxPAR || !boxFixed || !center ) {
        return false;
    }
    // the type first: choosing a type sets the box of the other types
    if ( !setChoice(type, { "box", "To Box" }) || !setChoice(resize, { "distort", "Distort" }) ) {
        return false;
    }
    const Box box = computeBox(inputFormat, inputPAR, targetPAR);
    ignore_result( boxSize->setValue(box.width, ViewSpec::all(), 0) );
    ignore_result( boxSize->setValue(box.height, ViewSpec::all(), 1) );
    ignore_result( boxPAR->setValue(box.par) );
    ignore_result( boxFixed->setValue(true) );
    ignore_result( center->setValue(false) );
    // keep what lies outside of the format (overscan, a Transform, a Blur), as the other inputs do: Reformat crops
    // its output to the box otherwise
    KnobBoolPtr preserveBBox = std::dynamic_pointer_cast<KnobBool>( reformat->getKnobByName(kReformatParamPreserveBBox) );
    if (preserveBBox) {
        ignore_result( preserveBBox->setValue(true) );
    }
    // keep the place of an input whose format doesn't start at (0, 0), e.g. an EXR display window with an offset: a
    // PAR change only relabels the pixels, and Reformat maps the input format onto a box at (0, 0) otherwise (Keep
    // Origin starts the box at the input format's lower-left corner). Older builds of the plug-in don't have it.
    KnobBoolPtr keepOrigin = std::dynamic_pointer_cast<KnobBool>( reformat->getKnobByName(kReformatParamKeepOrigin) );
    if (keepOrigin) {
        ignore_result( keepOrigin->setValue(true) );
    }

    return true;
}

NodePtr
create(const NodePtr& input,
       const NodePtr& output,
       double targetPAR)
{
    if ( !input || !output || !input->getEffectInstance() || !isAvailable() ) {
        return NodePtr();
    }
    NodeCollectionPtr group = output->getGroup();
    AppInstancePtr app = output->getApp();
    EffectInstancePtr inputEffect = input->getEffectInstance();
    const double inputPAR = inputEffect->getAspectRatio(-1);
    // in pixels at inputPAR, as Reformat reads it (a node always has one: its first input's, or the project's)
    const RectI format = inputEffect->getOutputFormat();
    if ( !group || !app || format.isNull() ) {
        return NodePtr();
    }
    CreateNodeArgs args(PLUGINID_OFX_REFORMAT, group);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
    NodePtr reformat = app->createNode(args);
    if (!reformat) {
        return NodePtr();
    }
    if ( !configure(reformat, format, inputPAR, targetPAR) ) {
        reformat->destroyNode(false, false);

        return NodePtr();
    }
    reformat->setLabel( QCoreApplication::translate("PixelAspectReformat", "%1 (PAR %2 to %3)")
                        .arg( QString::fromUtf8( reformat->getLabel().c_str() ) )
                        .arg( parString(inputPAR) )
                        .arg( parString(targetPAR) ).toStdString() );

    // halfway between the two nodes
    double ix, iy, ox, oy, iw, ih, ow, oh, rw, rh;
    input->getPosition(&ix, &iy);
    input->getSize(&iw, &ih);
    output->getPosition(&ox, &oy);
    output->getSize(&ow, &oh);
    reformat->getSize(&rw, &rh);
    reformat->setPosition( ( (ix + iw / 2) + (ox + ow / 2) ) / 2 - rw / 2, ( (iy + ih / 2) + (oy + oh / 2) ) / 2 - rh / 2 );

    return reformat;
}

NodePtr
connectWithReformat(const NodePtr& output,
                    int inputNumber,
                    const NodePtr& input,
                    bool* ok)
{
    *ok = false;
    if (!output || !input) {
        return NodePtr();
    }
    double inputPAR, targetPAR;
    if ( !getMismatch(*output, input, inputNumber, &inputPAR, &targetPAR) ) {
        *ok = output->connectInput(input, inputNumber);

        return NodePtr();
    }
    // the connection must be possible, apart from the PARs, before the Reformat is created
    const Node::CanConnectInputReturnValue ret = output->canConnectInput(input, inputNumber);
    if ( (ret != Node::eCanConnectInput_ok) && (ret != Node::eCanConnectInput_differentPars) &&
         (ret != Node::eCanConnectInput_differentFPS) ) {
        return NodePtr();
    }
    NodePtr reformat = create(input, output, targetPAR);
    if (!reformat) {
        return NodePtr();
    }
    if ( !reformat->connectInput(input, 0) || !output->connectInput(reformat, inputNumber) ) {
        reformat->destroyNode(false, false);

        return NodePtr();
    }
    *ok = true;

    return reformat;
}
} // namespace PixelAspectReformat

NATRON_NAMESPACE_EXIT
