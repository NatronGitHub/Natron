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

#include "ViewerTabPrivate.h"

#include <algorithm>
#include <cassert>
#include <stdexcept>

#include <QDebug>

#include "Engine/EffectInstance.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/TimeLine.h"
#include "Engine/Transform.h"
#include "Engine/ViewIdx.h"
#include "Engine/ViewerInstance.h"

#include "Gui/ActionShortcuts.h"
#include "Gui/ChannelsComboBox.h"
#include "Gui/ClickableLabel.h"
#include "Gui/Gui.h"
#include "Gui/NodeGui.h"
#include "Gui/GuiAppInstance.h"
#include "Gui/ViewerTab.h"


NATRON_NAMESPACE_ENTER


ViewerTabPrivate::ViewerTabPrivate(ViewerTab* publicInterface,
                                   ViewerInstance* node)
    : publicInterface(publicInterface)
    , viewer(NULL)
    , viewerContainer(NULL)
    , viewerLayout(NULL)
    , viewerSubContainer(NULL)
    , viewerSubContainerLayout(NULL)
    , mainLayout(NULL)
    , firstSettingsRow(NULL)
    , secondSettingsRow(NULL)
    , firstRowLayout(NULL)
    , secondRowLayout(NULL)
    , layerChoice(NULL)
    , alphaChannelChoice(NULL)
    , viewerChannels(NULL)
    , viewerChannelsAutoswitchedToAlpha(false)
    , zoomCombobox(NULL)
    , syncViewerButton(NULL)
    , centerViewerButton(NULL)
    , clipToProjectFormatButton(NULL)
    , fullFrameProcessingButton(NULL)
    , enableViewerRoI(NULL)
    , refreshButton(NULL)
    , pauseButton(NULL)
    , iconRefreshOff()
    , iconRefreshOn()
    , activateRenderScale(NULL)
    , renderScaleActive(false)
    , renderScaleCombo(NULL)
    , firstInputLabel(NULL)
    , firstInputImage(NULL)
    , compositingOperatorLabel(NULL)
    , compositingOperator(NULL)
    , secondInputLabel(NULL)
    , secondInputImage(NULL)
    , toggleGainButton(NULL)
    , gainBox(NULL)
    , gainSlider(NULL)
    , lastFstopValue(0.)
    , autoContrast(NULL)
    , gammaBox(NULL)
    , lastGammaValue(1.)
    , toggleGammaButton(NULL)
    , gammaSlider(NULL)
    , viewerColorSpace(NULL)
    , checkerboardButton(NULL)
    , pickerButton(NULL)
    , viewsComboBox(NULL)
    , currentViewIndex(0)
    , currentViewMutex()
    , infoWidget()
    , playerButtonsContainer(0)
    , playerLayout(NULL)
    , currentFrameBox(NULL)
    , firstFrame_Button(NULL)
    , previousKeyFrame_Button(NULL)
    , play_Backward_Button(NULL)
    , previousFrame_Button(NULL)
    , nextFrame_Button(NULL)
    , play_Forward_Button(NULL)
    , nextKeyFrame_Button(NULL)
    , lastFrame_Button(NULL)
    , previousIncrement_Button(NULL)
    , incrementSpinBox(NULL)
    , nextIncrement_Button(NULL)
    , playbackMode_Button(NULL)
    , playBackInputButton(NULL)
    , playBackInputSpinbox(NULL)
    , playBackOutputButton(NULL)
    , playBackOutputSpinbox(NULL)
    , playbackModeMutex()
    , playbackMode(ePlaybackModeLoop)
    , tripleSyncButton(0)
    , canEditFpsBox(NULL)
    , canEditFpsLabel(NULL)
    , fpsLockedMutex()
    , fpsLocked(true)
    , fpsBox(NULL)
    , userFps(24)
    , turboButton(NULL)
    , timeLineGui(NULL)
    , nodesContext()
    , currentNodeContext()
    , inputNamesMap()
    , compOperatorMutex()
    , compOperator(eViewerCompositingOperatorNone)
    , compOperatorPrevious(eViewerCompositingOperatorWipeUnder)
    , viewerNode(node)
    , visibleToolbarsMutex()
    , infobarVisible(true)
    , playerVisible(true)
    , timelineVisible(true)
    , leftToolbarVisible(true)
    , rightToolbarVisible(true)
    , topToolbarVisible(true)
    , isFileDialogViewer(false)
    , checkerboardMutex()
    , checkerboardEnabled(false)
    , fpsMutex()
    , fps(24.)
    , hasPenDown(false)
    , lastPenViewportPos()
    , lastPenPos()
    , lastPenTimestamp(0.)
    , lastPenModifiers(eKeyboardModifierNone)
    , sendingPenUp(false)
    , hasCaughtPenMotionWhileDragging(false)
    , draftRenderByDrag(false)
    , holdsRenders(false)
    , heldNodes()
    , overlaysFocused(false)
    , focusedOverlays()
    , loseFocusOnPenUp(false)
    , focusLostDuringDialog(false)
    , penMotionDue(false)
    , focusTracker(NULL)
{
    infoWidget[0] = infoWidget[1] = NULL;
}

bool
ViewerTabPrivate::endHoldingRenders()
{
    std::set<NodeWPtr, std::owner_less<NodeWPtr> > nodes;

    holdsRenders = false;
    nodes.swap(heldNodes);
    for (const NodeWPtr& weakNode : nodes) {
        const NodePtr node = weakNode.lock();
        const EffectInstancePtr effect = node ? node->getEffectInstance() : EffectInstancePtr();
        if (effect) { // (null once the node is destroyed)
            node->refreshPreviewsRecursivelyDownstream( effect->getCurrentTime() );
        }
    }

    return !nodes.empty();
}

#ifdef NATRON_TRANSFORM_AFFECTS_OVERLAYS
// The search of getOverlayTransform() and getTimeTransform(). visited: the nodes already visited. Without it, a
// node reached through several paths is searched once per path, and the number of paths doubles at each node
// whose inputs meet again upstream.
static bool
getOverlayTransformRecursive(double time,
                             ViewIdx view,
                             const NodePtr& target,
                             EffectInstance* currentNode,
                             Transform::Matrix3x3* transform,
                             std::set<EffectInstance*>* visited)
{
    if (!currentNode) {
        // (as getTimeTransformRecursive(): e.g. the viewer's node, gone before its tab)
        return false;
    }
    EffectInstance* targetNode = target->getEffectInstance().get();
    NodeGroup* isGroupNode = dynamic_cast<NodeGroup*>(targetNode);
    if (isGroupNode) {
        NodePtr output = isGroupNode->getOutputNodeInput(false);
        if (!output) {
            // nothing is connected to the Output node, or to the group input it leads to: the group is not
            // on the path of this viewer (e.g. an unconnected Group with a point interact, #1526)
            return false;
        }
        return getOverlayTransformRecursive(time, view, output, currentNode, transform, visited);
    }
    if ( currentNode == targetNode  ) {
        return true;
    }
    // A node already visited is either being searched (impossible without a cycle, which connections refuse,
    // #2233) or failed: the time and the view are the same for the whole search, so it fails on every path.
    if ( !visited->insert(currentNode).second ) {
        return false;
    }
    EffectInstancePtr input;
    StatusEnum stat = eStatusReplyDefault;
    Transform::Matrix3x3 mat;
    // call getTransform even of effects that claim not to support it, because it may still return
    // a transform to apply to the overlays (eg for Reformat).
    // If transform is not implemented, it should return eStatusReplyDefault:
    // http://openfx.sourceforge.net/Documentation/1.4/ofxProgrammingReference.html#mainEntryPoint
    // "the value kOfxStatReplyDefault is returned if the plug-in does not trap the action"
    if ( !currentNode->getNode()->isNodeDisabled() /*&& currentNode->getNode()->getCurrentCanTransform()*/ ) {
        // Always use draft mode to draw overlay (so that transforms are applied,
        // even in case of motion blur, see Transform3x3Plugin::getTransform() )
        stat = currentNode->getTransform_public(time, RenderScale::identity, /*draftRender=*/true, view, &input, &mat);
    }
    if (stat == eStatusFailed) {
        return false;
    } else if (stat == eStatusReplyDefault) {
        //No transfo matrix found, pass to the input...

        ///Test all inputs recursively, going from last to first, preferring non optional inputs.
        std::list<EffectInstance*> nonOptionalInputs;
        std::list<EffectInstance*> optionalInputs;
        int maxInp = currentNode->getNInputs();

        ///We cycle in reverse by default. It should be a setting of the application.
        ///In this case it will return input B instead of input A of a merge for example.
        for (int i = maxInp - 1; i >= 0; --i) {
            EffectInstancePtr inp = currentNode->getInput(i);
            bool optional = currentNode->isInputOptional(i);
            if (inp) {
                if (optional) {
                    optionalInputs.push_back( inp.get() );
                } else {
                    nonOptionalInputs.push_back( inp.get() );
                }
            }
        }

        if ( nonOptionalInputs.empty() && optionalInputs.empty() ) {
            return false;
        }

        ///Cycle through all non optional inputs first
        for (std::list<EffectInstance*> ::iterator it = nonOptionalInputs.begin(); it != nonOptionalInputs.end(); ++it) {
            mat = Transform::Matrix3x3(1, 0, 0, 0, 1, 0, 0, 0, 1);
            bool isOk = getOverlayTransformRecursive(time, view, target, *it, &mat, visited);
            if (isOk) {
                *transform = Transform::matMul(*transform, mat);

                return true;
            }
        }

        ///Cycle through optional inputs...
        for (std::list<EffectInstance*> ::iterator it = optionalInputs.begin(); it != optionalInputs.end(); ++it) {
            mat = Transform::Matrix3x3(1, 0, 0, 0, 1, 0, 0, 0, 1);
            bool isOk = getOverlayTransformRecursive(time, view, target, *it, &mat, visited);
            if (isOk) {
                *transform = Transform::matMul(*transform, mat);

                return true;
            }
        }

        return false;
    } else {
        assert(input);
        double par = input->getAspectRatio(-1);

        //The mat is in pixel coordinates, though
        mat = Transform::matMul(Transform::matPixelToCanonical(par, 1, 1, false), mat);
        mat = Transform::matMul( mat, Transform::matCanonicalToPixel(par, 1, 1, false) );
        *transform = Transform::matMul(*transform, mat);
        bool isOk = getOverlayTransformRecursive(time, view, target, input.get(), transform, visited);

        return isOk;
    }

    return false;
} // getOverlayTransformRecursive

bool
ViewerTabPrivate::getOverlayTransform(double time,
                                      ViewIdx view,
                                      const NodePtr& target,
                                      EffectInstance* currentNode,
                                      Transform::Matrix3x3* transform) const
{
    std::set<EffectInstance*> visited;

    return getOverlayTransformRecursive(time, view, target, currentNode, transform, &visited);
}

// The time at which the node reads its input inputNb at inTime, for the overlays upstream. A node that is an identity
// passes its input through at its identity time: that is where its output comes from, whatever frames it says it
// needs, which are only what its render action would read ("If the effect does not need to process any pixels, it
// should set the value of the kOfxPropName to the clip that the host should us as the output instead, and the
// kOfxPropTime property on outArgs to be the time at which the frame should be fetched from a clip",
// kOfxImageEffectActionIsIdentity, ofxImageEffect.h, OFX 1.5.1 and main). A plug-in whose two answers disagree (e.g.
// FrameBlend of openfx-misc with a range of one frame gave the time asked as its identity time) drew the overlays
// upstream at the first frame needed, not at the frame shown (#254). Otherwise, the first frame needed. Both are asked
// for view, the view that the viewer shows, at scale 1 (the overlays are drawn in canonical coordinates, whatever the
// proxy level of the viewer).
static double
transformTimeForNode(EffectInstance* currentNode,
                     int inputNb,
                     double inTime,
                     ViewIdx view)
{
    U64 nodeHash = currentNode->getHash();
    {
        double identityTime = inTime;
        ViewIdx identityView(0);
        int identityInputNb = -1;
        bool identity = false;
        try {
            // the question of a render of the whole image (EffectInstance::renderRoI()): its region of definition
            RectD rod;
            bool isProjectFormat = false;
            if ( currentNode->getRegionOfDefinition_public(nodeHash, inTime, RenderScale::identity, view, &rod, &isProjectFormat) != eStatusFailed ) {
                const RectI pixelRod = rod.toPixelEnclosing( 0, currentNode->getAspectRatio(-1) );
                identity = currentNode->isIdentity_public(true, nodeHash, inTime, RenderScale::identity, pixelRod, view,
                                                          &identityTime, &identityView, &identityInputNb);
            }
        } catch (...) {
            identity = false;
        }
        if (identity) {
            if (identityInputNb == inputNb) {
                return identityTime;
            } else if ( (identityInputNb == -2) && (identityTime != inTime) ) {
                // the node itself at another time: what it reads there
                inTime = identityTime;
            }
        }
    }
    FramesNeededMap framesNeeded = currentNode->getFramesNeeded_public(nodeHash, inTime, view, 0);
    FramesNeededMap::iterator foundInput0 = framesNeeded.find(inputNb /*input*/);

    if ( foundInput0 == framesNeeded.end() ) {
        return inTime;
    }

    // the frames of the input's view, else of its view 0 (the views of a plug-in that is not view aware)
    FrameRangesMap::iterator foundView0 = foundInput0->second.find(view);
    if ( foundView0 == foundInput0->second.end() ) {
        foundView0 = foundInput0->second.find( ViewIdx(0) );
    }
    if ( foundView0 == foundInput0->second.end() ) {
        return inTime;
    }

    if ( foundView0->second.empty() ) {
        return inTime;
    } else {
        return (foundView0->second.front().min);
    }
}

// See getOverlayTransformRecursive().
static bool
getTimeTransformRecursive(double time,
                          ViewIdx view,
                          const NodePtr& target,
                          EffectInstance* currentNode,
                          double *newTime,
                          std::set<EffectInstance*>* visited)
{
    if (!currentNode) {
        return false;
    }
    EffectInstance* targetNode = target->getEffectInstance().get();
    NodeGroup* isGroupNode = dynamic_cast<NodeGroup*>(targetNode);
    if (isGroupNode) {
        NodePtr output = isGroupNode->getOutputNodeInput(false);
        if (!output) {
            // nothing is connected to the Output node, or to the group input it leads to: the group is not
            // on the path of this viewer (e.g. an unconnected Group with a point interact, #1526)
            return false;
        }
        return getTimeTransformRecursive(time, view, output, currentNode, newTime, visited);
    }
    if ( currentNode == targetNode  ) {
        *newTime = time;

        return true;
    }
    // A node already visited is either being searched (impossible without a cycle, which connections refuse,
    // #2233) or failed: whether a node leads to the target does not depend on the time, so it fails on every path.
    if ( !visited->insert(currentNode).second ) {
        return false;
    }

    bool isDisabled = currentNode->getNode()->isNodeDisabled();


    ///Test all inputs recursively, going from last to first, preferring non optional inputs.
    std::list<int> nonOptionalInputs;
    std::list<int> optionalInputs;
    int maxInp = currentNode->getNInputs();

    ///We cycle in reverse by default. It should be a setting of the application.
    ///In this case it will return input B instead of input A of a merge for example.
    for (int i = maxInp - 1; i >= 0; --i) {
        bool optional = currentNode->isInputOptional(i);

        if (optional) {
            optionalInputs.push_back(i);
        } else {
            nonOptionalInputs.push_back(i);
        }

    }


    ///Cycle through all non optional inputs first
    for (std::list<int> ::iterator it = nonOptionalInputs.begin(); it != nonOptionalInputs.end(); ++it) {
        double inputTime;
        bool isOk = false;
        EffectInstancePtr input = currentNode->getInput(*it);
        if (input) {

            if ( !isDisabled ) {
                *newTime = transformTimeForNode(currentNode, *it, time, view);
            } else {
                *newTime = time;
            }
            isOk = getTimeTransformRecursive(*newTime, view, target, input.get(), &inputTime, visited);
        }
        if (isOk) {
            *newTime = inputTime;

            return true;
        }
    }

    ///Cycle through optional inputs...
    for (std::list<int> ::iterator it = optionalInputs.begin(); it != optionalInputs.end(); ++it) {
        double inputTime;
        bool isOk = false;
        EffectInstancePtr input = currentNode->getInput(*it);
        if (input) {
            if ( !isDisabled ) {
                *newTime = transformTimeForNode(currentNode, *it, time, view);
            } else {
                *newTime = time;
            }
            isOk = getTimeTransformRecursive(*newTime, view, target, input.get(), &inputTime, visited);
        }
        if (isOk) {
            *newTime = inputTime;

            return true;
        }
    }

    return false;
} // getTimeTransformRecursive

bool
ViewerTabPrivate::getTimeTransform(double time,
                                   ViewIdx view,
                                   const NodePtr& target,
                                   EffectInstance* currentNode,
                                   double *newTime) const
{
    std::set<EffectInstance*> visited;

    if ( !getTimeTransformRecursive(time, view, target, currentNode, newTime, &visited) ) {
        // the search wrote the times of the paths it tried (#2299)
        *newTime = time;

        return false;
    }

    return true;
}

#endif // ifdef NATRON_TRANSFORM_AFFECTS_OVERLAYS

void
ViewerTabPrivate::getComponentsAvailabel(std::set<ImagePlaneDesc>* comps) const
{
    int activeInputIdx[2];

    viewerNode->getActiveInputs(activeInputIdx[0], activeInputIdx[1]);
    EffectInstancePtr activeInput[2] = {EffectInstancePtr(), EffectInstancePtr()};
    double time = publicInterface->getGui()->getApp()->getTimeLine()->currentFrame();
    for (int i = 0; i < 2; ++i) {
        activeInput[i] = viewerNode->getInput(activeInputIdx[i]);
        if (activeInput[i]) {
            std::list<ImagePlaneDesc> compsAvailable;
            activeInput[i]->getAvailableLayers(time, ViewIdx(0), -1, &compsAvailable);
            for (std::list<ImagePlaneDesc>::iterator it = compsAvailable.begin(); it != compsAvailable.end(); ++it) {
                comps->insert(*it);
            }
        }
    }
}

std::list<ViewerTabPrivate::PluginViewerContext>::iterator
ViewerTabPrivate::findActiveNodeContextForPlugin(const std::string& pluginID)
{
    // Roto and RotoPaint are 2 different plug-ins but we don't want them at the same time in the viewer
    bool isRotoOrRotoPaint = pluginID == PLUGINID_NATRON_ROTO || pluginID == PLUGINID_NATRON_ROTOPAINT;
    for (std::list<PluginViewerContext>::iterator it = currentNodeContext.begin(); it != currentNodeContext.end(); ++it) {
        if (isRotoOrRotoPaint) {
            if (it->pluginID == PLUGINID_NATRON_ROTO || it->pluginID == PLUGINID_NATRON_ROTOPAINT) {
                return it;
            }
        } else {
            if (it->pluginID == pluginID) {
                return it;
            }
        }

    }

    return currentNodeContext.end();
}

bool
ViewerTabPrivate::hasInactiveNodeViewerContext(const NodePtr& node)
{
    std::list<ViewerTabPrivate::PluginViewerContext>::iterator found = findActiveNodeContextForPlugin( node->getPluginID() );

    if ( found == currentNodeContext.end() ) {
        return false;
    }
    NodeGuiPtr n = found->currentNode.lock();
    if (!n) {
        return false;
    }

    return n->getNode() != node;
}

bool
ViewerTabPrivate::overlayMayGetEvents(const NodePtr& node,
                                      bool keyAction) const
{
    // "An interact instance should be issued a gain focus action before any key or pen actions are issued"
    // (ofxInteracts.rst)
    EffectInstancePtr effect = node->getEffectInstance();
    if ( !effect || !effect->isOpenFX() || !effect->hasOverlay() ) {
        return true;
    }
    if ( !overlaysFocused && (keyAction || !loseFocusOnPenUp) ) {
        // the viewer lost the focus while a dialog showed, and the LoseFocus waits until it is gone
        // (ViewerTab::giveFocusToNewOverlaysNow()): no action until then. A drag during which the focus went keeps
        // its pen motions and its pen up, before its LoseFocus, but not the keys, which Natron passes to the viewer
        // from elsewhere (Gui::keyPressEvent()).
        return false;
    }

    return std::find_if( focusedOverlays.begin(), focusedOverlays.end(),
                         [&node](const NodeWPtr& w) { return w.lock() == node; } ) != focusedOverlays.end();
}

NATRON_NAMESPACE_EXIT
