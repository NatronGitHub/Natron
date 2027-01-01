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

#include "ViewerTab.h"
#include "ViewerTabPrivate.h"

#include <algorithm>
#include <cassert>
#include <stdexcept>

#include "Global/GLIncludes.h" //!<must be included before QGlWidget because of gl.h and glew.h

#include <QDebug>
#include <QCursor>
#include <QFile>
#include <QFileInfo>
#include <QPixmap>

GCC_DIAG_UNUSED_PRIVATE_FIELD_OFF
// /opt/local/include/QtGui/qmime.h:119:10: warning: private field 'type' is not used [-Wunused-private-field]
#include <QKeyEvent>
GCC_DIAG_UNUSED_PRIVATE_FIELD_ON

#include "Engine/EffectInstance.h"
#include "Engine/Node.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/ReadNode.h"
#include "Engine/Settings.h"
#include "Engine/TimeLine.h"
#include "Engine/KnobTypes.h"
#include "Engine/Transform.h"
#include "Engine/ViewIdx.h"
#include "Engine/ViewerInstance.h"
#include "Engine/WriteNode.h"

#include "Gui/Gui.h"
#include "Gui/GuiApplicationManager.h" // isKeybind
#include "Gui/GuiAppInstance.h"
#include "Gui/GuiTest.h" // focusWidget(), mouseButtons(), isActiveWindow()
#include "Gui/HostOverlay.h"
#include "Gui/KnobUndoCommand.h" // MultipleKnobEditsUndoCommand::beginOverlayGesture()
#include "Gui/NodeGui.h"
#include "Gui/QtEnumConvert.h"
#include "Gui/SpinBox.h"
#include "Gui/TimeLineGui.h"
#include "Gui/ViewerGL.h"


NATRON_NAMESPACE_ENTER

#ifdef NATRON_TRANSFORM_AFFECTS_OVERLAYS
//OpenGL is column-major for matrixes
static void
transformToOpenGLMatrix(const Transform::Matrix3x3& mat,
                        GLdouble* oglMat)
{
    oglMat[0] = mat.a; oglMat[4] = mat.b; oglMat[8]  = 0; oglMat[12] = mat.c;
    oglMat[1] = mat.d; oglMat[5] = mat.e; oglMat[9]  = 0; oglMat[13] = mat.f;
    oglMat[2] = 0;     oglMat[6] = 0;     oglMat[10] = 1; oglMat[14] = 0;
    oglMat[3] = mat.g; oglMat[7] = mat.h; oglMat[11] = 0; oglMat[15] = mat.i;
}

#endif

void
ViewerTab::drawOverlays(double time,
                        const RenderScale & renderScale) const
{
    NodePtr rotoPaintNode;
    RotoStrokeItemPtr curStroke;
    bool isDrawing;

    getGui()->getApp()->getActiveRotoDrawingStroke(&rotoPaintNode, &curStroke, &isDrawing);

    if ( !getGui() ||
         !getGui()->getApp() ||
         !_imp->viewer ||
         getGui()->getApp()->isClosing() ||
         isFileDialogViewer() ||
         (getGui()->isGUIFrozen() && !isDrawing) ) {
        return;
    }

    if ( getGui()->getApp()->isShowingDialog() ) {
        /*
           We may enter a situation where a plug-in called EffectInstance::message to show a dialog
           and would block the main thread until the user would click OK but Qt would request a paintGL() on the viewer
           because of focus changes. This would end-up in the interact draw action being called whilst the message() function
           did not yet return and may in some plug-ins cause deadlocks (happens in all Genarts Sapphire plug-ins).
         */
        return;
    }

    ViewIdx view = getCurrentView();
    NodesList nodes;
    getGui()->getNodesEntitledForOverlays(nodes);

    ///Draw overlays in reverse order of appearance so that the first (top) panel is drawn on top of everything else
    for (NodesList::reverse_iterator it = nodes.rbegin(); it != nodes.rend(); ++it) {
        NodeGuiPtr nodeUi = std::dynamic_pointer_cast<NodeGui>( (*it)->getNodeGui() );
        // the time of this node's overlay: that of the viewer, unless a node in between retimes it (not that of the
        // overlay drawn before it, #2299)
        double nodeTime = time;
#ifdef NATRON_TRANSFORM_AFFECTS_OVERLAYS
        if (!nodeUi) {
            continue;
        }
        bool ok = _imp->getTimeTransform(time, view, *it, getInternalNode(), &nodeTime);
        if (!ok && appPTR->getCurrentSettings()->viewerOverlaysPath()) {
            // overlay is not visible in current viewer, even though its parameter panel is open.
            continue;
        }
        //when retimed, modify the overlay color so it looks deemed to indicate that the user
        //cannot modify it
        nodeUi->setOverlayLocked(nodeTime != time);

        Transform::Matrix3x3 mat(1, 0, 0, 0, 1, 0, 0, 0, 1);
        ok = _imp->getOverlayTransform(nodeTime, view, *it, getInternalNode(), &mat);
        GLfloat oldMat[16];
        if (ok) {
            //Ok we've got a transform here, apply it to the OpenGL model view matrix

            GLdouble oglMat[16];
            transformToOpenGLMatrix(mat, oglMat);
            glMatrixMode(GL_MODELVIEW);
            glGetFloatv(GL_MODELVIEW_MATRIX, oldMat);
            glMultMatrixd(oglMat);
        }

#endif
        bool isInActiveViewerUI = _imp->hasInactiveNodeViewerContext(*it);
        if (!isInActiveViewerUI) {
            EffectInstancePtr effect = (*it)->getEffectInstance();
            assert(effect);
            // a draw during an action of the overlay (a pen-up that serves the events while it waits for a render,
            // RotoContext::evaluateNeatStrokeRender()) gives the action back its viewport, which may be another viewer
            OverlaySupport* const actionViewport =
                effect->isDoingInteractAction() ? effect->getCurrentViewportForOverlays() : NULL;
            effect->setCurrentViewportForOverlays_public(_imp->viewer);
            const bool testMode = appPTR->isTestMode();
            if ( testMode && nodeUi && nodeUi->getHostOverlay() ) {
                nodeUi->getHostOverlay()->clearDrawnParams();
            }
            effect->drawOverlay_public(nodeTime, renderScale, view);
            if (actionViewport) {
                effect->setCurrentViewportForOverlays_public(actionViewport);
            }
            if (testMode) {
                recordDrawnOverlays(*it, nodeUi, nodeTime);
            }
        }

#ifdef NATRON_TRANSFORM_AFFECTS_OVERLAYS
        if (ok) {
            glMatrixMode(GL_MODELVIEW);
            glLoadMatrixf(oldMat);
        }
#endif
    }
} // ViewerTab::drawOverlays

// What EffectInstance::drawOverlay_public() drew for node: the overlay of the effect, then the handles that the host
// overlay recorded
void
ViewerTab::recordDrawnOverlays(const NodePtr& node,
                               const NodeGuiPtr& nodeUi,
                               double time) const
{
    EffectInstancePtr effect = node->getEffectInstance();
    const std::string name = node->getFullyQualifiedName();

    // drawOverlay_public() calls drawOverlay() if the effect has an overlay or a host overlay; the overlay of a Roto
    // or RotoPaint node (its shapes and strokes) is drawn that way, without hasOverlay()
    if ( effect->hasOverlay() || ( node->getRotoContext() && node->hasHostOverlay() ) ) {
        DrawnOverlay o;
        o.node = name;
        o.kind = std::dynamic_pointer_cast<OfxEffectInstance>(effect) ? "ofx" : "node";
        o.time = time;
        _imp->drawnOverlays.push_back(o);
    }
    if ( nodeUi && nodeUi->getHostOverlay() ) {
        const std::list<std::string>& params = nodeUi->getHostOverlay()->getDrawnParams();
        for (std::list<std::string>::const_iterator it = params.begin(); it != params.end(); ++it) {
            DrawnOverlay o;
            o.node = name;
            o.kind = "host";
            o.param = *it;
            o.time = time;
            _imp->drawnOverlays.push_back(o);
        }
    }
}

const std::list<ViewerTab::DrawnOverlay>&
ViewerTab::getDrawnOverlays() const
{
    return _imp->drawnOverlays;
}

void
ViewerTab::clearDrawnOverlays()
{
    _imp->drawnOverlays.clear();
}

bool
ViewerTab::holdRenders(const NodePtr& node,
                       bool isPainting)
{
    // no button: a menu that the pen down opened took the pen up (the right-click menu of an overlay), no drag goes on
    if ( !_imp->holdsRenders || (GuiTest::mouseButtons() == Qt::NoButton) ) {
        return false;
    }
    if (isPainting) {
        // the render of a stroke shows the changes held back before it (the parameters set when the stroke was created)
        _imp->heldNodes.clear();

        return false;
    }
    _imp->heldNodes.insert(node);

    return true;
}

bool
ViewerTab::notifyOverlaysPenDown_internal(const NodePtr& node,
                                          const RenderScale & renderScale,
                                          PenType pen,
                                          const QPointF & viewportPos,
                                          const QPointF & pos,
                                          double pressure,
                                          double timestamp,
                                          KeyboardModifiers modifiers)
{
    QPointF transformPos;
    double time = getGui()->getApp()->getTimeLine()->currentFrame();
    ViewIdx view = getCurrentView();


#ifndef NATRON_TRANSFORM_AFFECTS_OVERLAYS
    transformPos = pos;
#else
    double transformedTime;
    bool ok = _imp->getTimeTransform(time, view, node, getInternalNode(), &transformedTime);
    if (ok) {
        /*
         * Do not allow interaction with retimed interacts otherwise the user may end up modifying keyframes at unexpected
         * (or invalid for floating point) frames, which may be confusing. Rather we indicate with the overlay color hint
         * that interact is not editable when it is retimed.
         */
        if (time != transformedTime) {
            return false;
        }
        time = transformedTime;
    }

    Transform::Matrix3x3 mat(1, 0, 0, 0, 1, 0, 0, 0, 1);
    ok = _imp->getOverlayTransform(time, view, node, getInternalNode(), &mat);
    if (!ok) {
        transformPos = pos;
    } else {
        mat = Transform::matInverse(mat);
        {
            Transform::Point3D p;
            p.x = pos.x();
            p.y = pos.y();
            p.z = 1;
            p = Transform::matApply(mat, p);
            if (p.z < 0) {
                // the transformed position has a negative z, don't send it
                return false;
            }
            transformPos.rx() = p.x / p.z;
            transformPos.ry() = p.y / p.z;
        }
    }
#endif

    bool isInActiveViewerUI = _imp->hasInactiveNodeViewerContext(node) ||
                              !_imp->overlayMayGetEvents(node); // an OFX interact: after GainFocus
    if (!isInActiveViewerUI) {
        EffectInstancePtr effect = node->getEffectInstance();
        assert(effect);
        effect->setCurrentViewportForOverlays_public(_imp->viewer);
        // the edits of the drag, until the pen up, make one undo command (#839)
        MultipleKnobEditsUndoCommand::beginOverlayGesture( effect.get() );
        bool didSmthing = effect->onOverlayPenDown_public(time, renderScale, view, viewportPos, transformPos, pressure, timestamp, pen, modifiers);
        if (!didSmthing) {
            MultipleKnobEditsUndoCommand::endOverlayGesture();
        }
        _imp->recordOverlayEvent(node, didSmthing);
        if (didSmthing) {
            //http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html
            // if the instance returns kOfxStatOK, the host should not pass the pen motion
            // to any other interactive object it may own that shares the same view.

            return true;
        }
    }


    return false;
} // ViewerTab::notifyOverlaysPenDown_internal

bool
ViewerTab::notifyOverlaysPenDown(const RenderScale & renderScale,
                                 PenType pen,
                                 const QPointF & viewportPos,
                                 const QPointF & pos,
                                 double pressure,
                                 double timestamp,
                                 KeyboardModifiers modifiers)
{
    if ( !getGui()->getApp() || getGui()->getApp()->isClosing() ) {
        return false;
    }

    if ( getGui()->getApp()->isShowingDialog() ) {
        /*
           We may enter a situation where a plug-in called EffectInstance::message to show a dialog
           and would block the main thread until the user would click OK but Qt would request a paintGL() on the viewer
           because of focus changes. This would end-up in the interact draw action being called whilst the message() function
           did not yet return and may in some plug-ins cause deadlocks (happens in all Genarts Sapphire plug-ins).
         */
        return false;
    }


    const int buttons = static_cast<int>( GuiTest::mouseButtons() );
    if ( _imp->hasPenDown && ( (buttons & (buttons - 1)) == 0 ) ) {
        // the pen up of the previous drag never reached the overlays (a dialog took it, and no FocusIn or
        // giveFocusToNewOverlaysNow() came since): it comes first. Not when this press is a second button pressed
        // during the drag (more than one button down): the drag goes on.
        sendPenUpPutOff(renderScale, _imp->focusLostDuringDialog || !_imp->overlaysFocused, false);
    }

    NodesList nodes;
    getGui()->getNodesEntitledForOverlays(nodes);
    giveFocusToNewOverlays(nodes, renderScale);
    if (_imp->penMotionDue) {
        // GainFocus came with this click (it gave the viewer the focus): a pen motion at its position first, with
        // the pen up, as when the pen comes there, so that a plug-in that picks its handle on a pen motion finds it.
        // Every overlay gets it, Natron's own and those that had the focus already: a pen-up motion at the pen's
        // position, as from the hover, so it changes nothing for them.
        notifyOverlaysPenMotion(renderScale, viewportPos, pos, 0., timestamp, modifiers);
    }

    _imp->hasPenDown = true;
    _imp->recordLastPen(viewportPos, pos, timestamp, modifiers);
    _imp->hasCaughtPenMotionWhileDragging = false;
    _imp->beginOverlayEvent();
    // before the overlays get the pen down, which may edit too (a point added to a shape); true already if this is a
    // second button pressed during the drag
    const bool wasHoldingRenders = _imp->holdsRenders;
    _imp->holdsRenders = wasHoldingRenders || appPTR->getCurrentSettings()->getRenderOnEditingFinishedOnly();

    ViewIdx view = getCurrentView();
    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
#ifdef NATRON_TRANSFORM_AFFECTS_OVERLAYS
        // (whether the node is upstream does not depend on the time; the time of the event is
        // notifyOverlaysPenDown_internal()'s, and timestamp, the time of the pen event, is not retimed, #2299)
        double nodeTime;
        bool ok = _imp->getTimeTransform(getGui()->getApp()->getTimeLine()->currentFrame(), view, *it, getInternalNode(), &nodeTime);
        if (!ok && appPTR->getCurrentSettings()->viewerOverlaysPath()) {
            // overlay is not visible in current viewer, even though its parameter panel is open.
            continue;
        }
#endif
        if ( notifyOverlaysPenDown_internal(*it, renderScale, pen, viewportPos, pos, pressure, timestamp, modifiers) ) {
            return true;
        }
    }
    if ( !wasHoldingRenders && _imp->endHoldingRenders() ) {
        // no overlay is dragged
        getGui()->renderAllViewers(true);
    }

    if (getGui()->getApp()->getOverlayRedrawRequestsCount() > 0) {
        getGui()->getApp()->redrawAllViewers();
    }
    getGui()->getApp()->clearOverlayRedrawRequests();

    return false;
}

bool
ViewerTab::notifyOverlaysPenDoubleClick(const RenderScale & renderScale,
                                        const QPointF & viewportPos,
                                        const QPointF & pos)
{
    if ( !getGui()->getApp() || getGui()->getApp()->isClosing() ) {
        return false;
    }

    NodesList nodes;
    getGui()->getNodesEntitledForOverlays(nodes);
    giveFocusToNewOverlays(nodes, renderScale);
    _imp->beginOverlayEvent();


    ViewIdx view = getCurrentView();
    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        QPointF transformPos;
        double time = getGui()->getApp()->getTimeLine()->currentFrame();
#ifndef NATRON_TRANSFORM_AFFECTS_OVERLAYS
        transformPos = pos;
#else
        double transformedTime;
        bool ok = _imp->getTimeTransform(time, view, *it, getInternalNode(), &transformedTime);
        if (!ok && appPTR->getCurrentSettings()->viewerOverlaysPath()) {
            // overlay is not visible in current viewer, even though its parameter panel is open.
            continue;
        }
        // a retimed overlay can't be edited, as for the other events (#2299)
        if (time != transformedTime) {
            continue;
        }

        Transform::Matrix3x3 mat(1, 0, 0, 0, 1, 0, 0, 0, 1);
        ok = _imp->getOverlayTransform(time, view, *it, getInternalNode(), &mat);
        if (!ok) {
            transformPos = pos;
        } else {
            mat = Transform::matInverse(mat);
            {
                Transform::Point3D p;
                p.x = pos.x();
                p.y = pos.y();
                p.z = 1;
                p = Transform::matApply(mat, p);
                if (p.z < 0) {
                    // the transformed position has a negative z, don't send it (to this overlay only)
                    continue;
                }
                transformPos.rx() = p.x / p.z;
                transformPos.ry() = p.y / p.z;
            }
        }
#endif

        bool isInActiveViewerUI = _imp->hasInactiveNodeViewerContext(*it) ||
                                  !_imp->overlayMayGetEvents(*it); // an OFX interact: after GainFocus
        if (!isInActiveViewerUI) {
            EffectInstancePtr effect = (*it)->getEffectInstance();
            assert(effect);
            effect->setCurrentViewportForOverlays_public(_imp->viewer);

            bool didSmthing = effect->onOverlayPenDoubleClicked_public(time, renderScale, view, viewportPos, transformPos);
            _imp->recordOverlayEvent(*it, didSmthing);
            if (didSmthing) {
                //http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html
                // if the instance returns kOfxStatOK, the host should not pass the pen motion
                // to any other interactive object it may own that shares the same view.

                return true;
            }
        }
    }

    return false;
} // ViewerTab::notifyOverlaysPenDoubleClick

bool
ViewerTab::notifyOverlaysPenMotion_internal(const NodePtr& node,
                                            const RenderScale & renderScale,
                                            const QPointF & viewportPos,
                                            const QPointF & pos,
                                            double pressure,
                                            double timestamp,
                                            KeyboardModifiers modifiers)
{
    double time = getGui()->getApp()->getTimeLine()->currentFrame();
    ViewIdx view = getCurrentView();

    QPointF transformPos;
#ifndef NATRON_TRANSFORM_AFFECTS_OVERLAYS
    transformPos = pos;
#else
    double transformedTime;
    bool ok = _imp->getTimeTransform(time, view, node, getInternalNode(), &transformedTime);
    if (!ok && appPTR->getCurrentSettings()->viewerOverlaysPath()) {
        // overlay is not visible in current viewer, even though its parameter panel is open.
        return false;
    }
    if (ok) {
        /*
         * Do not allow interaction with retimed interacts otherwise the user may end up modifying keyframes at unexpected
         * (or invalid for floating point) frames, which may be confusing. Rather we indicate with the overlay color hint
         * that interact is not editable when it is retimed.
         */
        if (time != transformedTime) {
            return false;
        }
        time = transformedTime;
    }


    Transform::Matrix3x3 mat(1, 0, 0, 0, 1, 0, 0, 0, 1);
    ok = _imp->getOverlayTransform(time, view, node, getInternalNode(), &mat);
    if (!ok) {
        transformPos = pos;
    } else {
        mat = Transform::matInverse(mat);
        {
            Transform::Point3D p;
            p.x = pos.x();
            p.y = pos.y();
            p.z = 1;
            p = Transform::matApply(mat, p);
            if (p.z < 0) {
                // the transformed position has a negative z, don't send it
                return false;
            }
            transformPos.rx() = p.x / p.z;
            transformPos.ry() = p.y / p.z;
        }
    }
#endif

    bool isInActiveViewerUI = _imp->hasInactiveNodeViewerContext(node) ||
                              !_imp->overlayMayGetEvents(node); // an OFX interact: after GainFocus
    if (!isInActiveViewerUI) {
        ///If we are dragging with mouse, set draft mode (not for roto though)
        if ( _imp->hasPenDown && !getGui()->isDraftRenderEnabled() ) {
            getGui()->setDraftRenderEnabled(true);
            _imp->draftRenderByDrag = true;
        }

        EffectInstancePtr effect = node->getEffectInstance();
        assert(effect);
        effect->setCurrentViewportForOverlays_public(_imp->viewer);
        bool didSmthing = effect->onOverlayPenMotion_public(time, renderScale, view, viewportPos, transformPos, pressure, timestamp, modifiers);
        _imp->recordOverlayEvent(node, didSmthing);
        if (didSmthing) {
            if (_imp->hasPenDown) {
                _imp->hasCaughtPenMotionWhileDragging = true;
            }

            //http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html
            // if the instance returns kOfxStatOK, the host should not pass the pen motion
            // to any other interactive object it may own that shares the same view.

            return true;
        }
    }

    return false;
} // ViewerTab::notifyOverlaysPenMotion_internal

bool
ViewerTab::notifyOverlaysPenMotion(const RenderScale & renderScale,
                                   const QPointF & viewportPos,
                                   const QPointF & pos,
                                   double pressure,
                                   double timestamp,
                                   KeyboardModifiers modifiers)
{
    bool didSomething = false;

    if ( !getGui()->getApp() || getGui()->getApp()->isClosing() ) {
        return false;
    }

    if ( getGui()->getApp()->isShowingDialog() ) {
        /*
           We may enter a situation where a plug-in called EffectInstance::message to show a dialog
           and would block the main thread until the user would click OK but Qt would request a paintGL() on the viewer
           because of focus changes. This would end-up in the interact draw action being called whilst the message() function
           did not yet return and may in some plug-ins cause deadlocks (happens in all Genarts Sapphire plug-ins).
         */
        return false;
    }

    if ( _imp->hasPenDown && (pressure <= 0.) ) {
        // a hover (ViewerGL passes the pressure 0 exactly when no button is down, for the mouse and the tablet) after
        // a drag whose pen up a dialog took, before giveFocusToNewOverlaysNow() or a FocusIn: that pen up first, at
        // the drag's last pen position
        didSomething = sendActionsPutOffByDialog(renderScale);
    }

    NodesList nodes;
    getGui()->getNodesEntitledForOverlays(nodes);
    giveFocusToNewOverlays(nodes, renderScale);
    _imp->penMotionDue = false;
    if (_imp->hasPenDown) {
        _imp->recordLastPen(viewportPos, pos, timestamp, modifiers);
    }
    _imp->beginOverlayEvent();

    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( notifyOverlaysPenMotion_internal(*it, renderScale, viewportPos, pos, pressure, timestamp, modifiers) ) {
            return true;
        }
    }

    if ( !didSomething && (getGui()->getApp()->getOverlayRedrawRequestsCount() > 0) ) {
        getGui()->getApp()->redrawAllViewers();
    }
    getGui()->getApp()->clearOverlayRedrawRequests();

    return didSomething;
}

bool
ViewerTab::getOverlayCursorFor(const NodePtr& node,
                               QCursor* cursor)
{
    EffectInstancePtr effect = node->getEffectInstance();
    if (!effect) {
        return false;
    }
    CursorEnum c;
    std::string image;
    int hx = 0, hy = 0;
    if ( !effect->getOverlayCursor(&c, &image, &hx, &hy) ) {
        return false;
    }
    if ( image.empty() ) {
        Qt::CursorShape shape;
        if ( !QtEnumConvert::toQtCursor(c, &shape) ) {
            return false;
        }
        *cursor = QCursor(shape);

        return true;
    }
    // "the file name, without any directory, of a PNG file in the Contents/Resources directory"
    QString name = QString::fromUtf8( image.c_str() );
    if ( name.contains( QLatin1Char('/') ) || name.contains( QLatin1Char('\\') ) ) {
        return false;
    }
    NodePtr resourcesNode = node;
    // The overlay of a Read/Write node is the one of its embedded reader/writer plug-in
    // (see ReadNode::getOverlayCursor): the image is in the resources of that plug-in.
    NodePtr embeddedNode;
    if ( ReadNode* isRead = dynamic_cast<ReadNode*>( effect.get() ) ) {
        embeddedNode = isRead->getEmbeddedReader();
    } else if ( WriteNode* isWrite = dynamic_cast<WriteNode*>( effect.get() ) ) {
        embeddedNode = isWrite->getEmbeddedWriter();
    }
    if (embeddedNode) {
        resourcesNode = embeddedNode;
    }
    QString resourcesPath = QString::fromUtf8( resourcesNode->getPluginResourcesPath().c_str() );
    if ( !resourcesPath.isEmpty() && !resourcesPath.endsWith( QLatin1Char('/') ) ) {
        resourcesPath += QLatin1Char('/');
    }
    QString filePath = resourcesPath + name;
    bool hiDpi = _imp->viewer->devicePixelRatioF() > 1.;
    QString key = filePath + QString::fromUtf8(hiDpi ? "@2x:" : ":") + QString::number(hx) + QLatin1Char(',') + QString::number(hy);
    // loading the PNG on every pen motion would be too slow: remember successes and failures
    std::map<QString, QCursor>::const_iterator found = _imp->overlayCursorCache.find(key);
    if ( found != _imp->overlayCursorCache.end() ) {
        *cursor = found->second;

        return true;
    }
    if ( _imp->overlayCursorFailures.count(key) ) {
        return false;
    }
    QPixmap pix;
    if (hiDpi) {
        QFileInfo fi(filePath);
        QString hiDpiPath = fi.path() + QLatin1Char('/') + fi.completeBaseName() + QString::fromUtf8("@2x.") + fi.suffix();
        if ( QFile::exists(hiDpiPath) && pix.load(hiDpiPath) ) {
            pix.setDevicePixelRatio(2.);
        }
    }
    if ( pix.isNull() && !pix.load(filePath) ) {
        _imp->overlayCursorFailures.insert(key);

        return false;
    }
    // the hot spot is in pixels of the 1x image
    *cursor = QCursor(pix, hx, hy);
    _imp->overlayCursorCache[key] = *cursor;

    return true;
}

bool
ViewerTab::getOverlaysCursor(QCursor* cursor)
{
    if ( !getGui() || !getGui()->getApp() || getGui()->getApp()->isClosing() ) {
        return false;
    }
    // only the overlays that received the last event: the one that caught it wins (even with
    // the default cursor), else the first non-default request in dispatch order
    NodePtr catcher = _imp->overlayEventCatcher.lock();
    if (catcher) {
        return getOverlayCursorFor(catcher, cursor);
    }
    for (std::list<NodeWPtr>::const_iterator it = _imp->overlayEventNodes.begin(); it != _imp->overlayEventNodes.end(); ++it) {
        NodePtr node = it->lock();
        if ( node && getOverlayCursorFor(node, cursor) ) {
            return true;
        }
    }

    return false;
}

bool
ViewerTab::notifyOverlaysPenUp(const RenderScale & renderScale,
                               const QPointF & viewportPos,
                               const QPointF & pos,
                               double pressure,
                               double timestamp,
                               KeyboardModifiers modifiers)
{
    if ( !getGui()->getApp() || getGui()->getApp()->isClosing() ) {
        _imp->hasPenDown = false;
        _imp->holdsRenders = false;
        _imp->heldNodes.clear();
        MultipleKnobEditsUndoCommand::endOverlayGesture();

        return false;
    }

    if ( getGui()->getApp()->isShowingDialog() ) {
        /*
           We may enter a situation where a plug-in called EffectInstance::message to show a dialog
           and would block the main thread until the user would click OK but Qt would request a paintGL() on the viewer
           because of focus changes. This would end-up in the interact draw action being called whilst the message() function
           did not yet return and may in some plug-ins cause deadlocks (happens in all Genarts Sapphire plug-ins).
           The overlays get this pen up, at its position, once the dialog is gone (sendActionsPutOffByDialog()), and
           the overlay undo gesture of the drag ends then.
         */
        if (_imp->hasPenDown) {
            _imp->recordLastPen(viewportPos, pos, timestamp, modifiers);
        }

        return false;
    }

    // the overlay drag ends with this function, once the pen up actions (which may edit too) are done
    struct EndOverlayGesture
    {
        ~EndOverlayGesture() { MultipleKnobEditsUndoCommand::endOverlayGesture(); }
    } endOverlayGesture;

    return sendOverlaysPenUp(renderScale, viewportPos, pos, pressure, timestamp, modifiers, false);
}

bool
ViewerTab::sendOverlaysPenUp(const RenderScale & renderScale,
                             const QPointF & viewportPos,
                             const QPointF & pos,
                             double pressure,
                             double timestamp,
                             KeyboardModifiers modifiers,
                             bool viewerRemoved)
{
    bool didSomething = false;
    // the actions below may give the focus, and take it from another viewer (takeFocusFromOtherViewers())
    struct SendingPenUp
    {
        explicit SendingPenUp(bool& flag) : _flag(flag), _previous(flag) { _flag = true; }

        ~SendingPenUp() { _flag = _previous; }

        SendingPenUp(const SendingPenUp&) = delete;
        SendingPenUp& operator=(const SendingPenUp&) = delete;

    private:
        bool& _flag;
        const bool _previous;
    } sendingPenUp(_imp->sendingPenUp);

    // the drag is over
    _imp->hasPenDown = false;

    // before the pen up actions: their edits render
    bool mustTriggerRender = _imp->endHoldingRenders();

    ///Reset draft
    _imp->draftRenderByDrag = false;
    if ( getGui()->isDraftRenderEnabled() ) {
        getGui()->setDraftRenderEnabled(false);
        mustTriggerRender |= _imp->hasCaughtPenMotionWhileDragging;
    }

    _imp->hasCaughtPenMotionWhileDragging = false;

    // the viewer is removed: its node may be gone already (ViewerGL::removeGUI() clears it before
    // Gui::removeViewerTab()), and the overlays are no longer on its path
    viewerRemoved = viewerRemoved || !getInternalNode();
    NodesList nodes;
    if (!viewerRemoved) {
        getGui()->getNodesEntitledForOverlays(nodes);
        didSomething |= giveFocusToNewOverlays(nodes, renderScale);
    } else {
        // the overlays that have the focus from this viewer get the pen up of its drag, at the untransformed position
        const std::list<NodeWPtr>& focused = _imp->focusedOverlays;
        for (std::list<NodeWPtr>::const_iterator it = focused.begin(); it != focused.end(); ++it) {
            NodePtr node = it->lock();
            if (node) {
                nodes.push_back(node);
            }
        }
    }
    _imp->beginOverlayEvent();

    double time = getGui()->getApp()->getTimeLine()->currentFrame();
    ViewIdx view = getCurrentView();

    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        QPointF transformPos;
#ifndef NATRON_TRANSFORM_AFFECTS_OVERLAYS
        transformPos = pos;
#else
        if (viewerRemoved) {
            transformPos = pos;
        } else {
            double transformedTime;
            bool ok = _imp->getTimeTransform(time, view, *it, getInternalNode(), &transformedTime);
            if ( !ok && appPTR->getCurrentSettings()->viewerOverlaysPath() ) {
                // overlay is not visible in current viewer, even though its parameter panel is open.
                continue;
            }
            /*
             * Do not allow interaction with retimed interacts otherwise the user may end up modifying keyframes at unexpected
             * (or invalid for floating point) frames, which may be confusing. Rather we indicate with the overlay color hint
             * that interact is not editable when it is retimed. The other overlays still get the event (#2299).
             */
            if (time != transformedTime) {
                continue;
            }

            Transform::Matrix3x3 mat(1, 0, 0, 0, 1, 0, 0, 0, 1);
            ok = _imp->getOverlayTransform(time, view, *it, getInternalNode(), &mat);
            if (!ok) {
                transformPos = pos;
            } else {
                mat = Transform::matInverse(mat);
                {
                    Transform::Point3D p;
                    p.x = pos.x();
                    p.y = pos.y();
                    p.z = 1;
                    p = Transform::matApply(mat, p);
                    if (p.z < 0) {
                        // the transformed position has a negative z, send it (because a penup may be necessary for a good execution of the plugin) but reverse z
                        p.z = - p.z;
                    }
                    transformPos.rx() = p.x / p.z;
                    transformPos.ry() = p.y / p.z;
                }
            }
        } // if (viewerRemoved) else
#endif

        bool isInActiveViewerUI = _imp->hasInactiveNodeViewerContext(*it) ||
                                  !_imp->overlayMayGetEvents(*it); // an OFX interact: after GainFocus
        if (!isInActiveViewerUI) {
            EffectInstancePtr effect = (*it)->getEffectInstance();
            assert(effect);
            effect->setCurrentViewportForOverlays_public(_imp->viewer);
            bool caught = effect->onOverlayPenUp_public(time, renderScale, view, viewportPos, transformPos, pressure, timestamp, modifiers);
            _imp->recordOverlayEvent(*it, caught);
            didSomething |= caught;
        }
    }

    if (_imp->loseFocusOnPenUp) {
        // the focus went during the drag (notifyOverlaysFocusLost()); the viewer that has it now gives it
        didSomething |= takeFocusFromOverlays(renderScale);
        getGui()->giveFocusToNewOverlaysLater();
    }

    if ( !mustTriggerRender && !didSomething && (getGui()->getApp()->getOverlayRedrawRequestsCount() > 0) ) {
        getGui()->getApp()->redrawAllViewers();
    }
    getGui()->getApp()->clearOverlayRedrawRequests();

    if (mustTriggerRender) {
        //We had draft enabled, or held back the renders, but penRelease didn't trigger any render, trigger one to
        //refresh the viewer (not a viewer being removed, #2875)
        getGui()->renderAllViewers(true, viewerRemoved ? this : nullptr);
    }


    return didSomething;
} // ViewerTab::sendOverlaysPenUp

bool
ViewerTab::checkNodeViewerContextShortcuts(const NodePtr& node,
                                           Qt::Key qKey,
                                           const Qt::KeyboardModifiers& mods)
{
    // Intercept plug-in defined shortcuts
    NodeViewerContextPtr context;

    for (std::list<ViewerTabPrivate::PluginViewerContext>::const_iterator it = _imp->currentNodeContext.begin(); it != _imp->currentNodeContext.end(); ++it) {
        NodeGuiPtr n = it->currentNode.lock();
        if (!n) {
            continue;
        }
        if (n->getNode() == node) {
            context = it->currentContext;
            break;
        }
    }

    // This is not an active node on the viewer ui, don't trigger any shortcuts
    if (!context) {
        return false;
    }

    EffectInstancePtr effect = node->getEffectInstance();
    assert(effect);
    const KnobsVec& knobs = effect->getKnobs();
    std::string pluginShortcutGroup;
    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        if ( (*it)->getInViewerContextHasShortcut() && !(*it)->getInViewerContextSecret() ) {
            if ( pluginShortcutGroup.empty() ) {
                pluginShortcutGroup = effect->getNode()->getPlugin()->getPluginShortcutGroup().toStdString();
            }
            if ( isKeybind(pluginShortcutGroup, (*it)->getName(), mods, qKey) ) {
                // This only works for groups and buttons, as defined in the spec
                KnobButton* isButton = dynamic_cast<KnobButton*>( it->get() );
                KnobGroup* isGrp = dynamic_cast<KnobGroup*>( it->get() );
                bool ret = false;
                // the edits that the plug-in answers with, while the key is held down, make one undo command
                const GestureAction_RAII action( effect.get() );

                if (isButton) {
                    if ( isButton->getIsCheckable() ) {
                        isButton->setValue(!isButton->getValue(), ViewSpec::all(), 0, eValueChangedReasonUserEdited, 0);

                        //Refresh the button state, because the setValue with reason eValueChangedReasonUserEdited will skip refreshing the UI
                        isButton->getSignalSlotHandler()->s_valueChanged(ViewSpec::all(), 0, eValueChangedReasonNatronGuiEdited);
                        ret = true;
                    } else {
                        ret = isButton->trigger();
                    }
                } else if (isGrp) {
                    // This can only be a toolbutton, notify the NodeViewerContext
                    context->onToolButtonShortcutPressed( QString::fromUtf8( isGrp->getName().c_str() ) );
                    ret = true;
                }

                return ret;
            }
        }
    }

    return false;
} // ViewerTab::checkNodeViewerContextShortcuts

bool
ViewerTab::notifyOverlaysKeyDown_internal(const NodePtr& node,
                                          const RenderScale & renderScale,
                                          Key k,
                                          KeyboardModifiers km,
                                          const QString& keyText,
                                          Qt::Key qKey,
                                          const Qt::KeyboardModifiers& mods)
{
    double time = getGui()->getApp()->getTimeLine()->currentFrame();
    ViewIdx view = getCurrentView();

#ifdef NATRON_TRANSFORM_AFFECTS_OVERLAYS
    double transformedTime;
    bool ok = _imp->getTimeTransform(time, ViewIdx(0), node, getInternalNode(), &transformedTime);
    if (!ok && appPTR->getCurrentSettings()->viewerOverlaysPath()) {
        // overlay is not visible in current viewer, even though its parameter panel is open.
        return false;
    }
    if (ok) {
        /*
         * Do not allow interaction with retimed interacts otherwise the user may end up modifying keyframes at unexpected
         * (or invalid for floating point) frames, which may be confusing. Rather we indicate with the overlay color hint
         * that interact is not editable when it is retimed.
         */
        if (time != transformedTime) {
            return false;
        }
        time = transformedTime;
    }
#endif

    bool isInActiveViewerUI = _imp->hasInactiveNodeViewerContext(node) ||
                              !_imp->overlayMayGetEvents(node, true); // an OFX interact: after GainFocus
    if (!isInActiveViewerUI) {
        EffectInstancePtr effect = node->getEffectInstance();
        assert(effect);
        effect->setCurrentViewportForOverlays_public(_imp->viewer);

        bool didSmthing = checkNodeViewerContextShortcuts(node, qKey, mods);

        if (!didSmthing) {
            didSmthing = effect->onOverlayKeyDown_public(time, renderScale, view, k, km, keyText);
            _imp->recordOverlayEvent(node, didSmthing);
        }
        if (didSmthing) {
            //http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html
            // if the instance returns kOfxStatOK, the host should not pass the pen motion
            // to any other interactive object it may own that shares the same view.

            return true;
        }
    }

    return false;
} // ViewerTab::notifyOverlaysKeyDown_internal

bool
ViewerTab::notifyOverlaysKeyDown(const RenderScale & renderScale,
                                 QKeyEvent* e)
{
    bool didSomething = false;
    GuiAppInstancePtr app = getGui()->getApp();

    if ( !app  || app->isClosing() ) {
        return false;
    }


    /*
       Modifiers key down/up should be passed to all active interacts always so that they can properly figure out
       whether they are up or down
     */
    bool isModifier = QtEnumConvert::isModifierKey( (Qt::Key)e->key() );
    Qt::Key qKey = (Qt::Key)e->key();
    Qt::KeyboardModifiers qMods = e->modifiers();
    Key natronKey = QtEnumConvert::fromQtKey(qKey, qMods);
    KeyboardModifiers natronMod = QtEnumConvert::fromQtModifiers(qMods);
    NodesList nodes;
    getGui()->getNodesEntitledForOverlays(nodes);
    giveFocusToNewOverlays(nodes, renderScale);
    _imp->beginOverlayEvent();

    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( !e->isAutoRepeat() ) {
            // the edits of a held key, until its key up, make one undo command
            MultipleKnobEditsUndoCommand::beginKeyGesture( (*it)->getEffectInstance().get(), qKey );
        }
        if ( notifyOverlaysKeyDown_internal(*it, renderScale, natronKey, natronMod, e->text(), qKey, qMods) ) {
            if (isModifier) {
                continue;
            }

            return true;
        }
    }

    if (!isModifier) {
        // The in-viewer shortcuts of a node without an overlay interact: Gui::getNodesEntitledForOverlays() leaves it
        // out (Node::shouldDrawOverlay() needs an overlay), so the loop above never looked them up. Only the shortcut
        // lookup runs here, under the other conditions of Node::shouldDrawOverlay(); overlay key and focus events
        // are unchanged.
        for (const ViewerTabPrivate::PluginViewerContext& context : _imp->currentNodeContext) {
            const NodeGuiPtr nodeGui = context.currentNode.lock();
            const NodePtr node = nodeGui ? nodeGui->getNode() : NodePtr();
            if ( !node || node->hasOverlay() || node->getRotoContext() || !node->isActivated() || node->isNodeDisabled() ||
                 node->getParentMultiInstance() || !node->isSettingsPanelVisible() || node->isSettingsPanelMinimized() ) {
                continue;
            }
            if ( !e->isAutoRepeat() ) {
                MultipleKnobEditsUndoCommand::beginKeyGesture( node->getEffectInstance().get(), qKey );
            }
            if ( checkNodeViewerContextShortcuts(node, qKey, qMods) ) {
                return true;
            }
        }
    }
    if ( !e->isAutoRepeat() ) {
        MultipleKnobEditsUndoCommand::endKeyGesture(qKey); // nothing caught the key
    }

    if (isModifier) {
        //Modifiers may not necessarily return true for plug-ins but may require a redraw
        app->queueRedrawForAllViewers();
    }

    if (app->getOverlayRedrawRequestsCount() > 0) {
        app->redrawAllViewers();
    }
    app->clearOverlayRedrawRequests();

    return didSomething;
} // ViewerTab::notifyOverlaysKeyDown

bool
ViewerTab::notifyOverlaysKeyUp(const RenderScale & renderScale,
                               QKeyEvent* e)
{
    bool didSomething = false;
    GuiAppInstancePtr app = getGui()->getApp();

    if ( !app || app->isClosing() ) {
        return false;
    }

    double time = getGui()->getApp()->getTimeLine()->currentFrame();
    ViewIdx view = getCurrentView();
    NodesList nodes;
    getGui()->getNodesEntitledForOverlays(nodes);
    giveFocusToNewOverlays(nodes, renderScale);
    _imp->beginOverlayEvent();
    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        EffectInstancePtr effect = (*it)->getEffectInstance();
        assert(effect);

#ifdef NATRON_TRANSFORM_AFFECTS_OVERLAYS
        double transformedTime;
        bool ok = _imp->getTimeTransform(time, ViewIdx(0), *it, getInternalNode(), &transformedTime);
        if (!ok && appPTR->getCurrentSettings()->viewerOverlaysPath()) {
            // overlay is not visible in current viewer, even though its parameter panel is open.
            continue;
        }
        /*
         * Do not allow interaction with retimed interacts otherwise the user may end up modifying keyframes at unexpected
         * (or invalid for floating point) frames, which may be confusing. Rather we indicate with the overlay color hint
         * that interact is not editable when it is retimed. The other overlays still get the event (#2299).
         */
        if (time != transformedTime) {
            continue;
        }
#endif


        bool isInActiveViewerUI = _imp->hasInactiveNodeViewerContext(*it) ||
                                  !_imp->overlayMayGetEvents(*it, true); // an OFX interact: after GainFocus
        if (!isInActiveViewerUI) {
            effect->setCurrentViewportForOverlays_public(_imp->viewer);
            bool caught = effect->onOverlayKeyUp_public( time, renderScale, view,
                                                         QtEnumConvert::fromQtKey( (Qt::Key)e->key(), e->modifiers() ), QtEnumConvert::fromQtModifiers( e->modifiers() ),
                                                         e->text() );
            _imp->recordOverlayEvent(*it, caught);
            didSomething |= caught;
        }
    }
    MultipleKnobEditsUndoCommand::endKeyGesture( e->key() );

    /*
       Do not catch the event if this is a modifier, let it propagate to the Gui
     */
    bool isModifier = QtEnumConvert::isModifierKey( (Qt::Key)e->key() );

    if (isModifier) {
        //Modifiers may not necessarily return true for plug-ins but may require a redraw
        app->queueRedrawForAllViewers();
    }

    if (app->getOverlayRedrawRequestsCount() > 0) {
        app->redrawAllViewers();
    }

    app->clearOverlayRedrawRequests();


    return didSomething;
} // ViewerTab::notifyOverlaysKeyUp

bool
ViewerTab::notifyOverlaysKeyRepeat_internal(const NodePtr& node,
                                            const RenderScale & renderScale,
                                            Key k,
                                            KeyboardModifiers km,
                                            const QString& keyText,
                                            Qt::Key qKey,
                                            const Qt::KeyboardModifiers& mods)
{
    ViewIdx view = getCurrentView();
    double time = getGui()->getApp()->getTimeLine()->currentFrame();

#ifdef NATRON_TRANSFORM_AFFECTS_OVERLAYS
    double transformedTime;
    bool ok = _imp->getTimeTransform(time, ViewIdx(0), node, getInternalNode(), &transformedTime);
    if (!ok && appPTR->getCurrentSettings()->viewerOverlaysPath()) {
        // overlay is not visible in current viewer, even though its parameter panel is open.
        return false;
    }
    if (ok) {
        /*
         * Do not allow interaction with retimed interacts otherwise the user may end up modifying keyframes at unexpected
         * (or invalid for floating point) frames, which may be confusing. Rather we indicate with the overlay color hint
         * that interact is not editable when it is retimed.
         */
        if (time != transformedTime) {
            return false;
        }
        time = transformedTime;
    }
#endif

    bool isInActiveViewerUI = _imp->hasInactiveNodeViewerContext(node) ||
                              !_imp->overlayMayGetEvents(node, true); // an OFX interact: after GainFocus
    if (!isInActiveViewerUI) {
        EffectInstancePtr effect = node->getEffectInstance();
        assert(effect);
        effect->setCurrentViewportForOverlays_public(_imp->viewer);

        bool didSmthing = checkNodeViewerContextShortcuts(node, qKey, mods);

        if (!didSmthing) {
            didSmthing = effect->onOverlayKeyRepeat_public(time, renderScale, view, k, km, keyText);
            _imp->recordOverlayEvent(node, didSmthing);
        }
        if (didSmthing) {
            //http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html
            // if the instance returns kOfxStatOK, the host should not pass the pen motion
            // to any other interactive object it may own that shares the same view.

            return true;
        }
    }


    return false;
}

bool
ViewerTab::notifyOverlaysKeyRepeat(const RenderScale & renderScale,
                                   QKeyEvent* e)
{
    if ( !getGui()->getApp() || getGui()->getApp()->isClosing() ) {
        return false;
    }

    Qt::Key qKey = (Qt::Key)e->key();
    Qt::KeyboardModifiers qMods = e->modifiers();
    Key natronKey = QtEnumConvert::fromQtKey(qKey, qMods);
    KeyboardModifiers natronMod = QtEnumConvert::fromQtModifiers( qMods );
    NodesList nodes;
    getGui()->getNodesEntitledForOverlays(nodes);
    giveFocusToNewOverlays(nodes, renderScale);
    _imp->beginOverlayEvent();

    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( notifyOverlaysKeyRepeat_internal(*it, renderScale, natronKey, natronMod, e->text(), qKey, qMods) ) {
            return true;
        }
    }

    if (getGui()->getApp()->getOverlayRedrawRequestsCount() > 0) {
        getGui()->getApp()->redrawAllViewers();
    }
    getGui()->getApp()->clearOverlayRedrawRequests();


    return false;
}

bool
ViewerTab::sendOverlayFocus(const NodePtr& node,
                            double nodeTime,
                            bool gained,
                            const RenderScale & renderScale)
{
    EffectInstancePtr effect = node->getEffectInstance();

    if (!effect) {
        return false;
    }
    effect->setCurrentViewportForOverlays_public(_imp->viewer);
    if (gained) {
        _imp->penMotionDue = true;

        return effect->onOverlayFocusGained_public( nodeTime, renderScale, getCurrentView() );
    }

    return effect->onOverlayFocusLost_public( nodeTime, renderScale, getCurrentView() );
}

bool
ViewerTab::giveFocusToNewOverlays(const NodesList& nodes,
                                  const RenderScale & renderScale)
{
    if (!_imp->overlaysFocused) {
        // no keyboard focus: the pen motions of the hover need none
        return false;
    }
    // the nodes that are gone
    _imp->focusedOverlays.remove_if([](const NodeWPtr& w) { return !w.lock(); });
    // each overlay interact is shared by all the viewers: its LoseFocus from another viewer comes first
    bool ret = takeFocusFromOtherViewers();

    double time = getGui()->getApp()->getTimeLine()->currentFrame();
    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        const NodePtr& node = *it;
        if ( std::find_if( _imp->focusedOverlays.begin(), _imp->focusedOverlays.end(),
                           [&node](const NodeWPtr& w) { return w.lock() == node; } ) != _imp->focusedOverlays.end() ) {
            continue;
        }
        if ( isOverlayFocusedByOtherViewer(node) ) {
            // still focused from a viewer where a drag goes on: GainFocus from here after its pen up
            continue;
        }
        double nodeTime = time;
#ifdef NATRON_TRANSFORM_AFFECTS_OVERLAYS
        // (the viewer's time if the node is not upstream; not that of the previous node, #2299)
        bool ok = _imp->getTimeTransform(time, ViewIdx(0), node, getInternalNode(), &nodeTime);
        if (!ok && appPTR->getCurrentSettings()->viewerOverlaysPath()) {
            // overlay is not visible in current viewer, even though its parameter panel is open.
            continue;
        }
#endif
        if ( _imp->hasInactiveNodeViewerContext(node) ) {
            continue;
        }
        // recorded first: the action may come back here (e.g. through a dialog's event loop)
        _imp->focusedOverlays.push_back(node);
        if ( sendOverlayFocus(node, nodeTime, true, renderScale) ) {
            ret = true;
        }
    }

    return ret;
} // ViewerTab::giveFocusToNewOverlays

bool
ViewerTab::takeFocusFromOverlays(const RenderScale & renderScale)
{
    std::list<NodeWPtr> overlays;

    overlays.swap(_imp->focusedOverlays);
    _imp->loseFocusOnPenUp = false;
    _imp->focusLostDuringDialog = false;

    double time = getGui()->getApp()->getTimeLine()->currentFrame();
    bool ret = false;
    for (std::list<NodeWPtr>::const_iterator it = overlays.begin(); it != overlays.end(); ++it) {
        NodePtr node = it->lock();
        if (!node) {
            continue;
        }
        // every overlay that got GainFocus, even if it is no longer shown (its settings panel closed)
        double nodeTime = time;
#ifdef NATRON_TRANSFORM_AFFECTS_OVERLAYS
        ignore_result( _imp->getTimeTransform(time, ViewIdx(0), node, getInternalNode(), &nodeTime) );
#endif
        if ( sendOverlayFocus(node, nodeTime, false, renderScale) ) {
            ret = true;
        }
    }

    return ret;
}

bool
ViewerTab::hasFocusInTree() const
{
    QWidget* w = GuiTest::focusWidget();

    return w && ( (w == this) || isAncestorOf(w) );
}

bool
ViewerTab::isDraggingOverlays() const
{
    // a pen down whose pen up never came (a context menu took it) is no drag
    return _imp->hasPenDown && (GuiTest::mouseButtons() != Qt::NoButton);
}

bool
ViewerTab::isOverlayFocusedByOtherViewer(const NodePtr& node) const
{
    const std::list<ViewerTab*>& viewers = getGui()->getViewersList();

    for (std::list<ViewerTab*>::const_iterator v = viewers.begin(); v != viewers.end(); ++v) {
        if (*v == this) {
            continue;
        }
        const std::list<NodeWPtr>& focused = (*v)->_imp->focusedOverlays;
        if ( std::find_if( focused.begin(), focused.end(), [&node](const NodeWPtr& w) { return w.lock() == node; } ) != focused.end() ) {
            return true;
        }
    }

    return false;
}

bool
ViewerTab::takeFocusFromOtherViewers()
{
    // copied: LoseFocus runs plug-in code
    const std::list<ViewerTab*> viewers = getGui()->getViewersList();
    bool ret = false;

    for (std::list<ViewerTab*>::const_iterator v = viewers.begin(); v != viewers.end(); ++v) {
        ViewerTab* other = *v;
        if ( (other == this) || other->_imp->focusedOverlays.empty() || other->isDraggingOverlays() || !other->_imp->viewer ) {
            // a drag there: its pen up sends LoseFocus
            continue;
        }
        // its LoseFocus was left pending (a dialog showed, or a pen down whose pen up never came)
        const RenderScale otherScale = RenderScale::fromMipmapLevel( other->_imp->viewer->getCurrentMipmapLevel() );
        if (other->_imp->hasPenDown) {
            // the pen up that a dialog took comes first (sendActionsPutOffByDialog()), then the LoseFocus. No mouse
            // button is down (other->isDraggingOverlays() is false), so this viewer is not dragging; the overlay undo
            // gesture is global: it ends with that pen up unless this viewer has a pen down of its own, or is sending
            // the pen up of its own drag (whose actions may still edit)
            other->_imp->loseFocusOnPenUp = true;
            ret |= other->sendOverlaysPenUp(otherScale, other->_imp->lastPenViewportPos, other->_imp->lastPenPos, 0.,
                                            other->_imp->lastPenTimestamp, other->_imp->lastPenModifiers, false);
            if (!_imp->hasPenDown && !_imp->sendingPenUp) {
                MultipleKnobEditsUndoCommand::endOverlayGesture();
            }
        }
        ret |= other->takeFocusFromOverlays(otherScale);
    }

    return ret;
}

bool
ViewerTab::sendPenUpPutOff(const RenderScale & renderScale,
                           bool focusLost,
                           bool viewerRemoved)
{
    // The pen up of the drag never reached the overlays: a dialog took it, or it came while the dialog showed
    // (notifyOverlaysPenUp()). They get it now, at the last pen position, with the pen up ("If a pen has only two
    // states (eg: a mouse button), these should map to 0.0 and 1.0", ofxInteract.h), while they still have the focus
    // (the pen up is issued to an interact that "has had kOfxInteractActionGainFocus called on it", ofxInteract.h),
    // so that they end their drag as on a release; then their LoseFocus if the focus went.
    if (focusLost) {
        _imp->loseFocusOnPenUp = true;
    }
    bool ret = sendOverlaysPenUp(renderScale, _imp->lastPenViewportPos, _imp->lastPenPos, 0., _imp->lastPenTimestamp,
                                 _imp->lastPenModifiers, viewerRemoved);
    MultipleKnobEditsUndoCommand::endOverlayGesture();

    return ret;
}

bool
ViewerTab::sendActionsPutOffByDialog(const RenderScale & renderScale)
{
    // the focus went while a dialog showed, even if it came back since, or it is not in the viewer now
    const bool focusLost = _imp->focusLostDuringDialog || !_imp->overlaysFocused;

    if ( isDraggingOverlays() ) {
        // the drag goes on (the dialog closed with the button still down): its LoseFocus comes after its pen up
        // (sendOverlaysPenUp()), never in its middle; focusLostDuringDialog stays set until then, in case a FocusIn
        // resets loseFocusOnPenUp first
        if (focusLost) {
            _imp->loseFocusOnPenUp = true;
        }

        return false;
    }
    bool ret = false;
    if (_imp->hasPenDown) {
        ret = sendPenUpPutOff(renderScale, focusLost, false);
    } else if (_imp->draftRenderByDrag) {
        endDragWithoutPenUp();
    }
    if (focusLost) {
        // (none left after the pen up's LoseFocus)
        ret |= takeFocusFromOverlays(renderScale);
    }

    return ret;
} // ViewerTab::sendActionsPutOffByDialog

void
ViewerTab::endDragWithoutPenUp(bool viewerRemoved)
{
    _imp->hasPenDown = false;
    MultipleKnobEditsUndoCommand::endOverlayGesture();
    bool mustTriggerRender = _imp->endHoldingRenders();
    if ( _imp->draftRenderByDrag && getGui()->isDraftRenderEnabled() ) {
        getGui()->setDraftRenderEnabled(false);
        // the drag's pen motions rendered in draft mode
        mustTriggerRender |= _imp->hasCaughtPenMotionWhileDragging;
    }
    if (mustTriggerRender) {
        // (not in a viewer being removed, #2875)
        getGui()->renderAllViewers(true, viewerRemoved ? this : nullptr);
    }
    _imp->draftRenderByDrag = false;
    _imp->hasCaughtPenMotionWhileDragging = false;
}

bool
ViewerTab::notifyOverlaysFocusGained(const RenderScale & renderScale)
{
    if ( !getGui()->getApp() || getGui()->getApp()->isClosing() ) {
        return false;
    }

    _imp->overlaysFocused = true;
    // the focus is back before the pen up of the drag during which it went: the overlays never lost it, unless a
    // dialog took it (focusLostDuringDialog: its LoseFocus comes after the pen up, sendActionsPutOffByDialog())
    _imp->loseFocusOnPenUp = false;

    if ( getGui()->getApp()->isShowingDialog() ) {
        /*
           We may enter a situation where a plug-in called EffectInstance::message to show a dialog
           and would block the main thread until the user would click OK but Qt would request a paintGL() on the viewer
           because of focus changes. This would end-up in the interact draw action being called whilst the message() function
           did not yet return and may in some plug-ins cause deadlocks (happens in all Genarts Sapphire plug-ins).
           The overlays get GainFocus before their next pen or key action (giveFocusToNewOverlays()).
         */
        return false;
    }

    // the focus is back after a dialog: the pen up that it took, and the LoseFocus of the focus that it took, first
    bool ret = sendActionsPutOffByDialog(renderScale);

    NodesList nodes;
    getGui()->getNodesEntitledForOverlays(nodes);
    ret |= giveFocusToNewOverlays(nodes, renderScale);

    if ( !ret && (getGui()->getApp()->getOverlayRedrawRequestsCount() > 0) ) {
        getGui()->getApp()->redrawAllViewers();
    }
    getGui()->getApp()->clearOverlayRedrawRequests();

    return ret;
} // ViewerTab::notifyOverlaysFocusGained

bool
ViewerTab::notifyOverlaysFocusLost(const RenderScale & renderScale)
{
    if ( !getGui()->getApp() || getGui()->getApp()->isClosing() ) {
        // a drag whose pen up may never come (#839)
        MultipleKnobEditsUndoCommand::endOverlayGesture();

        return false;
    }

    _imp->overlaysFocused = false;
    if ( getGui()->getApp()->isShowingDialog() ) {
        // the dialog took the focus: its LoseFocus comes once the dialog is gone, even if the focus comes back first
        _imp->focusLostDuringDialog = true;
    }
    if ( isDraggingOverlays() ) {
        // never in the middle of a drag: after its pen up (notifyOverlaysPenUp()), which also ends its undo gesture
        _imp->loseFocusOnPenUp = true;

        return false;
    }

    if ( getGui()->getApp()->isShowingDialog() ) {
        /*
           We may enter a situation where a plug-in called EffectInstance::message to show a dialog
           and would block the main thread until the user would click OK but Qt would request a paintGL() on the viewer
           because of focus changes. This would end-up in the interact draw action being called whilst the message() function
           did not yet return and may in some plug-ins cause deadlocks (happens in all Genarts Sapphire plug-ins).
           The overlays get no pen or key action until they get LoseFocus, once the dialog is gone
           (GuiAppInstance calls Gui::giveFocusToNewOverlaysLater(), then giveFocusToNewOverlaysNow()), unless the
           focus comes back to the viewer first. A drag whose pen up the dialog took ends then too, with a pen up
           before the LoseFocus (sendActionsPutOffByDialog()).
         */
        return false;
    }

    if (!_imp->hasPenDown) {
        // a held key, whose key up goes elsewhere
        MultipleKnobEditsUndoCommand::endOverlayGesture();
    }
    // a drag whose pen up never came ends with one, before the LoseFocus
    bool ret = sendActionsPutOffByDialog(renderScale);

    if ( !ret && (getGui()->getApp()->getOverlayRedrawRequestsCount() > 0) ) {
        getGui()->getApp()->redrawAllViewers();
    }
    getGui()->getApp()->clearOverlayRedrawRequests();

    return ret;
} // ViewerTab::notifyOverlaysFocusLost

void
ViewerTab::updateOverlaysFocus()
{
    if ( !getGui() || !_imp->viewer ) {
        // the app is closing
        return;
    }
    const bool focused = hasFocusInTree();
    if (focused == _imp->overlaysFocused) {
        // e.g. the focus went from the ViewerTab to its ViewerGL, or a popup menu opened (Qt keeps the focus widget)
        return;
    }
    const RenderScale renderScale = RenderScale::fromMipmapLevel( _imp->viewer->getCurrentMipmapLevel() );
    const bool didSomething = focused ? notifyOverlaysFocusGained(renderScale) : notifyOverlaysFocusLost(renderScale);
    if (didSomething) {
        _imp->viewer->update();
    }
}

void
ViewerTab::giveFocusToNewOverlaysNow()
{
    Gui* gui = getGui();
    GuiAppInstancePtr app = gui ? gui->getApp() : GuiAppInstancePtr();

    if ( !_imp->viewer || !app || app->isClosing() || app->isShowingDialog() ) {
        // a dialog: the overlays get GainFocus before their next pen or key action
        return;
    }
    // a drag whose pen up the dialog took, or that came while it showed (notifyOverlaysPenUp() then sends no
    // action), ends with a pen up at the last pen position; then the LoseFocus of a focus that went while the dialog
    // showed (notifyOverlaysFocusLost()), whether it came back or not
    const RenderScale renderScale = RenderScale::fromMipmapLevel( _imp->viewer->getCurrentMipmapLevel() );
    if ( sendActionsPutOffByDialog(renderScale) ) {
        _imp->viewer->update();
    }
    if (!_imp->overlaysFocused) {
        return;
    }
    if ( !GuiTest::isActiveWindow(this) ) {
        // only in the active window (the main window, or the floating window of the viewer's pane): the overlays get
        // GainFocus when the window is activated (the FocusIn that gives the viewer the focus back), or before their
        // next pen or key action
        return;
    }
    NodesList nodes;
    gui->getNodesEntitledForOverlays(nodes);
    bool ret = giveFocusToNewOverlays( nodes, RenderScale::fromMipmapLevel( _imp->viewer->getCurrentMipmapLevel() ) );
    if ( !ret && (app->getOverlayRedrawRequestsCount() > 0) ) {
        app->redrawAllViewers();
    }
    app->clearOverlayRedrawRequests();
    if (ret) {
        _imp->viewer->update();
    }
}

void
ViewerTab::notifyOverlaysPenCancelled()
{
    // the drag ends without its pen up: with it its overlay undo gesture, begun by the pen down, and its draft render
    // (#2875)
    endDragWithoutPenUp();
    if (!_imp->loseFocusOnPenUp) {
        return;
    }
    // the focus went while the menu was open (e.g. the press that closed it)
    Gui* gui = getGui();
    GuiAppInstancePtr app = gui ? gui->getApp() : GuiAppInstancePtr();
    if ( !app || app->isClosing() || app->isShowingDialog() || !_imp->viewer ) {
        return;
    }
    if ( takeFocusFromOverlays( RenderScale::fromMipmapLevel( _imp->viewer->getCurrentMipmapLevel() ) ) ) {
        _imp->viewer->update();
    }
    // the viewer that has the focus now gives it
    gui->giveFocusToNewOverlaysLater();
}

void
ViewerTab::notifyOverlaysViewerRemoved()
{
    _imp->overlaysFocused = false;
    Gui* gui = getGui();
    GuiAppInstancePtr app = gui ? gui->getApp() : GuiAppInstancePtr();
    if ( !app || app->isClosing() ) {
        // the overlays are destroyed with their effects
        _imp->focusedOverlays.clear();

        return;
    }
    const bool hasOverlays = !_imp->focusedOverlays.empty() && _imp->viewer;
    if ( _imp->hasPenDown && hasOverlays && !app->isShowingDialog() ) {
        // a drag in this viewer ends with it: its pen up never comes, so the overlays get one at the last pen
        // position, before their LoseFocus (the interact is shared by all the viewers, and would still be dragging)
        const RenderScale renderScale = RenderScale::fromMipmapLevel( _imp->viewer->getCurrentMipmapLevel() );
        ignore_result( sendPenUpPutOff(renderScale, true, true) );
    } else if (_imp->hasPenDown || _imp->draftRenderByDrag) {
        // no action while a dialog shows, or no overlay to send it to: the drag still ends, and with it its draft
        // render, which would stay on in the other viewers (#2875)
        endDragWithoutPenUp(true);
    }
    if (!hasOverlays) {
        return;
    }
    ignore_result( takeFocusFromOverlays( RenderScale::fromMipmapLevel( _imp->viewer->getCurrentMipmapLevel() ) ) );
    if (app->getOverlayRedrawRequestsCount() > 0) {
        app->redrawAllViewers();
    }
    app->clearOverlayRedrawRequests();
}

bool
ViewerTabFocusTracker::eventFilter(QObject* target,
                                   QEvent* e)
{
    // a widget's FocusIn or FocusOut, not that of a window or a graphics scene
    if ( ( (e->type() == QEvent::FocusIn) || (e->type() == QEvent::FocusOut) ) && target->isWidgetType() ) {
        _tab->updateOverlaysFocus();
    }

    return QObject::eventFilter(target, e);
}

NATRON_NAMESPACE_EXIT
