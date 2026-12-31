/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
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

#include "RotoPaint.h"

#include <sstream> // stringstream
#include <cassert>
#include <stdexcept>
#include <functional>
#include <list>
#include <memory> // make_shared
#include <set>
#include <vector>

#include "Engine/AppInstance.h"
#include "Engine/Hash64.h"
#include "Engine/Image.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeMetadata.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/Project.h"
#include "Engine/MergingEnum.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoContextPrivate.h" // the life time choices of the strokes
#include "Engine/RotoLayer.h" // complete for the templates of RotoContextPrivate.h
#include "Engine/Bezier.h"
#include "Engine/BezierCP.h"
#include "Engine/KnobTypes.h"
#include "Engine/RotoStrokeItem.h"
#include "Engine/RotoDrawableItem.h"
#include "Engine/RotoPoint.h"
#include "Engine/RotoUndoCommand.h"
#include "Engine/RotoPaintInteract.h"
#include "Engine/TimeLine.h"
#include "Engine/Transform.h"
#include "Engine/ViewIdx.h"


#include "Global/GLIncludes.h"
#include "Global/GlobalDefines.h"


#define ROTOPAINT_MASK_INPUT_INDEX 10

#define ROTOPAINT_VIEWER_UI_SECTIONS_SPACING_PX 5

NATRON_NAMESPACE_ENTER


std::string
RotoPaint::getPluginDescription() const
{
    return "RotoPaint is a vector based free-hand drawing node that helps for tasks such as rotoscoping, matting, etc...";
}

RotoPaint::RotoPaint(NodePtr node,
                     bool isPaintByDefault)
    : EffectInstance(node)
    , _imp( new RotoPaintPrivate(this, isPaintByDefault) )
{
    setSupportsRenderScaleMaybe(eSupportsYes);
}

RotoPaint::~RotoPaint()
{
}

bool
RotoPaint::isDefaultBehaviourPaintContext() const
{
    return _imp->isPaintByDefault;
}

std::string
RotoPaint::getPluginID() const
{
    return PLUGINID_NATRON_ROTOPAINT;
}

std::string
RotoPaint::getPluginLabel() const
{
    return "RotoPaint";
}

std::string
RotoNode::getPluginID() const
{
    return PLUGINID_NATRON_ROTO;
}

std::string
RotoNode::getPluginLabel() const
{
    return "Roto";
}

std::string
RotoNode::getPluginDescription() const
{
    return "Create masks and shapes";
}

bool
RotoPaint::isHostChannelSelectorSupported(bool* defaultR,
                                          bool* defaultG,
                                          bool* defaultB,
                                          bool* defaultA) const
{
    //Use our own selectors, we don't want Natron to copy back channels
    *defaultR = true;
    *defaultG = true;
    *defaultB = true;
    *defaultA = true;

    return false;
}

bool
RotoNode::isHostChannelSelectorSupported(bool* defaultR,
                                         bool* defaultG,
                                         bool* defaultB,
                                         bool* defaultA) const
{
    *defaultR = false;
    *defaultG = false;
    *defaultB = false;
    *defaultA = true;

    return false;
}

std::string
RotoPaint::getInputLabel (int inputNb) const
{
    if (inputNb == ROTOPAINT_MASK_INPUT_INDEX) {
        return "Mask";
    } else if (inputNb == 0) {
        return "Bg";
    } else {
        std::stringstream ss;
        ss << "Bg" << inputNb + 1;

        return ss.str();
    }
}

bool
RotoPaint::isInputMask(int inputNb) const
{
    return inputNb == ROTOPAINT_MASK_INPUT_INDEX;
}

void
RotoPaint::addAcceptedComponents(int inputNb,
                                 std::list<ImagePlaneDesc>* comps)
{
    if (inputNb != ROTOPAINT_MASK_INPUT_INDEX) {
        comps->push_back( ImagePlaneDesc::getRGBAComponents() );
        comps->push_back( ImagePlaneDesc::getRGBComponents() );
        comps->push_back( ImagePlaneDesc::getXYComponents() );
    }
    comps->push_back( ImagePlaneDesc::getAlphaComponents() );
}

void
RotoPaint::addSupportedBitDepth(std::list<ImageBitDepthEnum>* depths) const
{
    depths->push_back(eImageBitDepthFloat);
}

// What the Premultiply of a Roto or RotoPaint node multiplies the red, green and blue of its output by (#2418)
#define kRotoPaintParamPremultiplyBy "premultiplyBy"
#define kRotoPaintParamPremultiplyByLabel "Premultiply by"
#define kRotoPaintParamPremultiplyByHint \
    "What Premultiply multiplies the red, green and blue channels of the output by.\n" \
    "The projects, the copies and the PyPlugs that Natron 2.5 and earlier saved open with Output alpha, which they were " \
    "made with; new nodes use Shapes, and so do the PyPlugs written by hand. A preset saved by Natron 2.5 leaves " \
    "Premultiply by as it is on the node."
#define kRotoPaintParamPremultiplyByOptionShapes "shapes", "Shapes", \
    "The alpha that the shapes and paint strokes draw over a transparent image: outside them, the " \
    "colour is black (the alpha of the output is unchanged)."
#define kRotoPaintParamPremultiplyByOptionOutputAlpha "outputAlpha", "Output alpha", \
    "The alpha of the output, the background's included, as Natron 2.5 and earlier did."

// The format of a Roto or RotoPaint node without a Bg input (#2804), as the reference host's format parameter: with a
// Bg, the node has the Bg's format
#define kRotoPaintParamOutputFormatType "outputFormatType"
#define kRotoPaintParamOutputFormatTypeLabel "Output Format"
#define kRotoPaintParamOutputFormatTypeHint \
    "The format of the output when the Bg input is not connected (with a Bg input, the output has the format of the " \
    "Bg). Clip To Format clips to it, and an inverted shape covers it."
#define kRotoPaintParamOutputFormatTypeOptionProject "project", "Project", \
    "The project format, which the output follows when it changes."
#define kRotoPaintParamOutputFormatTypeOptionFormat "format", "Format", "The format chosen in the next parameter."
#define kRotoPaintParamOutputFormatTypeOptionInputs "inputs", "Inputs", \
    "The format of the first input that is connected, in input order (Bg2 to Bg10, then the Mask), or the project " \
    "format without one, as Natron 2.5 and earlier did."
#define kRotoPaintParamOutputFormatLabel "Format"
#define kRotoPaintParamOutputFormatHint "The format of the output without a Bg input, when Output Format is Format."

enum RotoPaintOutputFormatTypeEnum
{
    eRotoPaintOutputFormatTypeProject = 0,
    eRotoPaintOutputFormatTypeFormat,
    eRotoPaintOutputFormatTypeInputs // Natron 2.5: the default metadata
};

enum RotoPaintPremultiplyByEnum
{
    eRotoPaintPremultiplyByShapes = 0,
    eRotoPaintPremultiplyByOutputAlpha
};

// Clip To of a Roto or RotoPaint node (#2330): the region its output is clipped to, with the options of the reference
// host and the same IDs as the Clip To of openfx-misc's Roto plug-in
#define kRotoPaintParamClipType "clipType"
#define kRotoPaintParamClipTypeLabel "Clip To"
#define kRotoPaintParamClipTypeHint \
    "The region the output is clipped to, while a shape or a paint stroke is drawn at the frame: the output is the " \
    "union of the Bg input and the shapes, clipped to this region, and black outside it. Without any shape or paint " \
    "stroke, the Bg input is passed through unclipped. With a Mask input, only the shapes and strokes are clipped: " \
    "outside the region, the output is the Bg input as it comes in. A Mix below 1 mixes the clipped output with the Bg " \
    "input, outside the region too. The format is that of the Bg input, or the Output Format without a Bg input.\n" \
    "The projects, the copies and the PyPlugs that Natron 2.5 and earlier saved open with No Clip, which they were made " \
    "with; new nodes use Format, and so do the PyPlugs written by hand. A preset saved by Natron 2.5 leaves Clip To as " \
    "it is on the node."
#define kRotoPaintParamClipTypeOptionNone "none", "No Clip", "Do not clip the output."
#define kRotoPaintParamClipTypeOptionBBox "bbox", "BBox", \
    "Clip the output to the region of definition of the Bg input (no clip without a Bg input)."
#define kRotoPaintParamClipTypeOptionFormat "format", "Format", \
    "Clip the output to the format of the Bg input (the project format without a Bg input)."
#define kRotoPaintParamClipTypeOptionUnion "union", "Union BBox+Format", \
    "Clip the output to the union of the region of definition and the format of the Bg input (the project format " \
    "without a Bg input)."
#define kRotoPaintParamClipTypeOptionIntersect "intersect", "Intersect BBox+Format", \
    "Clip the output to the intersection of the region of definition and the format of the Bg input (the project " \
    "format without a Bg input)."

enum RotoPaintClipTypeEnum
{
    eRotoPaintClipTypeNone = 0,
    eRotoPaintClipTypeBBox,
    eRotoPaintClipTypeFormat,
    eRotoPaintClipTypeUnion,
    eRotoPaintClipTypeIntersect
};

void
RotoPaint::initializeKnobs()
{
    //This page is created in the RotoContext, before initializeKnobs() is called.
    KnobPagePtr generalPage = std::dynamic_pointer_cast<KnobPage>( getKnobByName("General") );

    assert(generalPage);


    KnobSeparatorPtr sep = AppManager::createKnob<KnobSeparator>(this, tr("Output"), 1, false);
    generalPage->addKnob(sep);


    std::string channelNames[4] = {kNatronOfxParamProcessR, kNatronOfxParamProcessG, kNatronOfxParamProcessB, kNatronOfxParamProcessA};
    std::string channelLabels[4] = {"R", "G", "B", "A"};
    bool defaultValues[4];
    bool channelSelectorSupported = isHostChannelSelectorSupported(&defaultValues[0], &defaultValues[1], &defaultValues[2], &defaultValues[3]);
    Q_UNUSED(channelSelectorSupported);

    for (int i = 0; i < 4; ++i) {
        KnobBoolPtr enabled =  AppManager::createKnob<KnobBool>(this, channelLabels[i], 1, false);
        enabled->setName(channelNames[i]);
        enabled->setAnimationEnabled(false);
        enabled->setAddNewLine(i == 3);
        enabled->setDefaultValue(defaultValues[i]);
        enabled->setHintToolTip( tr("Enable drawing onto this channel") );
        // with only A checked and no colour input, the output is alpha-only (getPreferredMetadata())
        enabled->setIsMetadataSlave(true);
        generalPage->addKnob(enabled);
        _imp->enabledKnobs[i] = enabled;
    }


    KnobBoolPtr premultKnob = AppManager::createKnob<KnobBool>(this, tr("Premultiply"), 1, false);
    premultKnob->setName("premultiply");
    premultKnob->setHintToolTip( tr("When checked, the red, green and blue channels of the output are multiplied by the alpha that the shapes "
                                    "and paint strokes draw over a transparent image (see Premultiply by).\n"
                                    "The pixels outside of the shapes and paint strokes are then black; the alpha of the output is unchanged "
                                    "(that of the background outside them).\n"
                                    "This should only be used if all the inputs are Opaque or UnPremultiplied, and only the Alpha channel "
                                    "is selected to be drawn by this node.") );
    premultKnob->setDefaultValue(false);
    premultKnob->setAnimationEnabled(false);
    premultKnob->setIsMetadataSlave(true);
    _imp->premultKnob = premultKnob;
    generalPage->addKnob(premultKnob);

    KnobChoicePtr premultByKnob = AppManager::createKnob<KnobChoice>( this, tr(kRotoPaintParamPremultiplyByLabel) );
    premultByKnob->setName(kRotoPaintParamPremultiplyBy);
    premultByKnob->setHintToolTip( tr(kRotoPaintParamPremultiplyByHint) );
    {
        std::vector<ChoiceOption> options;
        assert(options.size() == eRotoPaintPremultiplyByShapes);
        options.push_back( ChoiceOption(kRotoPaintParamPremultiplyByOptionShapes) );
        assert(options.size() == eRotoPaintPremultiplyByOutputAlpha);
        options.push_back( ChoiceOption(kRotoPaintParamPremultiplyByOptionOutputAlpha) );
        premultByKnob->populateChoices(options);
    }
    premultByKnob->setDefaultValue( (int)eRotoPaintPremultiplyByShapes );
    premultByKnob->setAnimationEnabled(false);
    generalPage->addKnob(premultByKnob);
    _imp->premultByKnob = premultByKnob;

    KnobChoicePtr clipTypeKnob = AppManager::createKnob<KnobChoice>( this, tr(kRotoPaintParamClipTypeLabel) );
    clipTypeKnob->setName(kRotoPaintParamClipType);
    clipTypeKnob->setHintToolTip( tr(kRotoPaintParamClipTypeHint) );
    {
        std::vector<ChoiceOption> options;
        assert(options.size() == eRotoPaintClipTypeNone);
        options.push_back( ChoiceOption(kRotoPaintParamClipTypeOptionNone) );
        assert(options.size() == eRotoPaintClipTypeBBox);
        options.push_back( ChoiceOption(kRotoPaintParamClipTypeOptionBBox) );
        assert(options.size() == eRotoPaintClipTypeFormat);
        options.push_back( ChoiceOption(kRotoPaintParamClipTypeOptionFormat) );
        assert(options.size() == eRotoPaintClipTypeUnion);
        options.push_back( ChoiceOption(kRotoPaintParamClipTypeOptionUnion) );
        assert(options.size() == eRotoPaintClipTypeIntersect);
        options.push_back( ChoiceOption(kRotoPaintParamClipTypeOptionIntersect) );
        clipTypeKnob->populateChoices(options);
    }
    // Format, the default of the reference host
    clipTypeKnob->setDefaultValue( (int)eRotoPaintClipTypeFormat );
    clipTypeKnob->setAnimationEnabled(false);
    generalPage->addKnob(clipTypeKnob);
    _imp->clipTypeKnob = clipTypeKnob;

    // the format without a Bg input: the project's (the default: what Natron 2.5 did) or one of the project's formats
    // (the knobs named kNatronParamFormatChoice, Size and Par, which Node::findPluginFormatKnobs() fills and keeps in
    // step)
    {
        KnobChoicePtr type = AppManager::createKnob<KnobChoice>( this, tr(kRotoPaintParamOutputFormatTypeLabel) );
        type->setName(kRotoPaintParamOutputFormatType);
        type->setHintToolTip( tr(kRotoPaintParamOutputFormatTypeHint) );
        std::vector<ChoiceOption> options;
        assert(options.size() == eRotoPaintOutputFormatTypeProject);
        options.push_back( ChoiceOption(kRotoPaintParamOutputFormatTypeOptionProject) );
        assert(options.size() == eRotoPaintOutputFormatTypeFormat);
        options.push_back( ChoiceOption(kRotoPaintParamOutputFormatTypeOptionFormat) );
        assert(options.size() == eRotoPaintOutputFormatTypeInputs);
        options.push_back( ChoiceOption(kRotoPaintParamOutputFormatTypeOptionInputs) );
        type->populateChoices(options);
        type->setDefaultValue( (int)eRotoPaintOutputFormatTypeProject );
        type->setAnimationEnabled(false);
        type->setIsMetadataSlave(true);
        type->setAddNewLine(false);
        generalPage->addKnob(type);
        _imp->outputFormatTypeKnob = type;

        KnobChoicePtr format = AppManager::createKnob<KnobChoice>( this, tr(kRotoPaintParamOutputFormatLabel) );
        format->setName(kNatronParamFormatChoice);
        format->setHintToolTip( tr(kRotoPaintParamOutputFormatHint) );
        format->setAnimationEnabled(false);
        format->setIsMetadataSlave(true);
        format->setSecretByDefault(true);
        generalPage->addKnob(format);
        _imp->outputFormatKnob = format;

        KnobIntPtr size = AppManager::createKnob<KnobInt>(this, std::string(kNatronParamFormatSize), 2);
        size->setName(kNatronParamFormatSize);
        size->setIsMetadataSlave(true);
        size->setAnimationEnabled(false);
        generalPage->addKnob(size);
        _imp->outputFormatSizeKnob = size;

        KnobDoublePtr par = AppManager::createKnob<KnobDouble>(this, std::string(kNatronParamFormatPar), 1);
        par->setName(kNatronParamFormatPar);
        par->setDefaultValue(1.);
        par->setIsMetadataSlave(true);
        par->setAnimationEnabled(false);
        generalPage->addKnob(par);
        _imp->outputFormatParKnob = par;
    }

    // A node made while a project saved by Natron 2.5 or earlier loads (also by its PyPlugs) premultiplies as Natron
    // 2.5 did, by the output alpha, doesn't clip its output, and has the format of its inputs without a Bg, unless the
    // project saved the parameters
    {
        const AppInstancePtr app = getApp();
        if ( app && app->getProject()->isLoadingProjectOlderThan26() ) {
            // modifications, which the project saves (the changes made while the knobs are made are not counted)
            premultByKnob->setValue( (int)eRotoPaintPremultiplyByOutputAlpha );
            premultByKnob->computeHasModifications();
            clipTypeKnob->setValue( (int)eRotoPaintClipTypeNone );
            clipTypeKnob->computeHasModifications();
            const KnobChoicePtr outputFormatType = _imp->outputFormatTypeKnob.lock();
            outputFormatType->setValue( (int)eRotoPaintOutputFormatTypeInputs );
            outputFormatType->computeHasModifications();
        }
    }

    RotoContextPtr context = getNode()->getRotoContext();
    assert(context);
    QObject::connect( context.get(), SIGNAL(refreshViewerOverlays()), this, SLOT(onRefreshAsked()) );
    QObject::connect( context.get(), SIGNAL(selectionChanged(int)), this, SLOT(onSelectionChanged(int)) );
    QObject::connect( context.get(), SIGNAL(itemLockedChanged(int)), this, SLOT(onCurveLockedChanged(int)) );
    QObject::connect( context.get(), SIGNAL(breakMultiStroke()), this, SLOT(onBreakMultiStrokeTriggered()) );

    /// Initializing the viewer interface
    KnobButtonPtr autoKeyingEnabled = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamAutoKeyingEnabledLabel) );
    autoKeyingEnabled->setName(kRotoUIParamAutoKeyingEnabled);
    autoKeyingEnabled->setHintToolTip( tr(kRotoUIParamAutoKeyingEnabledHint) );
    autoKeyingEnabled->setEvaluateOnChange(false);
    autoKeyingEnabled->setCheckable(true);
    autoKeyingEnabled->setDefaultValue(true);
    autoKeyingEnabled->setSecretByDefault(true);
    autoKeyingEnabled->setInViewerContextCanHaveShortcut(true);
    autoKeyingEnabled->setIconLabel(NATRON_IMAGES_PATH "autoKeyingEnabled.png", true);
    autoKeyingEnabled->setIconLabel(NATRON_IMAGES_PATH "autoKeyingDisabled.png", false);
    generalPage->addKnob(autoKeyingEnabled);
    _imp->ui->autoKeyingEnabledButton = autoKeyingEnabled;

    KnobButtonPtr featherLinkEnabled = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamFeatherLinkEnabledLabel) );
    featherLinkEnabled->setName(kRotoUIParamFeatherLinkEnabled);
    featherLinkEnabled->setCheckable(true);
    featherLinkEnabled->setEvaluateOnChange(false);
    featherLinkEnabled->setDefaultValue(true);
    featherLinkEnabled->setSecretByDefault(true);
    featherLinkEnabled->setInViewerContextCanHaveShortcut(true);
    featherLinkEnabled->setHintToolTip( tr(kRotoUIParamFeatherLinkEnabledHint) );
    featherLinkEnabled->setIconLabel(NATRON_IMAGES_PATH "featherLinkEnabled.png", true);
    featherLinkEnabled->setIconLabel(NATRON_IMAGES_PATH "featherLinkDisabled.png", false);
    generalPage->addKnob(featherLinkEnabled);
    _imp->ui->featherLinkEnabledButton = featherLinkEnabled;

    KnobButtonPtr displayFeatherEnabled = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamDisplayFeatherLabel) );
    displayFeatherEnabled->setName(kRotoUIParamDisplayFeather);
    displayFeatherEnabled->setHintToolTip( tr(kRotoUIParamDisplayFeatherHint) );
    displayFeatherEnabled->setEvaluateOnChange(false);
    displayFeatherEnabled->setCheckable(true);
    displayFeatherEnabled->setDefaultValue(true);
    displayFeatherEnabled->setSecretByDefault(true);
    displayFeatherEnabled->setInViewerContextCanHaveShortcut(true);
    addOverlaySlaveParam(displayFeatherEnabled);
    displayFeatherEnabled->setIconLabel(NATRON_IMAGES_PATH "featherEnabled.png", true);
    displayFeatherEnabled->setIconLabel(NATRON_IMAGES_PATH "featherDisabled.png", false);
    generalPage->addKnob(displayFeatherEnabled);
    _imp->ui->displayFeatherEnabledButton = displayFeatherEnabled;

    KnobButtonPtr stickySelection = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamStickySelectionEnabledLabel) );
    stickySelection->setName(kRotoUIParamStickySelectionEnabled);
    stickySelection->setHintToolTip( tr(kRotoUIParamStickySelectionEnabledHint) );
    stickySelection->setEvaluateOnChange(false);
    stickySelection->setCheckable(true);
    stickySelection->setDefaultValue(false);
    stickySelection->setSecretByDefault(true);
    stickySelection->setInViewerContextCanHaveShortcut(true);
    stickySelection->setIconLabel(NATRON_IMAGES_PATH "stickySelectionEnabled.png", true);
    stickySelection->setIconLabel(NATRON_IMAGES_PATH "stickySelectionDisabled.png", false);
    generalPage->addKnob(stickySelection);
    _imp->ui->stickySelectionEnabledButton = stickySelection;

    KnobButtonPtr bboxClickAnywhere = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamStickyBboxLabel) );
    bboxClickAnywhere->setName(kRotoUIParamStickyBbox);
    bboxClickAnywhere->setHintToolTip( tr(kRotoUIParamStickyBboxHint) );
    bboxClickAnywhere->setEvaluateOnChange(false);
    bboxClickAnywhere->setCheckable(true);
    bboxClickAnywhere->setDefaultValue(false);
    bboxClickAnywhere->setSecretByDefault(true);
    bboxClickAnywhere->setInViewerContextCanHaveShortcut(true);
    bboxClickAnywhere->setIconLabel(NATRON_IMAGES_PATH "viewer_roiEnabled.png", true);
    bboxClickAnywhere->setIconLabel(NATRON_IMAGES_PATH "viewer_roiDisabled.png", false);
    generalPage->addKnob(bboxClickAnywhere);
    _imp->ui->bboxClickAnywhereButton = bboxClickAnywhere;

    KnobButtonPtr rippleEditEnabled = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamRippleEditLabel) );
    rippleEditEnabled->setName(kRotoUIParamRippleEdit);
    rippleEditEnabled->setHintToolTip( tr(kRotoUIParamRippleEditLabelHint) );
    rippleEditEnabled->setEvaluateOnChange(false);
    rippleEditEnabled->setCheckable(true);
    rippleEditEnabled->setDefaultValue(false);
    rippleEditEnabled->setSecretByDefault(true);
    rippleEditEnabled->setInViewerContextCanHaveShortcut(true);
    rippleEditEnabled->setIconLabel(NATRON_IMAGES_PATH "rippleEditEnabled.png", true);
    rippleEditEnabled->setIconLabel(NATRON_IMAGES_PATH "rippleEditDisabled.png", false);
    generalPage->addKnob(rippleEditEnabled);
    _imp->ui->rippleEditEnabledButton = rippleEditEnabled;

    KnobButtonPtr addKeyframe = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamAddKeyFrameLabel) );
    addKeyframe->setName(kRotoUIParamAddKeyFrame);
    addKeyframe->setEvaluateOnChange(false);
    addKeyframe->setHintToolTip( tr(kRotoUIParamAddKeyFrameHint) );
    addKeyframe->setSecretByDefault(true);
    addKeyframe->setInViewerContextCanHaveShortcut(true);
    addKeyframe->setIconLabel(NATRON_IMAGES_PATH "addKF.png");
    generalPage->addKnob(addKeyframe);
    _imp->ui->addKeyframeButton = addKeyframe;

    KnobButtonPtr removeKeyframe = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamRemoveKeyframeLabel) );
    removeKeyframe->setName(kRotoUIParamRemoveKeyframe);
    removeKeyframe->setHintToolTip( tr(kRotoUIParamRemoveKeyframeHint) );
    removeKeyframe->setEvaluateOnChange(false);
    removeKeyframe->setSecretByDefault(true);
    removeKeyframe->setInViewerContextCanHaveShortcut(true);
    removeKeyframe->setIconLabel(NATRON_IMAGES_PATH "removeKF.png");
    generalPage->addKnob(removeKeyframe);
    _imp->ui->removeKeyframeButton = removeKeyframe;


    KnobButtonPtr showTransform = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamShowTransformLabel) );
    showTransform->setName(kRotoUIParamShowTransform);
    showTransform->setHintToolTip( tr(kRotoUIParamShowTransformHint) );
    showTransform->setEvaluateOnChange(false);
    showTransform->setSecretByDefault(true);
    showTransform->setCheckable(true);
    showTransform->setDefaultValue(true);
    showTransform->setInViewerContextCanHaveShortcut(true);
    showTransform->setInViewerContextNewLineActivated(true);
    showTransform->setIconLabel(NATRON_IMAGES_PATH "rotoShowTransformOverlay.png", true);
    showTransform->setIconLabel(NATRON_IMAGES_PATH "rotoHideTransformOverlay.png", false);
    generalPage->addKnob(showTransform);
    addOverlaySlaveParam(showTransform);
    _imp->ui->showTransformHandle = showTransform;
    // RotoPaint

    KnobBoolPtr multiStroke = AppManager::createKnob<KnobBool>( this, tr(kRotoUIParamMultiStrokeEnabledLabel) );
    multiStroke->setName(kRotoUIParamMultiStrokeEnabled);
    multiStroke->setInViewerContextLabel( tr(kRotoUIParamMultiStrokeEnabledLabel) );
    multiStroke->setHintToolTip( tr(kRotoUIParamMultiStrokeEnabledHint) );
    multiStroke->setEvaluateOnChange(false);
    multiStroke->setDefaultValue(true);
    multiStroke->setSecretByDefault(true);
    generalPage->addKnob(multiStroke);
    _imp->ui->multiStrokeEnabled = multiStroke;

    // the life time of the next stroke, as the Life Time parameter of the strokes, without Custom (#172)
    KnobChoicePtr lifeTime = AppManager::createKnob<KnobChoice>( this, tr(kRotoUIParamLifeTimeLabel) );
    lifeTime->setName(kRotoUIParamLifeTime);
    lifeTime->setInViewerContextLabel( tr(kRotoUIParamLifeTimeLabel) );
    lifeTime->setHintToolTip( tr(kRotoUIParamLifeTimeHint) );
    lifeTime->setEvaluateOnChange(false);
    lifeTime->setSecretByDefault(true);
    lifeTime->setAnimationEnabled(false);
    {
        std::vector<ChoiceOption> choices;
        assert(choices.size() == eRotoPaintItemLifeTimeTypeAll);
        choices.push_back( ChoiceOption( kRotoDrawableItemLifeTimeAll, "", tr(kRotoDrawableItemLifeTimeAllHelp).toStdString() ) );
        assert(choices.size() == eRotoPaintItemLifeTimeTypeSingle);
        choices.push_back( ChoiceOption( kRotoDrawableItemLifeTimeSingle, "", tr(kRotoDrawableItemLifeTimeSingleHelp).toStdString() ) );
        assert(choices.size() == eRotoPaintItemLifeTimeTypeFromStart);
        choices.push_back( ChoiceOption( kRotoDrawableItemLifeTimeFromStart, "", tr(kRotoDrawableItemLifeTimeFromStartHelp).toStdString() ) );
        assert(choices.size() == eRotoPaintItemLifeTimeTypeToEnd);
        choices.push_back( ChoiceOption( kRotoDrawableItemLifeTimeToEnd, "", tr(kRotoDrawableItemLifeTimeToEndHelp).toStdString() ) );
        lifeTime->populateChoices(choices);
    }
    // the default of the Life Time parameter of a new stroke
    lifeTime->setDefaultValue( (int)eRotoPaintItemLifeTimeTypeSingle );
    generalPage->addKnob(lifeTime);
    _imp->ui->lifeTimeChoice = lifeTime;

    KnobColorPtr colorWheel = AppManager::createKnob<KnobColor>(this, tr(kRotoUIParamColorWheelLabel), 3);
    colorWheel->setName(kRotoUIParamColorWheel);
    colorWheel->setHintToolTip( tr(kRotoUIParamColorWheelHint) );
    colorWheel->setEvaluateOnChange(false);
    colorWheel->setDefaultValue(1., 0);
    colorWheel->setDefaultValue(1., 1);
    colorWheel->setDefaultValue(1., 2);
    colorWheel->setSecretByDefault(true);
    generalPage->addKnob(colorWheel);
    _imp->ui->colorWheelButton = colorWheel;

    KnobChoicePtr blendingModes = AppManager::createKnob<KnobChoice>( this, tr(kRotoUIParamBlendingOpLabel) );
    blendingModes->setName(kRotoUIParamBlendingOp);
    blendingModes->setHintToolTip( tr(kRotoUIParamBlendingOpHint) );
    blendingModes->setEvaluateOnChange(false);
    blendingModes->setSecretByDefault(true);
    {
        std::vector<ChoiceOption> choices;
        Merge::getOperatorStrings(&choices);
        blendingModes->populateChoices(choices);
    }
    blendingModes->setDefaultValue( (int)eMergeOver );
    generalPage->addKnob(blendingModes);
    _imp->ui->compositingOperatorChoice = blendingModes;


    KnobDoublePtr opacityKnob = AppManager::createKnob<KnobDouble>( this, tr(kRotoUIParamOpacityLabel) );
    opacityKnob->setName(kRotoUIParamOpacity);
    opacityKnob->setInViewerContextLabel( tr(kRotoUIParamOpacityLabel) );
    opacityKnob->setHintToolTip( tr(kRotoUIParamOpacityHint) );
    opacityKnob->setEvaluateOnChange(false);
    opacityKnob->setSecretByDefault(true);
    opacityKnob->setDefaultValue(1.);
    opacityKnob->setMinimum(0.);
    opacityKnob->setMaximum(1.);
    opacityKnob->disableSlider();
    generalPage->addKnob(opacityKnob);
    _imp->ui->opacitySpinbox = opacityKnob;

    KnobButtonPtr pressureOpacity = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamPressureOpacityLabel) );
    pressureOpacity->setName(kRotoUIParamPressureOpacity);
    pressureOpacity->setHintToolTip( tr(kRotoUIParamPressureOpacityHint) );
    pressureOpacity->setEvaluateOnChange(false);
    pressureOpacity->setCheckable(true);
    pressureOpacity->setDefaultValue(true);
    pressureOpacity->setSecretByDefault(true);
    pressureOpacity->setInViewerContextCanHaveShortcut(true);
    pressureOpacity->setIconLabel(NATRON_IMAGES_PATH "rotopaint_pressure_on.png", true);
    pressureOpacity->setIconLabel(NATRON_IMAGES_PATH "rotopaint_pressure_off.png", false);
    generalPage->addKnob(pressureOpacity);
    _imp->ui->pressureOpacityButton = pressureOpacity;

    KnobDoublePtr sizeKnob = AppManager::createKnob<KnobDouble>( this, tr(kRotoUIParamSizeLabel) );
    sizeKnob->setName(kRotoUIParamSize);
    sizeKnob->setInViewerContextLabel( tr(kRotoUIParamSizeLabel) );
    sizeKnob->setHintToolTip( tr(kRotoUIParamSizeHint) );
    sizeKnob->setEvaluateOnChange(false);
    sizeKnob->setSecretByDefault(true);
    sizeKnob->setDefaultValue(25.);
    sizeKnob->setMinimum(0.);
    sizeKnob->setMaximum(1000.);
    sizeKnob->disableSlider();
    generalPage->addKnob(sizeKnob);
    _imp->ui->sizeSpinbox = sizeKnob;

    KnobButtonPtr pressureSize = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamPressureSizeLabel) );
    pressureSize->setName(kRotoUIParamPressureSize);
    pressureSize->setHintToolTip( tr(kRotoUIParamPressureSizeHint) );
    pressureSize->setEvaluateOnChange(false);
    pressureSize->setCheckable(true);
    pressureSize->setDefaultValue(false);
    pressureSize->setSecretByDefault(true);
    pressureSize->setInViewerContextCanHaveShortcut(true);
    pressureSize->setIconLabel(NATRON_IMAGES_PATH "rotopaint_pressure_on.png", true);
    pressureSize->setIconLabel(NATRON_IMAGES_PATH "rotopaint_pressure_off.png", false);
    generalPage->addKnob(pressureSize);
    _imp->ui->pressureSizeButton = pressureSize;

    KnobDoublePtr hardnessKnob = AppManager::createKnob<KnobDouble>( this, tr(kRotoUIParamHardnessLabel) );
    hardnessKnob->setName(kRotoUIParamHardness);
    hardnessKnob->setInViewerContextLabel( tr(kRotoUIParamHardnessLabel) );
    hardnessKnob->setHintToolTip( tr(kRotoUIParamHardnessHint) );
    hardnessKnob->setEvaluateOnChange(false);
    hardnessKnob->setSecretByDefault(true);
    hardnessKnob->setDefaultValue(.2);
    hardnessKnob->setMinimum(0.);
    hardnessKnob->setMaximum(1.);
    hardnessKnob->disableSlider();
    generalPage->addKnob(hardnessKnob);
    _imp->ui->hardnessSpinbox = hardnessKnob;

    KnobButtonPtr pressureHardness = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamPressureHardnessLabel) );
    pressureHardness->setName(kRotoUIParamPressureHardness);
    pressureHardness->setHintToolTip( tr(kRotoUIParamPressureHardnessHint) );
    pressureHardness->setEvaluateOnChange(false);
    pressureHardness->setCheckable(true);
    pressureHardness->setDefaultValue(false);
    pressureHardness->setSecretByDefault(true);
    pressureHardness->setInViewerContextCanHaveShortcut(true);
    pressureHardness->setIconLabel(NATRON_IMAGES_PATH "rotopaint_pressure_on.png", true);
    pressureHardness->setIconLabel(NATRON_IMAGES_PATH "rotopaint_pressure_off.png", false);
    generalPage->addKnob(pressureHardness);
    _imp->ui->pressureHardnessButton = pressureHardness;

    KnobButtonPtr buildUp = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamBuildUpLabel) );
    buildUp->setName(kRotoUIParamBuildUp);
    buildUp->setInViewerContextLabel( tr(kRotoUIParamBuildUpLabel) );
    buildUp->setHintToolTip( tr(kRotoUIParamBuildUpHint) );
    buildUp->setEvaluateOnChange(false);
    buildUp->setCheckable(true);
    buildUp->setDefaultValue(true);
    buildUp->setSecretByDefault(true);
    buildUp->setInViewerContextCanHaveShortcut(true);
    buildUp->setIconLabel(NATRON_IMAGES_PATH "rotopaint_buildup_on.png", true);
    buildUp->setIconLabel(NATRON_IMAGES_PATH "rotopaint_buildup_off.png", false);
    generalPage->addKnob(buildUp);
    _imp->ui->buildUpButton = buildUp;

    KnobButtonPtr autoConnectViewer = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamAutoConnectViewerLabel) );
    autoConnectViewer->setName(kRotoUIParamAutoConnectViewer);
    autoConnectViewer->setHintToolTip( tr(kRotoUIParamAutoConnectViewerHint) );
    autoConnectViewer->setEvaluateOnChange(false);
    autoConnectViewer->setCheckable(true);
    autoConnectViewer->setDefaultValue(false);
    autoConnectViewer->setSecretByDefault(true);
    autoConnectViewer->setInViewerContextCanHaveShortcut(true);
    autoConnectViewer->setIconLabel(NATRON_IMAGES_PATH "visible.png", true);
    autoConnectViewer->setIconLabel(NATRON_IMAGES_PATH "unvisible.png", false);
    generalPage->addKnob(autoConnectViewer);
    _imp->ui->autoConnectViewerButton = autoConnectViewer;

    KnobDoublePtr effectStrength = AppManager::createKnob<KnobDouble>( this, tr(kRotoUIParamEffectLabel) );
    effectStrength->setName(kRotoUIParamEffect);
    effectStrength->setInViewerContextLabel( tr(kRotoUIParamEffectLabel) );
    effectStrength->setHintToolTip( tr(kRotoUIParamEffectHint) );
    effectStrength->setEvaluateOnChange(false);
    effectStrength->setSecretByDefault(true);
    effectStrength->setDefaultValue(15);
    effectStrength->setMinimum(0.);
    effectStrength->setMaximum(100.);
    effectStrength->disableSlider();
    generalPage->addKnob(effectStrength);
    _imp->ui->effectSpinBox = effectStrength;

    KnobIntPtr timeOffsetSb = AppManager::createKnob<KnobInt>( this, tr(kRotoUIParamTimeOffsetLabel) );
    timeOffsetSb->setName(kRotoUIParamTimeOffset);
    timeOffsetSb->setInViewerContextLabel( tr(kRotoUIParamTimeOffsetLabel) );
    timeOffsetSb->setHintToolTip( tr(kRotoUIParamTimeOffsetHint) );
    timeOffsetSb->setEvaluateOnChange(false);
    timeOffsetSb->setSecretByDefault(true);
    timeOffsetSb->setDefaultValue(0);
    timeOffsetSb->disableSlider();
    generalPage->addKnob(timeOffsetSb);
    _imp->ui->timeOffsetSpinBox = timeOffsetSb;

    // its own label and tooltip, not the Time Offset's
    KnobChoicePtr timeOffsetMode = AppManager::createKnob<KnobChoice>( this, tr(kRotoUIParamTimeOffsetModeLabel) );
    timeOffsetMode->setName(kRotoUIParamTimeOffsetMode);
    timeOffsetMode->setHintToolTip( tr(kRotoUIParamTimeOffsetModeHint) );
    timeOffsetMode->setEvaluateOnChange(false);
    timeOffsetMode->setSecretByDefault(true);
    {
        std::vector<ChoiceOption> choices;
        choices.push_back(ChoiceOption("Relative", "", tr("The time offset is a number of frames relative to the current frame").toStdString()));
        choices.push_back(ChoiceOption("Absolute", "", tr("The time offset is a frame number in the source").toStdString()));
        timeOffsetMode->populateChoices(choices);
    }
    timeOffsetMode->setDefaultValue(0);
    generalPage->addKnob(timeOffsetMode);
    _imp->ui->timeOffsetModeChoice = timeOffsetMode;

    KnobChoicePtr sourceType = AppManager::createKnob<KnobChoice>( this, tr(kRotoUIParamSourceTypeLabel) );
    sourceType->setName(kRotoUIParamSourceType);
    sourceType->setHintToolTip( tr(kRotoUIParamSourceTypeHint) );
    sourceType->setEvaluateOnChange(false);
    sourceType->setSecretByDefault(true);
    {
        std::vector<ChoiceOption> choices;
        choices.push_back(ChoiceOption("foreground", "", ""));
        choices.push_back(ChoiceOption("background", "", ""));
        for (int i = 1; i < 10; ++i) {
            QString str = QString::fromUtf8("background") + QString::number(i + 1);
            choices.push_back( ChoiceOption(str.toStdString(), "", ""));
        }
        sourceType->populateChoices(choices);
    }
    sourceType->setDefaultValue(1);
    generalPage->addKnob(sourceType);
    _imp->ui->sourceTypeChoice = sourceType;


    KnobButtonPtr resetCloneOffset = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamResetCloneOffsetLabel) );
    resetCloneOffset->setName(kRotoUIParamResetCloneOffset);
    resetCloneOffset->setHintToolTip( tr(kRotoUIParamResetCloneOffsetHint) );
    resetCloneOffset->setEvaluateOnChange(false);
    resetCloneOffset->setSecretByDefault(true);
    resetCloneOffset->setInViewerContextCanHaveShortcut(true);
    resetCloneOffset->setInViewerContextNewLineActivated(true);
    generalPage->addKnob(resetCloneOffset);
    addOverlaySlaveParam(resetCloneOffset);
    _imp->ui->resetCloneOffsetButton = resetCloneOffset;


    // Roto
    addKnobToViewerUI(autoKeyingEnabled);
    addKnobToViewerUI(featherLinkEnabled);
    addKnobToViewerUI(displayFeatherEnabled);
    addKnobToViewerUI(stickySelection);
    addKnobToViewerUI(bboxClickAnywhere);
    addKnobToViewerUI(rippleEditEnabled);
    addKnobToViewerUI(addKeyframe);
    addKnobToViewerUI(removeKeyframe);
    addKnobToViewerUI(showTransform);

    // RotoPaint
    addKnobToViewerUI(multiStroke);
    multiStroke->setInViewerContextItemSpacing(ROTOPAINT_VIEWER_UI_SECTIONS_SPACING_PX);
    addKnobToViewerUI(lifeTime);
    lifeTime->setInViewerContextItemSpacing(ROTOPAINT_VIEWER_UI_SECTIONS_SPACING_PX);
    addKnobToViewerUI(colorWheel);
    colorWheel->setInViewerContextItemSpacing(ROTOPAINT_VIEWER_UI_SECTIONS_SPACING_PX);
    addKnobToViewerUI(blendingModes);
    blendingModes->setInViewerContextItemSpacing(ROTOPAINT_VIEWER_UI_SECTIONS_SPACING_PX);
    addKnobToViewerUI(opacityKnob);
    opacityKnob->setInViewerContextItemSpacing(1);
    addKnobToViewerUI(pressureOpacity);
    pressureOpacity->setInViewerContextItemSpacing(ROTOPAINT_VIEWER_UI_SECTIONS_SPACING_PX);
    addKnobToViewerUI(sizeKnob);
    sizeKnob->setInViewerContextItemSpacing(1);
    addKnobToViewerUI(pressureSize);
    pressureSize->setInViewerContextItemSpacing(ROTOPAINT_VIEWER_UI_SECTIONS_SPACING_PX);
    addKnobToViewerUI(hardnessKnob);
    hardnessKnob->setInViewerContextItemSpacing(1);
    addKnobToViewerUI(pressureHardness);
    pressureHardness->setInViewerContextItemSpacing(ROTOPAINT_VIEWER_UI_SECTIONS_SPACING_PX);
    addKnobToViewerUI(buildUp);
    buildUp->setInViewerContextItemSpacing(ROTOPAINT_VIEWER_UI_SECTIONS_SPACING_PX);
    addKnobToViewerUI(autoConnectViewer);
    autoConnectViewer->setInViewerContextItemSpacing(ROTOPAINT_VIEWER_UI_SECTIONS_SPACING_PX);
    addKnobToViewerUI(effectStrength);
    effectStrength->setInViewerContextItemSpacing(ROTOPAINT_VIEWER_UI_SECTIONS_SPACING_PX);
    addKnobToViewerUI(timeOffsetSb);
    timeOffsetSb->setInViewerContextItemSpacing(1);
    addKnobToViewerUI(timeOffsetMode);
    addKnobToViewerUI(sourceType);
    addKnobToViewerUI(resetCloneOffset);


    KnobPagePtr toolbar = AppManager::createKnob<KnobPage>( this, std::string(kRotoUIParamToolbar) );
    toolbar->setAsToolBar(true);
    toolbar->setEvaluateOnChange(false);
    toolbar->setSecretByDefault(true);
    _imp->ui->toolbarPage = toolbar;
    KnobGroupPtr selectionToolButton = AppManager::createKnob<KnobGroup>( this, tr(kRotoUIParamSelectionToolButtonLabel) );
    selectionToolButton->setName(kRotoUIParamSelectionToolButton);
    selectionToolButton->setAsToolButton(true);
    selectionToolButton->setEvaluateOnChange(false);
    selectionToolButton->setSecretByDefault(true);
    selectionToolButton->setInViewerContextCanHaveShortcut(true);
    selectionToolButton->setIsPersistent(false);
    toolbar->addKnob(selectionToolButton);
    _imp->ui->selectToolGroup = selectionToolButton;
    KnobGroupPtr editPointsToolButton = AppManager::createKnob<KnobGroup>( this, tr(kRotoUIParamEditPointsToolButtonLabel) );
    editPointsToolButton->setName(kRotoUIParamEditPointsToolButton);
    editPointsToolButton->setAsToolButton(true);
    editPointsToolButton->setEvaluateOnChange(false);
    editPointsToolButton->setSecretByDefault(true);
    editPointsToolButton->setInViewerContextCanHaveShortcut(true);
    editPointsToolButton->setIsPersistent(false);
    toolbar->addKnob(editPointsToolButton);
    _imp->ui->pointsEditionToolGroup = editPointsToolButton;
    KnobGroupPtr editBezierToolButton = AppManager::createKnob<KnobGroup>( this, tr(kRotoUIParamBezierEditionToolButtonLabel) );
    editBezierToolButton->setName(kRotoUIParamBezierEditionToolButton);
    editBezierToolButton->setAsToolButton(true);
    editBezierToolButton->setEvaluateOnChange(false);
    editBezierToolButton->setSecretByDefault(true);
    editBezierToolButton->setInViewerContextCanHaveShortcut(true);
    editBezierToolButton->setIsPersistent(false);
    toolbar->addKnob(editBezierToolButton);
    _imp->ui->bezierEditionToolGroup = editBezierToolButton;
    KnobGroupPtr paintToolButton = AppManager::createKnob<KnobGroup>( this, tr(kRotoUIParamPaintBrushToolButtonLabel) );
    paintToolButton->setName(kRotoUIParamPaintBrushToolButton);
    paintToolButton->setAsToolButton(true);
    paintToolButton->setEvaluateOnChange(false);
    paintToolButton->setSecretByDefault(true);
    paintToolButton->setInViewerContextCanHaveShortcut(true);
    paintToolButton->setIsPersistent(false);
    toolbar->addKnob(paintToolButton);
    _imp->ui->paintBrushToolGroup = paintToolButton;

    KnobGroupPtr cloneToolButton, effectToolButton, mergeToolButton;
    if (_imp->isPaintByDefault) {
        cloneToolButton = AppManager::createKnob<KnobGroup>( this, tr(kRotoUIParamCloneBrushToolButtonLabel) );
        cloneToolButton->setName(kRotoUIParamCloneBrushToolButton);
        cloneToolButton->setAsToolButton(true);
        cloneToolButton->setEvaluateOnChange(false);
        cloneToolButton->setSecretByDefault(true);
        cloneToolButton->setInViewerContextCanHaveShortcut(true);
        cloneToolButton->setIsPersistent(false);
        toolbar->addKnob(cloneToolButton);
        _imp->ui->cloneBrushToolGroup = cloneToolButton;
        effectToolButton = AppManager::createKnob<KnobGroup>( this, tr(kRotoUIParamEffectBrushToolButtonLabel) );
        effectToolButton->setName(kRotoUIParamEffectBrushToolButton);
        effectToolButton->setAsToolButton(true);
        effectToolButton->setEvaluateOnChange(false);
        effectToolButton->setSecretByDefault(true);
        effectToolButton->setInViewerContextCanHaveShortcut(true);
        effectToolButton->setIsPersistent(false);
        toolbar->addKnob(effectToolButton);
        _imp->ui->effectBrushToolGroup = effectToolButton;
        mergeToolButton = AppManager::createKnob<KnobGroup>( this, tr(kRotoUIParamMergeBrushToolButtonLabel) );
        mergeToolButton->setName(kRotoUIParamMergeBrushToolButton);
        mergeToolButton->setAsToolButton(true);
        mergeToolButton->setEvaluateOnChange(false);
        mergeToolButton->setSecretByDefault(true);
        mergeToolButton->setInViewerContextCanHaveShortcut(true);
        mergeToolButton->setIsPersistent(false);
        toolbar->addKnob(mergeToolButton);
        _imp->ui->mergeBrushToolGroup = mergeToolButton;
    }


    {
        KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamSelectAllToolButtonActionLabel) );
        tool->setName(kRotoUIParamSelectAllToolButtonAction);
        tool->setHintToolTip( tr(kRotoUIParamSelectAllToolButtonActionHint) );
        tool->setCheckable(true);
        tool->setDefaultValue(true);
        tool->setSecretByDefault(true);
        tool->setEvaluateOnChange(false);
        tool->setIconLabel(NATRON_IMAGES_PATH "cursor.png");
        tool->setIsPersistent(false);
        selectionToolButton->addKnob(tool);
        _imp->ui->selectAllAction = tool;
    }
    {
        KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamSelectPointsToolButtonActionLabel) );
        tool->setName(kRotoUIParamSelectPointsToolButtonAction);
        tool->setHintToolTip( tr(kRotoUIParamSelectPointsToolButtonActionHint) );
        tool->setCheckable(true);
        tool->setDefaultValue(false);
        tool->setSecretByDefault(true);
        tool->setEvaluateOnChange(false);
        tool->setIconLabel(NATRON_IMAGES_PATH "selectPoints.png");
        tool->setIsPersistent(false);
        selectionToolButton->addKnob(tool);
        _imp->ui->selectPointsAction = tool;
    }
    {
        KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamSelectShapesToolButtonActionLabel) );
        tool->setName(kRotoUIParamSelectShapesToolButtonAction);
        tool->setHintToolTip( tr(kRotoUIParamSelectShapesToolButtonActionHint) );
        tool->setCheckable(true);
        tool->setDefaultValue(false);
        tool->setSecretByDefault(true);
        tool->setEvaluateOnChange(false);
        tool->setIconLabel(NATRON_IMAGES_PATH "selectCurves.png");
        tool->setIsPersistent(false);
        selectionToolButton->addKnob(tool);
        _imp->ui->selectCurvesAction = tool;
    }
    {
        KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamSelectFeatherPointsToolButtonActionLabel) );
        tool->setName(kRotoUIParamSelectFeatherPointsToolButtonAction);
        tool->setHintToolTip( tr(kRotoUIParamSelectFeatherPointsToolButtonActionHint) );
        tool->setCheckable(true);
        tool->setDefaultValue(false);
        tool->setSecretByDefault(true);
        tool->setEvaluateOnChange(false);
        tool->setIconLabel(NATRON_IMAGES_PATH "selectFeather.png");
        tool->setIsPersistent(false);
        selectionToolButton->addKnob(tool);
        _imp->ui->selectFeatherPointsAction = tool;
    }
    {
        KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamAddPointsToolButtonActionLabel) );
        tool->setName(kRotoUIParamAddPointsToolButtonAction);
        tool->setHintToolTip( tr(kRotoUIParamAddPointsToolButtonActionHint) );
        tool->setCheckable(true);
        tool->setDefaultValue(true);
        tool->setSecretByDefault(true);
        tool->setEvaluateOnChange(false);
        tool->setIconLabel(NATRON_IMAGES_PATH "addPoints.png");
        tool->setIsPersistent(false);
        editPointsToolButton->addKnob(tool);
        _imp->ui->addPointsAction = tool;
    }
    {
        KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamRemovePointsToolButtonActionLabel) );
        tool->setName(kRotoUIParamRemovePointsToolButtonAction);
        tool->setHintToolTip( tr(kRotoUIParamRemovePointsToolButtonActionHint) );
        tool->setCheckable(true);
        tool->setDefaultValue(false);
        tool->setSecretByDefault(true);
        tool->setEvaluateOnChange(false);
        tool->setIconLabel(NATRON_IMAGES_PATH "removePoints.png");
        tool->setIsPersistent(false);
        editPointsToolButton->addKnob(tool);
        _imp->ui->removePointsAction = tool;
    }
    {
        KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamCuspPointsToolButtonActionLabel) );
        tool->setName(kRotoUIParamCuspPointsToolButtonAction);
        tool->setHintToolTip( tr(kRotoUIParamCuspPointsToolButtonActionHint) );
        tool->setCheckable(true);
        tool->setDefaultValue(false);
        tool->setSecretByDefault(true);
        tool->setEvaluateOnChange(false);
        tool->setIconLabel(NATRON_IMAGES_PATH "cuspPoints.png");
        tool->setIsPersistent(false);
        editPointsToolButton->addKnob(tool);
        _imp->ui->cuspPointsAction = tool;
    }
    {
        KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamSmoothPointsToolButtonActionLabel) );
        tool->setName(kRotoUIParamSmoothPointsToolButtonAction);
        tool->setHintToolTip( tr(kRotoUIParamSmoothPointsToolButtonActionHint) );
        tool->setCheckable(true);
        tool->setDefaultValue(false);
        tool->setSecretByDefault(true);
        tool->setEvaluateOnChange(false);
        tool->setIconLabel(NATRON_IMAGES_PATH "smoothPoints.png");
        tool->setIsPersistent(false);
        editPointsToolButton->addKnob(tool);
        _imp->ui->smoothPointsAction = tool;
    }
    {
        KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamOpenCloseCurveToolButtonActionLabel) );
        tool->setName(kRotoUIParamOpenCloseCurveToolButtonAction);
        tool->setHintToolTip( tr(kRotoUIParamOpenCloseCurveToolButtonActionHint) );
        tool->setCheckable(true);
        tool->setDefaultValue(false);
        tool->setSecretByDefault(true);
        tool->setEvaluateOnChange(false);
        tool->setIconLabel(NATRON_IMAGES_PATH "openCloseCurve.png");
        tool->setIsPersistent(false);
        editPointsToolButton->addKnob(tool);
        _imp->ui->openCloseCurveAction = tool;
    }

    {
        KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamRemoveFeatherToolButtonActionLabel) );
        tool->setName(kRotoUIParamRemoveFeatherToolButtonAction);
        tool->setHintToolTip( tr(kRotoUIParamRemoveFeatherToolButtonActionHint) );
        tool->setCheckable(true);
        tool->setDefaultValue(false);
        tool->setSecretByDefault(true);
        tool->setEvaluateOnChange(false);
        tool->setIconLabel(NATRON_IMAGES_PATH "removeFeather.png");
        tool->setIsPersistent(false);
        editPointsToolButton->addKnob(tool);
        _imp->ui->removeFeatherAction = tool;
    }

    {
        KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamDrawBezierToolButtonActionLabel) );
        tool->setName(kRotoUIParamDrawBezierToolButtonAction);
        tool->setHintToolTip( tr(kRotoUIParamDrawBezierToolButtonActionHint) );
        tool->setCheckable(true);
        tool->setDefaultValue(true);
        tool->setSecretByDefault(true);
        tool->setEvaluateOnChange(false);
        tool->setIconLabel(NATRON_IMAGES_PATH "bezier32.png");
        tool->setIsPersistent(false);
        editBezierToolButton->addKnob(tool);
        _imp->ui->drawBezierAction = tool;
    }

    {
        KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamDrawEllipseToolButtonActionLabel) );
        tool->setName(kRotoUIParamDrawEllipseToolButtonAction);
        tool->setHintToolTip( tr(kRotoUIParamDrawEllipseToolButtonActionHint) );
        tool->setCheckable(true);
        tool->setDefaultValue(false);
        tool->setSecretByDefault(true);
        tool->setEvaluateOnChange(false);
        tool->setIconLabel(NATRON_IMAGES_PATH "ellipse.png");
        tool->setIsPersistent(false);
        editBezierToolButton->addKnob(tool);
        _imp->ui->drawEllipseAction = tool;
    }

    {
        KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamDrawRectangleToolButtonActionLabel) );
        tool->setName(kRotoUIParamDrawRectangleToolButtonAction);
        tool->setHintToolTip( tr(kRotoUIParamDrawRectangleToolButtonActionHint) );
        tool->setCheckable(true);
        tool->setDefaultValue(false);
        tool->setSecretByDefault(true);
        tool->setEvaluateOnChange(false);
        tool->setIconLabel(NATRON_IMAGES_PATH "rectangle.png");
        tool->setIsPersistent(false);
        editBezierToolButton->addKnob(tool);
        _imp->ui->drawRectangleAction = tool;
    }
    {
        KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamDrawBrushToolButtonActionLabel) );
        tool->setName(kRotoUIParamDrawBrushToolButtonAction);
        tool->setHintToolTip( tr(kRotoUIParamDrawBrushToolButtonActionHint) );
        tool->setCheckable(true);
        tool->setDefaultValue(true);
        tool->setSecretByDefault(true);
        tool->setEvaluateOnChange(false);
        tool->setIconLabel(NATRON_IMAGES_PATH "rotopaint_solid.png");
        tool->setIsPersistent(false);
        paintToolButton->addKnob(tool);
        _imp->ui->brushAction = tool;
    }
    {
        KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamPencilToolButtonActionLabel) );
        tool->setName(kRotoUIParamPencilToolButtonAction);
        tool->setHintToolTip( tr(kRotoUIParamPencilToolButtonActionHint) );
        tool->setCheckable(true);
        tool->setDefaultValue(false);
        tool->setSecretByDefault(true);
        tool->setEvaluateOnChange(false);
        tool->setIconLabel(NATRON_IMAGES_PATH "rotoToolPencil.png");
        tool->setIsPersistent(false);
        paintToolButton->addKnob(tool);
        _imp->ui->pencilAction = tool;
    }

    {
        KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamEraserToolButtonActionLabel) );
        tool->setName(kRotoUIParamEraserToolButtonAction);
        tool->setHintToolTip( tr(kRotoUIParamEraserToolButtonActionHint) );
        tool->setCheckable(true);
        tool->setDefaultValue(false);
        tool->setSecretByDefault(true);
        tool->setEvaluateOnChange(false);
        tool->setIconLabel(NATRON_IMAGES_PATH "rotopaint_eraser.png");
        tool->setIsPersistent(false);
        paintToolButton->addKnob(tool);
        _imp->ui->eraserAction = tool;
    }
    if (_imp->isPaintByDefault) {
        {
            KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamCloneToolButtonActionLabel) );
            tool->setName(kRotoUIParamCloneToolButtonAction);
            tool->setHintToolTip( tr(kRotoUIParamCloneToolButtonActionHint) );
            tool->setCheckable(true);
            tool->setDefaultValue(true);
            tool->setSecretByDefault(true);
            tool->setEvaluateOnChange(false);
            tool->setIconLabel(NATRON_IMAGES_PATH "rotopaint_clone.png");
            tool->setIsPersistent(false);
            cloneToolButton->addKnob(tool);
            _imp->ui->cloneAction = tool;
        }
        {
            KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamRevealToolButtonActionLabel) );
            tool->setName(kRotoUIParamRevealToolButtonAction);
            tool->setHintToolTip( tr(kRotoUIParamRevealToolButtonActionHint) );
            tool->setCheckable(true);
            tool->setDefaultValue(false);
            tool->setSecretByDefault(true);
            tool->setEvaluateOnChange(false);
            tool->setIconLabel(NATRON_IMAGES_PATH "rotopaint_reveal.png");
            tool->setIsPersistent(false);
            cloneToolButton->addKnob(tool);
            _imp->ui->revealAction = tool;
        }


        {
            KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamBlurToolButtonActionLabel) );
            tool->setName(kRotoUIParamBlurToolButtonAction);
            tool->setHintToolTip( tr(kRotoUIParamBlurToolButtonActionHint) );
            tool->setCheckable(true);
            tool->setDefaultValue(true);
            tool->setSecretByDefault(true);
            tool->setEvaluateOnChange(false);
            tool->setIconLabel(NATRON_IMAGES_PATH "rotopaint_blur.png");
            tool->setIsPersistent(false);
            effectToolButton->addKnob(tool);
            _imp->ui->blurAction = tool;
        }
        {
            KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamSharpenToolButtonActionLabel) );
            tool->setName(kRotoUIParamSharpenToolButtonAction);
            tool->setHintToolTip( tr(kRotoUIParamSharpenToolButtonActionHint) );
            tool->setCheckable(true);
            tool->setDefaultValue(false);
            tool->setSecretByDefault(true);
            tool->setEvaluateOnChange(false);
            tool->setIconLabel(NATRON_IMAGES_PATH "rotopaint_sharpen.png");
            tool->setIsPersistent(false);
            effectToolButton->addKnob(tool);
            _imp->ui->sharpenAction = tool;
        }
        {
            KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamSmearToolButtonActionLabel) );
            tool->setName(kRotoUIParamSmearToolButtonAction);
            tool->setHintToolTip( tr(kRotoUIParamSmearToolButtonActionHint) );
            tool->setCheckable(true);
            tool->setDefaultValue(false);
            tool->setSecretByDefault(true);
            tool->setEvaluateOnChange(false);
            tool->setIconLabel(NATRON_IMAGES_PATH "rotopaint_smear.png");
            tool->setIsPersistent(false);
            effectToolButton->addKnob(tool);
            _imp->ui->smearAction = tool;
        }
        {
            KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamDodgeToolButtonActionLabel) );
            tool->setName(kRotoUIParamDodgeToolButtonAction);
            tool->setHintToolTip( tr(kRotoUIParamDodgeToolButtonActionHint) );
            tool->setCheckable(true);
            tool->setDefaultValue(true);
            tool->setSecretByDefault(true);
            tool->setEvaluateOnChange(false);
            tool->setIconLabel(NATRON_IMAGES_PATH "rotopaint_dodge.png");
            tool->setIsPersistent(false);
            mergeToolButton->addKnob(tool);
            _imp->ui->dodgeAction = tool;
        }
        {
            KnobButtonPtr tool = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamBurnToolButtonActionLabel) );
            tool->setName(kRotoUIParamBurnToolButtonAction);
            tool->setHintToolTip( tr(kRotoUIParamBurnToolButtonActionHint) );
            tool->setCheckable(true);
            tool->setDefaultValue(false);
            tool->setSecretByDefault(true);
            tool->setEvaluateOnChange(false);
            tool->setIconLabel(NATRON_IMAGES_PATH "rotopaint_burn.png");
            tool->setIsPersistent(false);
            mergeToolButton->addKnob(tool);
            _imp->ui->burnAction = tool;
        }
    } // if (_imp->isPaintByDefault) {

    // Right click menu
    KnobChoicePtr rightClickMenu = AppManager::createKnob<KnobChoice>( this, std::string(kRotoUIParamRightClickMenu) );
    rightClickMenu->setSecretByDefault(true);
    rightClickMenu->setEvaluateOnChange(false);
    generalPage->addKnob(rightClickMenu);
    _imp->ui->rightClickMenuKnob = rightClickMenu;
    {
        KnobButtonPtr action = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamRightClickMenuActionRemoveItemsLabel) );
        action->setName(kRotoUIParamRightClickMenuActionRemoveItems);
        action->setSecretByDefault(true);
        action->setEvaluateOnChange(false);
        action->setInViewerContextCanHaveShortcut(true);
        addOverlaySlaveParam(action);
        generalPage->addKnob(action);
        _imp->ui->removeItemsMenuAction = action;
    }
    {
        KnobButtonPtr action = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamRightClickMenuActionCuspItemsLabel) );
        action->setName(kRotoUIParamRightClickMenuActionCuspItems);
        action->setEvaluateOnChange(false);
        action->setSecretByDefault(true);
        action->setInViewerContextCanHaveShortcut(true);
        addOverlaySlaveParam(action);
        generalPage->addKnob(action);
        _imp->ui->cuspItemMenuAction = action;
    }
    {
        KnobButtonPtr action = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamRightClickMenuActionSmoothItemsLabel) );
        action->setName(kRotoUIParamRightClickMenuActionSmoothItems);
        action->setSecretByDefault(true);
        action->setEvaluateOnChange(false);
        action->setInViewerContextCanHaveShortcut(true);
        addOverlaySlaveParam(action);
        generalPage->addKnob(action);
        _imp->ui->smoothItemMenuAction = action;
    }
    {
        KnobButtonPtr action = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamRightClickMenuActionRemoveItemsFeatherLabel) );
        action->setName(kRotoUIParamRightClickMenuActionRemoveItemsFeather);
        action->setSecretByDefault(true);
        action->setEvaluateOnChange(false);
        action->setInViewerContextCanHaveShortcut(true);
        addOverlaySlaveParam(action);
        generalPage->addKnob(action);
        _imp->ui->removeItemFeatherMenuAction = action;
    }
    {
        KnobButtonPtr action = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamRightClickMenuActionReverseItemsFeatherLabel) );
        action->setName(kRotoUIParamRightClickMenuActionReverseItemsFeather);
        action->setHintToolTip( tr(kRotoUIParamRightClickMenuActionReverseItemsFeatherHint) );
        action->setSecretByDefault(true);
        action->setEvaluateOnChange(false);
        action->setInViewerContextCanHaveShortcut(true);
        addOverlaySlaveParam(action);
        generalPage->addKnob(action);
        _imp->ui->reverseItemFeatherMenuAction = action;
    }
    for (int widen = 1; widen >= 0; --widen) {
        KnobButtonPtr action = AppManager::createKnob<KnobButton>( this, widen ? tr(kRotoUIParamRightClickMenuActionWidenRibbonLabel) : tr(kRotoUIParamRightClickMenuActionNarrowRibbonLabel) );
        action->setName(widen ? kRotoUIParamRightClickMenuActionWidenRibbon : kRotoUIParamRightClickMenuActionNarrowRibbon);
        action->setHintToolTip( widen ? tr(kRotoUIParamRightClickMenuActionWidenRibbonHint) : tr(kRotoUIParamRightClickMenuActionNarrowRibbonHint) );
        action->setSecretByDefault(true);
        action->setEvaluateOnChange(false);
        action->setInViewerContextCanHaveShortcut(true);
        addOverlaySlaveParam(action);
        generalPage->addKnob(action);
        (widen ? _imp->ui->widenRibbonMenuAction : _imp->ui->narrowRibbonMenuAction) = action;
    }
    {
        KnobButtonPtr action = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamRightClickMenuActionNudgeBottomLabel) );
        action->setName(kRotoUIParamRightClickMenuActionNudgeBottom);
        action->setSecretByDefault(true);
        action->setEvaluateOnChange(false);
        action->setInViewerContextCanHaveShortcut(true);
        addOverlaySlaveParam(action);
        generalPage->addKnob(action);
        _imp->ui->nudgeBottomMenuAction = action;
    }
    {
        KnobButtonPtr action = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamRightClickMenuActionNudgeLeftLabel) );
        action->setName(kRotoUIParamRightClickMenuActionNudgeLeft);
        action->setSecretByDefault(true);
        action->setEvaluateOnChange(false);
        action->setInViewerContextCanHaveShortcut(true);
        addOverlaySlaveParam(action);
        generalPage->addKnob(action);
        _imp->ui->nudgeLeftMenuAction = action;
    }
    {
        KnobButtonPtr action = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamRightClickMenuActionNudgeTopLabel) );
        action->setName(kRotoUIParamRightClickMenuActionNudgeTop);
        action->setSecretByDefault(true);
        action->setEvaluateOnChange(false);
        action->setInViewerContextCanHaveShortcut(true);
        addOverlaySlaveParam(action);
        generalPage->addKnob(action);
        _imp->ui->nudgeTopMenuAction = action;
    }
    {
        KnobButtonPtr action = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamRightClickMenuActionNudgeRightLabel) );
        action->setName(kRotoUIParamRightClickMenuActionNudgeRight);
        action->setSecretByDefault(true);
        action->setEvaluateOnChange(false);
        action->setInViewerContextCanHaveShortcut(true);
        addOverlaySlaveParam(action);
        generalPage->addKnob(action);
        _imp->ui->nudgeRightMenuAction = action;
    }
    {
        KnobButtonPtr action = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamRightClickMenuActionSelectAllLabel) );
        action->setName(kRotoUIParamRightClickMenuActionSelectAll);
        action->setSecretByDefault(true);
        action->setEvaluateOnChange(false);
        action->setInViewerContextCanHaveShortcut(true);
        generalPage->addKnob(action);
        _imp->ui->selectAllMenuAction = action;
    }
    {
        KnobButtonPtr action = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamRightClickMenuActionOpenCloseLabel) );
        action->setName(kRotoUIParamRightClickMenuActionOpenClose);
        action->setSecretByDefault(true);
        action->setEvaluateOnChange(false);
        action->setInViewerContextCanHaveShortcut(true);
        addOverlaySlaveParam(action);
        generalPage->addKnob(action);
        _imp->ui->openCloseMenuAction = action;
    }
    {
        KnobButtonPtr action = AppManager::createKnob<KnobButton>( this, tr(kRotoUIParamRightClickMenuActionLockShapesLabel) );
        action->setName(kRotoUIParamRightClickMenuActionLockShapes);
        action->setSecretByDefault(true);
        action->setEvaluateOnChange(false);
        action->setInViewerContextCanHaveShortcut(true);
        addOverlaySlaveParam(action);
        generalPage->addKnob(action);
        _imp->ui->lockShapeMenuAction = action;
    }

    KnobButtonPtr defaultAction;
    KnobGroupPtr defaultRole;
    if (_imp->isPaintByDefault) {
        defaultAction = _imp->ui->brushAction.lock();
        defaultRole = _imp->ui->paintBrushToolGroup.lock();
    } else {
        defaultAction = _imp->ui->drawBezierAction.lock();
        defaultRole = _imp->ui->bezierEditionToolGroup.lock();
    }
    _imp->ui->setCurrentTool(defaultAction);
    _imp->ui->onRoleChangedInternal(defaultRole);
    _imp->ui->onToolChangedInternal(defaultAction);
} // RotoPaint::initializeKnobs

void
RotoPaint::getPluginShortcuts(std::list<PluginActionShortcut>* shortcuts)
{
    // Viewer buttons
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamAutoKeyingEnabled, kRotoUIParamAutoKeyingEnabledLabel) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamFeatherLinkEnabled, kRotoUIParamFeatherLinkEnabledLabel) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamDisplayFeather, kRotoUIParamDisplayFeatherLabel) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamStickySelectionEnabled, kRotoUIParamStickySelectionEnabledLabel) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamStickyBbox, kRotoUIParamStickyBboxLabel) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamRippleEdit, kRotoUIParamRippleEditLabel) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamAddKeyFrame, kRotoUIParamAddKeyFrameLabel) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamRemoveKeyframe, kRotoUIParamRemoveKeyframeLabel) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamShowTransform, kRotoUIParamShowTransformLabel, Key_T) );

    shortcuts->push_back( PluginActionShortcut(kRotoUIParamPressureOpacity, kRotoUIParamPressureOpacityLabel) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamPressureSize, kRotoUIParamPressureSizeLabel) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamPressureHardness, kRotoUIParamPressureHardnessLabel) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamBuildUp, kRotoUIParamBuildUpLabel) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamResetCloneOffset, kRotoUIParamResetCloneOffsetLabel) );

    // Toolbuttons
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamSelectionToolButton, kRotoUIParamSelectionToolButtonLabel, Key_Q) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamEditPointsToolButton, kRotoUIParamEditPointsToolButtonLabel, Key_D) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamBezierEditionToolButton, kRotoUIParamBezierEditionToolButtonLabel, Key_V) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamPaintBrushToolButton, kRotoUIParamPaintBrushToolButtonLabel, Key_N) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamCloneBrushToolButton, kRotoUIParamCloneBrushToolButtonLabel, Key_C) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamEffectBrushToolButton, kRotoUIParamEffectBrushToolButtonLabel, Key_X) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamMergeBrushToolButton, kRotoUIParamMergeBrushToolButtonLabel, Key_E) );

    // Right click actions
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamRightClickMenuActionRemoveItems, kRotoUIParamRightClickMenuActionRemoveItemsLabel, Key_BackSpace) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamRightClickMenuActionCuspItems, kRotoUIParamRightClickMenuActionCuspItemsLabel, Key_Z, eKeyboardModifierShift) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamRightClickMenuActionSmoothItems, kRotoUIParamRightClickMenuActionSmoothItemsLabel, Key_Z) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamRightClickMenuActionRemoveItemsFeather, kRotoUIParamRightClickMenuActionRemoveItemsFeatherLabel, Key_E, eKeyboardModifierShift) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamRightClickMenuActionReverseItemsFeather, kRotoUIParamRightClickMenuActionReverseItemsFeatherLabel) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamRightClickMenuActionNudgeLeft, kRotoUIParamRightClickMenuActionNudgeLeftLabel, Key_4, eKeyboardModifierKeypad) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamRightClickMenuActionNudgeBottom, kRotoUIParamRightClickMenuActionNudgeBottomLabel, Key_2, eKeyboardModifierKeypad) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamRightClickMenuActionNudgeTop, kRotoUIParamRightClickMenuActionNudgeTopLabel, Key_8, eKeyboardModifierKeypad) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamRightClickMenuActionNudgeRight, kRotoUIParamRightClickMenuActionNudgeRightLabel, Key_6, eKeyboardModifierKeypad) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamRightClickMenuActionSelectAll, kRotoUIParamRightClickMenuActionSelectAllLabel, Key_A, eKeyboardModifierControl) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamRightClickMenuActionOpenClose, kRotoUIParamRightClickMenuActionOpenCloseLabel, Key_Return) );
    shortcuts->push_back( PluginActionShortcut(kRotoUIParamRightClickMenuActionLockShapes, kRotoUIParamRightClickMenuActionLockShapesLabel, Key_L, eKeyboardModifierShift) );
}

bool
RotoPaint::shouldPreferPluginOverlayOverHostOverlay() const
{
    return !_imp->ui->ctrlDown;
}

bool
RotoPaint::shouldDrawHostOverlay() const
{
    KnobButtonPtr b = _imp->ui->showTransformHandle.lock();
    if (!b) {
        return true;
    }
    return b->getValue();
}

// A node of a file of Natron 2.5 (a copy, the clipboard, or a PyPlug exported by Natron 2.5; a project of Natron 2.5
// already gets them in initializeKnobs()) whose file doesn't save Premultiply by, Clip To or Output Format gets the value
// that Natron 2.5 had, Output alpha, No Clip and Inputs, unless a script set it
void
RotoPaint::keepNatron25DefaultValue(const KnobIPtr& knob)
{
    const KnobChoicePtr premultBy = _imp->premultByKnob.lock();
    const KnobChoicePtr clipType = _imp->clipTypeKnob.lock();
    const KnobChoicePtr outputFormatType = _imp->outputFormatTypeKnob.lock();
    KnobChoice* choice = nullptr;
    int value = 0;

    if ( premultBy && (knob.get() == premultBy.get()) ) {
        choice = premultBy.get();
        value = (int)eRotoPaintPremultiplyByOutputAlpha;
    } else if ( clipType && (knob.get() == clipType.get()) ) {
        choice = clipType.get();
        value = (int)eRotoPaintClipTypeNone;
    } else if ( outputFormatType && (knob.get() == outputFormatType.get()) ) {
        choice = outputFormatType.get();
        value = (int)eRotoPaintOutputFormatTypeInputs;
    }
    if ( choice && !choice->hasModifications() ) {
        choice->setValue(value);
        // a modification, which the next save writes
        choice->computeHasModifications();
    }
}

void
RotoPaint::onKnobsLoaded()
{
    refreshOutputFormatVisibility();
    // the Global motion-blur parameters are enabled in the Global mode (the tree, made after the knobs are loaded,
    // reads the Bg through the hold in that mode: RotoContext::refreshRotoPaintTree())
    getNode()->getRotoContext()->refreshMotionBlurModeKnobs();

    _imp->ui->selectedItems = getNode()->getRotoContext()->getSelectedCurves();

    // When loading a roto node, always switch to selection mode by default
    KnobButtonPtr defaultAction = _imp->ui->selectAllAction.lock();
    KnobGroupPtr defaultRole = _imp->ui->selectToolGroup.lock();;

    _imp->ui->setCurrentTool(defaultAction);
    _imp->ui->onRoleChangedInternal(defaultRole);
    _imp->ui->onToolChangedInternal(defaultAction);
}

bool
RotoPaint::knobChanged(KnobI* k,
                       ValueChangedReasonEnum reason,
                       ViewSpec view,
                       double time,
                       bool originatedFromMainThread)
{
    if (!k) {
        return false;
    }


    RotoContextPtr ctx = getNode()->getRotoContext();

    if (!ctx) {
        return false;
    }
    bool ret = true;
    if ( k == _imp->outputFormatTypeKnob.lock().get() ) {
        refreshOutputFormatVisibility();

        return true;
    }
    KnobIPtr kShared = k->shared_from_this();
    KnobButtonPtr isBtn = std::dynamic_pointer_cast<KnobButton>(kShared);
    KnobGroupPtr isGrp = std::dynamic_pointer_cast<KnobGroup>(kShared);
    if ( isBtn && _imp->ui->onToolChangedInternal(isBtn) ) {
        return true;
    } else if ( isGrp && _imp->ui->onRoleChangedInternal(isGrp) ) {
        return true;
    } else if ( k == _imp->ui->featherLinkEnabledButton.lock().get() ) {
        ctx->onFeatherLinkChanged( _imp->ui->featherLinkEnabledButton.lock()->getValue() );
    } else if ( k == _imp->ui->autoKeyingEnabledButton.lock().get() ) {
        ctx->onAutoKeyingChanged( _imp->ui->autoKeyingEnabledButton.lock()->getValue() );
    } else if ( k == _imp->ui->rippleEditEnabledButton.lock().get() ) {
        ctx->onRippleEditChanged( _imp->ui->rippleEditEnabledButton.lock()->getValue() );
    } else if ( k == _imp->ui->colorWheelButton.lock().get() ) {
        _imp->ui->onBreakMultiStrokeTriggered();
    } else if ( k == _imp->ui->multiStrokeEnabled.lock().get() ) {
        // a stroke already in the hierarchy must not be painted again as a new item
        _imp->ui->onBreakMultiStrokeTriggered();
    } else if ( k == _imp->ui->sourceTypeChoice.lock().get() ) {
        // the source of a stroke can't change while it is painted, and a foreground source needs a new stroke
        _imp->ui->onBreakMultiStrokeTriggered();
    } else if ( k == _imp->ui->lifeTimeChoice.lock().get() ) {
        // the next stroke has the new life time: a new item, not one more stroke of the item being painted (#172)
        _imp->ui->onBreakMultiStrokeTriggered();
    } else if ( k == _imp->ui->pressureOpacityButton.lock().get() ) {
        _imp->ui->onBreakMultiStrokeTriggered();
    } else if ( k == _imp->ui->pressureSizeButton.lock().get() ) {
        _imp->ui->onBreakMultiStrokeTriggered();
    } else if ( k == _imp->ui->hardnessSpinbox.lock().get() ) {
        _imp->ui->onBreakMultiStrokeTriggered();
    } else if ( k == _imp->ui->buildUpButton.lock().get() ) {
        _imp->ui->onBreakMultiStrokeTriggered();
    } else if ( k == _imp->ui->resetCloneOffsetButton.lock().get() ) {
        _imp->ui->onBreakMultiStrokeTriggered();
        _imp->ui->cloneOffset.first = _imp->ui->cloneOffset.second = 0;
    } else if ( ( k == _imp->ui->addKeyframeButton.lock().get() ) || ( k == _imp->ui->removeKeyframeButton.lock().get() ) ) {
        // an undo step, which gives the shapes back their points at a removed keyframe
        const bool add = ( k == _imp->ui->addKeyframeButton.lock().get() );
        // the selected shapes that the button changes: no undo step if there are none
        std::list<BezierPtr> shapes;
        for (SelectedItems::const_iterator it = _imp->ui->selectedItems.begin(); it != _imp->ui->selectedItems.end(); ++it) {
            BezierPtr isBezier = std::dynamic_pointer_cast<Bezier>(*it);
            if (!isBezier) {
                continue;
            }
            // Add: a shape with a point without a keyframe there (a shape keyed only at some of its points gets the
            // others); Remove: a shape with a keyframe there
            std::set<double> keyframes;
            isBezier->getKeyframeTimes(&keyframes);
            if ( add ? !isBezier->hasKeyframeOnEveryPoint(time) : (keyframes.count(time) != 0) ) {
                shapes.push_back(isBezier);
            }
        }
        if ( shapes.empty() ) {
            return true;
        }
        const std::function<void()> action = [shapes, time, add]() {
            for (std::list<BezierPtr>::const_iterator it = shapes.begin(); it != shapes.end(); ++it) {
                if (add) {
                    (*it)->setKeyframe(time);
                } else {
                    (*it)->removeKeyframe(time);
                }
            }
        };
        pushUndoCommand( std::make_shared<ShapeKeyframesUndoCommand>(getNode()->getRotoContext(),
                                                                     add ? tr("Add keyframe").toStdString() : tr("Remove keyframe").toStdString(),
                                                                     action) );
    } else if ( k == _imp->ui->removeItemsMenuAction.lock().get() ) {
        ///if control points are selected, delete them, otherwise delete the selected beziers
        if ( !_imp->ui->selectedCps.empty() ) {
            pushUndoCommand( new RemovePointUndoCommand(_imp->ui, _imp->ui->selectedCps) );
        } else if ( !_imp->ui->selectedItems.empty() ) {
            pushUndoCommand( new RemoveCurveUndoCommand(_imp->ui, _imp->ui->selectedItems) );
        }
    } else if ( k == _imp->ui->smoothItemMenuAction.lock().get() ) {
        if ( !_imp->ui->smoothSelectedCurve() ) {
            return false;
        }
    } else if ( k == _imp->ui->cuspItemMenuAction.lock().get() ) {
        if ( !_imp->ui->cuspSelectedCurve() ) {
            return false;
        }
    } else if ( k == _imp->ui->removeItemFeatherMenuAction.lock().get() ) {
        if ( !_imp->ui->removeFeatherForSelectedCurve() ) {
            return false;
        }
    } else if ( k == _imp->ui->reverseItemFeatherMenuAction.lock().get() ) {
        if ( !_imp->ui->reverseFeatherOfSelectedCurves() ) {
            return false;
        }
    } else if ( ( k == _imp->ui->widenRibbonMenuAction.lock().get() ) || ( k == _imp->ui->narrowRibbonMenuAction.lock().get() ) ) {
        const double factor = ( k == _imp->ui->widenRibbonMenuAction.lock().get() ) ? 1.25 : 1. / 1.25;
        if ( !_imp->ui->scaleRibbonWidthOfSelectedPoints(factor) ) {
            return false;
        }
    } else if ( k == _imp->ui->nudgeLeftMenuAction.lock().get() ) {
        if ( !_imp->ui->moveSelectedCpsWithKeyArrows(-1, 0) ) {
            return false;
        }
    } else if ( k == _imp->ui->nudgeRightMenuAction.lock().get() ) {
        if ( !_imp->ui->moveSelectedCpsWithKeyArrows(1, 0) ) {
            return false;
        }
    } else if ( k == _imp->ui->nudgeBottomMenuAction.lock().get() ) {
        if ( !_imp->ui->moveSelectedCpsWithKeyArrows(0, -1) ) {
            return false;
        }
    } else if ( k == _imp->ui->nudgeTopMenuAction.lock().get() ) {
        if ( !_imp->ui->moveSelectedCpsWithKeyArrows(0, 1) ) {
            return false;
        }
    } else if ( k == _imp->ui->selectAllMenuAction.lock().get() ) {
        _imp->ui->iSelectingwithCtrlA = true;
        ///if no bezier are selected, select all beziers
        if ( _imp->ui->selectedItems.empty() ) {
            std::list<RotoDrawableItemPtr> bez = ctx->getCurvesByRenderOrder();
            for (std::list<RotoDrawableItemPtr>::const_iterator it = bez.begin(); it != bez.end(); ++it) {
                ctx->select(*it, RotoItem::eSelectionReasonOverlayInteract);
                _imp->ui->selectedItems.push_back(*it);
            }
        } else {
            ///select all the control points of all selected beziers
            _imp->ui->selectedCps.clear();
            for (SelectedItems::iterator it = _imp->ui->selectedItems.begin(); it != _imp->ui->selectedItems.end(); ++it) {
                Bezier* isBezier = dynamic_cast<Bezier*>( it->get() );
                if (!isBezier) {
                    continue;
                }
                const std::list<BezierCPPtr> & cps = isBezier->getControlPoints();
                const std::list<BezierCPPtr> & fps = isBezier->getFeatherPoints();
                assert( cps.size() == fps.size() );

                std::list<BezierCPPtr>::const_iterator cpIT = cps.begin();
                for (std::list<BezierCPPtr>::const_iterator fpIT = fps.begin(); fpIT != fps.end(); ++fpIT, ++cpIT) {
                    _imp->ui->selectedCps.push_back( std::make_pair(*cpIT, *fpIT) );
                }
            }
            _imp->ui->computeSelectedCpsBBOX();
        }
    } else if ( k == _imp->ui->openCloseMenuAction.lock().get() ) {
        if ( ( (_imp->ui->selectedTool == eRotoToolDrawBezier) || (_imp->ui->selectedTool == eRotoToolOpenBezier) ) && _imp->ui->builtBezier && !_imp->ui->builtBezier->isCurveFinished() ) {
            pushUndoCommand( new OpenCloseUndoCommand(_imp->ui, _imp->ui->builtBezier) );

            _imp->ui->builtBezier.reset();
            _imp->ui->selectedCps.clear();
            _imp->ui->setCurrentTool( _imp->ui->selectAllAction.lock() );
            _imp->ui->getContext()->evaluateChange();
        }
    } else if ( k == _imp->ui->lockShapeMenuAction.lock().get() ) {
        _imp->ui->lockSelectedCurves();
    } else {
        ret = false;
    }

    if (!ret) {
        ret |= ctx->knobChanged(k, reason, view, time, originatedFromMainThread);
    }

    return ret;
} // RotoPaint::knobChanged

void
RotoPaint::refreshExtraStateAfterTimeChanged(bool isPlayback,
                                             double time)
{
    EffectInstance::refreshExtraStateAfterTimeChanged(isPlayback, time);
    if (time != _imp->ui->strokeBeingPaintedTimelineFrame) {
        if ( (_imp->ui->selectedTool == eRotoToolBlur) ||
            ( _imp->ui->selectedTool == eRotoToolBurn) ||
            ( _imp->ui->selectedTool == eRotoToolDodge) ||
            ( _imp->ui->selectedTool == eRotoToolClone) ||
            ( _imp->ui->selectedTool == eRotoToolEraserBrush) ||
            ( _imp->ui->selectedTool == eRotoToolSolidBrush) ||
            ( _imp->ui->selectedTool == eRotoToolReveal) ||
            ( _imp->ui->selectedTool == eRotoToolSmear) ||
            ( _imp->ui->selectedTool == eRotoToolSharpen) ) {
            _imp->ui->onBreakMultiStrokeTriggered();
        }
    }
    _imp->ui->computeSelectedCpsBBOX();
}

// Shows the format of Output Format when it is used, and sets its size from it then (Node::handleFormatKnob() doesn't
// while it is hidden)
void
RotoPaint::refreshOutputFormatVisibility()
{
    KnobChoicePtr type = _imp->outputFormatTypeKnob.lock();
    KnobChoicePtr format = _imp->outputFormatKnob.lock();
    if (!type || !format) {
        return;
    }
    const bool chosen = ( type->getValue() == (int)eRotoPaintOutputFormatTypeFormat );
    if ( format->getIsSecret() != !chosen ) {
        format->setSecret(!chosen);
        if (chosen) {
            getNode()->handleFormatKnob( format.get() );
        }
    }
}

// The format of the node without a Bg input, in pixels, and its pixel aspect ratio: the format chosen in Output Format,
// or the project format; false with Inputs (that of the default metadata)
bool
RotoPaint::getOutputFormatWithoutBg(RectI* format,
                                    double* par) const
{
    KnobChoicePtr type = _imp->outputFormatTypeKnob.lock();
    KnobIntPtr size = _imp->outputFormatSizeKnob.lock();
    KnobDoublePtr parKnob = _imp->outputFormatParKnob.lock();
    if ( type && size && parKnob && (type->getValue() == (int)eRotoPaintOutputFormatTypeFormat) &&
         (size->getValue(0) > 0) && (size->getValue(1) > 0) ) {
        *format = RectI( 0, 0, size->getValue(0), size->getValue(1) );
        *par = parKnob->getValue();

        return true;
    }
    if ( type && (type->getValue() == (int)eRotoPaintOutputFormatTypeInputs) ) {
        return false;
    }
    AppInstancePtr app = getApp();
    if (!app) {
        return false;
    }
    Format projectFormat;
    app->getProject()->getProjectDefaultFormat(&projectFormat);
    *format = projectFormat;
    *par = projectFormat.getPixelAspectRatio();

    return true;
}

RectD
RotoPaint::getFormatRegion() const
{
    const EffectInstancePtr bg = getInput(0);
    if (bg) {
        return bg->getOutputFormat().toCanonical_noClipping( 0, bg->getAspectRatio(-1) );
    }
    // the Output Format, not that of another input, except with Inputs (Natron 2.5): the format of the node
    RectI format;
    double par;
    if ( !getOutputFormatWithoutBg(&format, &par) ) {
        return getOutputFormat().toCanonical_noClipping( 0, getAspectRatio(-1) );
    }

    return format.toCanonical_noClipping(0, par);
}

// The format of the node (getFormatRegion()) changes with the Output Format, the Bg input or its format, and the
// project format, but is in no hash of the nodes of the tree. Clip To Format and Union clip to it, an inverted shape
// covers it, and every item is sampled in it near the line at infinity (RotoContext.cpp, samplingWindow(), #1954): when
// it changes, the node and every item get new node ages, so that neither a cached region of definition nor a cached
// image or mask of the old format is used (#2804).
void
RotoPaint::onMetadataRefreshed(const NodeMetadata& /*metadata*/)
{
    const RectD formatRegion = getFormatRegion();
    bool changed;
    {
        QMutexLocker l(&_imp->formatRegionMutex);
        changed = formatRegion != _imp->formatRegion;
        _imp->formatRegion = formatRegion;
    }
    const NodePtr node = getNode();
    if ( !changed || !node || node->getApp()->getProject()->isLoadingProject() ) {
        return; // while a project loads, nothing is cached yet (as RotoDrawableItem::incrementNodesAge())
    }
    const RotoContextPtr roto = node->getRotoContext();
    if (roto) {
        roto->onFormatRegionChanged();
    }
    node->incrementKnobsAge();
}

StatusEnum
RotoPaint::getPreferredMetadata(NodeMetadata& metadata)
{
    // Without a Bg input, the Output Format (#2804): the format chosen in it, or the project format, not that of
    // another input (a Mask, Bg2), which Clip To Format and the inverted shapes don't use either (getFormatRegion());
    // with Inputs, which the nodes of Natron 2.5 files get, the default metadata, as in Natron 2.5: the format of the
    // first input that is connected, in input order (Bg2 to Bg10, then the Mask)
    if ( !getInput(0) ) {
        RectI format;
        double par;
        if ( getOutputFormatWithoutBg(&format, &par) ) {
            metadata.setOutputFormat(format);
            metadata.setPixelAspectRatio(-1, par);
        }
    }

    // Only A drawn, and no colour input (no Bg, or an alpha-only Bg): the output is alpha-only, as in the
    // reference host. Merged over a plate, it gives a black matte (an alpha-only image has no colour, see
    // Image::convertToFormat()).
    bool drawsColour = false;
    for (int i = 0; i < 3; ++i) {
        drawsColour |= _imp->enabledKnobs[i].lock()->getValue();
    }
    const EffectInstancePtr bg = getInput(0);
    // In a project that converts alpha-only images as Natron 2.5 did (Project::getAlphaToColor()), it stays RGBA, as
    // in 2.5.
    const bool alphaOnly = !drawsColour && ( !bg || (bg->getMetadataNComps(-1) == 1) ) &&
                           (getApp()->getProject()->getAlphaToColor() == eAlphaToColorBlack);
    metadata.setNComps( -1, alphaOnly ? 1 : 4 );
    metadata.setComponentsType(-1, kNatronColorPlaneID);
    /*KnobBoolPtr premultKnob = _imp->premultKnob.lock();
       assert(premultKnob);
       bool premultiply = premultKnob->getValue();
       if (premultiply) {
        metadata.setOutputPremult(eImagePremultiplicationPremultiplied);
       } else {
        ImagePremultiplicationEnum srcPremult = eImagePremultiplicationOpaque;
        EffectInstancePtr input = getInput(0);
        if (input) {
            srcPremult = input->getPremult();
        }
        bool processA = getNode()->getProcessChannel(3);
        if ( (srcPremult == eImagePremultiplicationOpaque) && processA ) {
            metadata.setOutputPremult(eImagePremultiplicationUnPremultiplied);
        } else {
            metadata.setOutputPremult(eImagePremultiplicationPremultiplied);
        }
       }*/
    metadata.setOutputPremult(eImagePremultiplicationPremultiplied);

    return eStatusOK;
}

void
RotoPaint::onInputChanged(int inputNb)
{
    NodePtr inputNode = getNode()->getInput(0);

    getNode()->getRotoContext()->onRotoPaintInputChanged(inputNode);
    EffectInstance::onInputChanged(inputNb);
}

StatusEnum
RotoPaint::getRegionOfDefinition(U64 hash,
                                 double time,
                                 const RenderScale & scale,
                                 ViewIdx view,
                                 RectD* rod)
{
    StatusEnum st = EffectInstance::getRegionOfDefinition(hash, time, scale, view, rod);

    if (st == eStatusFailed) {
        // the RoD of an input failed (e.g. a Read whose file is missing): so does this one, as for the other
        // effects (#1602). The shapes' RoD alone would be cached as a success, and the node rendered without
        // its input (#2165).
        return st;
    }
    if (st != eStatusOK) {
        rod->x1 = rod->y1 = rod->x2 = rod->y2 = 0.;
    }
    RectD maskRod;
    getNode()->getRotoContext()->getMaskRegionOfDefinition(time, view, &maskRod);
    if ( maskRod.isNull() ) {
        // Without shapes or strokes drawn at this time, maskRod is empty, at the origin: merging it would add the
        // origin to the RoD, larger than the image of the input that the node passes through (#2073). The input is
        // passed through unclipped, as in the reference host.
        return eStatusOK;
    }
    if ( rod->isNull() ) {
        *rod = maskRod;
    } else {
        rod->merge(maskRod);
    }
    RectD clipRegion;
    RectD bgRod;
    if ( getClipRegion(time, scale, view, &clipRegion, &bgRod) ) {
        // black outside the region, an empty RoD if they don't overlap; where the output is mixed with the Bg input,
        // the Bg shows outside it too (getClipRegion())
        rod->clip(clipRegion);
        if ( !bgRod.isNull() ) {
            if ( rod->isNull() ) {
                *rod = bgRod;
            } else {
                rod->merge(bgRod);
            }
        }
    }

    return eStatusOK;
}

// The region that Clip To clips the output to at time, in canonical coordinates, as the reference host does (#2330):
// the region of definition of the Bg input (BBox), its format (getFormatRegion(): the Output Format without it, as the
// reference host uses its own format, not that of another input), their union (the format without a Bg input) or their intersection
// (the format without a Bg input). False where Clip To doesn't apply: No Clip, BBox without a Bg input, and a time at
// which no item has a region of definition (no item, or only open shapes whose points coincide), where the Bg input
// passes through unclipped. A closed shape that is still being drawn (not finished) draws nothing but has the bounding
// box of its points, so it clips, as it does once finished; so does an open shape whose Visible portion is empty.
// getRegionOfDefinition() and render() both use it, so that the region of definition and the render agree.
// With a Mask input or a Mix below 1, the host mixes the clipped output with the Bg input (by the mask, or mix * output
// + (1 - mix) * Bg; the reference host has no Mix), so the region of definition also covers the Bg's, which is returned
// in bgOutside (null otherwise). Measured with the reference host, through a Transform after the node (TestRotoParity's
// clip_mask_island_past and clip_mask_edge_repeat): with Format and a Mask that is 1 everywhere, its bbox grows by the
// Bg's, and past the format it repeats the last column of the format out to the end of the bbox, over a shape that lies
// there and the Bg; where the Mask is 0, the Bg shows past the format. That repetition is a defect, which Natron
// doesn't copy: past the region, the clipped output is black, mixed with the Bg by the mask.
// With No Clip and no Mask, a file that the reference host writes from the node directly repeats, past the format, the
// edge pixels of a shape that crosses the format edge; moved into the format by a Transform after the node, the whole
// shape is there, as in Natron (TestRotoParity's clip_wedge_none_past): that repetition comes from the writing.
bool
RotoPaint::getClipRegion(double time,
                         const RenderScale & scale,
                         ViewIdx view,
                         RectD* region,
                         RectD* bgOutside) const
{
    if (bgOutside) {
        bgOutside->clear();
    }
    KnobChoicePtr clipTypeKnob = _imp->clipTypeKnob.lock();
    const RotoPaintClipTypeEnum clipType = clipTypeKnob ? static_cast<RotoPaintClipTypeEnum>( clipTypeKnob->getValue() ) : eRotoPaintClipTypeNone;

    if (clipType == eRotoPaintClipTypeNone) {
        return false;
    }
    RectD itemsRod;
    getNode()->getRotoContext()->getMaskRegionOfDefinition(time, view, &itemsRod);
    if ( itemsRod.isNull() ) {
        return false;
    }
    const EffectInstancePtr bg = getInput(0);
    RectD bgRod;
    if (bg) {
        bool isProjectFormat;
        if ( bg->getRegionOfDefinition_public(bg->getRenderHash(), time, scale, view, &bgRod, &isProjectFormat) != eStatusOK ) {
            bgRod.clear();
        }
    }
    const RectD format = getFormatRegion();
    if ( format.isNull() ) {
        return false;
    }
    switch (clipType) {
    case eRotoPaintClipTypeBBox:
        if (!bg) {
            return false;
        }
        *region = bgRod;
        break;
    case eRotoPaintClipTypeFormat:
        *region = format;
        break;
    case eRotoPaintClipTypeUnion:
        *region = format;
        if ( !bgRod.isNull() ) {
            region->merge(bgRod);
        }
        break;
    case eRotoPaintClipTypeIntersect:
        *region = bg ? format.intersect(bgRod) : format;
        break;
    case eRotoPaintClipTypeNone:
        return false;
    }
    const bool masked = isMaskEnabled(ROTOPAINT_MASK_INPUT_INDEX) && getInput(ROTOPAINT_MASK_INPUT_INDEX);
    const bool mixedWithBg = masked || (getNode()->getHostMixingValue(time, view) < 1.);
    if (mixedWithBg && bgOutside) {
        *bgOutside = bgRod;
    }

    return true;
}

FramesNeededMap
RotoPaint::getFramesNeeded(double time,
                           ViewIdx view)
{
    FramesNeededMap ret;
    FrameRangesMap views;
    OfxRangeD range;

    range.min = range.max = time;
    views[view].push_back(range);
    ret.insert( std::make_pair(0, views) );
    // The host masking (see isHostMaskingEnabled()) reads the image of the Mask input, which is only fetched
    // if it is listed here. The other inputs are only read by the nodes of the RotoPaint tree.
    if ( getInput(ROTOPAINT_MASK_INPUT_INDEX) ) {
        ret.insert( std::make_pair(ROTOPAINT_MASK_INPUT_INDEX, views) );
    }

    return ret;
}

void
RotoPaint::getRegionsOfInterest(double time,
                                const RenderScale & scale,
                                const RectD & outputRoD, //!< the RoD of the effect, in canonical coordinates
                                const RectD & renderWindow, //!< the region to be rendered in the output image, in Canonical Coordinates
                                ViewIdx view,
                                RoIMap* ret)
{
    RotoContextPtr roto = getNode()->getRotoContext();
    NodePtr bottomMerge = roto->getRotoPaintBottomMergeNode();

    if (bottomMerge) {
        ret->insert( std::make_pair(bottomMerge->getEffectInstance(), renderWindow) );
    }
    EffectInstance::getRegionsOfInterest(time, scale, outputRoD, renderWindow, view, ret);
}

bool
RotoPaint::isIdentity(double time,
                      const RenderScale & scale,
                      const RectI & roi,
                      ViewIdx view,
                      double* inputTime,
                      ViewIdx* inputView,
                      int* inputNb)
{
    *inputView = view;
    NodePtr node = getNode();
    std::list<RotoDrawableItemPtr> items = node->getRotoContext()->getCurvesByRenderOrder();
    if ( items.empty() ) {
        // the output does not depend on the mask, which is not asked for (it may fail, #2194)
        *inputNb = 0;
        *inputTime = time;

        return true;
    }

    // a disabled mask is not applied (see EffectInstance::Implementation::renderHandler()), nor asked for by the
    // render (#2194)
    EffectInstancePtr maskInput = isMaskEnabled(ROTOPAINT_MASK_INPUT_INDEX) ? getInput(ROTOPAINT_MASK_INPUT_INDEX) : EffectInstancePtr();
    if (maskInput) {
        RectD maskRod;
        bool isProjectFormat;
        StatusEnum s = maskInput->getRegionOfDefinition_public(maskInput->getRenderHash(), time, scale, view, &maskRod, &isProjectFormat);
        if (s == eStatusFailed) {
            // not an identity, so that the render asks for the mask and fails, instead of rendering as if the mask
            // were black, as for the OFX effects (#1656, #2194)
            return false;
        }
        const RectI maskPixelRod = maskRod.toPixelEnclosing(scale, getAspectRatio(ROTOPAINT_MASK_INPUT_INDEX));
        if ( !maskPixelRod.intersects(roi) ) {
            *inputTime = time;
            *inputNb = 0;

            return true;
        }
    }

    return false;
}

// The alpha that the items draw over a transparent image, after an item of alpha a with the operator op over the alpha
// m of the items below it (Premultiply by the shapes, #2418). As in the reference host, over the alpha below for over
// and for its blending modes (minus, plus, exclusion..., as its renders show); the operators that the reference host
// doesn't have, with the alpha of the Merge plug-in: those that take alpha away (copy, in, mask, out, stencil, atop,
// xor, matte, conjoint-over) and disjoint-over.
static float
matteAfterItem(MergingFunctionEnum op,
               float a,
               float m)
{
    switch (op) {
    case eMergeCopy:
        return a;
    case eMergeIn:
    case eMergeMask:
        return a * m;
    case eMergeOut:
        return a * (1.f - m);
    case eMergeStencil:
        return m * (1.f - a);
    case eMergeATop:
        return m;
    case eMergeXOR:
        return a + m - 2.f * a * m;
    case eMergeMatte:
        return a * a + m * (1.f - a);
    case eMergeConjointOver:
        return std::max(a, m);
    case eMergeDisjointOver:
        return std::min(a + m, 1.f);
    default:
        return a + m * (1.f - a);
    }
}

// Premultiply by the shapes (#2418): multiplies the red, green and blue of the RGBA image over roi by the alpha that the
// activated items draw over a transparent image (their alpha, with their opacity and feather, from the bottom one up,
// each shape or solid stroke with its operator, matteAfterItem()), as the reference host does; the alpha is unchanged.
// The other paint strokes go over the items below, whatever they do to the image (an eraser, a clone, a blur...), as in
// the reference host. Without any item, the colour is black.
static void
premultiplyImageByShapes(Image& image,
                         const RectI& roi,
                         const std::list<RotoDrawableItemPtr>& items,
                         double time,
                         ViewIdx view,
                         unsigned int mipmapLevel)
{
    const int width = roi.width();
    std::vector<float> matte( (std::size_t)width * roi.height(), 0.f );

    for (const RotoDrawableItemPtr& item : items) {
        if ( !item->isActivated(time) ) {
            continue;
        }
        // a shape or a solid stroke with its operator; the other strokes (eraser, clone, reveal, blur, smear,
        // dodge, burn) over, as in the reference host, whose renders count them as coverage
        const RotoStrokeItem* stroke = dynamic_cast<const RotoStrokeItem*>( item.get() );
        const MergingFunctionEnum op = ( stroke && (stroke->getBrushType() != eRotoStrokeTypeSolid) ) ? eMergeOver :
                                       (MergingFunctionEnum)item->getCompositingOperator();
        const RectD maskRoI = roi.toCanonical_noClipping(mipmapLevel, 1.);
        const ImagePtr mask = item->renderMaskFromStroke(ImagePlaneDesc::getAlphaComponents(), time, view, eImageBitDepthFloat, mipmapLevel, &maskRoI);
        // the alpha of the item: its only channel, or its fourth (the cache may give the RGBA mask of the item). No
        // mask is an alpha of 0 over roi: the item draws nothing there (its box doesn't meet roi, #1942).
        const int nComps = mask ? (int)mask->getComponentsCount() : 0;
        if ( mask && ( ( (nComps != 1) && (nComps != 4) ) || (mask->getBitDepth() != eImageBitDepthFloat) ) ) {
            continue;
        }
        const int alpha = nComps - 1;
        // the item's alpha over roi (0 outside its bounds: the operators that cut the alpha below cut it there too)
        std::vector<float> itemAlpha( matte.size(), 0.f );
        const RectI area = mask ? mask->getBounds().intersect(roi) : RectI();
        if ( !area.isNull() ) {
            Image::ReadAccess acc = mask->getReadRights();
            for (int y = area.y1; y < area.y2; ++y) {
                const float* src = (const float*)acc.pixelAt(area.x1, y);
                float* dst = &itemAlpha[(std::size_t)(y - roi.y1) * width + (area.x1 - roi.x1)];
                for (int x = area.x1; x < area.x2; ++x, src += nComps, ++dst) {
                    *dst = std::min(std::max(src[alpha], 0.f), 1.f);
                }
            }
        }
        for (std::size_t i = 0; i < matte.size(); ++i) {
            matte[i] = std::min( std::max(matteAfterItem(op, itemAlpha[i], matte[i]), 0.f), 1.f );
        }
    }
    assert(image.getComponentsCount() == 4 && image.getBitDepth() == eImageBitDepthFloat);
    Image::WriteAccess acc = image.getWriteRights();
    for (int y = roi.y1; y < roi.y2; ++y) {
        float* pix = (float*)acc.pixelAt(roi.x1, y);
        if (!pix) {
            continue;
        }
        const float* m = &matte[(std::size_t)(y - roi.y1) * width];
        for (int x = 0; x < width; ++x, pix += 4) {
            for (int c = 0; c < 3; ++c) {
                pix[c] *= m[x];
            }
        }
    }
} // premultiplyImageByShapes

// Calls f(part) for the parts of roi outside region: four disjoint rectangles at most, roi if they don't overlap
template <typename F>
static void
forEachPartOutside(const RectI& roi,
                   const RectI& region,
                   F&& f)
{
    const RectI inside = roi.intersect(region);
    if ( inside.isNull() ) {
        f(roi);

        return;
    }
    // the parts of roi below, above, left and right of inside
    const RectI parts[4] = {
        RectI(roi.x1, roi.y1, roi.x2, inside.y1), RectI(roi.x1, inside.y2, roi.x2, roi.y2),
        RectI(roi.x1, inside.y1, inside.x1, inside.y2), RectI(inside.x2, inside.y1, roi.x2, inside.y2)
    };
    for (const RectI& part : parts) {
        if ( !part.isNull() ) {
            f(part);
        }
    }
}

// Adds the pixels of image over roi to *sum (made the size of roi times the components if empty): the renders of the
// Global motion blur (RotoPaint::render()) are summed in float, then divided once (setImageToMean()). A sum of floats
// is exact for the pixels that every render covers (a sum of ones), and within a few ulp of the mean elsewhere, with
// half the memory of a double buffer.
static void
addImageToSum(const Image& image,
              const RectI& roi,
              std::vector<float>* sum)
{
    assert(image.getBitDepth() == eImageBitDepthFloat);
    const int nComps = static_cast<int>( image.getComponentsCount() );
    const std::size_t rowSize = static_cast<std::size_t>( roi.width() ) * nComps;
    if ( sum->empty() ) {
        sum->assign(rowSize * roi.height(), 0.f);
    }
    Image::ReadAccess acc = image.getReadRights();
    for (int y = roi.y1; y < roi.y2; ++y) {
        const float* pix = reinterpret_cast<const float*>( acc.pixelAt(roi.x1, y) );
        if (!pix) {
            continue;
        }
        float* dst = &(*sum)[static_cast<std::size_t>(y - roi.y1) * rowSize];
        for (std::size_t i = 0; i < rowSize; ++i) {
            dst[i] += pix[i];
        }
    }
}

// Writes sum / count over roi into image (see addImageToSum())
static void
setImageToMean(const std::vector<float>& sum,
               std::size_t count,
               const RectI& roi,
               Image* image)
{
    assert(image->getBitDepth() == eImageBitDepthFloat);
    const int nComps = static_cast<int>( image->getComponentsCount() );
    const std::size_t rowSize = static_cast<std::size_t>( roi.width() ) * nComps;
    // every render of the sum filled roi (addImageToSum())
    assert( count > 0 && sum.size() == rowSize * roi.height() );
    if ( (count == 0) || ( sum.size() != rowSize * roi.height() ) ) {
        return;
    }
    Image::WriteAccess acc = image->getWriteRights();
    for (int y = roi.y1; y < roi.y2; ++y) {
        float* pix = reinterpret_cast<float*>( acc.pixelAt(roi.x1, y) );
        if (!pix) {
            continue;
        }
        const float* src = &sum[static_cast<std::size_t>(y - roi.y1) * rowSize];
        for (std::size_t i = 0; i < rowSize; ++i) {
            pix[i] = src[i] / static_cast<float>(count);
        }
    }
}

StatusEnum
RotoPaint::render(const RenderActionArgs& args)
{
    RotoContextPtr roto = getNode()->getRotoContext();
    RectD clipRegion;
    const bool hasClipRegion = getClipRegion(args.time, args.mappedScale, args.view, &clipRegion);
    const RectI clipPixels = hasClipRegion ? clipRegion.toPixelEnclosing( args.mappedScale, getAspectRatio(-1) ) : RectI();
    std::list<RotoDrawableItemPtr> items = roto->getCurvesByRenderOrder(false /*onlyActiveItems*/);
    ImageBitDepthEnum bgDepth = getBitDepth(0);
    std::list<ImagePlaneDesc> neededComps;

    for (std::list<std::pair<ImagePlaneDesc, ImagePtr> >::const_iterator plane = args.outputPlanes.begin();
         plane != args.outputPlanes.end(); ++plane) {
        neededComps.push_back(plane->first);
    }

    KnobBoolPtr premultKnob = _imp->premultKnob.lock();
    assert(premultKnob);
    bool premultiply = premultKnob->getValueAtTime(args.time);
    KnobChoicePtr premultByKnob = _imp->premultByKnob.lock();
    const bool premultiplyByShapes = premultByKnob && (premultByKnob->getValue() == (int)eRotoPaintPremultiplyByShapes);
    // premultiplies the RGBA plane, by the shapes (#2418) or by its alpha (Natron 2.5)
    // (by the shapes at treeTime, the time the tree is rendered at)
    const auto premultiplyPlane = [&](Image& plane, double treeTime) {
        if ( plane.getComponents() != ImagePlaneDesc::getRGBAComponents() ) {
            return;
        }
        if (premultiplyByShapes) {
            premultiplyImageByShapes(plane, args.roi, items, treeTime, args.view, args.mappedScale.toMipmapLevel());
        } else {
            plane.premultImage(args.roi);
        }
    };

    if ( items.empty() ) {
        RectI bgImgRoI;
        ImagePtr bgImg = getImage(0, args.time, args.mappedScale, args.view, 0, 0, false /*mapToClipPrefs*/, false /*dontUpscale*/, eStorageModeRAM /*returnOpenGLtexture*/, 0 /*textureDepth*/, &bgImgRoI);

        for (std::list<std::pair<ImagePlaneDesc, ImagePtr> >::const_iterator plane = args.outputPlanes.begin();
             plane != args.outputPlanes.end(); ++plane) {
            if (bgImg) {
                if ( bgImg->getComponents() != plane->second->getComponents() ) {
                    bgImg->convertToFormat( args.roi,
                                            getApp()->getDefaultColorSpaceForBitDepth( bgImg->getBitDepth() ),
                                            getApp()->getDefaultColorSpaceForBitDepth( plane->second->getBitDepth() ), 3
                                            , false, false, getAlphaToColorOfRender(), plane->second.get() );
                } else {
                    plane->second->pasteFrom(*bgImg, args.roi, false);
                }


                if (premultiply) {
                    premultiplyPlane(*plane->second, args.time);
                }
            } else {
                plane->second->fillZero(args.roi);
            }
        }
    } else {
        NodesList rotoPaintNodes;
        {
            bool ok = getThreadLocalRotoPaintTreeNodes(&rotoPaintNodes);
            if (!ok) {
                throw std::logic_error("RotoPaint::render(): getThreadLocalRotoPaintTreeNodes() failed");
            }
        }
        NodePtr bottomMerge = roto->getRotoPaintBottomMergeNode();
        RenderingFlagSetter flagIsRendering( bottomMerge );
        std::bitset<4> copyChannels;
        for (int i = 0; i < 4; ++i) {
            copyChannels[i] = _imp->enabledKnobs[i].lock()->getValue();
        }

        unsigned int mipmapLevel = args.mappedScale.toMipmapLevel();
        EffectInstancePtr bottomMergeEffect = bottomMerge->getEffectInstance();
        if (!bottomMergeEffect) {
            // destroyed during the render (Node::destroyNode() on the main thread)
            return eStatusFailed;
        }

        // the Bg input, at the frame: read once, also for the renders of the tree at the times of the Global motion blur
        RectI bgImgRoI;
        ImagePtr bgImg;
        ImagePremultiplicationEnum outputPremult = getPremult();
        bool triedGetImage = false;

        // Renders the tree at treeTime over args.roi into the output planes (the frame's time, or a time of the Global
        // motion blur, for which the caller pushed the render args of the nodes of the tree): false if the render
        // failed or was aborted (*aborted)
        const auto renderTreeAt = [&](double treeTime, bool* aborted) -> bool {
            *aborted = false;
            RenderRoIArgs rotoPaintArgs(treeTime,
                                        args.mappedScale,
                                        mipmapLevel,
                                        args.view,
                                        args.byPassCache,
                                        args.roi,
                                        RectD(),
                                        neededComps,
                                        bgDepth,
                                        false,
                                        this,
                                        eStorageModeRAM /*returnOpenGLtex*/,
                                        treeTime);
            std::map<ImagePlaneDesc, ImagePtr> rotoPaintImages;
            RenderRoIRetCode code = bottomMergeEffect->renderRoI(rotoPaintArgs, &rotoPaintImages);
            if (code == eRenderRoIRetCodeFailed) {
                return false;
            } else if (code == eRenderRoIRetCodeAborted) {
                *aborted = true;

                return false;
            } else if ( rotoPaintImages.empty() ) {
                for (std::list<std::pair<ImagePlaneDesc, ImagePtr> >::const_iterator plane = args.outputPlanes.begin();
                     plane != args.outputPlanes.end(); ++plane) {
                    plane->second->fillZero(args.roi);
                }

                return true;
            }
            assert( rotoPaintImages.size() == args.outputPlanes.size() );
            for (std::list<std::pair<ImagePlaneDesc, ImagePtr> >::const_iterator plane = args.outputPlanes.begin();
                 plane != args.outputPlanes.end(); ++plane) {
                std::map<ImagePlaneDesc, ImagePtr>::iterator rotoImagesIt = rotoPaintImages.find(plane->first);
                assert( rotoImagesIt != rotoPaintImages.end() );
                if ( rotoImagesIt == rotoPaintImages.end() ) {
                    continue;
                }
                if (!bgImg) {
                    if (!triedGetImage) {
                        bgImg = getImage(0, args.time, args.mappedScale, args.view, 0, 0, false /*mapToClipPrefs*/, false /*dontUpscale*/, eStorageModeRAM /*returnOpenGLtexture*/, 0 /*textureDepth*/, &bgImgRoI);
                        triedGetImage = true;
                    }
                }
                if ( !rotoImagesIt->second->getBounds().contains(args.roi) ) {
                    // We first fill with the bg image because the bounds of the image produced by the last merge of the rotopaint tree
                    // might not be equal to the bounds of the image produced by the rotopaint. This is because the RoD of the rotopaint is the
                    // union of all the mask strokes bounds, whereas all nodes inside the rotopaint tree don't take the mask RoD into account.
                    if (bgImg) {
                        RectI bgBounds = bgImg->getBounds();

                        // The bg bounds might not be inside the roi, but yet we need to fill the whole roi, so just fill borders
                        // with black and transparent, e.g:
                        /*
                            AAAAAAAAA
                            DDXXXXXBB
                            DDXXXXXBB
                            DDXXXXXBB
                            CCCCCCCCC
                         */
                        RectI merge = bgBounds;
                        merge.merge(args.roi);
                        RectI aRect;
                        aRect.x1 = merge.x1;
                        aRect.y1 = bgBounds.y2;
                        aRect.y2 = merge.y2;
                        aRect.x2 = merge.x2;

                        RectI bRect;
                        bRect.x1 = bgBounds.x2;
                        bRect.y1 = bgBounds.y1;
                        bRect.x2 = merge.x2;
                        bRect.y2 = bgBounds.y2;

                        RectI cRect;
                        cRect.x1 = merge.x1;
                        cRect.y1 = merge.y1;
                        cRect.x2 = merge.x2;
                        cRect.y2 = bgBounds.y1;

                        RectI dRect;
                        dRect.x1 = merge.x1;
                        dRect.y1 = bgBounds.y1;
                        dRect.x2 = bgBounds.x1;
                        dRect.y2 = bgBounds.y2;

                        plane->second->fillZero(aRect);
                        plane->second->fillZero(bRect);
                        plane->second->fillZero(cRect);
                        plane->second->fillZero(dRect);

                        if ( bgImg->getComponents() != plane->second->getComponents() ) {
                            const RectI intersection = args.roi.intersect(bgImg->getBounds());
                            if (!intersection.isNull()) {
                                bgImg->convertToFormat( intersection,
                                                        getApp()->getDefaultColorSpaceForBitDepth( rotoImagesIt->second->getBitDepth() ),
                                                        getApp()->getDefaultColorSpaceForBitDepth( plane->second->getBitDepth() ), 3
                                                        , false, false, getAlphaToColorOfRender(), plane->second.get() );
                            }
                        } else {
                            plane->second->pasteFrom(*bgImg, args.roi, false);
                        }
                    } else {
                        plane->second->fillZero(args.roi);
                    }
                }


                if ( rotoImagesIt->second->getComponents() != plane->second->getComponents() ) {
                    rotoImagesIt->second->convertToFormat( args.roi,
                                                           getApp()->getDefaultColorSpaceForBitDepth( rotoImagesIt->second->getBitDepth() ),
                                                           getApp()->getDefaultColorSpaceForBitDepth( plane->second->getBitDepth() ), 3
                                                           , false, false, getAlphaToColorOfRender(), plane->second.get() );
                } else {
                    plane->second->pasteFrom(*(rotoImagesIt->second), args.roi, false);
                }
                plane->second->copyUnProcessedChannels(args.roi, outputPremult, bgImg ? bgImg->getPremultiplication() : eImagePremultiplicationOpaque, copyChannels, bgImg, false, getAlphaToColorOfRender() );
                if (hasClipRegion) {
                    // outside the Clip To region (getClipRegion()): black
                    forEachPartOutside(args.roi, clipPixels, [&](const RectI& part) {
                        plane->second->fillZero(part);
                    });
                }
                if (premultiply) {
                    premultiplyPlane(*plane->second, treeTime);
                }
            }

            return true;
        };

        // Global motion blur (#2400): the tree rendered at each time of the node's shutter and averaged, as the
        // reference host renders it (measured black-box: the whole output is the mean of the renders, the Bg is not
        // blurred, and neither are the paint strokes). Every node of the tree gets the render args of the time the
        // node renders at, args.time, which is not the time of the root of the render when a time node is downstream:
        // the RenderTimeHold nodes hold the Bg and each paint stroke there, the items judge their lifetime and draw the
        // strokes there (RotoDrawableItem::getRenderFrame()), and each node's images are keyed by a hash of the node and
        // that time (EffectInstance::pushParallelRenderArgsTLS()), with the sample time as their time: images that no
        // other frame reuses, the masks', which don't depend on the Bg, included. While a stroke is being painted, the
        // frame alone: the stroke being drawn adds its last segment to its image at each render.
        if (roto->getMotionBlurMode() == eRotoMotionBlurModePerShape) {
            bool aborted = false;
            if ( !renderTreeAt(args.time, &aborted) ) {
                return aborted ? eStatusOK : eStatusFailed;
            }
        } else {
            const std::vector<double> sampleTimes = isDuringPaintStrokeCreationThreadLocal() ?
                                                    std::vector<double>(1, args.time) :
                                                    roto->getGlobalMotionBlurSampleTimes(args.time);
            std::vector<std::unique_ptr<ParallelRenderArgsPusher> > pushers;
            pushers.reserve( rotoPaintNodes.size() );
            for (const NodePtr& node : rotoPaintNodes) {
                const EffectInstancePtr effect = node->getEffectInstance();
                if (!effect) {
                    continue;
                }
                Hash64 hash;
                hash.append( effect->getRenderHash() );
                hash.append(args.time);
                hash.computeHash();
                pushers.push_back( std::make_unique<ParallelRenderArgsPusher>( effect, args.time, hash.value() ) );
            }
            if (sampleTimes.size() == 1) {
                bool aborted = false;
                if ( !renderTreeAt(sampleTimes.front(), &aborted) ) {
                    return aborted ? eStatusOK : eStatusFailed;
                }
            } else {
                // the sums over args.roi of the renders, per output plane
                std::vector<std::vector<float> > sums( args.outputPlanes.size() );
                for (double t : sampleTimes) {
                    bool aborted = false;
                    if ( !renderTreeAt(t, &aborted) ) {
                        return aborted ? eStatusOK : eStatusFailed;
                    }
                    std::size_t p = 0;
                    for (std::list<std::pair<ImagePlaneDesc, ImagePtr> >::const_iterator plane = args.outputPlanes.begin();
                         plane != args.outputPlanes.end(); ++plane, ++p) {
                        addImageToSum(*plane->second, args.roi, &sums[p]);
                    }
                }
                std::size_t p = 0;
                for (std::list<std::pair<ImagePlaneDesc, ImagePtr> >::const_iterator plane = args.outputPlanes.begin();
                     plane != args.outputPlanes.end(); ++plane, ++p) {
                    setImageToMean(sums[p], sampleTimes.size(), args.roi, plane->second.get());
                }
            }
        }
    } // RenderingFlagSetter

    return eStatusOK;
} // RotoPaint::render


void
RotoPaint::clearLastRenderedImage()
{
    EffectInstance::clearLastRenderedImage();
    NodesList rotoPaintNodes;
    NodePtr node = getNode();

    if (node) {
        RotoContextPtr roto = node->getRotoContext();
        assert(roto);
        roto->getRotoPaintTreeNodes(&rotoPaintNodes);
        for (NodesList::iterator it = rotoPaintNodes.begin(); it != rotoPaintNodes.end(); ++it) {
            (*it)->clearLastRenderedImage();
        }
    }
}

void
RotoPaint::drawOverlay(double time,
                       const RenderScale & /*renderScale*/,
                       ViewIdx /*view*/)
{
    std::list<RotoDrawableItemPtr> drawables = getNode()->getRotoContext()->getCurvesByRenderOrder();
    std::pair<double, double> pixelScale;
    std::pair<double, double> viewportSize;
    double screenPixelRatio = getCurrentViewportForOverlays()->getScreenPixelRatio();

    getCurrentViewportForOverlays()->getPixelScale(pixelScale.first, pixelScale.second);
    getCurrentViewportForOverlays()->getViewportSize(viewportSize.first, viewportSize.second);

    bool featherVisible = _imp->ui->isFeatherVisible();

    {
        GLProtectAttrib a(GL_HINT_BIT | GL_ENABLE_BIT | GL_LINE_BIT | GL_COLOR_BUFFER_BIT | GL_POINT_BIT | GL_CURRENT_BIT);

        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glEnable(GL_LINE_SMOOTH);
        glHint(GL_LINE_SMOOTH_HINT, GL_DONT_CARE);


        double cpWidth = kControlPointMidSize * 2;
        for (std::list<RotoDrawableItemPtr>::const_iterator it = drawables.begin(); it != drawables.end(); ++it) {
            if ( !(*it)->isGloballyActivated() ) {
                continue;
            }


            Bezier* isBezier = dynamic_cast<Bezier*>( it->get() );
            RotoStrokeItem* isStroke = dynamic_cast<RotoStrokeItem*>( it->get() );
            if (isStroke) {
                if (_imp->ui->selectedTool != eRotoToolSelectAll) {
                    continue;
                }

                bool selected = false;
                for (SelectedItems::const_iterator it2 = _imp->ui->selectedItems.begin(); it2 != _imp->ui->selectedItems.end(); ++it2) {
                    if (it2->get() == isStroke) {
                        selected = true;
                        break;
                    }
                }
                if (!selected) {
                    continue;
                }

                std::list<std::list<std::pair<Point, double> > > strokes;
                isStroke->evaluateStroke(0, time, &strokes);
                bool locked = (*it)->isLockedRecursive();
                double curveColor[4];
                if (!locked) {
                    (*it)->getOverlayColor(curveColor);
                } else {
                    curveColor[0] = 0.8; curveColor[1] = 0.8; curveColor[2] = 0.8; curveColor[3] = 1.;
                }
                glColor4dv(curveColor);

                for (std::list<std::list<std::pair<Point, double> > >::iterator itStroke = strokes.begin(); itStroke != strokes.end(); ++itStroke) {
                    glLineWidth(1.5 * screenPixelRatio);
                    glBegin(GL_LINE_STRIP);
                    for (std::list<std::pair<Point, double> >::const_iterator it2 = itStroke->begin(); it2 != itStroke->end(); ++it2) {
                        glVertex2f(it2->first.x, it2->first.y);
                    }
                    glEnd();
                }
            } else if (isBezier) {
                ///draw the bezier
                // check if the bbox is visible
                // if the bbox is visible, compute the polygon and draw it.


                RectD bbox = isBezier->getBoundingBox(time);

                // Is the Bezier a closed curve? Only if not an open Bezier, and it's finished.
                const bool isLoop = !isBezier->isOpenBezier() && isBezier->isCurveFinished();

                // To decomment you must transform the viewport by the OpenGL transform first
                //if ( !getCurrentViewportForOverlays()->isVisibleInViewport(bbox) ) {
                //                  continue;
                //            }

                std::list<ParametricPoint > points;

                isBezier->evaluateAtTime_DeCasteljau(true, time, 0,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                                     100,
#else
                                                     1,
#endif
                                                     &points, NULL);

                bool locked = (*it)->isLockedRecursive();
                double curveColor[4];
                if (!locked) {
                    (*it)->getOverlayColor(curveColor);
                } else {
                    curveColor[0] = 0.8; curveColor[1] = 0.8; curveColor[2] = 0.8; curveColor[3] = 1.;
                }
                glColor4dv(curveColor);
                glLineWidth(1.5 * screenPixelRatio);
                glBegin(isLoop ? GL_LINE_LOOP : GL_LINE_STRIP);
                for (std::list<ParametricPoint >::const_iterator it2 = points.begin(); it2 != points.end(); ++it2) {
                    glVertex2f(it2->x, it2->y);
                }
                glEnd();

                ///draw the feather points
                std::list<ParametricPoint > featherPoints;
                RectD featherBBox;
                featherBBox.setupInfinity();
                bool clockWise = isBezier->isFeatherPolygonClockwiseOriented(true, time);


                if (featherVisible) {
                    ///Draw feather only if visible (button is toggled in the user interface)
                    isBezier->evaluateFeatherPointsAtTime_DeCasteljau(true, time, 0,
#ifdef ROTO_BEZIER_EVAL_ITERATIVE
                                                                      100,
#else
                                                                      1,
#endif
                                                                      true, &featherPoints, &featherBBox);

                    if ( !featherPoints.empty() ) {
                        glLineStipple(2, 0xAAAA);
                        glEnable(GL_LINE_STIPPLE);
                        glLineWidth(1.5 * screenPixelRatio);
                        glBegin(isLoop ? GL_LINE_LOOP : GL_LINE_STRIP);
                        for (std::list<ParametricPoint >::const_iterator it2 = featherPoints.begin(); it2 != featherPoints.end(); ++it2) {
                            glVertex2f(it2->x, it2->y);
                        }
                        glEnd();
                        glDisable(GL_LINE_STIPPLE);
                    }
                }

                ///draw the control points if the bezier is selected
                bool selected = false;
                for (SelectedItems::const_iterator it2 = _imp->ui->selectedItems.begin(); it2 != _imp->ui->selectedItems.end(); ++it2) {
                    if (it2->get() == isBezier) {
                        selected = true;
                        break;
                    }
                }


                // a shape that crosses the line at infinity of its perspective transform draws nothing: nor do its
                // points, which can't be picked either (#1943)
                if ( selected && !locked && isBezier->hasFiniteImageAtTime(true, time) ) {
                    Transform::Matrix3x3 transform;
                    isBezier->getTransformAtTime(time, &transform);

                    const std::list<BezierCPPtr> & cps = isBezier->getControlPoints();
                    const std::list<BezierCPPtr> & featherPts = isBezier->getFeatherPoints();
                    assert( cps.size() == featherPts.size() );

                    if ( cps.empty() ) {
                        continue;
                    }


                    glColor3d(0.85, 0.67, 0.);

                    std::list<BezierCPPtr>::const_iterator itF = featherPts.begin();
                    std::list<BezierCPPtr>::const_iterator prevF = featherPts.end();
                    if ( prevF != featherPts.begin() ) {
                        --prevF;
                    }
                    std::list<BezierCPPtr>::const_iterator nextF = featherPts.begin();
                    if ( nextF != featherPts.end() ) {
                        ++nextF;
                    }
                    for (std::list<BezierCPPtr>::const_iterator it2 = cps.begin(); it2 != cps.end();
                         ++it2) {
                        if ( nextF == featherPts.end() ) {
                            nextF = featherPts.begin();
                        }
                        if ( prevF == featherPts.end() ) {
                            prevF = featherPts.begin();
                        }
                        assert( itF != featherPts.end() ); // because cps.size() == featherPts.size()
                        if ( itF == featherPts.end() ) {
                            break;
                        }
                        double x, y;
                        Transform::Point3D p, pF;
                        (*it2)->getPositionAtTime(true, time, ViewIdx(0), &p.x, &p.y);
                        p.z = 1.;

                        double xF, yF;
                        (*itF)->getPositionAtTime(true, time,  ViewIdx(0), &pF.x, &pF.y);
                        pF.z = 1.;

                        // where the shape is drawn, with the perspective divides (#1943); a point without an image is
                        // not drawn
                        if ( !Transform::mapPoint(transform, &p) || !Transform::mapPoint(transform, &pF) ) {
                            if ( itF != featherPts.end() ) {
                                ++itF;
                            }
                            if ( nextF != featherPts.end() ) {
                                ++nextF;
                            }
                            if ( prevF != featherPts.end() ) {
                                ++prevF;
                            }
                            continue;
                        }

                        x = p.x;
                        y = p.y;
                        xF = pF.x;
                        yF = pF.y;

                        ///draw the feather point only if it is distinct from the associated point
                        bool drawFeather = featherVisible;
                        if (featherVisible) {
                            drawFeather = !(*it2)->equalsAtTime(true, time, ViewIdx(0), **itF);
                        }


                        ///if the control point is the only control point being dragged, color it to identify it to the user
                        bool colorChanged = false;
                        SelectedCPs::const_iterator firstSelectedCP = _imp->ui->selectedCps.begin();
                        if ( ( firstSelectedCP != _imp->ui->selectedCps.end() ) &&
                             ( ( firstSelectedCP->first == *it2) || ( firstSelectedCP->second == *it2) ) &&
                             ( _imp->ui->selectedCps.size() == 1) &&
                             ( ( _imp->ui->state == eEventStateDraggingSelectedControlPoints) || ( _imp->ui->state == eEventStateDraggingControlPoint) ) ) {
                            glColor3f(0., 1., 1.);
                            colorChanged = true;
                        }

                        glEnable(GL_POINT_SMOOTH);
                        glPointSize(cpWidth * screenPixelRatio);
                        // code below draws GL_POINTS
                        for (SelectedCPs::const_iterator cpIt = _imp->ui->selectedCps.begin();
                             cpIt != _imp->ui->selectedCps.end();
                             ++cpIt) {
                            ///if the control point is selected, draw its tangent handles
                            if (cpIt->first == *it2) {
                                _imp->ui->drawSelectedCp(time, cpIt->first, x, y, transform);
                                if (drawFeather) {
                                    _imp->ui->drawSelectedCp(time, cpIt->second, xF, yF, transform);
                                }
                                glColor3f(0.2, 1., 0.);
                                colorChanged = true;
                                break;
                            } else if (cpIt->second == *it2) {
                                _imp->ui->drawSelectedCp(time, cpIt->second, x, y, transform);
                                if (drawFeather) {
                                    _imp->ui->drawSelectedCp(time, cpIt->first, xF, yF, transform);
                                }
                                glColor3f(0.2, 1., 0.);
                                colorChanged = true;
                                break;
                            }
                        } // for(cpIt)

                        glBegin(GL_POINTS);
                        glVertex2f(x,y);
                        glEnd();

                        if (colorChanged) {
                            glColor3d(0.85, 0.67, 0.);
                        }

                        if ( (firstSelectedCP->first == *itF)
                             && ( _imp->ui->selectedCps.size() == 1) &&
                             ( ( _imp->ui->state == eEventStateDraggingSelectedControlPoints) || ( _imp->ui->state == eEventStateDraggingControlPoint) )
                             && !colorChanged ) {
                            glColor3f(0.2, 1., 0.);
                            colorChanged = true;
                        }


                        double distFeatherX = 20. * pixelScale.first;
                        bool isHovered = false;
                        if (_imp->ui->featherBarBeingHovered.first) {
                            assert(_imp->ui->featherBarBeingHovered.second);
                            if ( _imp->ui->featherBarBeingHovered.first->isFeatherPoint() ) {
                                isHovered = _imp->ui->featherBarBeingHovered.first == *itF;
                            } else if ( _imp->ui->featherBarBeingHovered.second->isFeatherPoint() ) {
                                isHovered = _imp->ui->featherBarBeingHovered.second == *itF;
                            }
                        }

                        if (drawFeather) {
                            glEnable(GL_POINT_SMOOTH);
                            glPointSize(cpWidth * screenPixelRatio);
                            glBegin(GL_POINTS);
                            glVertex2f(xF, yF);
                            glEnd();


                            if ( ( (_imp->ui->state == eEventStateDraggingFeatherBar) &&
                                   ( ( *itF == _imp->ui->featherBarBeingDragged.first) || ( *itF == _imp->ui->featherBarBeingDragged.second) ) ) ||
                                 isHovered ) {
                                glColor3f(0.2, 1., 0.);
                                colorChanged = true;
                            } else {
                                glColor4dv(curveColor);
                            }

                            ///draw a link between the feather point and the control point.
                            ///Also extend that link of 20 pixels beyond the feather point: the bar, where
                            ///isNearbyFeatherBar() finds it (a shape of one point has none).
                            Point controlPoint;
                            controlPoint.x = x;
                            controlPoint.y = y;
                            Point barEnd;
                            barEnd.x = xF;
                            barEnd.y = yF;
                            if (cps.size() > 1) {
                                Bezier::expandToFeatherDistance(true, controlPoint, &barEnd, distFeatherX, time, clockWise, transform, prevF, itF, nextF);
                            }

                            glLineWidth(1.5 * screenPixelRatio);
                            glBegin(GL_LINE_STRIP);
                            glVertex2f(x, y);
                            glVertex2f(xF, yF);
                            glVertex2f(barEnd.x, barEnd.y);
                            glEnd();

                            glColor3d(0.85, 0.67, 0.);
                        } else if (featherVisible) {
                            ///if the feather point is identical to the control point
                            ///draw a small hint line that the user can drag to move the feather point
                            if ( !isBezier->isOpenBezier() && ( (_imp->ui->selectedTool == eRotoToolSelectAll) || (_imp->ui->selectedTool == eRotoToolSelectFeatherPoints) ) ) {
                                int cpCount = (*it2)->getBezier()->getControlPointsCount();
                                if (cpCount > 1) {
                                    Point controlPoint;
                                    controlPoint.x = x;
                                    controlPoint.y = y;
                                    Point featherPoint;
                                    featherPoint.x = xF;
                                    featherPoint.y = yF;


                                    Bezier::expandToFeatherDistance(true, controlPoint, &featherPoint, distFeatherX, time, clockWise, transform, prevF, itF, nextF);

                                    if ( ( (_imp->ui->state == eEventStateDraggingFeatherBar) &&
                                           ( ( *itF == _imp->ui->featherBarBeingDragged.first) ||
                                             ( *itF == _imp->ui->featherBarBeingDragged.second) ) ) || isHovered ) {
                                        glColor3f(0.2, 1., 0.);
                                        colorChanged = true;
                                    } else {
                                        glColor4dv(curveColor);
                                    }

                                    glLineWidth(1.5 * screenPixelRatio);
                                    glBegin(GL_LINES);
                                    glVertex2f(x, y);
                                    glVertex2f(featherPoint.x, featherPoint.y);
                                    glEnd();

                                    glColor3d(0.85, 0.67, 0.);
                                }
                            }
                        } // isFeatherVisible()


                        if (colorChanged) {
                            glColor3d(0.85, 0.67, 0.);
                        }

                        // increment for next iteration
                        if ( itF != featherPts.end() ) {
                            ++itF;
                        }
                        if ( nextF != featherPts.end() ) {
                            ++nextF;
                        }
                        if ( prevF != featherPts.end() ) {
                            ++prevF;
                        }
                    } // for(it2)
                } // if ( ( selected != _imp->ui->selectedBeziers.end() ) && !locked ) {
            } // if (isBezier)
            glCheckError();
        } // for (std::list<RotoDrawableItemPtr>::const_iterator it = drawables.begin(); it != drawables.end(); ++it) {

        if ( _imp->isPaintByDefault &&
             ( ( _imp->ui->selectedRole == eRotoRoleMergeBrush) ||
               ( _imp->ui->selectedRole == eRotoRolePaintBrush) ||
               ( _imp->ui->selectedRole == eRotoRoleEffectBrush) ||
               ( _imp->ui->selectedRole == eRotoRoleCloneBrush) ) &&
             ( _imp->ui->selectedTool != eRotoToolOpenBezier) ) {
            Point cursorPos;
            getCurrentViewportForOverlays()->getCursorPosition(cursorPos.x, cursorPos.y);
            RectD viewportRect = getCurrentViewportForOverlays()->getViewportRect();

            if ( viewportRect.contains(cursorPos.x, cursorPos.y) ) {
                //Draw a circle  around the cursor
                double brushSize = _imp->ui->sizeSpinbox.lock()->getValue();
                GLdouble projection[16];
                glGetDoublev( GL_PROJECTION_MATRIX, projection);
                Point shadow; // how much to translate GL_PROJECTION to get exactly one pixel on screen
                shadow.x = 2. / (projection[0] * viewportSize.first);
                shadow.y = 2. / (projection[5] * viewportSize.second);

                double halfBrush = brushSize / 2.;
                QPointF ellipsePos;
                if ( (_imp->ui->state == eEventStateDraggingBrushSize) || (_imp->ui->state == eEventStateDraggingBrushOpacity) ) {
                    ellipsePos = _imp->ui->mouseCenterOnSizeChange;
                } else {
                    ellipsePos = _imp->ui->lastMousePos;
                }
                double opacity = _imp->ui->opacitySpinbox.lock()->getValue();

                for (int l = 0; l < 2; ++l) {
                    glMatrixMode(GL_PROJECTION);
                    int direction = (l == 0) ? 1 : -1;
                    // translate (1,-1) pixels
                    glTranslated(direction * shadow.x, -direction * shadow.y, 0);
                    glMatrixMode(GL_MODELVIEW);
                    _imp->ui->drawEllipse(ellipsePos.x(), ellipsePos.y(), halfBrush, halfBrush, l, 1.f, 1.f, 1.f, opacity);

                    glColor3f(.5f * l * opacity, .5f * l * opacity, .5f * l * opacity);


                    if ( ( (_imp->ui->selectedTool == eRotoToolClone) || (_imp->ui->selectedTool == eRotoToolReveal) ) &&
                         ( ( _imp->ui->cloneOffset.first != 0) || ( _imp->ui->cloneOffset.second != 0) ) ) {
                        glLineWidth(1.5 * screenPixelRatio);
                        glBegin(GL_LINES);

                        if (_imp->ui->state == eEventStateDraggingCloneOffset) {
                            //draw a line between the center of the 2 ellipses
                            glVertex2d( ellipsePos.x(), ellipsePos.y() );
                            glVertex2d(ellipsePos.x() + _imp->ui->cloneOffset.first, ellipsePos.y() + _imp->ui->cloneOffset.second);
                        }
                        //draw a cross in the center of the source ellipse
                        glVertex2d(ellipsePos.x() + _imp->ui->cloneOffset.first, ellipsePos.y()  + _imp->ui->cloneOffset.second - halfBrush);
                        glVertex2d(ellipsePos.x() + _imp->ui->cloneOffset.first, ellipsePos.y() +  _imp->ui->cloneOffset.second + halfBrush);
                        glVertex2d(ellipsePos.x() + _imp->ui->cloneOffset.first - halfBrush, ellipsePos.y()  + _imp->ui->cloneOffset.second);
                        glVertex2d(ellipsePos.x() + _imp->ui->cloneOffset.first + halfBrush, ellipsePos.y()  + _imp->ui->cloneOffset.second);
                        glEnd();


                        //draw the source ellipse
                        _imp->ui->drawEllipse(ellipsePos.x() + _imp->ui->cloneOffset.first, ellipsePos.y() + _imp->ui->cloneOffset.second, halfBrush, halfBrush, l, 1.f, 1.f, 1.f, opacity / 2.);
                    }
                }
            }
        }
    } // GLProtectAttrib a(GL_HINT_BIT | GL_ENABLE_BIT | GL_LINE_BIT | GL_COLOR_BUFFER_BIT | GL_POINT_BIT | GL_CURRENT_BIT);

    if (_imp->ui->showCpsBbox) {
        _imp->ui->drawSelectedCpsBBOX();
    }
    glCheckError();
} // drawOverlay

void
RotoPaint::onInteractViewportSelectionCleared(KeyboardModifiers /*modifiers*/)
{
    if (!_imp->ui->isStickySelectionEnabled()  && !_imp->ui->shiftDown) {
        _imp->ui->clearSelection();
    }

    if ( (_imp->ui->selectedTool == eRotoToolDrawBezier) || (_imp->ui->selectedTool == eRotoToolOpenBezier) ) {
        if ( ( (_imp->ui->selectedTool == eRotoToolDrawBezier) || (_imp->ui->selectedTool == eRotoToolOpenBezier) ) && _imp->ui->builtBezier && !_imp->ui->builtBezier->isCurveFinished() ) {
            pushUndoCommand( new OpenCloseUndoCommand(_imp->ui, _imp->ui->builtBezier) );

            _imp->ui->builtBezier.reset();
            _imp->ui->selectedCps.clear();
            _imp->ui->setCurrentTool( _imp->ui->selectAllAction.lock() );
            _imp->ui->getContext()->evaluateChange();
        }
    }
}

void
RotoPaint::onInteractViewportSelectionUpdated(const RectD& rectangle,
                                              bool onRelease,
                                              KeyboardModifiers /*modifiers*/)
{
    if ( !onRelease || !getNode()->isSettingsPanelVisible() ) {
        return;
    }

    bool stickySel = _imp->ui->isStickySelectionEnabled();
    if (!stickySel && !_imp->ui->shiftDown) {
        _imp->ui->clearCPSSelection();
        _imp->ui->selectedItems.clear();
    }

    int selectionMode = -1;
    if (_imp->ui->selectedTool == eRotoToolSelectAll) {
        selectionMode = 0;
    } else if (_imp->ui->selectedTool == eRotoToolSelectPoints) {
        selectionMode = 1;
    } else if ( (_imp->ui->selectedTool == eRotoToolSelectFeatherPoints) || (_imp->ui->selectedTool == eRotoToolSelectCurves) ) {
        selectionMode = 2;
    }


    bool featherVisible = _imp->ui->isFeatherVisible();
    RotoContextPtr ctx = getNode()->getRotoContext();
    assert(ctx);
    std::list<RotoDrawableItemPtr> curves = ctx->getCurvesByRenderOrder();
    for (std::list<RotoDrawableItemPtr>::const_iterator it = curves.begin(); it != curves.end(); ++it) {
        BezierPtr isBezier = std::dynamic_pointer_cast<Bezier>(*it);
        if ( (*it)->isLockedRecursive() ) {
            continue;
        }

        if (isBezier) {
            SelectedCPs points  = isBezier->controlPointsWithinRect(rectangle.x1, rectangle.x2, rectangle.y1, rectangle.y2, 0, selectionMode);
            if (_imp->ui->selectedTool != eRotoToolSelectCurves) {
                for (SelectedCPs::iterator ptIt = points.begin(); ptIt != points.end(); ++ptIt) {
                    if ( !featherVisible && ptIt->first->isFeatherPoint() ) {
                        continue;
                    }
                    SelectedCPs::iterator foundCP = std::find(_imp->ui->selectedCps.begin(), _imp->ui->selectedCps.end(), *ptIt);
                    if ( foundCP == _imp->ui->selectedCps.end() ) {
                        if (!_imp->ui->shiftDown || !_imp->ui->ctrlDown) {
                            _imp->ui->selectedCps.push_back(*ptIt);
                        }
                    } else {
                        if (_imp->ui->shiftDown && _imp->ui->ctrlDown) {
                            _imp->ui->selectedCps.erase(foundCP);
                        }
                    }
                }
            }
            if ( !points.empty() ) {
                _imp->ui->selectedItems.push_back(isBezier);
            }
        }
    }

    if ( !_imp->ui->selectedItems.empty() ) {
        ctx->select(_imp->ui->selectedItems, RotoItem::eSelectionReasonOverlayInteract);
    } else if (!stickySel && !_imp->ui->shiftDown) {
        ctx->clearSelection(RotoItem::eSelectionReasonOverlayInteract);
    }

    _imp->ui->computeSelectedCpsBBOX();
} // RotoPaint::onInteractViewportSelectionUpdated

bool
RotoPaint::onOverlayPenDoubleClicked(double /*time*/,
                                     const RenderScale & /*renderScale*/,
                                     ViewIdx /*view*/,
                                     const QPointF & /*viewportPos*/,
                                     const QPointF & pos)
{
    bool didSomething = false;
    std::pair<double, double> pixelScale;

    getCurrentViewportForOverlays()->getPixelScale(pixelScale.first, pixelScale.second);

    if (_imp->ui->selectedTool == eRotoToolSelectAll) {
        double bezierSelectionTolerance = kBezierSelectionTolerance * pixelScale.first;
        double nearbyBezierT;
        int nearbyBezierCPIndex;
        bool isFeather;
        BezierPtr nearbyBezier =
            getNode()->getRotoContext()->isNearbyBezier(pos.x(), pos.y(), bezierSelectionTolerance, &nearbyBezierCPIndex, &nearbyBezierT, &isFeather);

        if (nearbyBezier) {
            ///If the bezier is already selected and we re-click on it, change the transform mode
            _imp->ui->handleBezierSelection(nearbyBezier);
            _imp->ui->clearCPSSelection();
            const std::list<BezierCPPtr> & cps = nearbyBezier->getControlPoints();
            const std::list<BezierCPPtr> & fps = nearbyBezier->getFeatherPoints();
            assert( cps.size() == fps.size() );
            std::list<BezierCPPtr>::const_iterator itCp = cps.begin();
            std::list<BezierCPPtr>::const_iterator itFp = fps.begin();
            for (; itCp != cps.end(); ++itCp, ++itFp) {
                _imp->ui->selectedCps.push_back( std::make_pair(*itCp, *itFp) );
            }
            if (_imp->ui->selectedCps.size() > 1) {
                _imp->ui->computeSelectedCpsBBOX();
            }
            didSomething = true;
        }
    }

    return didSomething;
} // onOverlayPenDoubleClicked

// Whether state drags a corner handle of the box of the selected points
static bool
isBBoxCornerState(EventStateEnum state)
{
    switch (state) {
    case eEventStateDraggingBBoxTopLeft:
    case eEventStateDraggingBBoxTopRight:
    case eEventStateDraggingBBoxBtmLeft:
    case eEventStateDraggingBBoxBtmRight:
        return true;
    default:
        return false;
    }
}

bool
RotoPaint::onOverlayPenDown(double time,
                            const RenderScale & /*renderScale*/,
                            ViewIdx /*view*/,
                            const QPointF & /*viewportPos*/,
                            const QPointF & pos,
                            double pressure,
                            double timestamp,
                            PenType pen,
                            KeyboardModifiers /*modifiers*/)
{
    // a new drag: its undo commands don't merge with those of the previous one
    ++_imp->ui->dragCount;
    // the hit tests of the event read the box of the selected points: it is computed once
    SelectedCpsBBoxScope bboxScope(*_imp->ui);
    NodePtr node = getNode();

    std::pair<double, double> pixelScale;
    getCurrentViewportForOverlays()->getPixelScale(pixelScale.first, pixelScale.second);

    bool didSomething = false;
    double tangentSelectionTol = kTangentHandleSelectionTolerance * pixelScale.first;
    double cpSelectionTolerance = kControlPointSelectionTolerance * pixelScale.first;

    _imp->ui->lastTabletDownTriggeredEraser = false;
    if ( _imp->isPaintByDefault && ( (pen == ePenTypeEraser) || (pen == ePenTypePen) || (pen == ePenTypeCursor) ) ) {
        if ( (pen == ePenTypeEraser) && (_imp->ui->selectedTool != eRotoToolEraserBrush) ) {
            _imp->ui->setCurrentTool( _imp->ui->eraserAction.lock() );
            _imp->ui->lastTabletDownTriggeredEraser = true;
        }
    }

    RotoContextPtr context = node->getRotoContext();
    assert(context);

    const bool featherVisible = _imp->ui->isFeatherVisible();

    //////////////////BEZIER SELECTION
    /////Check if the point is nearby a bezier
    ///tolerance for bezier selection
    double bezierSelectionTolerance = kBezierSelectionTolerance * pixelScale.first;
    double nearbyBezierT;
    int nearbyBezierCPIndex;
    bool isFeather;
    BezierPtr nearbyBezier =
        context->isNearbyBezier(pos.x(), pos.y(), bezierSelectionTolerance, &nearbyBezierCPIndex, &nearbyBezierT, &isFeather);
    std::pair<BezierCPPtr, BezierCPPtr> nearbyCP;
    int nearbyCpIndex = -1;
    if (nearbyBezier) {
        /////////////////CONTROL POINT SELECTION
        //////Check if the point is nearby a control point of a selected bezier
        ///Find out if the user selected a control point

        Bezier::ControlPointSelectionPrefEnum pref = Bezier::eControlPointSelectionPrefWhateverFirst;
        if ( (_imp->ui->selectedTool == eRotoToolSelectFeatherPoints) && featherVisible ) {
            pref = Bezier::eControlPointSelectionPrefFeatherFirst;
        }

        nearbyCP = nearbyBezier->isNearbyControlPoint(pos.x(), pos.y(), cpSelectionTolerance, pref, &nearbyCpIndex);
    }

    ////////////////// TANGENT SELECTION
    ///in all cases except cusp/smooth if a control point is selected, check if the user clicked on a tangent handle
    ///in which case we go into eEventStateDraggingTangent mode
    if ( !nearbyCP.first &&
         ( _imp->ui->selectedTool != eRotoToolCuspPoints) &&
         ( _imp->ui->selectedTool != eRotoToolSmoothPoints) &&
         ( _imp->ui->selectedTool != eRotoToolSelectCurves) ) {
        for (SelectedCPs::iterator it = _imp->ui->selectedCps.begin(); it != _imp->ui->selectedCps.end(); ++it) {
            if ( (_imp->ui->selectedTool == eRotoToolSelectAll) ||
                 ( _imp->ui->selectedTool == eRotoToolDrawBezier) ) {
                int ret = it->first->isNearbyTangent(true, time, ViewIdx(0), pos.x(), pos.y(), tangentSelectionTol);
                if (ret >= 0) {
                    _imp->ui->tangentBeingDragged = it->first;
                    _imp->ui->state = ret == 0 ? eEventStateDraggingLeftTangent : eEventStateDraggingRightTangent;
                    didSomething = true;
                } else {
                    ///try with the counter part point
                    if (it->second) {
                        ret = it->second->isNearbyTangent(true, time, ViewIdx(0), pos.x(), pos.y(), tangentSelectionTol);
                    }
                    if (ret >= 0) {
                        _imp->ui->tangentBeingDragged = it->second;
                        _imp->ui->state = ret == 0 ? eEventStateDraggingLeftTangent : eEventStateDraggingRightTangent;
                        didSomething = true;
                    }
                }
            } else if (_imp->ui->selectedTool == eRotoToolSelectFeatherPoints) {
                const BezierCPPtr & fp = it->first->isFeatherPoint() ? it->first : it->second;
                int ret = fp->isNearbyTangent(true, time, ViewIdx(0), pos.x(), pos.y(), tangentSelectionTol);
                if (ret >= 0) {
                    _imp->ui->tangentBeingDragged = fp;
                    _imp->ui->state = ret == 0 ? eEventStateDraggingLeftTangent : eEventStateDraggingRightTangent;
                    didSomething = true;
                }
            } else if (_imp->ui->selectedTool == eRotoToolSelectPoints) {
                const BezierCPPtr & cp = it->first->isFeatherPoint() ? it->second : it->first;
                int ret = cp->isNearbyTangent(true, time,  ViewIdx(0), pos.x(), pos.y(), tangentSelectionTol);
                if (ret >= 0) {
                    _imp->ui->tangentBeingDragged = cp;
                    _imp->ui->state = ret == 0 ? eEventStateDraggingLeftTangent : eEventStateDraggingRightTangent;
                    didSomething = true;
                }
            }

            ///check in case this is a feather tangent
            if (_imp->ui->tangentBeingDragged && _imp->ui->tangentBeingDragged->isFeatherPoint() && !featherVisible) {
                _imp->ui->tangentBeingDragged.reset();
                _imp->ui->state = eEventStateNone;
                didSomething = false;
            }

            if (didSomething) {
                return didSomething;
            }
        }
    }


    switch (_imp->ui->selectedTool) {
    case eRotoToolSelectAll:
    case eRotoToolSelectPoints:
    case eRotoToolSelectFeatherPoints: {
        if ( ( _imp->ui->selectedTool == eRotoToolSelectFeatherPoints) && !featherVisible ) {
            ///nothing to do
            break;
        }
        std::pair<BezierCPPtr, BezierCPPtr> featherBarSel;
        if ( ( ( _imp->ui->selectedTool == eRotoToolSelectAll) || ( _imp->ui->selectedTool == eRotoToolSelectFeatherPoints) ) ) {
            featherBarSel = _imp->ui->isNearbyFeatherBar(time, pixelScale, pos);
            if (featherBarSel.first && !featherVisible) {
                featherBarSel.first.reset();
                featherBarSel.second.reset();
            }
        }


        if (nearbyBezier) {
            // The handles and the crosshair of the selected points' box are drawn over the curve of their shape: they
            // come before it, else the selected points cannot be moved together when the crosshair is on that curve
            // (#833). The curves of the other shapes, a click that adds a point (Ctrl+Alt) and the menu still go to
            // the curve.
            const EventStateEnum bboxState = _imp->ui->boxComesBeforeCurve(nearbyBezier, pen) ?
                                             _imp->ui->isMouseInteractingWithCPSBbox(pos, cpSelectionTolerance, pixelScale) :
                                             eEventStateNone;
            if ( !nearbyCP.first && isBBoxCornerState(bboxState) ) {
                // a corner handle of the box comes before the feather bars (see below)
                _imp->ui->state = bboxState;
                didSomething = true;
            } else if (nearbyCP.first) {
                _imp->ui->handleControlPointSelection(nearbyCP);
                _imp->ui->handleBezierSelection(nearbyBezier);
                if (pen == ePenTypeRMB) {
                    _imp->ui->state = eEventStateNone;
                    _imp->ui->showMenuForControlPoint(nearbyCP.first);
                }
                didSomething = true;
            } else if (featherBarSel.first) {
                _imp->ui->clearCPSSelection();
                _imp->ui->featherBarBeingDragged = featherBarSel;

                ///Also select the point only if the curve is the same!
                if (featherBarSel.first->getBezier() == nearbyBezier) {
                    _imp->ui->handleControlPointSelection(_imp->ui->featherBarBeingDragged);
                    _imp->ui->handleBezierSelection(nearbyBezier);
                }
                _imp->ui->state = eEventStateDraggingFeatherBar;
                _imp->ui->featherBarDragAllPoints = _imp->ui->shiftDown > 0;
                didSomething = true;
            } else if (bboxState != eEventStateNone) {
                _imp->ui->state = bboxState;
                didSomething = true;
            } else {
                bool found = false;
                for (SelectedItems::iterator it = _imp->ui->selectedItems.begin(); it != _imp->ui->selectedItems.end(); ++it) {
                    if ( it->get() == nearbyBezier.get() ) {
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    _imp->ui->handleBezierSelection(nearbyBezier);
                }
                if (pen == ePenTypeLMB || pen == ePenTypeMMB) {
                    if (_imp->ui->ctrlDown && _imp->ui->altDown && !_imp->ui->shiftDown) {
                        pushUndoCommand( new AddPointUndoCommand(_imp->ui, nearbyBezier, nearbyBezierCPIndex, nearbyBezierT) );
                        _imp->ui->evaluateOnPenUp = true;
                    } else {
                        _imp->ui->state = eEventStateDraggingSelectedControlPoints;
                        _imp->ui->bezierBeingDragged = nearbyBezier;
                    }
                } else if (pen == ePenTypeRMB) {
                    _imp->ui->showMenuForCurve(nearbyBezier);
                }
                didSomething = true;
            }
        } else {
            // A corner handle of the selected points' box comes before the feather bars: next to a selected corner
            // point, a corner of the box lies under the point's feather bar (#2278). A feather bar comes before the
            // middle handles: on a shape whose points are all selected, the extreme points (those of an ellipse) are
            // in the middle of the box's edges, and their feather bars lie under the middle handles. The crosshair
            // and a click anywhere in the box come last. The hover shows the same.
            const EventStateEnum bboxState = _imp->ui->isMouseInteractingWithCPSBbox(pos, cpSelectionTolerance, pixelScale);
            if ( isBBoxCornerState(bboxState) ) {
                _imp->ui->state = bboxState;
                didSomething = true;
            } else if (featherBarSel.first) {
                _imp->ui->clearCPSSelection();
                _imp->ui->featherBarBeingDragged = featherBarSel;
                _imp->ui->handleControlPointSelection(_imp->ui->featherBarBeingDragged);
                _imp->ui->state = eEventStateDraggingFeatherBar;
                _imp->ui->featherBarDragAllPoints = _imp->ui->shiftDown > 0;
                didSomething = true;
            }
            if (_imp->ui->state == eEventStateNone) {
                _imp->ui->state = bboxState;
                if (_imp->ui->state != eEventStateNone) {
                    didSomething = true;
                }
            }
        }
        break;
    }
    case eRotoToolSelectCurves:

        if (nearbyBezier) {
            ///If the bezier is already selected and we re-click on it, change the transform mode
            bool found = false;
            for (SelectedItems::iterator it = _imp->ui->selectedItems.begin(); it != _imp->ui->selectedItems.end(); ++it) {
                if ( it->get() == nearbyBezier.get() ) {
                    found = true;
                    break;
                }
            }
            if (!found) {
                _imp->ui->handleBezierSelection(nearbyBezier);
            }
            if (pen == ePenTypeRMB) {
                _imp->ui->showMenuForCurve(nearbyBezier);
            } else {
                if (_imp->ui->ctrlDown && _imp->ui->altDown && !_imp->ui->shiftDown) {
                    pushUndoCommand( new AddPointUndoCommand(_imp->ui, nearbyBezier, nearbyBezierCPIndex, nearbyBezierT) );
                    _imp->ui->evaluateOnPenUp = true;
                }
            }
            didSomething = true;
        } else {
            if (_imp->ui->state == eEventStateNone) {
                _imp->ui->state = _imp->ui->isMouseInteractingWithCPSBbox(pos, cpSelectionTolerance, pixelScale);
                if (_imp->ui->state != eEventStateNone) {
                    didSomething = true;
                }
            }
        }
        break;
    case eRotoToolAddPoints:
        ///If the user clicked on a bezier and this bezier is selected add a control point by
        ///splitting up the targeted segment
        if (nearbyBezier) {
            bool found = false;
            for (SelectedItems::iterator it = _imp->ui->selectedItems.begin(); it != _imp->ui->selectedItems.end(); ++it) {
                if ( it->get() == nearbyBezier.get() ) {
                    found = true;
                    break;
                }
            }
            if (found) {
                ///check that the point is not too close to an existing point
                if (nearbyCP.first) {
                    _imp->ui->handleControlPointSelection(nearbyCP);
                } else {
                    pushUndoCommand( new AddPointUndoCommand(_imp->ui, nearbyBezier, nearbyBezierCPIndex, nearbyBezierT) );
                    _imp->ui->evaluateOnPenUp = true;
                }
                didSomething = true;
            }
        }
        break;
    case eRotoToolRemovePoints:
        if (nearbyCP.first) {
            assert( nearbyBezier && nearbyBezier == nearbyCP.first->getBezier() );
            if ( nearbyCP.first->isFeatherPoint() ) {
                pushUndoCommand( new RemovePointUndoCommand(_imp->ui, nearbyBezier, nearbyCP.second) );
            } else {
                pushUndoCommand( new RemovePointUndoCommand(_imp->ui, nearbyBezier, nearbyCP.first) );
            }
            didSomething = true;
        }
        break;
    case eRotoToolRemoveFeatherPoints:
        if (nearbyCP.first) {
            assert(nearbyBezier);
            std::list<RemoveFeatherUndoCommand::RemoveFeatherData> datas;
            RemoveFeatherUndoCommand::RemoveFeatherData data;
            data.curve = nearbyBezier;
            data.points.push_back(nearbyCP.first->isFeatherPoint() ? nearbyCP.first : nearbyCP.second);
            datas.push_back(data);
            pushUndoCommand( new RemoveFeatherUndoCommand(_imp->ui, datas) );
            didSomething = true;
        }
        break;
    case eRotoToolOpenCloseCurve:
        if (nearbyBezier) {
            pushUndoCommand( new OpenCloseUndoCommand(_imp->ui, nearbyBezier) );
            didSomething = true;
        }
        break;
    case eRotoToolSmoothPoints:

        if (nearbyCP.first) {
            std::list<SmoothCuspUndoCommand::SmoothCuspCurveData> datas;
            SmoothCuspUndoCommand::SmoothCuspCurveData data;
            data.curve = nearbyBezier;
            data.newPoints.push_back(nearbyCP);
            datas.push_back(data);
            pushUndoCommand( new SmoothCuspUndoCommand(_imp->ui, datas, time, false, pixelScale) );
            didSomething = true;
        }
        break;
    case eRotoToolCuspPoints:
        // as Smooth Points: with auto-keying off, the point is changed without a keyframe
        if (nearbyCP.first) {
            std::list<SmoothCuspUndoCommand::SmoothCuspCurveData> datas;
            SmoothCuspUndoCommand::SmoothCuspCurveData data;
            data.curve = nearbyBezier;
            data.newPoints.push_back(nearbyCP);
            datas.push_back(data);
            pushUndoCommand( new SmoothCuspUndoCommand(_imp->ui, datas, time, true, pixelScale) );
            didSomething = true;
        }
        break;
    case eRotoToolDrawBezier:
    case eRotoToolOpenBezier: {
        if ( _imp->ui->builtBezier && _imp->ui->builtBezier->isCurveFinished() ) {
            _imp->ui->builtBezier.reset();
            _imp->ui->clearSelection();
            _imp->ui->setCurrentTool( _imp->ui->selectAllAction.lock() );

            return true;
        }
        if (_imp->ui->builtBezier) {
            ///if the user clicked on a control point of the bezier, select the point instead.
            ///if that point is the starting point of the curve, close the curve
            const std::list<BezierCPPtr> & cps = _imp->ui->builtBezier->getControlPoints();
            int i = 0;
            for (std::list<BezierCPPtr>::const_iterator it = cps.begin(); it != cps.end(); ++it, ++i) {
                double x, y;
                (*it)->getPositionAtTime(true, time, ViewIdx(0), &x, &y);
                if ( ( x >= (pos.x() - cpSelectionTolerance) ) && ( x <= (pos.x() + cpSelectionTolerance) ) &&
                     ( y >= (pos.y() - cpSelectionTolerance) ) && ( y <= (pos.y() + cpSelectionTolerance) ) ) {
                    if ( it == cps.begin() ) {
                        // Close the shape, and let a drag set the tangents of its first point, as for the other
                        // points: the shape is finished, and the selection tool selected, on pen up (#653)
                        pushUndoCommand( new OpenCloseUndoCommand(_imp->ui, _imp->ui->builtBezier) );
                        _imp->ui->tangentBeingDragged = *it;
                        _imp->ui->state = eEventStateClosingBezierTangent;
                        // the first point selected, so that the overlay draws the tangents being dragged
                        _imp->ui->setSelection( _imp->ui->builtBezier,
                                                std::make_pair( *it, _imp->ui->builtBezier->getFeatherPointAtIndex(0) ) );
                        _imp->ui->lastMousePos = pos;
                    } else {
                        BezierCPPtr fp = _imp->ui->builtBezier->getFeatherPointAtIndex(i);
                        assert(fp);
                        _imp->ui->handleControlPointSelection( std::make_pair(*it, fp) );
                    }

                    return true;
                }
            }
        }

        bool isOpenBezier = _imp->ui->selectedTool == eRotoToolOpenBezier;
        // Keep a reference to the command until its curve is read: without an undo stack (no node GUI),
        // pushUndoCommand() runs redo() and destroys the command right away.
        std::shared_ptr<MakeBezierUndoCommand> cmd = std::make_shared<MakeBezierUndoCommand>(_imp->ui, _imp->ui->builtBezier, isOpenBezier, true, pos.x(), pos.y(), time);
        pushUndoCommand(cmd);
        _imp->ui->builtBezier = cmd->getCurve();
        assert(_imp->ui->builtBezier);
        // Re-render the node when the pen is released, otherwise the current frame keeps its stale image (issue #510).
        // This also covers the tangent drag that may follow (eEventStateBuildingBezierControlPointTangent).
        // A closed bezier is only rendered once finished, and finishing it evaluates the node.
        if (isOpenBezier) {
            _imp->ui->evaluateOnPenUp = true;
        }
        _imp->ui->state = eEventStateBuildingBezierControlPointTangent;
        didSomething = true;
        break;
    }
    case eRotoToolDrawBSpline:

        break;
    case eRotoToolDrawEllipse: {
        _imp->ui->click = pos;
        pushUndoCommand( new MakeEllipseUndoCommand(_imp->ui, true, false, false, pos.x(), pos.y(), pos.x(), pos.y(), time) );
        _imp->ui->state = eEventStateBuildingEllipse;
        didSomething = true;
        break;
    }
    case eRotoToolDrawRectangle: {
        _imp->ui->click = pos;
        pushUndoCommand( new MakeRectangleUndoCommand(_imp->ui, true, false, false, pos.x(), pos.y(), pos.x(), pos.y(), time) );
        _imp->ui->evaluateOnPenUp = true;
        _imp->ui->state = eEventStateBuildingRectangle;
        didSomething = true;
        break;
    }
    case eRotoToolSolidBrush:
    case eRotoToolEraserBrush:
    case eRotoToolClone:
    case eRotoToolReveal:
    case eRotoToolBlur:
    case eRotoToolSharpen:
    case eRotoToolSmear:
    case eRotoToolDodge:
    case eRotoToolBurn: {
        if ( ( ( _imp->ui->selectedTool == eRotoToolClone) || ( _imp->ui->selectedTool == eRotoToolReveal) ) && _imp->ui->ctrlDown &&
             !_imp->ui->shiftDown && !_imp->ui->altDown ) {
            _imp->ui->state = eEventStateDraggingCloneOffset;
        } else if (_imp->ui->shiftDown && !_imp->ui->ctrlDown && !_imp->ui->altDown) {
            _imp->ui->state = eEventStateDraggingBrushSize;
            _imp->ui->mouseCenterOnSizeChange = pos;
        } else if (_imp->ui->ctrlDown && _imp->ui->shiftDown) {
            _imp->ui->state = eEventStateDraggingBrushOpacity;
            _imp->ui->mouseCenterOnSizeChange = pos;
        } else {
            /*
               Check that all viewers downstream are connected directly to the RotoPaint to avoid glitches and bugs
             */
            _imp->ui->checkViewersAreDirectlyConnected();
            bool multiStrokeEnabled = _imp->ui->isMultiStrokeEnabled();
            if (_imp->ui->strokeBeingPaint &&
                _imp->ui->strokeBeingPaint->getParentLayer() &&
                multiStrokeEnabled) {
                RotoLayerPtr layer = _imp->ui->strokeBeingPaint->getParentLayer();
                if (!layer) {
                    layer = context->findDeepestSelectedLayer();
                    if (!layer) {
                        layer = context->getOrCreateBaseLayer();
                    }
                    assert(layer);
                    context->addItem(layer, 0, _imp->ui->strokeBeingPaint, RotoItem::eSelectionReasonOther);
                }

                context->getNode()->getApp()->setUserIsPainting(context->getNode(), _imp->ui->strokeBeingPaint, true);

                KnobIntPtr lifeTimeFrameKnob = _imp->ui->strokeBeingPaint->getLifeTimeFrameKnob();
                lifeTimeFrameKnob->setValue( context->getTimelineCurrentTime() );

                _imp->ui->strokeBeingPaint->appendPoint( true, RotoPoint(pos.x(), pos.y(), pressure, timestamp) );
            } else {
                if (_imp->ui->strokeBeingPaint &&
                    !_imp->ui->strokeBeingPaint->getParentLayer() &&
                    multiStrokeEnabled) {
                    _imp->ui->strokeBeingPaint.reset();
                }
                if ( !_imp->ui->makeStroke( false, RotoPoint(pos.x(), pos.y(), pressure, timestamp) ) ) {
                    break; // no stroke: a plug-in is missing (#2457)
                }
            }
            context->evaluateChange();
            _imp->ui->state = eEventStateBuildingStroke;
            setCurrentCursor(eCursorBlank);
        }
        didSomething = true;
        break;
    }
    default:
        assert(false);
        break;
    } // switch

    _imp->ui->lastClickPos = pos;
    _imp->ui->lastMousePos = pos;

    return didSomething;
} // penDown

bool
RotoPaint::onOverlayPenMotion(double time,
                              const RenderScale & /*renderScale*/,
                              ViewIdx /*view*/,
                              const QPointF & /*viewportPos*/,
                              const QPointF & pos,
                              double pressure,
                              double timestamp,
                              KeyboardModifiers /*modifiers*/)
{
    // the hit tests of the event read the box of the selected points: it is computed once
    SelectedCpsBBoxScope bboxScope(*_imp->ui);
    std::pair<double, double> pixelScale;

    getCurrentViewportForOverlays()->getPixelScale(pixelScale.first, pixelScale.second);

    RotoContextPtr context = getNode()->getRotoContext();
    assert(context);
    if (!context) {
        return false;
    }
    bool didSomething = false; // Set if an actual action was performed based on mouse motion.
    bool redraw = false; // Set if we just need a redraw (e.g., hover state changed).
    HoverStateEnum lastHoverState = _imp->ui->hoverState;
    ///Set the cursor to the appropriate case
    bool cursorSet = false;
    double cpTol = kControlPointSelectionTolerance * pixelScale.first;

    if ( context->isRotoPaint() &&
         ( ( _imp->ui->selectedRole == eRotoRoleMergeBrush) ||
           ( _imp->ui->selectedRole == eRotoRoleCloneBrush) ||
           ( _imp->ui->selectedRole == eRotoRolePaintBrush) ||
           ( _imp->ui->selectedRole == eRotoRoleEffectBrush) ) ) {
        if (_imp->ui->state != eEventStateBuildingStroke) {
            setCurrentCursor(eCursorCross);
        } else {
            setCurrentCursor(eCursorBlank);
        }
        cursorSet = true;
    }

    switch (_imp->ui->selectedTool) {
    case eRotoToolSolidBrush:
    case eRotoToolEraserBrush:
    case eRotoToolClone:
    case eRotoToolReveal:
    case eRotoToolBlur:
    case eRotoToolSharpen:
    case eRotoToolSmear:
    case eRotoToolDodge:
    case eRotoToolBurn: {
        redraw = true; // Those tools use the overlay to draw the tool
    }
    default:
        break;
    } // switch

    if ( !cursorSet && _imp->ui->showCpsBbox && (_imp->ui->state != eEventStateDraggingControlPoint) && (_imp->ui->state != eEventStateDraggingSelectedControlPoints)
         && ( _imp->ui->state != eEventStateDraggingLeftTangent) &&
         ( _imp->ui->state != eEventStateDraggingRightTangent) ) {
        double bboxTol = cpTol;
        HoverStateEnum newState = _imp->ui->hoverState;
        // a click there takes the feather bar before a middle handle (onOverlayPenDown(), #2278); computed only when
        // no corner handle is under the pointer
        const auto onFeatherBar = [&]() {
            return _imp->ui->isFeatherVisible() &&
                   ( (_imp->ui->selectedTool == eRotoToolSelectAll) || (_imp->ui->selectedTool == eRotoToolSelectFeatherPoints) ) &&
                   _imp->ui->isNearbyFeatherBar(time, pixelScale, pos).first;
        };
        if ( _imp->ui->isNearbyBBoxBtmLeft(pos, bboxTol, pixelScale) ) {
            newState = eHoverStateBboxBtmLeft;
        } else if ( _imp->ui->isNearbyBBoxBtmRight(pos, bboxTol, pixelScale) ) {
            newState = eHoverStateBboxBtmRight;
        } else if ( _imp->ui->isNearbyBBoxTopRight(pos, bboxTol, pixelScale) ) {
            newState = eHoverStateBboxTopRight;
        } else if ( _imp->ui->isNearbyBBoxTopLeft(pos, bboxTol, pixelScale) ) {
            newState = eHoverStateBboxTopLeft;
        } else if ( _imp->ui->isNearbySelectedCpsCrossHair(pos) || onFeatherBar() ) {
            // a click there drags the crosshair (isMouseInteractingWithCPSBbox()) or the feather bar, not a middle
            // handle
            newState = eHoverStateNothing;
        } else if ( _imp->ui->isNearbyBBoxMidTop(pos, bboxTol, pixelScale) ) {
            newState = eHoverStateBboxMidTop;
        } else if ( _imp->ui->isNearbyBBoxMidRight(pos, bboxTol, pixelScale) ) {
            newState = eHoverStateBboxMidRight;
        } else if ( _imp->ui->isNearbyBBoxMidBtm(pos, bboxTol, pixelScale) ) {
            newState = eHoverStateBboxMidBtm;
        } else if ( _imp->ui->isNearbyBBoxMidLeft(pos, bboxTol, pixelScale) ) {
            newState = eHoverStateBboxMidLeft;
        } else if (lastHoverState != eHoverStateNothing) {
            newState = eHoverStateNothing;
        }
        if (_imp->ui->hoverState != newState) {
            redraw = true;
            _imp->ui->hoverState = newState;
        }
    }
    const bool featherVisible = _imp->ui->isFeatherVisible();

    if ( (_imp->ui->state == eEventStateNone) && (_imp->ui->hoverState == eHoverStateNothing) ) {
        if ( (_imp->ui->state != eEventStateDraggingControlPoint) && (_imp->ui->state != eEventStateDraggingSelectedControlPoints) ) {
            for (SelectedItems::const_iterator it = _imp->ui->selectedItems.begin(); it != _imp->ui->selectedItems.end(); ++it) {
                int index = -1;
                Bezier* isBezier = dynamic_cast<Bezier*>( it->get() );
                if (isBezier) {
                    std::pair<BezierCPPtr, BezierCPPtr> nb =
                        isBezier->isNearbyControlPoint(pos.x(), pos.y(), cpTol, Bezier::eControlPointSelectionPrefWhateverFirst, &index);
                    if ( (index != -1) && ( ( !nb.first->isFeatherPoint() && !featherVisible ) || featherVisible ) ) {
                        setCurrentCursor(eCursorCross);
                        cursorSet = true;
                        break;
                    }
                }
            }
        }
        if ( !cursorSet && (_imp->ui->state != eEventStateDraggingLeftTangent) && (_imp->ui->state != eEventStateDraggingRightTangent) ) {
            ///find a nearby tangent
            for (SelectedCPs::const_iterator it = _imp->ui->selectedCps.begin(); it != _imp->ui->selectedCps.end(); ++it) {
                if (it->first->isNearbyTangent(true, time,  ViewIdx(0), pos.x(), pos.y(), cpTol) != -1) {
                    setCurrentCursor(eCursorCross);
                    cursorSet = true;
                    break;
                }
            }
        }
        // the curve, the feather bar and the box under the pointer, in the order of onOverlayPenDown() (#833)
        BezierPtr nearbyBezier;
        if ( !cursorSet && (_imp->ui->state != eEventStateDraggingControlPoint) && (_imp->ui->state != eEventStateDraggingSelectedControlPoints) && (_imp->ui->state != eEventStateDraggingLeftTangent) &&
             ( _imp->ui->state != eEventStateDraggingRightTangent) ) {
            double bezierSelectionTolerance = kBezierSelectionTolerance * pixelScale.first;
            double nearbyBezierT;
            int nearbyBezierCPIndex;
            bool isFeather;
            nearbyBezier = context->isNearbyBezier(pos.x(), pos.y(), bezierSelectionTolerance, &nearbyBezierCPIndex, &nearbyBezierT, &isFeather);
            if (isFeather && !featherVisible) {
                nearbyBezier.reset();
            }
        }
        // a click takes a feather bar before the box with these tools
        const bool featherBarFirst = featherVisible &&
                                     ( (_imp->ui->selectedTool == eRotoToolSelectAll) || (_imp->ui->selectedTool == eRotoToolSelectFeatherPoints) ) &&
                                     _imp->ui->isNearbyFeatherBar(time, pixelScale, pos).first;
        if ( !cursorSet && (_imp->ui->selectedCps.size() > 1) && !featherBarFirst &&
             ( !nearbyBezier || _imp->ui->boxComesBeforeCurve(nearbyBezier, ePenTypeLMB) ) ) {
            const bool clickAnywhere = _imp->ui->isBboxClickAnywhereEnabled();
            if ( ( clickAnywhere && _imp->ui->isWithinSelectedCpsBBox(pos) ) || _imp->ui->isNearbySelectedCpsCrossHair(pos) ) {
                setCurrentCursor(eCursorSizeAll);
                cursorSet = true;
            }
        }
        if (!cursorSet && nearbyBezier) {
            setCurrentCursor(eCursorPointingHand);
            cursorSet = true;
        }

        SelectedCP nearbyFeatherBar;
        if (!cursorSet && featherVisible) {
            nearbyFeatherBar = _imp->ui->isNearbyFeatherBar(time, pixelScale, pos);
            if (nearbyFeatherBar.first && nearbyFeatherBar.second) {
                _imp->ui->featherBarBeingHovered = nearbyFeatherBar;
                redraw = true;
            }
        }
        if (!nearbyFeatherBar.first || !nearbyFeatherBar.second) {
            if (_imp->ui->featherBarBeingHovered.first || _imp->ui->featherBarBeingHovered.second) {
                _imp->ui->featherBarBeingHovered.first.reset();
                _imp->ui->featherBarBeingHovered.second.reset();
                redraw = true;
            }
        }

        if ( (_imp->ui->state != eEventStateNone) || _imp->ui->featherBarBeingHovered.first || (lastHoverState != _imp->ui->hoverState) ) {
            redraw = true;
        }
        if (!cursorSet) {
            setCurrentCursor(eCursorDefault);
        }
    }

    double dx = pos.x() - _imp->ui->lastMousePos.x();
    double dy = pos.y() - _imp->ui->lastMousePos.y();
    switch (_imp->ui->state) {
    case eEventStateDraggingSelectedControlPoints: {
        if (_imp->ui->bezierBeingDragged) {
            SelectedCPs cps;
            const std::list<BezierCPPtr>& c = _imp->ui->bezierBeingDragged->getControlPoints();
            const std::list<BezierCPPtr>& f = _imp->ui->bezierBeingDragged->getFeatherPoints();
            assert( c.size() == f.size() || !_imp->ui->bezierBeingDragged->useFeatherPoints() );
            bool useFeather = _imp->ui->bezierBeingDragged->useFeatherPoints();
            std::list<BezierCPPtr>::const_iterator itFp = f.begin();
            for (std::list<BezierCPPtr>::const_iterator itCp = c.begin(); itCp != c.end(); ++itCp) {
                if (useFeather) {
                    cps.push_back( std::make_pair(*itCp, *itFp) );
                    ++itFp;
                } else {
                    cps.push_back( std::make_pair( *itCp, BezierCPPtr() ) );
                }
            }
            pushUndoCommand( new MoveControlPointsUndoCommand(_imp->ui, cps, dx, dy, time) );
        } else {
            pushUndoCommand( new MoveControlPointsUndoCommand(_imp->ui, _imp->ui->selectedCps, dx, dy, time) );
        }
        _imp->ui->evaluateOnPenUp = true;
        _imp->ui->computeSelectedCpsBBOX();
        didSomething = true;
        break;
    }
    case eEventStateDraggingControlPoint: {
        assert(_imp->ui->cpBeingDragged.first);
        std::list<SelectedCP> toDrag;
        toDrag.push_back(_imp->ui->cpBeingDragged);
        pushUndoCommand( new MoveControlPointsUndoCommand(_imp->ui, toDrag, dx, dy, time) );
        _imp->ui->evaluateOnPenUp = true;
        _imp->ui->computeSelectedCpsBBOX();
        didSomething = true;
    };  break;
    case eEventStateBuildingBezierControlPointTangent: {
        assert(_imp->ui->builtBezier);
        bool isOpenBezier = _imp->ui->selectedTool == eRotoToolOpenBezier;
        pushUndoCommand( new MakeBezierUndoCommand(_imp->ui, _imp->ui->builtBezier, isOpenBezier, false, dx, dy, time) );
        didSomething = true;
        break;
    }
    case eEventStateClosingBezierTangent: {
        assert(_imp->ui->tangentBeingDragged);
        // both tangents of the first point, by opposite amounts, as eEventStateBuildingBezierControlPointTangent
        pushUndoCommand( new MoveTangentUndoCommand(_imp->ui, dx, dy, time, _imp->ui->tangentBeingDragged,
                                                    /*left=*/ false, /*breakTangents=*/ false, /*symmetric=*/ true) );
        _imp->ui->evaluateOnPenUp = true;
        didSomething = true;
        break;
    }
    case eEventStateBuildingEllipse: {
        bool fromCenter = _imp->ui->ctrlDown > 0;
        bool constrained = _imp->ui->shiftDown > 0;
        pushUndoCommand( new MakeEllipseUndoCommand(_imp->ui, false, fromCenter, constrained, _imp->ui->click.x(), _imp->ui->click.y(), pos.x(), pos.y(), time) );

        didSomething = true;
        _imp->ui->evaluateOnPenUp = true;
        break;
    }
    case eEventStateBuildingRectangle: {
        bool fromCenter = _imp->ui->ctrlDown > 0;
        bool constrained = _imp->ui->shiftDown > 0;
        pushUndoCommand( new MakeRectangleUndoCommand(_imp->ui, false, fromCenter, constrained, _imp->ui->click.x(), _imp->ui->click.y(), pos.x(), pos.y(), time) );
        didSomething = true;
        _imp->ui->evaluateOnPenUp = true;
        break;
    }
    case eEventStateDraggingLeftTangent: {
        assert(_imp->ui->tangentBeingDragged);
        pushUndoCommand( new MoveTangentUndoCommand( _imp->ui, dx, dy, time, _imp->ui->tangentBeingDragged, true,
                                                     _imp->ui->ctrlDown && !_imp->ui->shiftDown && !_imp->ui->altDown ) );
        _imp->ui->evaluateOnPenUp = true;
        didSomething = true;
        break;
    }
    case eEventStateDraggingRightTangent: {
        assert(_imp->ui->tangentBeingDragged);
        pushUndoCommand( new MoveTangentUndoCommand( _imp->ui, dx, dy, time, _imp->ui->tangentBeingDragged, false,
                                                     _imp->ui->ctrlDown && !_imp->ui->shiftDown && !_imp->ui->altDown ) );
        _imp->ui->evaluateOnPenUp = true;
        didSomething = true;
        break;
    }
    case eEventStateDraggingFeatherBar: {
        // with Shift held at the start of the drag, the feather points of the whole shape move as far as the dragged
        // one (#92)
        pushUndoCommand( new MoveFeatherBarUndoCommand(_imp->ui, dx, dy, _imp->ui->featherBarBeingDragged, time,
                                                       _imp->ui->featherBarDragAllPoints) );
        _imp->ui->evaluateOnPenUp = true;
        didSomething = true;
        break;
    }
    case eEventStateDraggingBBoxTopLeft:
    case eEventStateDraggingBBoxTopRight:
    case eEventStateDraggingBBoxBtmRight:
    case eEventStateDraggingBBoxBtmLeft: {
        QPointF center = _imp->ui->getSelectedCpsBBOXCenter();
        double rot = 0;
        double sx = 1., sy = 1.;

        if (_imp->ui->transformMode == eSelectedCpsTransformModeRotateAndSkew) {
            double angle = std::atan2( pos.y() - center.y(), pos.x() - center.x() );
            double prevAngle = std::atan2( _imp->ui->lastMousePos.y() - center.y(), _imp->ui->lastMousePos.x() - center.x() );
            rot = angle - prevAngle;
        } else {
            // the scale ratio is the ratio of distances to the center
            double prevDist = ( _imp->ui->lastMousePos.x() - center.x() ) * ( _imp->ui->lastMousePos.x() - center.x() ) +
                              ( _imp->ui->lastMousePos.y() - center.y() ) * ( _imp->ui->lastMousePos.y() - center.y() );
            if (prevDist != 0) {
                double dist = ( pos.x() - center.x() ) * ( pos.x() - center.x() ) + ( pos.y() - center.y() ) * ( pos.y() - center.y() );
                double ratio = std::sqrt(dist / prevDist);
                sx *= ratio;
                sy *= ratio;
            }
        }

        double tx = 0., ty = 0.;
        double skewX = 0., skewY = 0.;
        pushUndoCommand( new TransformUndoCommand(_imp->ui, center.x(), center.y(), rot, skewX, skewY, tx, ty, sx, sy, time) );
        _imp->ui->evaluateOnPenUp = true;
        didSomething = true;
        break;
    }
    case eEventStateDraggingBBoxMidTop:
    case eEventStateDraggingBBoxMidBtm:
    case eEventStateDraggingBBoxMidLeft:
    case eEventStateDraggingBBoxMidRight: {
        QPointF center = _imp->ui->getSelectedCpsBBOXCenter();
        double rot = 0;
        double sx = 1., sy = 1.;
        double skewX = 0., skewY = 0.;
        double tx = 0., ty = 0.;
        TransformUndoCommand::TransformPointsSelectionEnum type = TransformUndoCommand::eTransformAllPoints;
        if (!_imp->ui->shiftDown) {
            type = TransformUndoCommand::eTransformAllPoints;
        } else {
            if (_imp->ui->state == eEventStateDraggingBBoxMidTop) {
                type = TransformUndoCommand::eTransformMidTop;
            } else if (_imp->ui->state == eEventStateDraggingBBoxMidBtm) {
                type = TransformUndoCommand::eTransformMidBottom;
            } else if (_imp->ui->state == eEventStateDraggingBBoxMidLeft) {
                type = TransformUndoCommand::eTransformMidLeft;
            } else if (_imp->ui->state == eEventStateDraggingBBoxMidRight) {
                type = TransformUndoCommand::eTransformMidRight;
            }
        }

        const QRectF bbox = _imp->ui->getSelectedCpsBBox();

        switch (type) {
        case TransformUndoCommand::eTransformMidBottom:
            center.rx() = bbox.center().x();
            center.ry() = bbox.top();
            break;
        case TransformUndoCommand::eTransformMidTop:
            center.rx() = bbox.center().x();
            center.ry() = bbox.bottom();
            break;
        case TransformUndoCommand::eTransformMidRight:
            center.rx() = bbox.left();
            center.ry() = bbox.center().y();
            break;
        case TransformUndoCommand::eTransformMidLeft:
            center.rx() = bbox.right();
            center.ry() = bbox.center().y();
            break;
        default:
            break;
        }

        bool processX = _imp->ui->state == eEventStateDraggingBBoxMidRight || _imp->ui->state == eEventStateDraggingBBoxMidLeft;

        if (_imp->ui->transformMode == eSelectedCpsTransformModeRotateAndSkew) {
            if (!processX) {
                const double addSkew = ( pos.x() - _imp->ui->lastMousePos.x() ) / ( pos.y() - center.y() );
                skewX += addSkew;
            } else {
                const double addSkew = ( pos.y() - _imp->ui->lastMousePos.y() ) / ( pos.x() - center.x() );
                skewY += addSkew;
            }
        } else {
            // the scale ratio is the ratio of distances to the center
            double prevDist = ( _imp->ui->lastMousePos.x() - center.x() ) * ( _imp->ui->lastMousePos.x() - center.x() ) +
                              ( _imp->ui->lastMousePos.y() - center.y() ) * ( _imp->ui->lastMousePos.y() - center.y() );
            if (prevDist != 0) {
                double dist = ( pos.x() - center.x() ) * ( pos.x() - center.x() ) + ( pos.y() - center.y() ) * ( pos.y() - center.y() );
                double ratio = std::sqrt(dist / prevDist);
                if (processX) {
                    sx *= ratio;
                } else {
                    sy *= ratio;
                }
            }
        }


        pushUndoCommand( new TransformUndoCommand(_imp->ui, center.x(), center.y(), rot, skewX, skewY, tx, ty, sx, sy, time) );
        _imp->ui->evaluateOnPenUp = true;
        didSomething = true;
        break;
    }
    case eEventStateBuildingStroke: {
        if (_imp->ui->strokeBeingPaint) {
            // disable draft during painting
            if ( getApp()->isDraftRenderEnabled() ) {
                getApp()->setDraftRenderEnabled(false);
            }

            RotoPoint p(pos.x(), pos.y(), pressure, timestamp);
            if ( _imp->ui->strokeBeingPaint->appendPoint(false, p) ) {
                _imp->ui->lastMousePos = pos;
                context->evaluateChange_noIncrement();
                didSomething = true;
            }
        }
        break;
    }
    case eEventStateDraggingCloneOffset: {
        _imp->ui->cloneOffset.first -= dx;
        _imp->ui->cloneOffset.second -= dy;
        _imp->ui->onBreakMultiStrokeTriggered();
        break;
    }
    case eEventStateDraggingBrushSize: {
        KnobDoublePtr sizeSb = _imp->ui->sizeSpinbox.lock();
        double size = 0;
        if (sizeSb) {
            size = sizeSb->getValue();
        }
        size += ( (dx + dy) / 2. );
        const double scale = 0.01;      // i.e. round to nearest one-hundreth
        size = std::floor(size / scale + 0.5) * scale;
        if (sizeSb) {
            sizeSb->setValue( std::max(1., size) );
        }
        _imp->ui->onBreakMultiStrokeTriggered();
        didSomething = true;
        break;
    }
    case eEventStateDraggingBrushOpacity: {
        KnobDoublePtr opaSb = _imp->ui->opacitySpinbox.lock();
        double opa = 0;
        if (opaSb) {
            opa = opaSb->getValue();
        }
        // steps of 0.05: more opaque to the right or up, less to the left or down
        const double delta = (dx + dy) / 2.;
        double newOpa = opa;
        if (delta > 0) {
            newOpa = std::min(1., opa + 0.05);
        } else if (delta < 0) {
            newOpa = std::max(0., opa - 0.05);
        }
        const double scale = 0.01;      // i.e. round to nearest one-hundreth
        newOpa = std::floor(newOpa / scale + 0.5) * scale;
        if (opaSb) {
            opaSb->setValue(newOpa);
        }
        _imp->ui->onBreakMultiStrokeTriggered();
        didSomething = true;
        break;
    }
    case eEventStateNone:
    default:
        break;
    } // switch
    _imp->ui->lastMousePos = pos;

    if (redraw) {
        redrawOverlayInteract();
    }

    return didSomething;
} // onOverlayPenMotion

bool
RotoPaint::onOverlayPenUp(double /*time*/,
                          const RenderScale & /*renderScale*/,
                          ViewIdx /*view*/,
                          const QPointF & /*viewportPos*/,
                          const QPointF & /*pos*/,
                          double /*pressure*/,
                          double /*timestamp*/,
                          KeyboardModifiers /*modifiers*/)
{
    // the drag ends: the commands that follow (a nudge, a menu action) don't merge with its commands
    ++_imp->ui->dragCount;
    RotoContextPtr context = getNode()->getRotoContext();

    assert(context);
    if (!context) {
        return false;
    }

    if (_imp->ui->evaluateOnPenUp) {
        context->evaluateChange();
        getApp()->triggerAutoSave();

        //sync other viewers linked to this roto
        redrawOverlayInteract();
        _imp->ui->evaluateOnPenUp = false;
    }

    bool ret = false;
    if (_imp->ui->state == eEventStateClosingBezierTangent) {
        // the shape closed on pen down is finished (#653)
        _imp->ui->builtBezier.reset();
        _imp->ui->selectedCps.clear();
        _imp->ui->setCurrentTool( _imp->ui->selectAllAction.lock() );
        ret = true;
    }
    _imp->ui->tangentBeingDragged.reset();
    _imp->ui->bezierBeingDragged.reset();
    _imp->ui->cpBeingDragged.first.reset();
    _imp->ui->cpBeingDragged.second.reset();
    _imp->ui->featherBarBeingDragged.first.reset();
    _imp->ui->featherBarBeingDragged.second.reset();

    if ( (_imp->ui->state == eEventStateDraggingBBoxMidLeft) ||
         ( _imp->ui->state == eEventStateDraggingBBoxMidLeft) ||
         ( _imp->ui->state == eEventStateDraggingBBoxMidTop) ||
         ( _imp->ui->state == eEventStateDraggingBBoxMidBtm) ||
         ( _imp->ui->state == eEventStateDraggingBBoxTopLeft) ||
         ( _imp->ui->state == eEventStateDraggingBBoxTopRight) ||
         ( _imp->ui->state == eEventStateDraggingBBoxBtmRight) ||
         ( _imp->ui->state == eEventStateDraggingBBoxBtmLeft) ) {
        _imp->ui->computeSelectedCpsBBOX();
    }

    if (_imp->ui->state == eEventStateBuildingStroke) {
        assert(_imp->ui->strokeBeingPaint);
        context->getNode()->getApp()->setUserIsPainting(context->getNode(), _imp->ui->strokeBeingPaint, false);
        assert( _imp->ui->strokeBeingPaint->getParentLayer() );

        // the painted stroke: without Multi-Stroke, makeStroke() below prepares the next one in strokeBeingPaint
        const RotoStrokeItemPtr paintedStroke = _imp->ui->strokeBeingPaint;
        bool multiStrokeEnabled = _imp->ui->isMultiStrokeEnabled();
        if (!multiStrokeEnabled) {
            pushUndoCommand( new AddStrokeUndoCommand(_imp->ui, paintedStroke) );
            _imp->ui->makeStroke( true, RotoPoint() );
        } else {
            pushUndoCommand( new AddMultiStrokeUndoCommand(_imp->ui, paintedStroke) );
        }
        // The stroke is finished before its neat render, which renders its nodes as for a finished stroke
        // (RotoStrokeItem::endPaintStrokeCreation())
        paintedStroke->setStrokeFinished();

        /**
         * Do a neat render for the stroke (better interpolation). This call is blocking otherwise the user might
         * attempt to make a new stroke while the previous stroke is not finished... this would yield artifacts.
         **/
        setCurrentCursor(eCursorBusy);
        context->evaluateNeatStrokeRender();
        if ( context->isRotoPaint() &&
         ( ( _imp->ui->selectedRole == eRotoRoleMergeBrush) ||
           ( _imp->ui->selectedRole == eRotoRoleCloneBrush) ||
           ( _imp->ui->selectedRole == eRotoRolePaintBrush) ||
           ( _imp->ui->selectedRole == eRotoRoleEffectBrush) ) ) {
            setCurrentCursor(eCursorCross);
        } else {
            setCurrentCursor(eCursorDefault);
        }
        ret = true;
    }

    _imp->ui->state = eEventStateNone;

    if ( (_imp->ui->selectedTool == eRotoToolDrawEllipse) || (_imp->ui->selectedTool == eRotoToolDrawRectangle) ) {
        _imp->ui->selectedCps.clear();
        _imp->ui->setCurrentTool( _imp->ui->selectAllAction.lock() );
        ret = true;
    }

    if (_imp->ui->lastTabletDownTriggeredEraser) {
        _imp->ui->setCurrentTool( _imp->ui->lastPaintToolAction.lock() );
        ret = true;
    }

    return ret;
} // onOverlayPenUp

bool
RotoPaint::onOverlayKeyDown(double /*time*/,
                            const RenderScale & /*renderScale*/,
                            ViewIdx /*view*/,
                            Key key,
                            KeyboardModifiers /*modifiers*/,
                            const QString& /*keyText*/)
{
    bool didSomething = false;

    if ( (key == Key_Shift_L) || (key == Key_Shift_R) ) {
        ++_imp->ui->shiftDown;
    } else if ( (key == Key_Control_L) || (key == Key_Control_R) ) {
        ++_imp->ui->ctrlDown;
    } else if ( (key == Key_Alt_L) || (key == Key_Alt_R) ) {
        ++_imp->ui->altDown;
    }

    if (_imp->ui->ctrlDown && !_imp->ui->shiftDown && !_imp->ui->altDown) {
        if ( !_imp->ui->iSelectingwithCtrlA && _imp->ui->showCpsBbox && ( (key == Key_Control_L) || (key == Key_Control_R) ) ) {
            _imp->ui->transformMode = _imp->ui->transformMode == eSelectedCpsTransformModeTranslateAndScale ?
                                      eSelectedCpsTransformModeRotateAndSkew : eSelectedCpsTransformModeTranslateAndScale;
            didSomething = true;
        }
    }

    if ( ( (key == Key_Escape) && ( (_imp->ui->selectedTool == eRotoToolDrawBezier) || (_imp->ui->selectedTool == eRotoToolOpenBezier) ) ) ) {
        if ( ( (_imp->ui->selectedTool == eRotoToolDrawBezier) || (_imp->ui->selectedTool == eRotoToolOpenBezier) ) && _imp->ui->builtBezier && !_imp->ui->builtBezier->isCurveFinished() ) {
            pushUndoCommand( new OpenCloseUndoCommand(_imp->ui, _imp->ui->builtBezier) );

            _imp->ui->builtBezier.reset();
            _imp->ui->selectedCps.clear();
            _imp->ui->setCurrentTool( _imp->ui->selectAllAction.lock() );
            getNode()->getRotoContext()->evaluateChange();
            didSomething = true;
        }
    }

    return didSomething;
} //onOverlayKeyDown

bool
RotoPaint::onOverlayKeyUp(double /*time*/,
                          const RenderScale & /*renderScale*/,
                          ViewIdx /*view*/,
                          Key key,
                          KeyboardModifiers /*modifiers*/,
                          const QString& /*keyText*/)
{
    bool didSomething = false;

    if ( (key == Key_Shift_L) || (key == Key_Shift_R) ) {
        if (_imp->ui->shiftDown) {
            --_imp->ui->shiftDown;
        }
    } else if ( (key == Key_Control_L) || (key == Key_Control_R) ) {
        if (_imp->ui->ctrlDown) {
            --_imp->ui->ctrlDown;
        }
    } else if ( (key == Key_Alt_L) || (key == Key_Alt_R) ) {
        if (_imp->ui->altDown) {
            --_imp->ui->altDown;
        }
    }


    if (!_imp->ui->ctrlDown) {
        if ( !_imp->ui->iSelectingwithCtrlA && _imp->ui->showCpsBbox && ( (key == Key_Control_L) || (key == Key_Control_R) ) ) {
            _imp->ui->transformMode = (_imp->ui->transformMode == eSelectedCpsTransformModeTranslateAndScale ?
                                       eSelectedCpsTransformModeRotateAndSkew : eSelectedCpsTransformModeTranslateAndScale);
            didSomething = true;
        }
    }

    if ( ( (key == Key_Control_L) || (key == Key_Control_R) ) && _imp->ui->iSelectingwithCtrlA ) {
        _imp->ui->iSelectingwithCtrlA = false;
    }

    if (_imp->ui->evaluateOnKeyUp) {
        getNode()->getRotoContext()->evaluateChange();
        getNode()->getApp()->triggerAutoSave();
        redrawOverlayInteract();
        _imp->ui->evaluateOnKeyUp = false;
    }

    return didSomething;
} // onOverlayKeyUp

bool
RotoPaint::onOverlayKeyRepeat(double /*time*/,
                              const RenderScale & /*renderScale*/,
                              ViewIdx /*view*/,
                              Key /*key*/,
                              KeyboardModifiers /*modifiers*/,
                              const QString& /*keyText*/)
{
    return false;
} // onOverlayKeyRepeat

bool
RotoPaint::onOverlayFocusGained(double /*time*/,
                                const RenderScale & /*renderScale*/,
                                ViewIdx /*view*/)
{
    return false;
} // onOverlayFocusGained

bool
RotoPaint::onOverlayFocusLost(double /*time*/,
                              const RenderScale & /*renderScale*/,
                              ViewIdx /*view*/)
{
    _imp->ui->shiftDown = 0;
    _imp->ui->ctrlDown = 0;
    _imp->ui->altDown = 0;

    return true;
} // onOverlayFocusLost

void
RotoPaint::onRefreshAsked()
{
    redrawOverlayInteract();
}

void
RotoPaint::onCurveLockedChanged(int reason)
{
    RotoItemPtr item = getNode()->getRotoContext()->getLastItemLocked();

    if ( item && ( (RotoItem::SelectionReasonEnum)reason != RotoItem::eSelectionReasonOverlayInteract ) ) {
        assert(item);
        bool changed = false;
        if (item) {
            _imp->ui->onCurveLockedChangedRecursive(item, &changed);
        }

        if (changed) {
            redrawOverlayInteract();
        }
    }
}

void
RotoPaint::onBreakMultiStrokeTriggered()
{
    _imp->ui->onBreakMultiStrokeTriggered();
}

void
RotoPaint::onSelectionChanged(int reason)
{
    if ( (RotoItem::SelectionReasonEnum)reason != RotoItem::eSelectionReasonOverlayInteract ) {
        _imp->ui->selectedItems = getNode()->getRotoContext()->getSelectedCurves();
        // e.g. a shape removed from Python
        _imp->ui->deselectPointsOfUnselectedShapes();
        redrawOverlayInteract();
    }
}

NATRON_NAMESPACE_EXIT
NATRON_NAMESPACE_USING
#include "moc_RotoPaint.cpp"

