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

#include "RotoDrawableItem.h"

#include <algorithm> // min, max
#include <sstream>
#include <locale>
#include <limits>
#include <cassert>
#include <cstring> // for std::memcpy
#include <stdexcept>

#include <QLineF>
#include <QDebug>

#include <ofxhImageEffect.h>

#include "Engine/RotoContextPrivate.h"

#include "Engine/AppInstance.h"
#include "Engine/Bezier.h"
#include "Engine/BezierCP.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/NodeSerialization.h"
#include "Engine/OfxParamInstance.h" // choiceOptionsFromProperties()
#include "Engine/CoonsRegularization.h"
#include "Engine/FeatherPoint.h"
#include "Engine/Hash64.h"
#include "Engine/Image.h"
#include "Engine/ImageParams.h"
#include "Engine/Interpolation.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/ProjectSerialization.h" // ProjectBeingLoadedInfo
#include "Engine/Curve.h"
#include "Engine/KnobSerialization.h"
#include "Engine/RenderStats.h"
#include "Engine/RotoDrawableItemSerialization.h"
#include "Engine/RotoLayer.h"
#include "Engine/RotoStrokeItem.h"
#include "Engine/RotoContext.h"
#include "Engine/Settings.h"
#include "Engine/TimeLine.h"
#include "Engine/Transform.h"
#include "Engine/ViewIdx.h"
#include "Engine/ViewerInstance.h"

#define kMergeOFXParamOperation "operation"
#define kMergeOFXParamInvertMask "maskInvert"
#define kConstantOFXParamColor "color"
#define kGeneratorParamExtent "extent"
#define kGeneratorParamExtentOptionDefault "default" // the RoD of the Source, if it is connected
#define kMergeOFXParamBBox "bbox"
#define kMergeOFXParamBBoxOptionB "b"
#define kBlurCImgParamSize "size"
#define kBlurCImgParamBoundary "boundary"
#define kBlurCImgParamBoundaryOptionDirichlet "black"
#define kBlurCImgParamBoundaryOptionNeumann "nearest"
#define kBlurCImgParamExpandRoD "expandRoD"
#define kSharpenCImgParamAmount "amount"
#define kBlurCImgParamQuality "quality"
#define kSharpenCImgParamMaximum "maximum"
#define kTimeOffsetParamOffset "timeOffset"
#define kFrameHoldParamFirstFrame "firstFrame"

// Clip To, a parameter of openfx-misc's Roto plug-in (PLUGINID_OFX_ROTO), and its No Clip option
#define kRotoParamClipType "clipType"
#define kRotoParamClipTypeOptionNone "none"

#define kTransformParamTranslate "translate"
#define kTransformParamRotate "rotate"
#define kTransformParamScale "scale"
#define kTransformParamUniform "uniform"
#define kTransformParamSkewX "skewX"
#define kTransformParamSkewY "skewY"
#define kTransformParamSkewOrder "skewOrder"
#define kTransformParamCenter "center"
#define kTransformParamFilter "filter"
#define kTransformParamDownscaleFiltering "downscaleFiltering" // a Choice (kParamFilterDownscale in SupportExt's ofxsFilter.h)
#define kTransformParamDownscaleFilteringOptionSupersampling "supersampling" // its filtering before the parameter
#define kTransformParamResetCenter "resetCenter"
#define kTransformParamBlackOutside "black_outside"
#define kTransformParamCenterChanged "transformCenterChanged" // SupportExt's kParamTransformCenterChanged

// Which, a parameter of openfx-misc's Switch plug-in (PLUGINID_OFX_SWITCH): the input it gives
#define kSwitchParamWhich "which"

//This will enable correct evaluation of beziers
//#define ROTO_USE_MESH_PATTERN_ONLY

// The number of pressure levels is 256 on an old Wacom Graphire 4, and 512 on an entry-level Wacom Bamboo
// 512 should be OK, see:
// http://www.davidrevoy.com/article182/calibrating-wacom-stylus-pressure-on-krita
#define ROTO_PRESSURE_LEVELS 512


NATRON_NAMESPACE_ENTER


////////////////////////////////////RotoDrawableItem////////////////////////////////////

// Whether the items being made are those of a file of Natron 2.5 or earlier (or of an unknown version): a project that
// the app loads (the items of its nodes and those that its PyPlugs make), the nodes of a copy (the clipboard) or a
// preset that the context loads (RotoContext::isLoadingNatron25Items()), or the items that the script of a PyPlug
// exported by Natron 2.5 makes. They render as in Natron 2.5: the Natron 2.5 feather fall-off curve (#2394), and from,
// which was B - a colour, becomes minus (#2393); the saved strokes (not those that Python makes) get the Natron 2.5
// brush (#2398, in load()). Not a Python project or a PyPlug written by hand, which make items as Natron 2.6 does.
static bool
isMakingNatron25Items(const RotoContext& context)
{
    const NodePtr node = context.getNode();
    const AppInstancePtr app = node ? node->getApp() : AppInstancePtr();

    return context.isLoadingNatron25Items() ||
           ( app && ( app->getProject()->isLoadingProjectOlderThan26() || app->isCreatingPyPlugExportedBefore26() ) );
}

// Whether item is a shape or a solid stroke of a project of Natron 2.5 or earlier that is loading: its operator from
// becomes minus (B - a colour, 2.5's from, convertFromToMinus()). The other strokes merge as they did in 2.5: their
// from stays.
static bool
convertsFromOfProjectOlderThan26(const RotoDrawableItem& item)
{
    const RotoStrokeItem* isStroke = dynamic_cast<const RotoStrokeItem*>(&item);

    return ( !isStroke || (isStroke->getBrushType() == eRotoStrokeTypeSolid) ) && isMakingNatron25Items( *item.getContext() );
}

// Makes the from of an operator minus: its value, or each of its keyframes that is from, whatever the current frame
// (#2476: an animated operator renders each frame with its keyframe, #2406). False if it has no from.
static bool
convertFromToMinus(KnobChoice& compOperator)
{
    const CurvePtr curve = compOperator.getCurve(ViewSpec::current(), 0);
    const KeyFrameSet keys = curve ? curve->getKeyFrames_mt_safe() : KeyFrameSet();
    bool converted = false;

    for (const KeyFrame& k : keys) {
        if ( (int)k.getValue() == (int)eMergeFrom ) {
            compOperator.setValueAtTime(k.getTime(), (int)eMergeMinus, ViewSpec::all(), 0);
            converted = true;
        }
    }
    if ( keys.empty() && (compOperator.getValue() == (int)eMergeFrom) ) {
        compOperator.setValue( (int)eMergeMinus );
        converted = true;
    }

    return converted;
}

RotoDrawableItem::RotoDrawableItem(const RotoContextPtr& context,
                                   const std::string & name,
                                   const RotoLayerPtr& parent,
                                   bool isStroke)
    : RotoItem(context, name, parent)
    , _imp( new RotoDrawableItemPrivate(isStroke) )
{
#ifdef NATRON_ROTO_INVERTIBLE
    QObject::connect( _imp->inverted->getSignalSlotHandler().get(), SIGNAL(valueChanged(ViewSpec,int,int)), this, SIGNAL(invertedStateChanged()) );
#endif
    QObject::connect( this, SIGNAL(overlayColorChanged()), context.get(), SIGNAL(refreshViewerOverlays()) );
    QObject::connect( _imp->color->getSignalSlotHandler().get(), SIGNAL(valueChanged(ViewSpec,int,int)), this, SIGNAL(shapeColorChanged()) );
    QObject::connect( _imp->compOperator->getSignalSlotHandler().get(), SIGNAL(valueChanged(ViewSpec,int,int)), this,
                      SIGNAL(compositingOperatorChanged(ViewSpec,int,int)) );
    std::vector<ChoiceOption> operators;
    Merge::getOperatorStrings(&operators);

    _imp->compOperator->populateChoices(operators);
    _imp->compOperator->setDefaultValueFromID( Merge::getOperatorString(eMergeCopy) );
    if ( isMakingNatron25Items(*context) ) {
        // the feather of Natron 2.5, unless the project saved a curve (load())
        _imp->featherFallOffCurve->setValue( (int)eRotoFeatherFallOffCurveNatron25 );
    }
    // the parameters have no holder: their expressions are evaluated in the context of the Roto node, with this item
    for (const KnobIPtr& knob : _imp->knobs) {
        setKnobExpressionItem(*knob, this, context);
    }
}

RotoDrawableItem::~RotoDrawableItem()
{
    // The item goes for good (an undo keeps a removed item): the expressions that read its parameters, with Python's
    // ItemBase.getParam(), no longer depend on them. A knob may outlive its item (an undo command, a Python object):
    // it forgets the item.
    for (const KnobIPtr& knob : _imp->knobs) {
        KnobHelper* helper = dynamic_cast<KnobHelper*>( knob.get() );
        if (helper) {
            helper->removeDependenciesOfListeners();
        }
        setKnobExpressionItem( *knob, NULL, RotoContextPtr() );
    }
}

void
RotoDrawableItem::setKnobExpressionItem(KnobI& knob,
                                        RotoDrawableItem* item,
                                        const RotoContextPtr& context)
{
    KnobHelper* helper = dynamic_cast<KnobHelper*>(&knob);
    // The Time Offset and its mode choose the internal node of a Clone or Reveal stroke, and the offset is copied,
    // negated or as relative frames, into the TimeOffset or FrameHold node (copyCloneTimeOffset()), whose parameters
    // can't follow an expression of the stroke: they take none ("This parameter cannot have an expression").
    const std::string& name = knob.getName();
    if ( item && ( (name == kRotoBrushTimeOffsetParam) || (name == kRotoBrushTimeOffsetModeParam) ) ) {
        return;
    }

    if (helper) {
        helper->setExpressionItem(item, context);
    }
}

void
RotoDrawableItem::addKnob(const KnobIPtr& knob)
{
    _imp->knobs.push_back(knob);
    setKnobExpressionItem( *knob, this, getContext() );
}

void
RotoDrawableItem::setNodesThreadSafetyForRotopainting()
{
    assert( std::dynamic_pointer_cast<RotoStrokeItem>( std::dynamic_pointer_cast<RotoDrawableItem>( shared_from_this() ) ) );

    getContext()->getNode()->setRenderThreadSafety(eRenderSafetyInstanceSafe);
    getContext()->setWhileCreatingPaintStrokeOnMergeNodes(true);
    if (_imp->effectNode) {
        _imp->effectNode->setWhileCreatingPaintStroke(true);
        _imp->effectNode->setRenderThreadSafety(eRenderSafetyInstanceSafe);
    }
    for (const NodePtr& node : getBlendNodes()) {
        if (node) {
            node->setWhileCreatingPaintStroke(true);
            node->setRenderThreadSafety(eRenderSafetyInstanceSafe);
        }
    }
    if (_imp->mergeNode) {
        _imp->mergeNode->setWhileCreatingPaintStroke(true);
        _imp->mergeNode->setRenderThreadSafety(eRenderSafetyInstanceSafe);
    }
    if (_imp->timeOffsetNode) {
        _imp->timeOffsetNode->setWhileCreatingPaintStroke(true);
        _imp->timeOffsetNode->setRenderThreadSafety(eRenderSafetyInstanceSafe);
    }
    if (_imp->frameHoldNode) {
        _imp->frameHoldNode->setWhileCreatingPaintStroke(true);
        _imp->frameHoldNode->setRenderThreadSafety(eRenderSafetyInstanceSafe);
    }
}

// The Roto plug-in draws the shape (its Roto input, rendered by Natron) over its Source, which is not connected. Its
// Clip To parameter (openfx-misc #413) can clip that drawing to the project format: set it to No Clip, the output of
// Roto 1.0, so that shapes are never clipped whatever the default of the plug-in version (Roto 1.0 has no Clip To).
// Process R, G, B and A are checked by Node::attachRotoItem(); Premultiply and Replace only change the Source.
static void
setRotoPluginNoClip(Node& rotoNode)
{
    KnobChoicePtr clipType = std::dynamic_pointer_cast<KnobChoice>( rotoNode.getKnobByName(kRotoParamClipType) );

    if (clipType) {
        clipType->setValueFromID(kRotoParamClipTypeOptionNone, 0);
    }
}

// declared in RotoContextPrivate.h
void
RotoDrawableItemPrivate::describeCloneDownscaleFiltering(KnobChoice& knob)
{
    // the plug-in version that the strokes create (RotoDrawableItem::createNodes(), AppInstance::createNodeInternal())
    Plugin* plugin = NULL;
    try {
        plugin = appPTR->getPluginBinary(QString::fromUtf8(PLUGINID_OFX_TRANSFORM), kRotoPaintTransformMajorVersion, -1, false);
    } catch (const std::exception&) {
        return; // no Transform plug-in
    }
    OFX::Host::ImageEffect::ImageEffectPlugin* ofxPlugin = plugin ? plugin->getOfxPlugin() : NULL;
    if ( !ofxPlugin || appPTR->areOFXPluginsUnloaded() ) {
        return;
    }
    ContextEnum ctx;
    OFX::Host::ImageEffect::Descriptor* desc = plugin->getOfxDesc(&ctx);
    if (!desc) {
        try {
            desc = appPTR->getPluginContextAndDescribe(ofxPlugin, &ctx);
        } catch (const std::exception& e) {
            qDebug() << "RotoPaint: the description of" << plugin->getPluginID() << "failed:" << e.what();

            return;
        }
        assert(desc);
        plugin->setOfxDesc(desc, ctx);
    }
    const std::map<std::string, OFX::Host::Param::Descriptor*>& params = desc->getParams();
    const std::map<std::string, OFX::Host::Param::Descriptor*>::const_iterator found = params.find(kTransformParamDownscaleFiltering);
    // a StrChoice param (OFX 1.5) since openfx-supportext#454, a Choice param before
    const std::string type = ( found == params.end() || !found->second ) ? std::string() : found->second->getType();
    const bool isStrChoice = (type == kOfxParamTypeStrChoice);
    if ( !isStrChoice && (type != kOfxParamTypeChoice) ) {
        return; // a Transform without it: the choice has no options
    }
    const OFX::Host::Property::Set& properties = found->second->getProperties();
    const std::vector<ChoiceOption> options = choiceOptionsFromProperties(properties);
    knob.setHintToolTip( QString::fromUtf8( found->second->getHint().c_str() ) );
    knob.populateChoices( options, choiceDisplayOrderFromProperties(properties) );
    // the options are the descriptor's for the whole session: a project restores the value and the keyframes by option
    // ID (RotoDrawableItem::load(), Node::loadKnob()), a Python project sets them by ID, and a saved ID that the
    // plug-in no longer has gives the default, as for the StrChoice param itself (OfxStrChoiceInstance)
    knob.setFixedOptions(true);
    if (isStrChoice) {
        knob.setOptionRestoration(KnobChoice::eOptionRestorationExactIDOrDefault);
    }
    // the default: the option ID of a StrChoice param, the index of a Choice param
    std::string defaultID;
    if (isStrChoice) {
        defaultID = properties.getStringProperty(kOfxParamPropDefault);
    } else {
        const int def = properties.getIntProperty(kOfxParamPropDefault);
        if ( (def >= 0) && ( def < (int)options.size() ) ) {
            defaultID = options[def].id;
        }
    }
    if ( !defaultID.empty() && knob.hasOption_mt_safe(defaultID) ) {
        knob.setDefaultValueFromID(defaultID);
    }
}

// A parameter of an internal node (to) that gives the value of a parameter of the item (from): when from has an
// expression in one of the dimensions, each dimension of to follows from's, fromDimension or the same one
// (slaveTo()), so that the internal node reads from's value, whose expression is evaluated with the item (thisItem)
// at the time of the node's render; true then. A copy of the expression (Knob::clone()) would be compiled with the
// internal node, where thisItem doesn't exist: to copies none (KnobHelper::setClonesNoExpressions()). Otherwise to
// stops following from, and the caller copies from's values and animation, as before item parameters had
// expressions; false then.
static bool
followItemExpressions(const KnobIPtr& to,
                      const KnobIPtr& from,
                      int fromDimension = -1)
{
    if (!to || !from) {
        return false;
    }
    bool hasExpression = false;
    for (int i = 0; !hasExpression && i < from->getDimension(); ++i) {
        hasExpression = ( (fromDimension == -1) || (i == fromDimension) ) && !from->getExpression(i).empty();
    }
    if (hasExpression) {
        // slaveTo() clones from: not its expression, which the internal node would compile with itself
        if ( KnobHelper * toHelper = dynamic_cast<KnobHelper * >( to.get() ) ) {
            toHelper->setClonesNoExpressions();
        }
    }
    for (int i = 0; i < to->getDimension(); ++i) {
        const int masterDimension = (fromDimension == -1) ? i : fromDimension;
        if ( masterDimension >= from->getDimension() ) {
            continue;
        }
        const std::pair<int, KnobIPtr> master = to->getMaster(i);
        const bool follows = (master.second == from) && (master.first == masterDimension);
        if (hasExpression && !follows) {
            if (master.second) {
                to->unSlave(i, false);
            }
            to->slaveTo(i, from, masterDimension);
        } else if (!hasExpression && follows) {
            to->unSlave(i, false);
        }
    }

    return hasExpression;
}

// Copies the Downscale Filtering of a Clone or Reveal stroke to the Downscale Filtering of its Transform node, by
// option ID (a Transform without it has no options to copy: describeCloneDownscaleFiltering())
static void
copyCloneDownscaleFiltering(KnobChoice& cloneDownscaleFiltering,
                            Node& transformNode)
{
    // the value of a selected stroke is its master's, the panel of the node (see copyColorToConstant())
    const KnobIPtr master = cloneDownscaleFiltering.getMaster(0).second;
    KnobChoice* from = master ? dynamic_cast<KnobChoice*>( master.get() ) : &cloneDownscaleFiltering;
    if (!from) {
        return;
    }
    KnobChoicePtr choice = std::dynamic_pointer_cast<KnobChoice>( transformNode.getKnobByName(kTransformParamDownscaleFiltering) );
    if (!choice) {
        return;
    }
    std::vector<std::string> fromIDs, toIDs;
    for (const ChoiceOption& option : from->getEntries_mt_safe()) {
        fromIDs.push_back(option.id);
    }
    for (const ChoiceOption& option : choice->getEntries_mt_safe()) {
        toIDs.push_back(option.id);
    }
    if (fromIDs == toIDs) {
        // the same options at the same indices (both from the plug-in's descriptor): the Transform follows an expression
        // of the stroke's, evaluated with the stroke; otherwise the copy keeps the animation
        if ( !followItemExpressions( choice, cloneDownscaleFiltering.shared_from_this() ) ) {
            // (never an expression, which the Transform would compile with itself: the panel's shows another stroke's)
            choice->setClonesNoExpressions();
            choice->clone(from);
        }
    } else {
        const std::string id = from->getActiveEntry().id;
        if ( choice->hasOption_mt_safe(id) ) {
            choice->setValueFromID(id, 0);
        }
    }
}

// The colour of the Constant node of a shape or solid stroke (colorNode): the colour of the item, opaque
static void
copyColorToConstant(const KnobColorPtr& color,
                    Node& constantNode)
{
    KnobColorPtr constantColor = std::dynamic_pointer_cast<KnobColor>( constantNode.getKnobByName(kConstantOFXParamColor) );

    if ( !constantColor || (constantColor->getDimension() != 4) ) {
        return;
    }
    if ( followItemExpressions(constantColor, color) ) {
        // the item's expression, evaluated with it (the item's Color has 3 dimensions: alpha stays opaque)
        constantColor->setValue(1., ViewSpec::all(), 3);

        return;
    }
    for (int i = 0; i < 3; ++i) {
        // the color of a selected item follows the panel of the node (its master, RotoContext::selectInternal()):
        // the item's own values are those it had when it was selected
        const std::pair<int, KnobIPtr> master = color->getMaster(i);
        if (master.second) {
            constantColor->clone(master.second.get(), i, master.first);
        } else {
            constantColor->clone(color.get(), i, i);
        }
    }
    constantColor->setValue(1., ViewSpec::all(), 3);
}

// The index of the Mask input of a Merge node, or -1
static int
getMaskInputIndex(const Node& mergeNode)
{
    const int nInputs = mergeNode.getNInputs();

    for (int i = 0; i < nInputs; ++i) {
        if ( mergeNode.getEffectInstance()->isInputMask(i) ) {
            return i;
        }
    }

    return -1;
}

// Sets the operator of a Merge node, not animated, if it is not that already
static void
setMergeOperator(Node& mergeNode,
                 const std::string& op)
{
    KnobChoicePtr operation = std::dynamic_pointer_cast<KnobChoice>( mergeNode.getKnobByName(kMergeOFXParamOperation) );

    if (!operation) {
        return;
    }
    if ( operation->isAnimated(0) ) {
        operation->removeAnimation(ViewSpec::all(), 0);
    }
    if (operation->getActiveEntry().id != op) {
        operation->setValueFromID(op, 0);
    }
}

// Gives the operator of an item (compOperator) to a Merge node: its value, or its keyframes if perFrame
// (RotoDrawableItem::isOperatorAnimatedPerFrame(), #2406), so that the Merge renders each frame with the operator of
// that frame, whatever the current frame. With eBlendingKeysCopy, the keyframes of the blending modes
// (rotoBlendsColor()) are copy: the Merge of an item whose operator goes from blending modes to other operators copies
// the blend at their frames (#2475). The Merge's keyframes are set again only if they differ (each change invalidates
// its renders).
enum BlendingKeysEnum
{
    eBlendingKeysAsIs, // the keyframes of the blending modes are those modes
    eBlendingKeysCopy, // they are copy
};

static void
copyOperatorToMerge(KnobChoice& compOperator,
                    bool perFrame,
                    Node& mergeNode,
                    BlendingKeysEnum blendingKeys = eBlendingKeysAsIs)
{
    KnobChoicePtr operation = std::dynamic_pointer_cast<KnobChoice>( mergeNode.getKnobByName(kMergeOFXParamOperation) );
    // the curve of the operator, or of the panel's if the item is selected (its master)
    const CurvePtr curve = compOperator.getCurve(ViewSpec::current(), 0);

    if ( !operation || !curve || !perFrame ) {
        setMergeOperator( mergeNode, compOperator.getEntry( compOperator.getValue() ).id );

        return;
    }
    // the keyframes of the Merge: the options of the item by their ID
    const std::vector<ChoiceOption> options = operation->getEntries_mt_safe();
    std::vector<std::pair<double, int> > keys;
    const KeyFrameSet keyFrames = curve->getKeyFrames_mt_safe();
    for (const KeyFrame& k : keyFrames) {
        const bool copy = (blendingKeys == eBlendingKeysCopy) && rotoBlendsColor( (MergingFunctionEnum)(int)k.getValue() );
        const std::string id = copy ? Merge::getOperatorString(eMergeCopy) : compOperator.getEntry( (int)k.getValue() ).id;
        for (std::size_t i = 0; i < options.size(); ++i) {
            if (options[i].id == id) {
                keys.push_back( std::make_pair(k.getTime(), (int)i) );
                break;
            }
        }
    }
    const CurvePtr mergeCurve = operation->getCurve(ViewSpec::current(), 0, true);
    if (mergeCurve) {
        const KeyFrameSet mergeKeys = mergeCurve->getKeyFrames_mt_safe();
        std::vector<std::pair<double, int> > current;
        for (const KeyFrame& k : mergeKeys) {
            current.push_back( std::make_pair(k.getTime(), (int)k.getValue()) );
        }
        if (current == keys) {
            return;
        }
    }
    operation->removeAnimation(ViewSpec::all(), 0);
    for (const std::pair<double, int>& k : keys) {
        operation->setValueAtTime(k.first, k.second, ViewSpec::all(), 0);
    }
}

// Keys the Which of the Switch node of an item whose operator goes from blending modes to other operators (#2475): 1
// (the blend, masked by the item) at the keyframes of a blending mode, 0 (the item) at the others. The keyframes of an
// integer are constant, as those of the operator: the Switch changes at the same frames. Set again only if they differ.
static void
copyOperatorToSwitch(KnobChoice& compOperator,
                     Node& switchNode)
{
    KnobIntPtr which = std::dynamic_pointer_cast<KnobInt>( switchNode.getKnobByName(kSwitchParamWhich) );
    const CurvePtr curve = compOperator.getCurve(ViewSpec::current(), 0);

    if (!which || !curve) {
        return;
    }
    std::vector<std::pair<double, int> > keys;
    for (const KeyFrame& k : curve->getKeyFrames_mt_safe()) {
        keys.push_back( std::make_pair( k.getTime(), rotoBlendsColor( (MergingFunctionEnum)(int)k.getValue() ) ? 1 : 0 ) );
    }
    const CurvePtr whichCurve = which->getCurve(ViewSpec::current(), 0, true);
    if (whichCurve) {
        std::vector<std::pair<double, int> > current;
        for (const KeyFrame& k : whichCurve->getKeyFrames_mt_safe()) {
            current.push_back( std::make_pair(k.getTime(), (int)k.getValue()) );
        }
        if (current == keys) {
            return;
        }
    }
    which->removeAnimation(ViewSpec::all(), 0);
    for (const std::pair<double, int>& k : keys) {
        which->setValueAtTime(k.first, k.second, ViewSpec::all(), 0);
    }
}

// The Blur node of a Blur stroke extends the image beyond its edges with its edge pixels, as the reference host extends
// every image, so that a strong blur near an edge of the image doesn't fade to transparent black (#2420): its Border
// Conditions are Nearest, and Expand RoD is off (the image it blurs ends at its RoD, where the border conditions
// apply). With the Natron 2.5 brush, the defaults of the Blur plug-in: Black, and Expand RoD on.
static void
setBlurBoundary(Node& blurNode,
                bool natron25Brush)
{
    KnobChoicePtr boundary = std::dynamic_pointer_cast<KnobChoice>( blurNode.getKnobByName(kBlurCImgParamBoundary) );
    KnobBoolPtr expandRoD = std::dynamic_pointer_cast<KnobBool>( blurNode.getKnobByName(kBlurCImgParamExpandRoD) );

    if (boundary) {
        boundary->setValueFromID(natron25Brush ? kBlurCImgParamBoundaryOptionDirichlet : kBlurCImgParamBoundaryOptionNeumann, 0);
    }
    if (expandRoD) {
        expandRoD->setValue(natron25Brush);
    }
}

// The Effect of a Blur or Sharpen stroke, its curve included when it is animated, in both sizes of its BlurCImg or
// SharpenCImg node, at every change and on load, so that an animated Effect renders animated; or, when the Effect has an
// expression, both sizes follow it, evaluated with the stroke at the frame of the render (followItemExpressions())
static void
copyEffectToSize(KnobDouble& effect,
                 Node& effectNode)
{
    KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( effectNode.getKnobByName(kBlurCImgParamSize) );

    if ( size && !followItemExpressions(size, effect.shared_from_this(), 0) ) {
        size->clone(&effect, 0, 0);
        size->clone(&effect, 1, 0);
    }
}

// The SharpenCImg node of a Sharpen stroke, an unsharp mask, as the reference host's Sharpen brush, which was measured
// (#1909): the image plus 0.5 times its difference with its blur, a Gaussian whose full width at half maximum is the
// effect of the stroke (SharpenCImg's FIR Gaussian, Size), with no limit on the difference (Maximum), the image extended
// beyond its edges by its edge pixels (Nearest), as the reference host extends every image.
static void
setSharpenParams(Node& sharpenNode,
                 KnobDouble& effect)
{
    KnobDoublePtr amount = std::dynamic_pointer_cast<KnobDouble>( sharpenNode.getKnobByName(kSharpenCImgParamAmount) );
    KnobDoublePtr maximum = std::dynamic_pointer_cast<KnobDouble>( sharpenNode.getKnobByName(kSharpenCImgParamMaximum) );
    // SharpenCImg 5 from openfx-misc 1298378b2 on blurs on a reduced image above Quality pixels (15 by default): the
    // reference host's blur is the full Gaussian at every effect. 1000 is larger than the largest Effect (100).
    KnobIntPtr quality = std::dynamic_pointer_cast<KnobInt>( sharpenNode.getKnobByName(kBlurCImgParamQuality) );

    copyEffectToSize(effect, sharpenNode);
    if (amount) {
        amount->setValue(0.5);
    }
    if (maximum) {
        maximum->setValue( std::numeric_limits<double>::max() );
    }
    if (quality) {
        quality->setValue(1000);
    }
    setBlurBoundary(sharpenNode, false);
}

static bool isRelativeAnimatedTimeOffset(KnobInt& timeOffset, KnobChoice& timeOffsetMode);
static void copyCloneTimeOffset(KnobInt& timeOffset, KnobChoice& timeOffsetMode, Node& timeOffsetNode, Node& frameHoldNode);

// The Extend Edges of the Transform node of a Clone or Reveal stroke (#2417), if the Transform plug-in has it
// (openfx-misc, with SupportExt's extendEdges): with Black Outside off, the transformed source is extended beyond its
// edges by its edge pixels, as the reference host extends every image, so that a moved, rotated or scaled source
// leaves no transparent hole in the stroke. Off with the Natron 2.5 brush (the strokes of Natron 2.5 projects).
static void
setCloneExtendEdges(Node& transformNode,
                    bool natron25Brush)
{
    KnobBoolPtr extendEdges = std::dynamic_pointer_cast<KnobBool>( transformNode.getKnobByName(kTransformParamExtendEdges) );

    if (extendEdges) {
        extendEdges->setValue(!natron25Brush);
    }
}

// Copies the clone parameters of a Clone or Reveal stroke (translate, rotate, scale, skew, center, filter, Black Outside,
// Downscale Filtering) to its Transform node, and sets its Extend Edges (#2417): when the stroke loads, and when its
// nodes are made for a copy that already has its values (a paste)
void
RotoDrawableItem::copyCloneKnobsToTransform()
{
    if (!_imp->effectNode) {
        return;
    }
    // The stroke's Center drives its Transform node (#2492). The openfx-misc Transform moves its center to the centre of
    // its source (or of the project, without one) when its source is connected outside a project load, unless its
    // center was set, which Knob::clone() doesn't tell it: the connection of the stroke's nodes in the session (a new
    // or pasted stroke, a change of Time Offset Mode) moved it, but not the load of a project.
    KnobBoolPtr centerChanged = std::dynamic_pointer_cast<KnobBool>( _imp->effectNode->getKnobByName(kTransformParamCenterChanged) );
    if (centerChanged) {
        centerChanged->setValue(true);
    }
    KnobIPtr translateKnob = _imp->effectNode->getKnobByName(kTransformParamTranslate);
    KnobDouble* translate = dynamic_cast<KnobDouble*>( translateKnob.get() );
    if ( translate && !followItemExpressions(translateKnob, _imp->cloneTranslate) ) {
        translate->clone( _imp->cloneTranslate.get() );
    }
    KnobIPtr rotateKnob = _imp->effectNode->getKnobByName(kTransformParamRotate);
    KnobDouble* rotate = dynamic_cast<KnobDouble*>( rotateKnob.get() );
    if ( rotate && !followItemExpressions(rotateKnob, _imp->cloneRotate) ) {
        rotate->clone( _imp->cloneRotate.get() );
    }
    KnobIPtr scaleKnob = _imp->effectNode->getKnobByName(kTransformParamScale);
    KnobDouble* scale = dynamic_cast<KnobDouble*>( scaleKnob.get() );
    if ( scale && !followItemExpressions(scaleKnob, _imp->cloneScale) ) {
        scale->clone( _imp->cloneScale.get() );
    }
    KnobIPtr uniformKnob = _imp->effectNode->getKnobByName(kTransformParamUniform);
    KnobBool* uniform = dynamic_cast<KnobBool*>( uniformKnob.get() );
    if ( uniform && !followItemExpressions(uniformKnob, _imp->cloneScaleUniform) ) {
        uniform->clone( _imp->cloneScaleUniform.get() );
    }
    KnobIPtr skewxKnob = _imp->effectNode->getKnobByName(kTransformParamSkewX);
    KnobDouble* skewX = dynamic_cast<KnobDouble*>( skewxKnob.get() );
    if ( skewX && !followItemExpressions(skewxKnob, _imp->cloneSkewX) ) {
        skewX->clone( _imp->cloneSkewX.get() );
    }
    KnobIPtr skewyKnob = _imp->effectNode->getKnobByName(kTransformParamSkewY);
    KnobDouble* skewY = dynamic_cast<KnobDouble*>( skewyKnob.get() );
    if ( skewY && !followItemExpressions(skewyKnob, _imp->cloneSkewY) ) {
        skewY->clone( _imp->cloneSkewY.get() );
    }
    KnobIPtr skewOrderKnob = _imp->effectNode->getKnobByName(kTransformParamSkewOrder);
    KnobChoice* skewOrder = dynamic_cast<KnobChoice*>( skewOrderKnob.get() );
    if ( skewOrder && !followItemExpressions(skewOrderKnob, _imp->cloneSkewOrder) ) {
        skewOrder->clone( _imp->cloneSkewOrder.get() );
    }
    KnobIPtr centerKnob = _imp->effectNode->getKnobByName(kTransformParamCenter);
    KnobDouble* center = dynamic_cast<KnobDouble*>( centerKnob.get() );
    if ( center && !followItemExpressions(centerKnob, _imp->cloneCenter) ) {
        center->clone( _imp->cloneCenter.get() );
    }
    KnobIPtr filterKnob = _imp->effectNode->getKnobByName(kTransformParamFilter);
    KnobChoice* filter = dynamic_cast<KnobChoice*>( filterKnob.get() );
    if ( filter && !followItemExpressions(filterKnob, _imp->cloneFilter) ) {
        filter->clone( _imp->cloneFilter.get() );
    }
    KnobIPtr boKnob = _imp->effectNode->getKnobByName(kTransformParamBlackOutside);
    KnobBool* bo = dynamic_cast<KnobBool*>( boKnob.get() );
    if ( bo && !followItemExpressions(boKnob, _imp->cloneBlackOutside) ) {
        bo->clone( _imp->cloneBlackOutside.get() );
    }
    copyCloneDownscaleFiltering(*_imp->cloneDownscaleFiltering, *_imp->effectNode);
    setCloneExtendEdges( *_imp->effectNode, _imp->natron25Brush->getValue() );
}

QString
RotoDrawableItem::internalNodeNamePrefix() const
{
    RotoContextPtr context = getContext();
    QString prefix = QString::fromUtf8( context->getNode()->getScriptName_mt_safe().c_str() );

    prefix.append( QLatin1Char('_') );
    prefix.append( QString::fromUtf8( getScriptName().c_str() ) );
    prefix.append( QLatin1Char('_') );
    prefix.append( QString::number( context->getAge() ) );
    prefix.append( QLatin1Char('_') );

    return prefix;
}

NodePtr
RotoDrawableItem::createInternalNode(const char* pluginID,
                                     int majorVersion,
                                     const char* name)
{
    assert( QThread::currentThread() == qApp->thread() );
    RotoDrawableItemPtr thisShared = std::dynamic_pointer_cast<RotoDrawableItem>( shared_from_this() );
    assert(thisShared);
    NodePtr node = getContext()->getNode();
    CreateNodeArgs args( pluginID, NodeCollectionPtr() );
    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, majorVersion, 0);
    // also when that major is obsolete or deactivated (see the kRotoPaint*MajorVersion defines, RotoContextPrivate.h)
    args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
    args.setProperty<bool>(kCreateNodeArgsPropOutOfProject, true);
    args.setProperty<bool>(kCreateNodeArgsPropNoNodeGUI, true);
    args.setProperty<std::string>( kCreateNodeArgsPropNodeInitialName, ( internalNodeNamePrefix() + QString::fromUtf8(name) ).toStdString() );
    NodePtr created = node->getApp()->createNode(args);
    if (!created) {
        throw std::runtime_error( std::string("Rotopaint requires the plug-in ") + pluginID + " in order to work" );
    }
    // (the mask input of a Merge node attached to the item is the item, rendered by the RotoContext)
    created->attachRotoItem(thisShared);
    if ( node->isDuringPaintStrokeCreation() ) {
        created->setWhileCreatingPaintStroke(true);
        created->setRenderThreadSafety(eRenderSafetyInstanceSafe);
    }

    return created;
}

void
RotoDrawableItem::createBlendNodes()
{
    assert(!_imp->colorNode && !_imp->blendNode);
    _imp->colorNode = createInternalNode(PLUGINID_OFX_CONSTANT, kRotoPaintConstantMajorVersion, "Color");
    _imp->blendNode = createInternalNode(PLUGINID_OFX_MERGE, kRotoPaintMergeMajorVersion, "Blend");
    copyColorToConstant(_imp->color, *_imp->colorNode);
    // The colour has the RoD of its Source (refreshNodesConnections() connects it), and so has the blend of the image
    // with the colour: the item's bounding box (its effect node), also where it is outside the project format
    // (#2449), and where the image below it is smaller than the item (#2902). The colour had the RoD of the project
    // format: the blend of the whole frame was computed for every such item (#2442), and the colour was 0 outside the
    // format.
    KnobChoicePtr extent = std::dynamic_pointer_cast<KnobChoice>( _imp->colorNode->getKnobByName(kGeneratorParamExtent) );
    if (extent) {
        extent->setValueFromID(kGeneratorParamExtentOptionDefault, 0);
    }
    KnobChoicePtr bbox = std::dynamic_pointer_cast<KnobChoice>( _imp->blendNode->getKnobByName(kMergeOFXParamBBox) );
    if (bbox) {
        bbox->setValueFromID(kMergeOFXParamBBoxOptionB, 0);
    }
} // RotoDrawableItem::createBlendNodes

void
RotoDrawableItem::createMixedOperatorNodes()
{
    assert(!_imp->blendMaskNode && !_imp->switchNode);
    _imp->blendMaskNode = createInternalNode(PLUGINID_OFX_MERGE, kRotoPaintMergeMajorVersion, "BlendMask");
    _imp->switchNode = createInternalNode(PLUGINID_OFX_SWITCH, kRotoPaintSwitchMajorVersion, "Switch");
    // the blend inside the item, the tree upstream outside it, as the merge of a blending mode copies it
    setMergeOperator( *_imp->blendMaskNode, Merge::getOperatorString(eMergeCopy) );
} // RotoDrawableItem::createMixedOperatorNodes

void
RotoDrawableItem::createNodes(bool connectNodes)
{
    const std::list<KnobIPtr>& knobs = getKnobs();

    for (std::list<KnobIPtr>::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        QObject::connect( (*it)->getSignalSlotHandler().get(), SIGNAL(valueChanged(ViewSpec,int,int)), this, SLOT(onRotoKnobChanged(ViewSpec,int,int)) );
    }

    RotoContextPtr context = getContext();
    NodePtr node = context->getNode();
    AppInstancePtr app = node->getApp();
    QString fixedNamePrefix = internalNodeNamePrefix();

    QString pluginId;
    int pluginMajorVersion = -1; // the highest, for a built-in plug-in
    RotoStrokeType type;
    RotoDrawableItemPtr thisShared = std::dynamic_pointer_cast<RotoDrawableItem>( shared_from_this() );
    assert(thisShared);
    RotoStrokeItemPtr isStroke = std::dynamic_pointer_cast<RotoStrokeItem>(thisShared);

    if (isStroke) {
        type = isStroke->getBrushType();
    } else {
        type = eRotoStrokeTypeSolid;
    }

    switch (type) {
    case eRotoStrokeTypeBlur:
        pluginId = QString::fromUtf8(PLUGINID_OFX_BLURCIMG);
        pluginMajorVersion = kRotoPaintBlurCImgMajorVersion;
        break;
    case eRotoStrokeTypeEraser:
        pluginId = QString::fromUtf8(PLUGINID_OFX_CONSTANT);
        pluginMajorVersion = kRotoPaintConstantMajorVersion;
        break;
    case eRotoStrokeTypeSolid:
        pluginId = QString::fromUtf8(PLUGINID_OFX_ROTO);
        pluginMajorVersion = kRotoPaintRotoMajorVersion;
        break;
    case eRotoStrokeTypeClone:
    case eRotoStrokeTypeReveal:
        pluginId = QString::fromUtf8(PLUGINID_OFX_TRANSFORM);
        pluginMajorVersion = kRotoPaintTransformMajorVersion;
        break;
    case eRotoStrokeTypeBurn:
    case eRotoStrokeTypeDodge:
        //uses merge
        break;
    case eRotoStrokeTypeSharpen:
        pluginId = QString::fromUtf8(PLUGINID_OFX_SHARPENCIMG);
        pluginMajorVersion = kRotoPaintSharpenCImgMajorVersion;
        break;
    case eRotoStrokeTypeSmear:
        pluginId = QString::fromUtf8(PLUGINID_NATRON_ROTOSMEAR);
        break;
    }

    QString baseFixedName = fixedNamePrefix;
    if ( !pluginId.isEmpty() ) {
        fixedNamePrefix.append( QString::fromUtf8("Effect") );

        CreateNodeArgs args( pluginId.toStdString(), NodeCollectionPtr() );
        args.setProperty<int>(kCreateNodeArgsPropPluginVersion, pluginMajorVersion, 0);
        args.setProperty<bool>(kCreateNodeArgsPropOutOfProject, true);
        args.setProperty<bool>(kCreateNodeArgsPropNoNodeGUI, true);
        args.setProperty<bool>(kCreateNodeArgsPropTrustPluginID, true);
        args.setProperty<std::string>(kCreateNodeArgsPropNodeInitialName, fixedNamePrefix.toStdString());
        args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);

        _imp->effectNode = app->createNode(args);
        if (!_imp->effectNode) {
            throw std::runtime_error("Rotopaint requires the plug-in " + pluginId.toStdString() + " in order to work");
        }
        assert(_imp->effectNode);

        if (type == eRotoStrokeTypeSolid) {
            setRotoPluginNoClip(*_imp->effectNode);
        } else if ( (type == eRotoStrokeTypeClone) || (type == eRotoStrokeTypeReveal) ) {
            copyCloneDownscaleFiltering(*_imp->cloneDownscaleFiltering, *_imp->effectNode);
        }

        if ( (type == eRotoStrokeTypeClone) || (type == eRotoStrokeTypeReveal) ) {
            {
                fixedNamePrefix = baseFixedName;
                fixedNamePrefix.append( QString::fromUtf8("TimeOffset") );
                CreateNodeArgs args(PLUGINID_OFX_TIMEOFFSET, NodeCollectionPtr() );
                args.setProperty<int>(kCreateNodeArgsPropPluginVersion, kRotoPaintTimeOffsetMajorVersion, 0);
                args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
                args.setProperty<bool>(kCreateNodeArgsPropOutOfProject, true);
                args.setProperty<bool>(kCreateNodeArgsPropNoNodeGUI, true);
                args.setProperty<std::string>(kCreateNodeArgsPropNodeInitialName, fixedNamePrefix.toStdString());

                _imp->timeOffsetNode = app->createNode(args);
                if (!_imp->timeOffsetNode) {
                    throw std::runtime_error("Rotopaint requires the plug-in " PLUGINID_OFX_TIMEOFFSET " in order to work");
                }
                assert(_imp->timeOffsetNode);
            }
            {
                fixedNamePrefix = baseFixedName;
                fixedNamePrefix.append( QString::fromUtf8("FrameHold") );
                // its First Frame is an integer in FrameHold 1 (copyCloneTimeOffset()), obsolete since FrameHold 2
                CreateNodeArgs args( PLUGINID_OFX_FRAMEHOLD, NodeCollectionPtr() );
                args.setProperty<int>(kCreateNodeArgsPropPluginVersion, kRotoPaintFrameHoldMajorVersion, 0);
                args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
                args.setProperty<bool>(kCreateNodeArgsPropOutOfProject, true);
                args.setProperty<bool>(kCreateNodeArgsPropNoNodeGUI, true);
                args.setProperty<std::string>(kCreateNodeArgsPropNodeInitialName, fixedNamePrefix.toStdString());
                _imp->frameHoldNode = app->createNode(args);
                if (!_imp->frameHoldNode) {
                    throw std::runtime_error("Rotopaint requires the plug-in " PLUGINID_OFX_FRAMEHOLD " in order to work");
                }
                assert(_imp->frameHoldNode);
            }
        }
    }

    fixedNamePrefix = baseFixedName;
    fixedNamePrefix.append( QString::fromUtf8("Merge") );

    CreateNodeArgs args( PLUGINID_OFX_MERGE, NodeCollectionPtr() );
    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, kRotoPaintMergeMajorVersion, 0);
    args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
    args.setProperty<bool>(kCreateNodeArgsPropOutOfProject, true);
    args.setProperty<bool>(kCreateNodeArgsPropNoNodeGUI, true);
    args.setProperty<std::string>(kCreateNodeArgsPropNodeInitialName, fixedNamePrefix.toStdString());

    _imp->mergeNode = app->createNode(args);
    if (!_imp->mergeNode) {
        throw std::runtime_error("Rotopaint requires the plug-in " PLUGINID_OFX_MERGE " in order to work");
    }
    assert(_imp->mergeNode);

    if ( (type != eRotoStrokeTypeSolid) && (type != eRotoStrokeTypeSmear) ) {
        int maxInp = _imp->mergeNode->getNInputs();
        for (int i = 0; i < maxInp; ++i) {
            if ( _imp->mergeNode->getEffectInstance()->isInputMask(i) ) {
                //Connect this rotopaint node as a mask
                bool ok = _imp->mergeNode->connectInput(node, i);
                assert(ok);
                Q_UNUSED(ok);
                break;
            }
        }
    }

    KnobIPtr mergeOperatorKnob = _imp->mergeNode->getKnobByName(kMergeOFXParamOperation);
    assert(mergeOperatorKnob);
    KnobChoice* mergeOp = dynamic_cast<KnobChoice*>( mergeOperatorKnob.get() );
    assert(mergeOp);

    KnobChoicePtr compOp = getOperatorKnob();
    MergingFunctionEnum op;
    if ( (type == eRotoStrokeTypeDodge) || (type == eRotoStrokeTypeBurn) ) {
        op = (type == eRotoStrokeTypeDodge ? eMergeColorDodge : eMergeColorBurn);
    } else if (type == eRotoStrokeTypeSolid) {
        op = eMergeOver;
    } else {
        op = eMergeCopy;
    }
    if (mergeOp) {
        mergeOp->setValueFromID(Merge::getOperatorString(op), 0);
    }
    compOp->setValueFromID(Merge::getOperatorString(op), 0);

    if (isStroke) {
        if (type == eRotoStrokeTypeBlur) {
            copyEffectToSize(*isStroke->getBrushEffectKnob(), *_imp->effectNode);
            setBlurBoundary( *_imp->effectNode, _imp->natron25Brush->getValue() );
        } else if (type == eRotoStrokeTypeSharpen) {
            setSharpenParams( *_imp->effectNode, *isStroke->getBrushEffectKnob() );
        }

        setNodesThreadSafetyForRotopainting();
    }

    ///Attach this stroke to the underlying nodes used
    if (_imp->effectNode) {
        _imp->effectNode->attachRotoItem(thisShared);
    }
    if (_imp->mergeNode) {
        _imp->mergeNode->attachRotoItem(thisShared);
    }
    if (_imp->timeOffsetNode) {
        _imp->timeOffsetNode->attachRotoItem(thisShared);
    }
    if (_imp->frameHoldNode) {
        _imp->frameHoldNode->attachRotoItem(thisShared);
    }


    if ( (type == eRotoStrokeTypeClone) || (type == eRotoStrokeTypeReveal) ) {
        // the values of the stroke: a pasted copy has them already
        copyCloneKnobsToTransform();
        copyCloneTimeOffset(*_imp->timeOffset, *_imp->timeOffsetMode, *_imp->timeOffsetNode, *_imp->frameHoldNode);
    }

    if (connectNodes) {
        refreshNodesConnections();
    }
} // RotoDrawableItem::createNodes

std::string
RotoDrawableItem::getCacheID() const
{
    assert(_imp->mergeNode);

    //The cache iD is the one of the internal merge node + RotoDrawableItem
    return _imp->mergeNode->getCacheID() + ".RotoDrawableItem";
}

// The nodes of an operator animated from blending modes to other operators, when it no longer is: not an output of the
// tree upstream
static void
disconnectMixedOperatorNodes(Node& blendMaskNode,
                             Node& switchNode)
{
    for (int i = 0; i < blendMaskNode.getNInputs(); ++i) {
        blendMaskNode.disconnectInput(i);
    }
    for (int i = 0; i < switchNode.getNInputs(); ++i) {
        switchNode.disconnectInput(i);
    }
}

void
RotoDrawableItem::disconnectNodes()
{
    _imp->mergeNode->disconnectInput(0);
    _imp->mergeNode->disconnectInput(1);
    if (_imp->effectNode) {
        _imp->effectNode->disconnectInput(0);
    }
    if (_imp->timeOffsetNode) {
        _imp->timeOffsetNode->disconnectInput(0);
    }
    if (_imp->frameHoldNode) {
        _imp->frameHoldNode->disconnectInput(0);
    }
    if (_imp->blendNode) {
        _imp->colorNode->disconnectInput(0);
        _imp->blendNode->disconnectInput(0);
        _imp->blendNode->disconnectInput(1);
    }
    if (_imp->switchNode) {
        disconnectMixedOperatorNodes(*_imp->blendMaskNode, *_imp->switchNode);
    }
}

void
RotoDrawableItem::deactivateNodes()
{
    if (_imp->effectNode) {
        _imp->effectNode->deactivate(std::list<NodePtr>(), true, false, false, false);
    }
    for (const NodePtr& node : getBlendNodes()) {
        if (node) {
            node->deactivate(std::list<NodePtr>(), true, false, false, false);
        }
    }
    if (_imp->mergeNode) {
        _imp->mergeNode->deactivate(std::list<NodePtr>(), true, false, false, false);
    }
    if (_imp->timeOffsetNode) {
        _imp->timeOffsetNode->deactivate(std::list<NodePtr>(), true, false, false, false);
    }
    if (_imp->frameHoldNode) {
        _imp->frameHoldNode->deactivate(std::list<NodePtr>(), true, false, false, false);
    }
}

void
RotoDrawableItem::activateNodes()
{
    if (_imp->effectNode) {
        _imp->effectNode->activate(std::list<NodePtr>(), false, false);
    }
    for (const NodePtr& node : getBlendNodes()) {
        if (node) {
            node->activate(std::list<NodePtr>(), false, false);
        }
    }
    _imp->mergeNode->activate(std::list<NodePtr>(), false, false);
    if (_imp->timeOffsetNode) {
        _imp->timeOffsetNode->activate(std::list<NodePtr>(), false, false);
    }
    if (_imp->frameHoldNode) {
        _imp->frameHoldNode->activate(std::list<NodePtr>(), false, false);
    }
}

static RotoDrawableItem*
findPreviousOfItemInLayer(RotoLayer* layer,
                          RotoItem* item)
{
    RotoItems layerItems = layer->getItems_mt_safe();

    if ( layerItems.empty() ) {
        return 0;
    }
    RotoItems::iterator found = layerItems.end();
    if (item) {
        for (RotoItems::iterator it = layerItems.begin(); it != layerItems.end(); ++it) {
            if (it->get() == item) {
                found = it;
                break;
            }
        }
        assert( found != layerItems.end() );
    } else {
        found = layerItems.end();
    }

    if ( found != layerItems.end() ) {
        ++found;
        for (; found != layerItems.end(); ++found) {
            //We found another stroke below at the same level
            RotoDrawableItem* isDrawable = dynamic_cast<RotoDrawableItem*>( found->get() );
            if (isDrawable) {
                assert(isDrawable != item);

                return isDrawable;
            }

            //Cycle through a layer that is at the same level
            RotoLayer* isLayer = dynamic_cast<RotoLayer*>( found->get() );
            if (isLayer) {
                RotoDrawableItem* si = findPreviousOfItemInLayer(isLayer, 0);
                if (si) {
                    assert(si != item);

                    return si;
                }
            }
        }
    }

    //Item was still not found, find in great parent layer
    RotoLayerPtr parentLayer = layer->getParentLayer();
    if (!parentLayer) {
        return 0;
    }
    RotoItems greatParentItems = parentLayer->getItems_mt_safe();

    found = greatParentItems.end();
    for (RotoItems::iterator it = greatParentItems.begin(); it != greatParentItems.end(); ++it) {
        if (it->get() == layer) {
            found = it;
            break;
        }
    }
    assert( found != greatParentItems.end() );
    RotoDrawableItem* ret = findPreviousOfItemInLayer(parentLayer.get(), layer);
    //assert(ret != item); // This assert will pop up when creating 2 layers in a row (one parent and child)

    return ret;
} // findPreviousOfItemInLayer

RotoDrawableItem*
RotoDrawableItem::findPreviousInHierarchy()
{
    RotoLayerPtr layer = getParentLayer();

    if (!layer) {
        return 0;
    }

    return findPreviousOfItemInLayer(layer.get(), this);
}

// Whether a Clone or Reveal stroke clones through its FrameHold node in the Relative mode: its offset is animated, which
// TimeOffset's offset can't be (copyCloneTimeOffset())
static bool
isRelativeAnimatedTimeOffset(KnobInt& timeOffset,
                             KnobChoice& timeOffsetMode)
{
    return (timeOffsetMode.getValue() == 0) && timeOffset.isAnimated(0);
}

// Whether a Clone or Reveal stroke clones the current frame: a Relative time offset of 0 that isn't animated. Its
// TimeOffset node is then left out of its tree (refreshNodesConnections()), so that the Transform node of the stroke
// takes its source directly and concatenates with the transforms upstream of the RotoPaint node, which a time node
// between them would stop: the source is resampled once (#2489; the reference host resamples it twice there). Not
// with the Natron 2.5 brush (the strokes of Natron 2.5 projects), which keeps the TimeOffset node and resamples twice.
static bool
clonesTheCurrentFrame(KnobInt& timeOffset,
                      KnobChoice& timeOffsetMode,
                      bool natron25Brush)
{
    return !natron25Brush && (timeOffsetMode.getValue() == 0) && !timeOffset.isAnimated(0) && (timeOffset.getValue() == 0);
}

// The frames that an animated Relative time offset clones, t + offset(t) at each frame t, as the curve of the frame of
// a FrameHold node (#2438). Each keyframe of the offset gives one at the same frame, its value and its slopes plus
// those of t (1), so that a cubic or linear segment between two keyframes is the offset's plus t, and so is the
// extrapolation. After a Constant keyframe, the offset is the same up to the next keyframe: the frames go up by 1 a
// frame, to one frame before the next keyframe (one more keyframe), then to the next offset.
static void
makeRelativeCloneFrames(const KeyFrameSet& offsetKeys,
                        Curve* frames)
{
    for (KeyFrameSet::const_iterator it = offsetKeys.begin(); it != offsetKeys.end(); ++it) {
        const bool constant = (it->getInterpolation() == eKeyframeTypeConstant);
        frames->addKeyFrame( KeyFrame(it->getTime(), it->getTime() + it->getValue(), it->getLeftDerivative() + 1.,
                                      constant ? 1. : it->getRightDerivative() + 1., eKeyframeTypeBroken) );
        KeyFrameSet::const_iterator next = it;
        ++next;
        if ( constant && ( next != offsetKeys.end() ) && (next->getTime() - 1. > it->getTime()) ) {
            const double t = next->getTime() - 1.;
            frames->addKeyFrame( KeyFrame(t, t + it->getValue(), 1., 1., eKeyframeTypeBroken) );
        }
    }
}

// Copies the Clone time offset of a Clone or Reveal stroke to its TimeOffset node (the Relative mode: the stroke clones
// the frame at that offset from the current one) and to its FrameHold node (Absolute: the frame number; Relative,
// when the offset is animated: the current frame plus the offset at that frame, which TimeOffset can't do). TimeOffset
// shows frame t - offset of its input ("frame f from the input will be at f + offset"), hence the minus sign; its
// offset is an integer in TimeOffset 1, a double since TimeOffset 2, and does not animate (#2416): it has the offset
// at the current frame. FrameHold's First Frame is an integer in FrameHold 1 (kRotoPaintFrameHoldMajorVersion), a double
// since FrameHold 2.
static void
copyCloneTimeOffset(KnobInt& timeOffset,
                    KnobChoice& timeOffsetMode,
                    Node& timeOffsetNode,
                    Node& frameHoldNode)
{
    const int value = timeOffset.getValue();
    KnobIPtr offset = timeOffsetNode.getKnobByName(kTimeOffsetParamOffset);

    if ( KnobDouble* isDouble = dynamic_cast<KnobDouble*>( offset.get() ) ) {
        isDouble->setValue(-value);
    } else if ( KnobInt* isInt = dynamic_cast<KnobInt*>( offset.get() ) ) {
        isInt->setValue(-value);
    }
    KnobInt* firstFrame = dynamic_cast<KnobInt*>( frameHoldNode.getKnobByName(kFrameHoldParamFirstFrame).get() );
    assert(firstFrame);
    if (!firstFrame) {
        return;
    }
    // the curve of the offset, or of the panel's if the stroke is selected (its master)
    const CurvePtr curve = timeOffset.getCurve(ViewSpec::current(), 0);
    if ( curve && isRelativeAnimatedTimeOffset(timeOffset, timeOffsetMode) ) {
        Curve frames;
        makeRelativeCloneFrames(curve->getKeyFrames_mt_safe(), &frames);
        firstFrame->cloneCurve(ViewSpec::all(), 0, frames);
    } else {
        firstFrame->clone(&timeOffset);
    }
}

void
RotoDrawableItem::onRotoKnobChanged(ViewSpec /*view*/,
                                    int /*dimension*/,
                                    int reason)
{
    KnobSignalSlotHandler* handler = qobject_cast<KnobSignalSlotHandler*>( sender() );

    if (!handler) {
        return;
    }

    KnobIPtr triggerKnob = handler->getKnob();
    assert(triggerKnob);
    rotoKnobChanged(triggerKnob, (ValueChangedReasonEnum)reason);
}

void
RotoDrawableItem::rotoKnobChanged(const KnobIPtr& knob,
                                  ValueChangedReasonEnum reason)
{
    KnobChoicePtr compKnob = getOperatorKnob();

#ifdef NATRON_ROTO_INVERTIBLE
    KnobBoolPtr invertKnob = getInvertedKnob();
#endif

    RotoStrokeItem* isStroke = dynamic_cast<RotoStrokeItem*>(this);
    RotoStrokeType type;

    if (isStroke) {
        type = isStroke->getBrushType();
    } else {
        type = eRotoStrokeTypeSolid;
    }

    if ( (reason == eValueChangedReasonSlaveRefresh) && (knob != _imp->center) && (knob != _imp->cloneCenter) ) {
        getContext()->s_breakMultiStroke();
    }

    if ( (knob == compKnob) && convertsFromOfProjectOlderThan26(*this) && convertFromToMinus(*compKnob) ) {
        // set by a PyPlug of a Natron 2.5 project while it loads: as 2.5 rendered it (see load()); the change of the
        // conversion comes here again
        return;
    }
    if (knob == compKnob) {
        // (the tree may change below: it gives the operator again)
        copyOperatorToNodes();

        // The compositing operator decides whether the items share one Merge node (RotoContext::refreshRotoPaintTree()),
        // and which operator it uses: rebuild the tree, also when the operator is set from Python or by a plug-in, not
        // only from the panel (the tree is not rebuilt while a project loads, it is once it is loaded).
        if (reason != eValueChangedReasonTimeChanged) {
            getContext()->refreshRotoPaintTree();
        }
    }
#ifdef NATRON_ROTO_INVERTIBLE
    else if (knob == invertKnob) {
        // renderMaskFromStroke() inverts the mask of the item, which is also the mask of its Merge with a blending
        // mode: the Merge must not invert it again (#2804). The tree may change: an inverted shape has its own Merge
        // (as for the operator, also when it is set from Python, #2390).
        if (reason != eValueChangedReasonTimeChanged) {
            getContext()->refreshRotoPaintTree();
        }
    }
#endif
    else if ( (knob == _imp->color) && _imp->colorNode ) {
        copyColorToConstant(_imp->color, *_imp->colorNode);
    } else if (knob == _imp->sourceColor) {
        refreshNodesConnections();
    } else if ( (knob == _imp->effectStrength) && _imp->effectNode &&
                ( (type == eRotoStrokeTypeBlur) || (type == eRotoStrokeTypeSharpen) ) ) {
        // the others have no effect; not on a time change: the curve is the same at every frame
        if (reason != eValueChangedReasonTimeChanged) {
            copyEffectToSize(*_imp->effectStrength, *_imp->effectNode);
        }
    } else if ( (knob == _imp->natron25Brush) && (type == eRotoStrokeTypeBlur) && _imp->effectNode ) {
        setBlurBoundary( *_imp->effectNode, _imp->natron25Brush->getValue() );
    } else if ( (knob == _imp->natron25Brush) && ( (type == eRotoStrokeTypeClone) || (type == eRotoStrokeTypeReveal) ) && _imp->effectNode ) {
        setCloneExtendEdges( *_imp->effectNode, _imp->natron25Brush->getValue() );
        // the Natron 2.5 brush keeps the TimeOffset node in the tree (clonesTheCurrentFrame())
        refreshNodesConnections();
    } else if ( ( (knob == _imp->timeOffset) || (knob == _imp->timeOffsetMode) ) && _imp->timeOffsetNode ) {
        // the mode and the animation of the offset choose the node that clones (refreshNodesConnections())
        copyCloneTimeOffset(*_imp->timeOffset, *_imp->timeOffsetMode, *_imp->timeOffsetNode, *_imp->frameHoldNode);
        refreshNodesConnections();
    }

    if ( (type == eRotoStrokeTypeClone) || (type == eRotoStrokeTypeReveal) ) {
        if (knob == _imp->cloneTranslate) {
            KnobIPtr translateKnob = _imp->effectNode->getKnobByName(kTransformParamTranslate);
            KnobDouble* translate = dynamic_cast<KnobDouble*>( translateKnob.get() );
            if ( translate && !followItemExpressions(translateKnob, _imp->cloneTranslate) ) {
                translate->clone( _imp->cloneTranslate.get() );
            }
        } else if (knob == _imp->cloneRotate) {
            KnobIPtr rotateKnob = _imp->effectNode->getKnobByName(kTransformParamRotate);
            KnobDouble* rotate = dynamic_cast<KnobDouble*>( rotateKnob.get() );
            if ( rotate && !followItemExpressions(rotateKnob, _imp->cloneRotate) ) {
                rotate->clone( _imp->cloneRotate.get() );
            }
        } else if (knob == _imp->cloneScale) {
            KnobIPtr scaleKnob = _imp->effectNode->getKnobByName(kTransformParamScale);
            KnobDouble* scale = dynamic_cast<KnobDouble*>( scaleKnob.get() );
            if ( scale && !followItemExpressions(scaleKnob, _imp->cloneScale) ) {
                scale->clone( _imp->cloneScale.get() );
            }
        } else if (knob == _imp->cloneScaleUniform) {
            KnobIPtr uniformKnob = _imp->effectNode->getKnobByName(kTransformParamUniform);
            KnobBool* uniform = dynamic_cast<KnobBool*>( uniformKnob.get() );
            if ( uniform && !followItemExpressions(uniformKnob, _imp->cloneScaleUniform) ) {
                uniform->clone( _imp->cloneScaleUniform.get() );
            }
        } else if (knob == _imp->cloneSkewX) {
            KnobIPtr skewxKnob = _imp->effectNode->getKnobByName(kTransformParamSkewX);
            KnobDouble* skewX = dynamic_cast<KnobDouble*>( skewxKnob.get() );
            if ( skewX && !followItemExpressions(skewxKnob, _imp->cloneSkewX) ) {
                skewX->clone( _imp->cloneSkewX.get() );
            }
        } else if (knob == _imp->cloneSkewY) {
            KnobIPtr skewyKnob = _imp->effectNode->getKnobByName(kTransformParamSkewY);
            KnobDouble* skewY = dynamic_cast<KnobDouble*>( skewyKnob.get() );
            if ( skewY && !followItemExpressions(skewyKnob, _imp->cloneSkewY) ) {
                skewY->clone( _imp->cloneSkewY.get() );
            }
        } else if (knob == _imp->cloneSkewOrder) {
            KnobIPtr skewOrderKnob = _imp->effectNode->getKnobByName(kTransformParamSkewOrder);
            KnobChoice* skewOrder = dynamic_cast<KnobChoice*>( skewOrderKnob.get() );
            if ( skewOrder && !followItemExpressions(skewOrderKnob, _imp->cloneSkewOrder) ) {
                skewOrder->clone( _imp->cloneSkewOrder.get() );
            }
        } else if (knob == _imp->cloneCenter) {
            KnobIPtr centerKnob = _imp->effectNode->getKnobByName(kTransformParamCenter);
            KnobDouble* center = dynamic_cast<KnobDouble*>( centerKnob.get() );
            if ( center && !followItemExpressions(centerKnob, _imp->cloneCenter) ) {
                center->clone( _imp->cloneCenter.get() );
            }
        } else if (knob == _imp->cloneFilter) {
            KnobIPtr filterKnob = _imp->effectNode->getKnobByName(kTransformParamFilter);
            KnobChoice* filter = dynamic_cast<KnobChoice*>( filterKnob.get() );
            if ( filter && !followItemExpressions(filterKnob, _imp->cloneFilter) ) {
                filter->clone( _imp->cloneFilter.get() );
            }
        } else if (knob == _imp->cloneBlackOutside) {
            KnobIPtr boKnob = _imp->effectNode->getKnobByName(kTransformParamBlackOutside);
            KnobBool* bo = dynamic_cast<KnobBool*>( boKnob.get() );
            if ( bo && !followItemExpressions(boKnob, _imp->cloneBlackOutside) ) {
                bo->clone( _imp->cloneBlackOutside.get() );
            }
        } else if (knob == _imp->cloneDownscaleFiltering) {
            copyCloneDownscaleFiltering(*_imp->cloneDownscaleFiltering, *_imp->effectNode);
        }
    }


    incrementNodesAge();
} // RotoDrawableItem::rotoKnobChanged

void
RotoDrawableItem::incrementNodesAge()
{
    if ( getContext()->getNode()->getApp()->getProject()->isLoadingProject() ) {
        return;
    }
    if (_imp->effectNode) {
        _imp->effectNode->incrementKnobsAge();
    }
    for (const NodePtr& node : getBlendNodes()) {
        if (node) {
            node->incrementKnobsAge();
        }
    }
    if (_imp->mergeNode) {
        _imp->mergeNode->incrementKnobsAge();
    }
    if (_imp->timeOffsetNode) {
        _imp->timeOffsetNode->incrementKnobsAge();
    }
    if (_imp->frameHoldNode) {
        _imp->frameHoldNode->incrementKnobsAge();
    }
    // The hash of the Roto node does not depend on these nodes (they are not its inputs): without a new age, the node
    // rendered by a script after a change of its shapes (made outside the viewer and the properties panel, which call
    // RotoContext::evaluateChange()) was the cached image of the previous render.
    NodePtr rotoNode = getContext()->getNode();
    if (rotoNode) {
        rotoNode->incrementKnobsAge();
    }
}

NodePtr
RotoDrawableItem::getEffectNode() const
{
    return _imp->effectNode;
}

NodePtr
RotoDrawableItem::getColorNode() const
{
    return _imp->colorNode;
}

NodePtr
RotoDrawableItem::getBlendNode() const
{
    return _imp->blendNode;
}

std::vector<NodePtr>
RotoDrawableItem::getBlendNodes() const
{
    std::vector<NodePtr> nodes;

    for (const NodePtr& node : { _imp->colorNode, _imp->blendNode, _imp->blendMaskNode, _imp->switchNode, _imp->strokeHoldNode }) {
        if (node) {
            nodes.push_back(node);
        }
    }

    return nodes;
}

NodePtr
RotoDrawableItem::getEffectOutputNode() const
{
    if ( _imp->strokeHoldNode && (_imp->strokeHoldNode->getInput(0) == _imp->effectNode) ) {
        return _imp->strokeHoldNode;
    }

    return _imp->effectNode;
}

NodePtr
RotoDrawableItem::refreshStrokeHold()
{
    // not the strokes whose source is the items below them (Blur, Sharpen, Smear, a Clone or Reveal from the
    // foreground): they read them at the sample times, blurred, as in the reference host (measured black-box: a Blur
    // stroke over a moving square blurs its blurred edge; a Clone of it from the foreground copies the blurred edge).
    // Dodge and Burn, which have no effect node (they merge with the items below), get no hold either.
    const RotoStrokeItem* isStroke = dynamic_cast<const RotoStrokeItem*>(this);
    const RotoStrokeType type = isStroke ? isStroke->getBrushType() : eRotoStrokeTypeSolid;
    const bool readsTheItemsBelow = (type == eRotoStrokeTypeBlur) || (type == eRotoStrokeTypeSharpen) ||
                                    (type == eRotoStrokeTypeSmear) ||
                                    ( ( (type == eRotoStrokeTypeClone) || (type == eRotoStrokeTypeReveal) ) &&
                                      (_imp->sourceColor->getValue() == 0) );
    const bool hold = isStroke && _imp->effectNode && (type != eRotoStrokeTypeEraser) && !readsTheItemsBelow &&
                      (getContext()->getMotionBlurMode() == eRotoMotionBlurModeGlobal);
    if (hold && !_imp->strokeHoldNode) {
        _imp->strokeHoldNode = createInternalNode(PLUGINID_NATRON_RENDERTIMEHOLD, -1, "StrokeHold");
    }
    if (_imp->strokeHoldNode) {
        const NodePtr input = hold ? _imp->effectNode : NodePtr();
        if (_imp->strokeHoldNode->getInput(0) != input) {
            _imp->strokeHoldNode->disconnectInput(0);
            if (input) {
                _imp->strokeHoldNode->connectInputBase(input, 0);
            }
        }
    }

    return getEffectOutputNode();
}

NodePtr
RotoDrawableItem::getMergeNode() const
{
    return _imp->mergeNode;
}

NodePtr
RotoDrawableItem::getTimeOffsetNode() const
{
    return _imp->timeOffsetNode;
}

NodePtr
RotoDrawableItem::getFrameHoldNode() const
{
    return _imp->frameHoldNode;
}

void
RotoDrawableItem::refreshNodesConnections()
{
    RotoDrawableItem* previous = findPreviousInHierarchy();
    // the Bg input, through the RenderTimeHold node that holds it at the frame in the Global motion-blur mode
    NodePtr rotoPaintInput = getContext()->getTreeBackgroundNode();
    NodePtr upstreamNode = previous ? previous->getMergeNode() : rotoPaintInput;
    RotoStrokeItem* isStroke = dynamic_cast<RotoStrokeItem*>(this);
    RotoStrokeType type;

    if (isStroke) {
        type = isStroke->getBrushType();
    } else {
        type = eRotoStrokeTypeSolid;
    }

    if ( _imp->effectNode &&
         ( type != eRotoStrokeTypeEraser) ) {
        /*
           Tree for this effect goes like this:
                  Effect - <Optional Time Node>------- Reveal input (Reveal/Clone) or Upstream Node otherwise
                /
           Merge
           \--------------------------------------Upstream Node

         */

        NodePtr effectInput;
        if ( !_imp->timeOffsetNode ||
             clonesTheCurrentFrame( *_imp->timeOffset, *_imp->timeOffsetMode, _imp->natron25Brush->getValue() ) ) {
            effectInput = _imp->effectNode;
            if (_imp->timeOffsetNode) {
                // not in the tree: the source goes to the effect node (below)
                for (const NodePtr& timeNode : { _imp->timeOffsetNode, _imp->frameHoldNode }) {
                    if ( timeNode->getInput(0) ) {
                        timeNode->disconnectInput(0);
                    }
                }
            }
        } else {
            double timeOffsetMode_i = _imp->timeOffsetMode->getValue();
            if ( (timeOffsetMode_i == 0) && !isRelativeAnimatedTimeOffset(*_imp->timeOffset, *_imp->timeOffsetMode) ) {
                //relative
                effectInput = _imp->timeOffsetNode;
            } else {
                // absolute, or relative and animated (see copyCloneTimeOffset())
                effectInput = _imp->frameHoldNode;
            }
            if (_imp->effectNode->getInput(0) != effectInput) {
                _imp->effectNode->disconnectInput(0);
                _imp->effectNode->connectInputBase(effectInput, 0);
            }
        }
        /*
         * This case handles: Stroke, Blur, Sharpen, Smear, Clone
         *
         * A blending mode (multiply, min...: rotoBlendsColor()) of a shape or solid stroke changes the tree upstream
         * inside the item only, as in the reference host: (1 - a) B + a op(B, colour), on the four channels (the colour is opaque),
         * where a is the alpha of the item (with its opacity and feather), and B is unchanged outside. blendNode
         * computes op(B, colour), with B as its A input and the colour (colorNode) as its B input, as the reference
         * host orders them (its minus is B - colour, its overlay is that of B); the merge, masked by the item, copies
         * it. The merge of the other operators merges the item (premultiplied, A) with B.
         */
        // what the tree reads the effect from: in the Global motion-blur mode, a paint stroke's hold at the frame
        const NodePtr effectOutput = refreshStrokeHold();
        const OperatorTreeEnum tree = getOperatorTree();
        const bool blendColor = (tree == eOperatorTreeBlend);
        const bool mixed = (tree == eOperatorTreeMixed);
        if ( (blendColor || mixed) && !_imp->blendNode ) {
            createBlendNodes();
        }
        if ( mixed && !_imp->switchNode ) {
            createMixedOperatorNodes();
        }
        if (blendColor || mixed) {
            // The Source of the colour gives it its RoD (see createBlendNodes()): the effect node, which draws the
            // item, has the item's bounding box, so the colour and the blend work there only (#2442), also outside
            // the project format (#2449). Also for an item that covers the format: the image below may be smaller
            // than the item, and the colour would have no pixels where that image has none (#2902).
            if (_imp->colorNode->getInput(0) != effectOutput) {
                _imp->colorNode->disconnectInput(0);
                _imp->colorNode->connectInputBase(effectOutput, 0);
            }
            if (_imp->blendNode->getInput(0) != _imp->colorNode) {
                _imp->blendNode->disconnectInput(0);
                _imp->blendNode->connectInputBase(_imp->colorNode, 0); // B
            }
            if (_imp->blendNode->getInput(1) != upstreamNode) {
                _imp->blendNode->disconnectInput(1);
                if (upstreamNode) {
                    _imp->blendNode->connectInputBase(upstreamNode, 1); // A
                }
            }
        } else if (_imp->blendNode) {
            // no longer used: not an output of the tree upstream
            _imp->colorNode->disconnectInput(0);
            _imp->blendNode->disconnectInput(0);
            _imp->blendNode->disconnectInput(1);
        }
        if (mixed) {
            /*
             * An operator animated from blending modes to other operators (#2475): both trees, and the merge picks one
             * at each frame. blendMaskNode copies the blend (A) over the tree upstream (B) where the item is (masked
             * by it), as the merge of a blending mode does; switchNode gives the merge blendMaskNode at the frames of
             * a blending mode, where the merge copies it, and the item at the others, which the merge merges with the
             * operator of the frame (copyOperatorToNodes()).
             */
            const struct
            {
                const NodePtr& node;
                int input;
                const NodePtr& source;
            } connections[] = {
                { _imp->blendMaskNode, 0, upstreamNode }, // B
                { _imp->blendMaskNode, 1, _imp->blendNode }, // A
                { _imp->switchNode, 0, effectOutput }, // the other operators
                { _imp->switchNode, 1, _imp->blendMaskNode }, // the blending modes
            };
            for (const auto& c : connections) {
                if (c.node->getInput(c.input) != c.source) {
                    c.node->disconnectInput(c.input);
                    if (c.source) {
                        c.node->connectInputBase(c.source, c.input);
                    }
                }
            }
            const int maskInput = getMaskInputIndex(*_imp->blendMaskNode);
            const NodePtr mask = getContext()->getNode();
            if ( (maskInput >= 0) && (_imp->blendMaskNode->getInput(maskInput) != mask) ) {
                _imp->blendMaskNode->disconnectInput(maskInput);
                _imp->blendMaskNode->connectInputBase(mask, maskInput); // the item, rendered by the RotoContext
            }
        } else if (_imp->switchNode) {
            disconnectMixedOperatorNodes(*_imp->blendMaskNode, *_imp->switchNode);
        }
        copyOperatorToNodes();
        const NodePtr aInput = mixed ? _imp->switchNode : blendColor ? _imp->blendNode : effectOutput;
        if (_imp->mergeNode->getInput(1) != aInput) {
            _imp->mergeNode->disconnectInput(1);
            _imp->mergeNode->connectInputBase(aInput, 1); // A
        }
        if (type == eRotoStrokeTypeSolid) {
            // (mixed: blendMaskNode is masked instead)
            const int maskInput = getMaskInputIndex(*_imp->mergeNode);
            const NodePtr mask = blendColor ? getContext()->getNode() : NodePtr();
            if ( (maskInput >= 0) && (_imp->mergeNode->getInput(maskInput) != mask) ) {
                _imp->mergeNode->disconnectInput(maskInput);
                if (mask) {
                    _imp->mergeNode->connectInputBase(mask, maskInput); // the item, rendered by the RotoContext
                }
            }
        }

        if (_imp->mergeNode->getInput(0) != upstreamNode) {
            _imp->mergeNode->disconnectInput(0);
            if (upstreamNode) {
                _imp->mergeNode->connectInputBase(upstreamNode, 0); // B
            }
        }


        int reveal_i = _imp->sourceColor->getValue();
        NodePtr revealInput;
        bool shouldUseUpstreamForReveal = true;
        if ( ( (type == eRotoStrokeTypeReveal) ||
               ( type == eRotoStrokeTypeClone) ) && ( reveal_i > 0) ) {
            shouldUseUpstreamForReveal = false;
            revealInput = getContext()->getNode()->getInput(reveal_i - 1);
        }
        if (!revealInput && shouldUseUpstreamForReveal) {
            if (type != eRotoStrokeTypeSolid) {
                revealInput = upstreamNode;
            }
        }

        if (revealInput) {
            if (effectInput->getInput(0) != revealInput) {
                effectInput->disconnectInput(0);
                effectInput->connectInputBase(revealInput, 0);
            }
        } else {
            if ( effectInput->getInput(0) ) {
                effectInput->disconnectInput(0);
            }
        }
    } else {
        assert(type == eRotoStrokeTypeEraser ||
               type == eRotoStrokeTypeDodge ||
               type == eRotoStrokeTypeBurn);


        if (type == eRotoStrokeTypeEraser) {
            /*
               Tree for this effect goes like this:
                    Constant or RotoPaint bg input
                    /
               Merge
               \--------------------Upstream Node

             */


            NodePtr eraserInput = rotoPaintInput ? rotoPaintInput : _imp->effectNode;
            if (_imp->mergeNode->getInput(1) != eraserInput) {
                _imp->mergeNode->disconnectInput(1);
                if (eraserInput) {
                    _imp->mergeNode->connectInputBase(eraserInput, 1); // A
                }
            }


            if (_imp->mergeNode->getInput(0) != upstreamNode) {
                _imp->mergeNode->disconnectInput(0);
                if (upstreamNode) {
                    _imp->mergeNode->connectInputBase(upstreamNode, 0); // B
                }
            }
        }  else if ( (type == eRotoStrokeTypeDodge) || (type == eRotoStrokeTypeBurn) ) {
            /*
               Tree for this effect goes like this:
                            Upstream Node
                            /
               Merge (Dodge/Burn)
                            \Upstream Node

             */


            if (_imp->mergeNode->getInput(1) != upstreamNode) {
                _imp->mergeNode->disconnectInput(1);
                if (upstreamNode) {
                    _imp->mergeNode->connectInputBase(upstreamNode, 1); // A
                }
            }


            if (_imp->mergeNode->getInput(0) != upstreamNode) {
                _imp->mergeNode->disconnectInput(0);
                if (upstreamNode) {
                    _imp->mergeNode->connectInputBase(upstreamNode, 0); // B
                }
            }
        } else {
            //unhandled case
            assert(false);
        }
    } //if (_imp->effectNode &&  type != eRotoStrokeTypeEraser)
} // RotoDrawableItem::refreshNodesConnections

void
RotoDrawableItem::resetNodesThreadSafety()
{
    if (_imp->effectNode) {
        _imp->effectNode->revertToPluginThreadSafety();
    }
    for (const NodePtr& node : getBlendNodes()) {
        if (node) {
            node->revertToPluginThreadSafety();
        }
    }
    _imp->mergeNode->revertToPluginThreadSafety();
    if (_imp->timeOffsetNode) {
        _imp->timeOffsetNode->revertToPluginThreadSafety();
    }
    if (_imp->frameHoldNode) {
        _imp->frameHoldNode->revertToPluginThreadSafety();
    }
    getContext()->getNode()->revertToPluginThreadSafety();
}

void
RotoDrawableItem::clone(const RotoItem* other)
{
    const RotoDrawableItem* otherDrawable = dynamic_cast<const RotoDrawableItem*>(other);

    if (!otherDrawable) {
        return;
    }
    const std::list<KnobIPtr>& otherKnobs = otherDrawable->getKnobs();
    assert( otherKnobs.size() == _imp->knobs.size() );
    if ( otherKnobs.size() != _imp->knobs.size() ) {
        return;
    }
    std::list<KnobIPtr>::iterator it = _imp->knobs.begin();
    std::list<KnobIPtr>::const_iterator otherIt = otherKnobs.begin();
    for (; it != _imp->knobs.end(); ++it, ++otherIt) {
        (*it)->clone(*otherIt);
        // a brush option of the copy (paste, duplicate) doesn't get the keyframes of the original's (#2341)
        (*it)->dropKeyFramesIfNotAnimating();
    }
    {
        QMutexLocker l(&itemMutex);
        std::memcpy(_imp->overlayColor, otherDrawable->_imp->overlayColor, sizeof(double) * 4);
    }
    RotoItem::clone(other);
}

void
RotoDrawableItem::restoreSavedExpressions(const std::map<std::string, std::string>& oldNewScriptNamesMapping)
{
    std::list<std::pair<KnobIWPtr, KnobSerializationPtr> > saved;

    saved.swap(_imp->savedExpressions);
    for (std::list<std::pair<KnobIWPtr, KnobSerializationPtr> >::const_iterator it = saved.begin(); it != saved.end(); ++it) {
        const KnobIPtr knob = it->first.lock();
        if (knob) {
            it->second->restoreExpressions(knob, oldNewScriptNamesMapping);
        }
    }
    if ( !saved.empty() ) {
        refreshInternalNodesExpressions();
    }
}

void
RotoDrawableItem::refreshInternalNodesExpressions()
{
    if (_imp->colorNode) {
        copyColorToConstant(_imp->color, *_imp->colorNode);
    }
    const RotoStrokeItem* isStroke = dynamic_cast<const RotoStrokeItem*>(this);
    const RotoStrokeType type = isStroke ? isStroke->getBrushType() : eRotoStrokeTypeSolid;
    if ( _imp->effectNode && ( (type == eRotoStrokeTypeClone) || (type == eRotoStrokeTypeReveal) ) ) {
        copyCloneKnobsToTransform();
    } else if ( _imp->effectNode && ( (type == eRotoStrokeTypeBlur) || (type == eRotoStrokeTypeSharpen) ) ) {
        copyEffectToSize(*_imp->effectStrength, *_imp->effectNode);
    }
}

static void
serializeRotoKnob(const KnobIPtr & knob,
                  KnobSerialization* serialization)
{
    std::pair<int, KnobIPtr> master = knob->getMaster(0);

    if (master.second) {
        serialization->initialize(master.second);
    } else {
        serialization->initialize(knob);
    }
}

void
RotoDrawableItem::save(RotoItemSerialization *obj) const
{
    RotoDrawableItemSerialization* s = dynamic_cast<RotoDrawableItemSerialization*>(obj);

    assert(s);
    if (!s) {
        throw std::logic_error("RotoDrawableItem::save()");
    }
    for (std::list<KnobIPtr>::const_iterator it = _imp->knobs.begin(); it != _imp->knobs.end(); ++it) {
        KnobSerializationPtr k = std::make_shared<KnobSerialization>(*it);
        serializeRotoKnob( *it, k.get() );
        s->_knobs.push_back(k);
    }
    {
        QMutexLocker l(&itemMutex);
        std::memcpy(s->_overlayColor, _imp->overlayColor, sizeof(double) * 4);
    }
    RotoItem::save(obj);
}

void
RotoDrawableItem::load(const RotoItemSerialization &obj)
{
    RotoItem::load(obj);
    const RotoDrawableItemSerialization & s = dynamic_cast<const RotoDrawableItemSerialization &>(obj);

    bool hasNatron25Brush = false;
    bool hasDownscaleFiltering = false;
    for (std::list<KnobSerializationPtr>::const_iterator it = s._knobs.begin(); it != s._knobs.end(); ++it) {
        hasNatron25Brush = hasNatron25Brush || ( (*it)->getName() == kRotoBrushNatron25Param );
        hasDownscaleFiltering = hasDownscaleFiltering || ( (*it)->getName() == kRotoBrushDownscaleFilteringParam );
        for (std::list<KnobIPtr>::const_iterator it2 = _imp->knobs.begin(); it2 != _imp->knobs.end(); ++it2) {
            if ( (*it2)->getName() == (*it)->getName() ) {
                KnobSignalSlotHandlerPtr s = (*it2)->getSignalSlotHandler();
                s->blockSignals(true);
                // a menu by its saved option ID, as Node::loadKnob() restores it: the options of Downscale Filtering
                // are the Transform plug-in's, whose order may change (describeCloneDownscaleFiltering())
                KnobChoice* isChoice = dynamic_cast<KnobChoice*>( it2->get() );
                if ( !isChoice || !restoreChoiceByOptionID(*isChoice, **it) ) {
                    (*it2)->clone( (*it)->getKnob().get() );
                }
                // the brush options don't animate: no keyframes saved when a script set them (#2341)
                (*it2)->dropKeyFramesIfNotAnimating();
                s->blockSignals(false);
                // Its expressions, which may read other nodes, are restored once they all exist (Node::storeKnobsLinks()).
                // Not those of a project or copy of Natron 2.5 or earlier, which copied the expression of the node's
                // parameter into the selected items, where it was never evaluated nor loaded (#3156).
                if ( (*it)->hasLinksOrExpressions() && !isMakingNatron25Items( *getContext() ) ) {
                    _imp->savedExpressions.push_back( std::make_pair(KnobIWPtr(*it2), *it) );
                }
                break;
            }
        }
    }
    {
        QMutexLocker l(&itemMutex);
        std::memcpy(_imp->overlayColor, s._overlayColor, sizeof(double) * 4);
    }
    // A stroke of a file saved by Natron 2.5 or earlier (a project, a copy) has no Natron 2.5 brush parameter: it gets it
    // checked, so that it renders as it did (#2398); by a development version of 2.6, the default (unchecked). A saved
    // value is kept. Only here, for the saved strokes: strokes that a PyPlug makes are 2.6 strokes (Python can make
    // strokes since 2.6), whose PyPlug doesn't write the default value.
    if ( !hasNatron25Brush && dynamic_cast<RotoStrokeItem*>(this) && isMakingNatron25Items( *getContext() ) ) {
        KnobSignalSlotHandlerPtr handler = _imp->natron25Brush->getSignalSlotHandler();
        handler->blockSignals(true);
        _imp->natron25Brush->setValue(true);
        handler->blockSignals(false);
    }
    // Downscale Filtering of a Clone or Reveal stroke of a project saved by Natron 2.5 or earlier, which didn't have
    // it: Supersampling, the filtering of the Transform of Natron 2.5, so that a stroke that scales its source down
    // renders as it did (#2521); new strokes get the default of the Transform plug-in (Exact). Its Transform gets it
    // below.
    const RotoStrokeItem* stroke = dynamic_cast<const RotoStrokeItem*>(this);
    const bool clones = stroke && ( (stroke->getBrushType() == eRotoStrokeTypeClone) || (stroke->getBrushType() == eRotoStrokeTypeReveal) );
    if ( !hasDownscaleFiltering && clones && isMakingNatron25Items( *getContext() ) &&
         _imp->cloneDownscaleFiltering->hasOption_mt_safe(kTransformParamDownscaleFilteringOptionSupersampling) ) {
        KnobSignalSlotHandlerPtr handler = _imp->cloneDownscaleFiltering->getSignalSlotHandler();
        handler->blockSignals(true);
        _imp->cloneDownscaleFiltering->setValueFromID(kTransformParamDownscaleFilteringOptionSupersampling, 0);
        handler->blockSignals(false);
    }
    // A project saved before the fall-off curve existed has none: by Natron 2.5 or earlier, the item got the Natron 2.5
    // curve when it was made (see isMakingNatron25Items()); by a development version of 2.6, the default
    // (Linear). A saved curve, default or not, is kept. And from becomes minus in a 2.5 project.
    if ( convertsFromOfProjectOlderThan26(*this) ) {
        KnobSignalSlotHandlerPtr handler = _imp->compOperator->getSignalSlotHandler();
        handler->blockSignals(true);
        convertFromToMinus(*_imp->compOperator);
        handler->blockSignals(false);
    }

    RotoStrokeType type;
    RotoStrokeItem* isStroke = dynamic_cast<RotoStrokeItem*>(this);
    if (isStroke) {
        type = isStroke->getBrushType();
    } else {
        type = eRotoStrokeTypeSolid;
    }

    copyOperatorToNodes();

    if ( (type == eRotoStrokeTypeClone) || (type == eRotoStrokeTypeReveal) ) {
        copyCloneKnobsToTransform();

        // Natron 2.5 and earlier cloned frame t - offset for a Relative offset (#2416): a project saved by them keeps
        // its render, its offset negated. An animated offset has each keyframe negated: Natron 2.5 rendered it with
        // one offset (its TimeOffset node had the value at the current frame when the offset last changed, #2438),
        // the keyframes are followed at each frame.
        if ( (_imp->timeOffsetMode->getValue() == 0) && isMakingNatron25Items( *getContext() ) ) {
            KnobSignalSlotHandlerPtr handler = _imp->timeOffset->getSignalSlotHandler();
            handler->blockSignals(true);
            const CurvePtr curve = _imp->timeOffset->getCurve(ViewSpec::current(), 0);
            const KeyFrameSet keys = curve ? curve->getKeyFrames_mt_safe() : KeyFrameSet();
            for (const KeyFrame& k : keys) {
                _imp->timeOffset->setValueAtTime(k.getTime(), -(int)k.getValue(), ViewSpec::all(), 0);
            }
            if ( keys.empty() ) {
                _imp->timeOffset->setValue( -_imp->timeOffset->getValue() );
            }
            handler->blockSignals(false);
        }
        copyCloneTimeOffset(*_imp->timeOffset, *_imp->timeOffsetMode, *_imp->timeOffsetNode, *_imp->frameHoldNode);
    } else if (type == eRotoStrokeTypeBlur) {
        KnobIPtr knob = _imp->effectNode->getKnobByName(kBlurCImgParamSize);
        KnobDouble* isDbl = dynamic_cast<KnobDouble*>( knob.get() );
        if ( isDbl && _imp->natron25Brush->getValue() ) {
            // as Natron 2.5 loaded it: the effect in the horizontal size only, the vertical one left at its default
            isDbl->clone( _imp->effectStrength.get() );
        } else if (isDbl) {
            // the effect in both sizes of the blur, as when the stroke is made or its effect changes
            copyEffectToSize(*_imp->effectStrength, *_imp->effectNode);
        }
        setBlurBoundary( *_imp->effectNode, _imp->natron25Brush->getValue() );
    } else if (type == eRotoStrokeTypeSharpen) {
        setSharpenParams(*_imp->effectNode, *_imp->effectStrength);
    }
} // RotoDrawableItem::load

double
RotoDrawableItem::getRenderFrame(double time) const
{
    if ( !_imp->mergeNode || (getContext()->getMotionBlurMode() != eRotoMotionBlurModeGlobal) ) {
        return time;
    }
    const EffectInstancePtr merge = _imp->mergeNode->getEffectInstance();
    const ParallelRenderArgsPtr args = merge ? merge->getParallelRenderArgsTLS() : ParallelRenderArgsPtr();

    return args ? args->time : time;
}

bool
RotoDrawableItem::isActivated(double time) const
{
    // in the Global motion-blur mode, the lifetime is judged at the frame, not at the sample times
    return isActivatedAtFrame( getRenderFrame(time) );
}

bool
RotoDrawableItem::isActivatedAtFrame(double time) const
{
    if ( !isGloballyActivated() ) {
        return false;
    }
    try {
        // A parameter with an expression is read at time, which a render gives. Without one, without a time (at frame
        // 0, KnobHelper::getCurrentTime()), as Natron 2.5 read them: its projects render the same.
        const auto read = [time](KnobIntBase & knob) {
            return knob.getExpression(0).empty() ? knob.getValue() : knob.getValueAtTime(time);
        };
        RotoPaintItemLifeTimeTypeEnum lifetime = (RotoPaintItemLifeTimeTypeEnum)read(*_imp->lifeTime);
        switch (lifetime) {
        case eRotoPaintItemLifeTimeTypeAll: {
            return true;
        }
        case eRotoPaintItemLifeTimeTypeSingle: {
            return time == read(*_imp->lifeTimeFrame);
        }
        case eRotoPaintItemLifeTimeTypeFromStart: {
            return time <= read(*_imp->lifeTimeFrame);
        }
        case eRotoPaintItemLifeTimeTypeToEnd: {
            return time >= read(*_imp->lifeTimeFrame);
        }
        case eRotoPaintItemLifeTimeTypeCustom: {
            return _imp->activated->getValueAtTime(time);
        }
        }
    } catch (std::runtime_error&) {
    }
    return false;
}

void
RotoDrawableItem::setActivated(bool a,
                               double time)
{
    _imp->activated->setValueAtTime(time, a, ViewSpec::all(), 0);
    getContext()->onItemKnobChanged();
}

double
RotoDrawableItem::getOpacity(double time) const
{
    ///MT-safe thanks to Knob
    return _imp->opacity->getValueAtTime(time);
}

void
RotoDrawableItem::setOpacity(double o,
                             double time)
{
    _imp->opacity->setValueAtTime(time, o, ViewSpec::all(), 0);
    getContext()->onItemKnobChanged();
}

double
RotoDrawableItem::getFeatherDistance(double time) const
{
    ///MT-safe thanks to Knob
    return _imp->feather->getValueAtTime(time);
}

void
RotoDrawableItem::setFeatherDistance(double d,
                                     double time)
{
    _imp->feather->setValueAtTime(time, d, ViewSpec::all(), 0);
    getContext()->onItemKnobChanged();
}

int
RotoDrawableItem::getNumKeyframesFeatherDistance() const
{
    return _imp->feather->getKeyFramesCount(ViewSpec::current(), 0);
}

void
RotoDrawableItem::setFeatherFallOff(double f,
                                    double time)
{
    _imp->featherFallOff->setValueAtTime(time, f, ViewSpec::all(), 0);
    getContext()->onItemKnobChanged();
}

double
RotoDrawableItem::getFeatherFallOff(double time) const
{
    ///MT-safe thanks to Knob
    return _imp->featherFallOff->getValueAtTime(time);
}

RotoFeatherFallOffCurveEnum
RotoDrawableItem::getFeatherFallOffCurve(double time) const
{
    const int curve = _imp->featherFallOffCurve->getValueAtTime(time);

    if ( (curve < 0) || (curve > (int)eRotoFeatherFallOffCurveNatron25) ) {
        return eRotoFeatherFallOffCurveLinear;
    }

    return (RotoFeatherFallOffCurveEnum)curve;
}

bool
RotoDrawableItem::getInverted(double time) const
{
    ///MT-safe thanks to Knob
#ifdef NATRON_ROTO_INVERTIBLE
    if ( !canBeInverted() ) {
        return false;
    }

    return _imp->inverted->getValueAtTime(time);
#else
    Q_UNUSED(time);

    return false;
#endif
}

void
RotoDrawableItem::getColor(double time,
                           double* color) const
{
    color[0] = _imp->color->getValueAtTime(time, 0);
    color[1] = _imp->color->getValueAtTime(time, 1);
    color[2] = _imp->color->getValueAtTime(time, 2);
}

void
RotoDrawableItem::setColor(double time,
                           double r,
                           double g,
                           double b)
{
    _imp->color->setValueAtTime(time, r, ViewSpec::all(), 0);
    _imp->color->setValueAtTime(time, g, ViewSpec::all(), 1);
    _imp->color->setValueAtTime(time, b, ViewSpec::all(), 2);
    getContext()->onItemKnobChanged();
}

int
RotoDrawableItem::getCompositingOperator() const
{
    return _imp->compOperator->getValue();
}

void
RotoDrawableItem::setCompositingOperator(int op)
{
    _imp->compOperator->setValue( op);
}

std::string
RotoDrawableItem::getCompositingOperatorToolTip() const
{
    return _imp->compOperator->getHintToolTipFull();
}

void
RotoDrawableItem::getOverlayColor(double* color) const
{
    QMutexLocker l(&itemMutex);
    std::memcpy(color, _imp->overlayColor, sizeof(double) * 4);
}

void
RotoDrawableItem::setOverlayColor(const double *color)
{
    ///MT-safe: only called on the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    {
        QMutexLocker l(&itemMutex);
        std::memcpy(_imp->overlayColor, color, sizeof(double) * 4);
    }
    Q_EMIT overlayColorChanged();
}

KnobBoolPtr RotoDrawableItem::getActivatedKnob() const
{
    return _imp->activated;
}

KnobDoublePtr RotoDrawableItem::getFeatherKnob() const
{
    return _imp->feather;
}

KnobDoublePtr RotoDrawableItem::getFeatherFallOffKnob() const
{
    return _imp->featherFallOff;
}

KnobChoicePtr RotoDrawableItem::getFeatherFallOffCurveKnob() const
{
    return _imp->featherFallOffCurve;
}

KnobDoublePtr RotoDrawableItem::getOpacityKnob() const
{
    return _imp->opacity;
}

bool
RotoDrawableItem::canBeInverted() const
{
    // closed shapes only: the Inverted parameter of a paint stroke or an open shape (set from Python or from a
    // file) is ignored
    const Bezier* isBezier = dynamic_cast<const Bezier*>(this);

    return isBezier && !isBezier->isOpenBezier();
}

KnobBoolPtr RotoDrawableItem::getInvertedKnob() const
{
#ifdef NATRON_ROTO_INVERTIBLE

    return _imp->inverted;
#else

    return KnobBoolPtr();
#endif
}

KnobChoicePtr RotoDrawableItem::getOperatorKnob() const
{
    return _imp->compOperator;
}

bool
RotoDrawableItem::isOperatorAnimatedPerFrame() const
{
    // the curve of the operator, or of the panel's if the item is selected (its master)
    const CurvePtr curve = _imp->compOperator->getCurve(ViewSpec::current(), 0);

    return curve && curve->isAnimated();
}

RotoDrawableItem::OperatorTreeEnum
RotoDrawableItem::getOperatorTree() const
{
    const RotoStrokeItem* isStroke = dynamic_cast<const RotoStrokeItem*>(this);
    const bool solid = !isStroke || (isStroke->getBrushType() == eRotoStrokeTypeSolid);
    bool blends = false;
    bool others = false;

    if (solid) {
        const CurvePtr curve = _imp->compOperator->getCurve(ViewSpec::current(), 0);
        const KeyFrameSet keys = curve ? curve->getKeyFrames_mt_safe() : KeyFrameSet();
        for (const KeyFrame& k : keys) {
            ( rotoBlendsColor( (MergingFunctionEnum)(int)k.getValue() ) ? blends : others ) = true;
        }
        if ( keys.empty() ) {
            blends = rotoBlendsColor( (MergingFunctionEnum)getCompositingOperator() );
        }
    }

    return !blends ? eOperatorTreeItem : others ? eOperatorTreeMixed : eOperatorTreeBlend;
}

void
RotoDrawableItem::copyOperatorToNodes()
{
    const OperatorTreeEnum tree = getOperatorTree();
    const bool perFrame = isOperatorAnimatedPerFrame();

    if ( (tree != eOperatorTreeItem) && _imp->blendNode ) {
        copyOperatorToMerge(*_imp->compOperator, perFrame, *_imp->blendNode);
    }
    switch (tree) {
    case eOperatorTreeMixed:
        // the item merged with the operator of its frame, the blend copied at the frames of a blending mode
        copyOperatorToMerge(*_imp->compOperator, perFrame, *_imp->mergeNode, eBlendingKeysCopy);
        if (_imp->switchNode) {
            copyOperatorToSwitch(*_imp->compOperator, *_imp->switchNode);
        }
        break;
    case eOperatorTreeBlend:
        setMergeOperator( *_imp->mergeNode, Merge::getOperatorString(eMergeCopy) );
        break;
    case eOperatorTreeItem:
        copyOperatorToMerge(*_imp->compOperator, perFrame, *_imp->mergeNode);
        break;
    }
}

KnobColorPtr RotoDrawableItem::getColorKnob() const
{
    return _imp->color;
}

KnobDoublePtr
RotoDrawableItem::getBrushSizeKnob() const
{
    return _imp->brushSize;
}

KnobDoublePtr
RotoDrawableItem::getBrushHardnessKnob() const
{
    return _imp->brushHardness;
}

KnobDoublePtr
RotoDrawableItem::getBrushSpacingKnob() const
{
    return _imp->brushSpacing;
}

KnobDoublePtr
RotoDrawableItem::getOpenSplineWidthKnob() const
{
    return _imp->openSplineWidth;
}

KnobChoicePtr
RotoDrawableItem::getOpenSplineStartTypeKnob() const
{
    return _imp->openSplineStartType;
}

KnobChoicePtr
RotoDrawableItem::getOpenSplineEndTypeKnob() const
{
    return _imp->openSplineEndType;
}

KnobDoublePtr
RotoDrawableItem::getBrushEffectKnob() const
{
    return _imp->effectStrength;
}

KnobDoublePtr
RotoDrawableItem::getBrushVisiblePortionKnob() const
{
    return _imp->visiblePortion;
}

KnobBoolPtr
RotoDrawableItem::getPressureOpacityKnob() const
{
    return _imp->pressureOpacity;
}

KnobBoolPtr
RotoDrawableItem::getPressureSizeKnob() const
{
    return _imp->pressureSize;
}

KnobBoolPtr
RotoDrawableItem::getPressureHardnessKnob() const
{
    return _imp->pressureHardness;
}

KnobBoolPtr
RotoDrawableItem::getBuildupKnob() const
{
    return _imp->buildUp;
}

KnobBoolPtr
RotoDrawableItem::getNatron25BrushKnob() const
{
    return _imp->natron25Brush;
}

KnobIntPtr
RotoDrawableItem::getTimeOffsetKnob() const
{
    return _imp->timeOffset;
}

KnobChoicePtr
RotoDrawableItem::getTimeOffsetModeKnob() const
{
    return _imp->timeOffsetMode;
}

KnobChoicePtr
RotoDrawableItem::getBrushSourceTypeKnob() const
{
    return _imp->sourceColor;
}

KnobDoublePtr
RotoDrawableItem::getBrushCloneTranslateKnob() const
{
    return _imp->cloneTranslate;
}

KnobDoublePtr
RotoDrawableItem::getCenterKnob() const
{
    return _imp->center;
}

KnobChoicePtr
RotoDrawableItem::getLifeTimeKnob() const
{
    return _imp->lifeTime;
}

KnobIntPtr
RotoDrawableItem::getLifeTimeFrameKnob() const
{
    return _imp->lifeTimeFrame;
}

KnobBoolPtr
RotoDrawableItem::getMotionBlurOnKnob() const
{
    return _imp->motionBlurOn;
}

KnobDoublePtr
RotoDrawableItem::getMotionBlurSamplesKnob() const
{
    return _imp->motionBlur;
}

KnobDoublePtr
RotoDrawableItem::getMotionBlurShutterKnob() const
{
    return _imp->shutter;
}

KnobChoicePtr
RotoDrawableItem::getMotionBlurShutterOffsetKnob() const
{
    return _imp->shutterOffset;
}

KnobDoublePtr
RotoDrawableItem::getMotionBlurCustomShutterOffsetKnob() const
{
    return _imp->customOffset;
}

void
RotoDrawableItem::setKeyframeOnAllTransformParameters(double time)
{
    _imp->translate->setValueAtTime(time, _imp->translate->getValue(0), ViewSpec::all(), 0);
    _imp->translate->setValueAtTime(time, _imp->translate->getValue(1), ViewSpec::all(), 1);

    _imp->scale->setValueAtTime(time, _imp->scale->getValue(0), ViewSpec::all(), 0);
    _imp->scale->setValueAtTime(time, _imp->scale->getValue(1), ViewSpec::all(), 1);

    _imp->rotate->setValueAtTime(time, _imp->rotate->getValue(0), ViewSpec::all(), 0);

    _imp->skewX->setValueAtTime(time, _imp->skewX->getValue(0), ViewSpec::all(), 0);
    _imp->skewY->setValueAtTime(time, _imp->skewY->getValue(0), ViewSpec::all(), 0);
}

const std::list<KnobIPtr>&
RotoDrawableItem::getKnobs() const
{
    return _imp->knobs;
}

KnobIPtr
RotoDrawableItem::getKnobByName(const std::string& name) const
{
    for (std::list<KnobIPtr>::const_iterator it = _imp->knobs.begin(); it != _imp->knobs.end(); ++it) {
        if ( (*it)->getName() == name ) {
            return *it;
        }
    }

    return KnobIPtr();
}

void
RotoDrawableItem::getTransformAtTime(double time,
                                     Transform::Matrix3x3* matrix) const
{
    double tx = _imp->translate->getValueAtTime(time, 0);
    double ty = _imp->translate->getValueAtTime(time, 1);
    double sx = _imp->scale->getValueAtTime(time, 0);
    double sy = _imp->scaleUniform->getValueAtTime(time) ? sx : _imp->scale->getValueAtTime(time, 1);
    double skewX = _imp->skewX->getValueAtTime(time, 0);
    double skewY = _imp->skewY->getValueAtTime(time, 0);
    double rot = _imp->rotate->getValueAtTime(time, 0);

    rot = Transform::toRadians(rot);
    double centerX = _imp->center->getValueAtTime(time, 0);
    double centerY = _imp->center->getValueAtTime(time, 1);
    bool skewOrderYX = _imp->skewOrder->getValueAtTime(time) == 1;
    *matrix = Transform::matTransformCanonical(tx, ty, sx, sy, skewX, skewY, skewOrderYX, rot, centerX, centerY);

    Transform::Matrix3x3 extraMat;
    extraMat.a = _imp->extraMatrix->getValueAtTime(time, 0); extraMat.b = _imp->extraMatrix->getValueAtTime(time, 1); extraMat.c = _imp->extraMatrix->getValueAtTime(time, 2);
    extraMat.d = _imp->extraMatrix->getValueAtTime(time, 3); extraMat.e = _imp->extraMatrix->getValueAtTime(time, 4); extraMat.f = _imp->extraMatrix->getValueAtTime(time, 5);
    extraMat.g = _imp->extraMatrix->getValueAtTime(time, 6); extraMat.h = _imp->extraMatrix->getValueAtTime(time, 7); extraMat.i = _imp->extraMatrix->getValueAtTime(time, 8);
    *matrix = Transform::matMul(*matrix, extraMat);
}

/**
 * @brief Set the transform at the given time
 **/
void
RotoDrawableItem::setTransform(double time,
                               double tx,
                               double ty,
                               double sx,
                               double sy,
                               double centerX,
                               double centerY,
                               double rot,
                               double skewX,
                               double skewY)
{
    bool autoKeying = getContext()->isAutoKeyingEnabled();

    if (autoKeying) {
        _imp->translate->setValueAtTime(time, tx, ViewSpec::all(), 0);
        _imp->translate->setValueAtTime(time, ty, ViewSpec::all(), 1);

        _imp->scale->setValueAtTime(time, sx, ViewSpec::all(), 0);
        _imp->scale->setValueAtTime(time, sy, ViewSpec::all(), 1);

        _imp->center->setValueAtTime(time, centerX, ViewSpec::all(), 0);
        _imp->center->setValueAtTime(time, centerY, ViewSpec::all(), 1);

        _imp->rotate->setValueAtTime(time, rot, ViewSpec::all(), 0);

        _imp->skewX->setValueAtTime(time, skewX, ViewSpec::all(), 0);
        _imp->skewY->setValueAtTime(time, skewY, ViewSpec::all(), 0);
    } else {
        _imp->translate->setValue(tx, ViewSpec::all(), 0);
        _imp->translate->setValue(ty, ViewSpec::all(), 1);

        _imp->scale->setValue(sx, ViewSpec::all(), 0);
        _imp->scale->setValue(sy, ViewSpec::all(), 1);

        _imp->center->setValue(centerX, ViewSpec::all(), 0);
        _imp->center->setValue(centerY, ViewSpec::all(), 1);

        _imp->rotate->setValue(rot, ViewSpec::all(), 0);

        _imp->skewX->setValue(skewX, ViewSpec::all(), 0);
        _imp->skewY->setValue(skewY, ViewSpec::all(), 0);
    }

    onTransformSet(time);
}

void
RotoDrawableItem::setExtraMatrix(bool setKeyframe,
                                 double time,
                                 const Transform::Matrix3x3& mat)
{
    const KnobChanges_RAII changes( _imp->extraMatrix->getHolder() );
    KnobDimensionsChange_RAII change(_imp->extraMatrix); // one change of the matrix, not one per coefficient
    if (setKeyframe) {
        _imp->extraMatrix->setValueAtTime(time, mat.a, ViewSpec::all(), 0); _imp->extraMatrix->setValueAtTime(time, mat.b, ViewSpec::all(), 1); _imp->extraMatrix->setValueAtTime(time, mat.c, ViewSpec::all(), 2);
        _imp->extraMatrix->setValueAtTime(time, mat.d, ViewSpec::all(), 3); _imp->extraMatrix->setValueAtTime(time, mat.e, ViewSpec::all(), 4); _imp->extraMatrix->setValueAtTime(time, mat.f, ViewSpec::all(), 5);
        _imp->extraMatrix->setValueAtTime(time, mat.g, ViewSpec::all(), 6); _imp->extraMatrix->setValueAtTime(time, mat.h, ViewSpec::all(), 7); _imp->extraMatrix->setValueAtTime(time, mat.i, ViewSpec::all(), 8);
    } else {
        _imp->extraMatrix->setValue(mat.a, ViewSpec::all(), 0); _imp->extraMatrix->setValue(mat.b, ViewSpec::all(), 1); _imp->extraMatrix->setValue(mat.c, ViewSpec::all(), 2);
        _imp->extraMatrix->setValue(mat.d, ViewSpec::all(), 3); _imp->extraMatrix->setValue(mat.e, ViewSpec::all(), 4); _imp->extraMatrix->setValue(mat.f, ViewSpec::all(), 5);
        _imp->extraMatrix->setValue(mat.g, ViewSpec::all(), 6); _imp->extraMatrix->setValue(mat.h, ViewSpec::all(), 7); _imp->extraMatrix->setValue(mat.i, ViewSpec::all(), 8);
    }
    change.end();
}

void
RotoDrawableItem::resetTransformCenter()
{
    double time = getContext()->getNode()->getApp()->getTimeLine()->currentFrame();
    // the shape at this frame, not the box that its motion blur sweeps over the shutter (#2400)
    const Bezier* isBezier = dynamic_cast<const Bezier*>(this);
    const RectD bbox = isBezier ? isBezier->getBoundingBoxAtFrame(time) : getBoundingBox(time);
    KnobDoublePtr centerKnob = _imp->center;

    const KnobChanges_RAII changes( centerKnob->getHolder() );

    std::pair<int, KnobIPtr> hasMaster = centerKnob->getMaster(0);
    if (hasMaster.second) {
        for (int i = 0; i < centerKnob->getDimension(); ++i) {
            dynamic_cast<KnobI*>( centerKnob.get() )->unSlave(i, false);
        }
    }
    dynamic_cast<KnobI*>( centerKnob.get() )->removeAnimation(ViewSpec::all(), 0);
    dynamic_cast<KnobI*>( centerKnob.get() )->removeAnimation(ViewSpec::all(), 1);
    centerKnob->setValues( (bbox.x1 + bbox.x2) / 2., (bbox.y1 + bbox.y2) / 2., ViewSpec::all(), eValueChangedReasonNatronInternalEdited );
    if (hasMaster.second) {
        for (int i = 0; i < centerKnob->getDimension(); ++i) {
            dynamic_cast<KnobI*>( centerKnob.get() )->slaveTo(i, hasMaster.second, i);
        }
    }
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_RotoDrawableItem.cpp"
