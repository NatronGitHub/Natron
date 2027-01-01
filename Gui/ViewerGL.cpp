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

#include "ViewerGL.h"
#include "ViewerGLPrivate.h"

#include <cassert>
#include <algorithm> // min, max, stable_sort
#include <list>
#include <set>
#include <cmath> // floor
#include <limits>
#include <cstring> // for std::memcpy, std::memset, std::strcmp, std::strchr
#include <stdexcept>

#include "Global/GLIncludes.h" //!<must be included before QGlWidget because of gl.h and glew.h

#include <QMenu>
#include <QToolButton>
#include <QApplication> // qApp
#include <QGuiApplication> // queryKeyboardModifiers
#include <QScreen>
#include <QWindow>

GCC_DIAG_UNUSED_PRIVATE_FIELD_OFF
// /opt/local/include/QtGui/qmime.h:119:10: warning: private field 'type' is not used [-Wunused-private-field]
#include <QKeyEvent>
#include <QMouseEvent>
GCC_DIAG_UNUSED_PRIVATE_FIELD_ON
#include <QTreeWidget>
#include <QTabBar>

#include <QOpenGLShaderProgram>

#include "Engine/Lut.h"
#include "Engine/Node.h"
#include "Engine/NodeGuiI.h"
#include "Engine/Project.h"
#include "Engine/OfxOverlayInteract.h"
#include "Engine/KnobTypes.h"
#include "Engine/Settings.h"
#include "Engine/Timer.h" // for gettimeofday
#include "Engine/Texture.h"
#include "Engine/Utils.h"
#include "Engine/ViewIdx.h"
#include "Engine/ViewerInstance.h"

#include "Gui/ActionShortcuts.h" // kShortcutGroupViewer ...
#include "Gui/CurveWidget.h"
#include "Gui/Gui.h"
#include "Gui/GuiAppInstance.h"
#include "Gui/GuiApplicationManager.h" // isMouseShortcut
#include "Gui/GuiDefines.h"
#include "Gui/GuiMacros.h" // buttonDownIsLeft...
#include "Gui/GuiTest.h"
#include "Gui/Histogram.h"
#include "Gui/InfoViewerWidget.h"
#include "Gui/Menu.h"
#include "Gui/NodeGraph.h"
#include "Gui/NodeGui.h"
#include "Gui/KnobGuiParametric.h"
#include "Gui/NodeSettingsPanel.h"
#include "Gui/QtEnumConvert.h"
#include "Gui/Shaders.h"
#include "Gui/TabWidget.h"
#include "Gui/ViewerTab.h"

#include <QOpenGLContext>
#include <QTimer>
#include <QRegularExpression>


#define USER_ROI_BORDER_TICK_SIZE 15.f
#define USER_ROI_CROSS_RADIUS 15.f
#define USER_ROI_SELECTION_POINT_SIZE 8.f
#define USER_ROI_CLICK_TOLERANCE 8.f

#define PERSISTENT_MESSAGE_LEFT_OFFSET_PIXELS 20
// at most that many node messages at the top of the viewer (#459)
#define NATRON_VIEWER_MAX_PERSISTENT_MESSAGES 3

#ifndef M_PI
#define M_PI        3.14159265358979323846264338327950288   /* pi             */
#endif
#ifndef M_PI_2
#define M_PI_2      1.57079632679489661923132169163975144   /* pi/2           */
#endif
#ifndef M_PI_4
#define M_PI_4      0.785398163397448309615660845819875721  /* pi/4           */
#endif

#ifndef M_LN2
#define M_LN2       0.693147180559945309417232121458176568  /* loge(2)        */
#endif


/*This class is the the core of the viewer : what displays images, overlays, etc...
   Everything related to OpenGL will (almost always) be in this class */

NATRON_NAMESPACE_ENTER


ViewerGL::ViewerGL(ViewerTab* parent,
                   const QOpenGLWidget* shareWidget)
    : QOpenGLWidget(parent)
    , _imp( new Implementation(this, parent) )
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    // Unlike QGLWidget, QOpenGLWidget takes no share widget: the argument is kept for API compatibility.
    Q_UNUSED(shareWidget);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    //setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);


    populateMenu();

    QObject::connect( appPTR, SIGNAL(checkerboardSettingsChanged()), this, SLOT(onCheckerboardSettingsChanged()) );
}

ViewerGL::~ViewerGL()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    if ( QOpenGLContext* glContext = context() ) {
        // ~QOpenGLWidget destroys the context after this object is gone: don't get its signal
        glContext->disconnect(this);
        makeCurrent();
        releaseGLResources();
    }
}

QSize
ViewerGL::sizeHint() const
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );

    return _imp->sizeH;
}

const QFont &
ViewerGL::textFont() const
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );

    return *_imp->_textFont;
}

/**
 *@returns Returns true if the viewer is displaying something.
 **/
bool
ViewerGL::displayingImage() const
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );

    return _imp->displayTextures[0].isVisible || _imp->displayTextures[1].isVisible;
}

void
ViewerGL::resizeGL(int w,
                   int h)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    if ( (h == 0) || (w == 0) ) { // prevent division by 0
        return;
    }
    glCheckError();
    glViewport (0, 0, w, h);
    _imp->updateDitherAmplitude();
    double zoomWidth = w;
    double zoomHeight = h;

    assert( zoomWidth == width() && zoomHeight == height() ); // if this crashes here, then the viewport size has to be stored to compute glShadow
    bool zoomSinceLastFit;
    double oldWidth, oldHeight;
    {
        QMutexLocker l(&_imp->zoomCtxMutex);
        oldWidth = _imp->zoomCtx.screenWidth();
        oldHeight = _imp->zoomCtx.screenHeight();
        // until the first paint of a projection restored from a project, the bottom-left corner of the current
        // projection stays (see restoreProjection()); the top of the image otherwise
        _imp->zoomCtx.setScreenSize(zoomWidth, zoomHeight, /*alignTop=*/ !_imp->projectionToRestore, /*alignRight=*/ false);
        zoomSinceLastFit = _imp->zoomOrPannedSinceLastFit;
    }
    glCheckError();
    _imp->ms = eMouseStateUndefined;
    assert(_imp->viewerTab);
    ViewerInstance* viewer = _imp->viewerTab->getInternalNode();
    assert(viewer);

    bool isLoadingProject = _imp->viewerTab->getGui() &&
                            _imp->viewerTab->getGui()->getApp()->getProject()->isLoadingProject();

    if (!zoomSinceLastFit && !isLoadingProject) {
        fitImageToFormat();
    }
    if ( viewer->getUiContext() && !isLoadingProject  &&
         ( ( oldWidth != zoomWidth) || ( oldHeight != zoomHeight) ) ) {
        viewer->renderCurrentFrame(true);

        if ( !_imp->persistentMessages.empty() ) {
            updatePersistentMessage();
        } else {
            update();
        }
    }
}

/**
 * @brief Used to setup the blending mode to draw the first texture
 **/
class BlendSetter
{
    bool didBlend;

public:

    BlendSetter(ImagePremultiplicationEnum premult)
    {
        didBlend = premult != eImagePremultiplicationOpaque;
        if (didBlend) {
            glEnable(GL_BLEND);
        }
        switch (premult) {
        case eImagePremultiplicationPremultiplied:
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            break;
        case eImagePremultiplicationUnPremultiplied:
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            break;
        case eImagePremultiplicationOpaque:
            break;
        }
    }

    ~BlendSetter()
    {
        if (didBlend) {
            glDisable(GL_BLEND);
        }
    }
};

void
ViewerGL::paintGL()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );

    //if app is closing, just return
    if ( !_imp->viewerTab->getGui() ) {
        return;
    }
    {
        // shown at its size: later resizes keep the top of the image (see restoreProjection())
        QMutexLocker l(&_imp->zoomCtxMutex);
        _imp->projectionToRestore = false;
    }
    glCheckError();
    _imp->viewerTab->clearDrawnOverlays();
    if ( !glFramebufferIsComplete() ) {
        return;
    }

    // query the keyboard modifiers once per paint, not once per overlay draw action
    struct PaintKeyboardModifiersSetter
    {
        ViewerGL::Implementation* const imp;
        PaintKeyboardModifiersSetter(ViewerGL::Implementation* i)
            : imp(i)
        {
            imp->paintKeyboardModifiers = QGuiApplication::queryKeyboardModifiers();
            imp->inPaintGL = true;
        }

        ~PaintKeyboardModifiersSetter()
        {
            imp->inPaintGL = false;
        }
    } paintKeyboardModifiersSetter( _imp.get() );


    {
        double screenPixelRatio = getScreenPixelRatio();
        if (screenPixelRatio != _imp->_screenPixelRatio) {
            _imp->_screenPixelRatio = screenPixelRatio;
            _imp->_textFont.reset(new QFont(appFont, appFontSize * screenPixelRatio));
        }
    }
    assert(_imp->_textFont);

    double zoomLeft, zoomRight, zoomBottom, zoomTop;
    {
        QMutexLocker l(&_imp->zoomCtxMutex);
        assert(0 < _imp->zoomCtx.factor() && _imp->zoomCtx.factor() <= 1024);
        zoomLeft = _imp->zoomCtx.left();
        zoomRight = _imp->zoomCtx.right();
        zoomBottom = _imp->zoomCtx.bottom();
        zoomTop = _imp->zoomCtx.top();
    }
    if ( (zoomLeft == zoomRight) || (zoomTop == zoomBottom) ) {
        clearColorBuffer( _imp->clearColor.redF(), _imp->clearColor.greenF(), _imp->clearColor.blueF(), _imp->clearColor.alphaF() );
        glCheckError();

        return;
    }

    {
        //GLProtectAttrib a(GL_TRANSFORM_BIT); // GL_MODELVIEW is active by default

        // Note: the OFX spec says that the GL_MODELVIEW should be the identity matrix
        // http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#ImageEffectOverlays
        // However,
        // - Nuke uses a different matrix (RoD.width is the width of the RoD of the displayed image)
        // - Nuke transforms the interacts using the modelview if there are Transform nodes between the viewer and the interact.


        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glOrtho(zoomLeft, zoomRight, zoomBottom, zoomTop, -1, 1);
        _imp->glShadow.setX( (zoomRight - zoomLeft) / width() );
        _imp->glShadow.setY( (zoomTop - zoomBottom) / height() );
        //glScalef(RoD.width, RoD.width, 1.0); // for compatibility with Nuke
        //glTranslatef(1, 1, 0);     // for compatibility with Nuke
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();
        //glTranslatef(-1, -1, 0);        // for compatibility with Nuke
        //glScalef(1/RoD.width, 1./RoD.width, 1.0); // for compatibility with Nuke

        glCheckError();


        // don't even bind the shader on 8-bits gamma-compressed textures
        ViewerCompositingOperatorEnum compOperator = _imp->viewerTab->getCompositingOperator();

        ///Determine whether we need to draw each texture or not
        int activeInputs[2];
        ViewerInstance* internalViewer = _imp->viewerTab->getInternalNode();
        if (!internalViewer) {
            return;
        }
        internalViewer->getActiveInputs(activeInputs[0], activeInputs[1]);
        bool drawTexture[2];
        drawTexture[0] = _imp->displayTextures[0].isVisible;
        drawTexture[1] = _imp->displayTextures[1].isVisible && compOperator != eViewerCompositingOperatorNone;
        if ( (activeInputs[0] == activeInputs[1]) &&
             (compOperator != eViewerCompositingOperatorWipeMinus) &&
             (compOperator != eViewerCompositingOperatorStackMinus) ) {
            drawTexture[1] = false;
        }

        double wipeMix;
        {
            QMutexLocker l(&_imp->wipeControlsMutex);
            wipeMix = _imp->mixAmount;
        }
        GLuint savedTexture;
        bool stack = (compOperator == eViewerCompositingOperatorStackUnder ||
                      compOperator == eViewerCompositingOperatorStackOver ||
                      compOperator == eViewerCompositingOperatorStackMinus ||
                      compOperator == eViewerCompositingOperatorStackOnionSkin ||
                      false);

        glGetIntegerv(GL_TEXTURE_BINDING_2D, (GLint*)&savedTexture);
        {
            GLProtectAttrib a(GL_COLOR_BUFFER_BIT | GL_ENABLE_BIT | GL_CURRENT_BIT);

            clearColorBuffer( _imp->clearColor.redF(), _imp->clearColor.greenF(), _imp->clearColor.blueF(), _imp->clearColor.alphaF() );
            glCheckErrorIgnoreOSXBug();

            glEnable (GL_TEXTURE_2D);
            glColor4d(1., 1., 1., 1.);
            glBlendColor(1, 1, 1, wipeMix);

            bool checkerboard = _imp->viewerTab->isCheckerboardEnabled();
            if (checkerboard) {
                // draw checkerboard texture, but only on the left side if in wipe mode
                RectD canonicalFormat = _imp->displayTextures[0].format;
                if (compOperator == eViewerCompositingOperatorNone) {
                    _imp->drawCheckerboardTexture(canonicalFormat);
                } else if ( operatorIsWipe(compOperator) ) {
                    QPolygonF polygonPoints;
                    Implementation::WipePolygonEnum t = _imp->getWipePolygon(canonicalFormat,
                                                                             false,
                                                                             &polygonPoints);
                    if (t == Implementation::eWipePolygonFull) {
                        _imp->drawCheckerboardTexture(canonicalFormat);
                    } else if (t == Implementation::eWipePolygonPartial) {
                        _imp->drawCheckerboardTexture(polygonPoints);
                    }
                }
            }


            ///Depending on the premultiplication of the input image we use a different blending func
            ImagePremultiplicationEnum premultA = _imp->displayTextures[0].premult;

            // Left side of the wipe is displayed as Opaque if there is no checkerboard.
            // That way, unpremultiplied images can easily be displayed, even if their alpha is zero.
            // We do not "unpremult" premultiplied RGB for displaying it, because it is the usual way
            // to visualize masks: areas with alpha=0 appear as black.
            switch (compOperator) {
            case eViewerCompositingOperatorNone: {
                if (drawTexture[0]) {
                    BlendSetter b(checkerboard ? premultA : eImagePremultiplicationOpaque);
                    _imp->drawRenderingVAO(_imp->displayTextures[0].mipmapLevel, 0, eDrawPolygonModeWhole, true);
                }
                break;
            }
            case eViewerCompositingOperatorWipeUnder:
            case eViewerCompositingOperatorStackUnder: {
                if (drawTexture[0] && !stack) {
                    BlendSetter b(checkerboard ? premultA : eImagePremultiplicationOpaque);
                    _imp->drawRenderingVAO(_imp->displayTextures[0].mipmapLevel, 0, eDrawPolygonModeWipeLeft, true);
                }
                if (drawTexture[0]) {
                    BlendSetter b(premultA);
                    _imp->drawRenderingVAO(_imp->displayTextures[0].mipmapLevel, 0, stack ? eDrawPolygonModeWhole : eDrawPolygonModeWipeRight, false);
                }
                if (drawTexture[1]) {
                    glEnable(GL_BLEND);
                    glBlendFunc(GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA);
                    _imp->drawRenderingVAO(_imp->displayTextures[1].mipmapLevel, 1, stack ? eDrawPolygonModeWhole : eDrawPolygonModeWipeRight, false);
                    glDisable(GL_BLEND);
                }

                break;
            }
            case eViewerCompositingOperatorWipeOver:
            case eViewerCompositingOperatorStackOver: {
                if (drawTexture[0] && !stack) {
                    BlendSetter b(checkerboard ? premultA : eImagePremultiplicationOpaque);
                    _imp->drawRenderingVAO(_imp->displayTextures[0].mipmapLevel, 0, eDrawPolygonModeWipeLeft, true);
                }
                if (drawTexture[1]) {
                    glEnable(GL_BLEND);
                    glBlendFunc(GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA);
                    _imp->drawRenderingVAO(_imp->displayTextures[1].mipmapLevel, 1, stack ? eDrawPolygonModeWhole : eDrawPolygonModeWipeRight, false);
                    glDisable(GL_BLEND);
                }
                if (drawTexture[0]) {
                    BlendSetter b(premultA);
                    _imp->drawRenderingVAO(_imp->displayTextures[0].mipmapLevel, 0, stack ? eDrawPolygonModeWhole : eDrawPolygonModeWipeRight, false);
                }

                break;
            }
            case eViewerCompositingOperatorWipeMinus:
            case eViewerCompositingOperatorStackMinus: {
                if (drawTexture[0] && !stack) {
                    BlendSetter b(checkerboard ? premultA : eImagePremultiplicationOpaque);
                    _imp->drawRenderingVAO(_imp->displayTextures[0].mipmapLevel, 0, eDrawPolygonModeWipeLeft, true);
                }
                if (drawTexture[0]) {
                    BlendSetter b(premultA);
                    _imp->drawRenderingVAO(_imp->displayTextures[0].mipmapLevel, 0, stack ? eDrawPolygonModeWhole : eDrawPolygonModeWipeRight, false);
                }
                if (drawTexture[1]) {
                    glEnable(GL_BLEND);
                    glBlendFunc(GL_CONSTANT_ALPHA, GL_ONE);
                    glBlendEquation(GL_FUNC_REVERSE_SUBTRACT);
                    _imp->drawRenderingVAO(_imp->displayTextures[1].mipmapLevel, 1, stack ? eDrawPolygonModeWhole : eDrawPolygonModeWipeRight, false);
                    glDisable(GL_BLEND);
                }
                break;
            }
            case eViewerCompositingOperatorWipeOnionSkin:
            case eViewerCompositingOperatorStackOnionSkin: {
                if (drawTexture[0] && !stack) {
                    BlendSetter b(checkerboard ? premultA : eImagePremultiplicationOpaque);
                    _imp->drawRenderingVAO(_imp->displayTextures[0].mipmapLevel, 0, eDrawPolygonModeWipeLeft, true);
                }
                if (drawTexture[0]) {
                    BlendSetter b(premultA);
                    _imp->drawRenderingVAO(_imp->displayTextures[0].mipmapLevel, 0, stack ? eDrawPolygonModeWhole : eDrawPolygonModeWipeRight, false);
                }
                if (drawTexture[1]) {
                    glEnable(GL_BLEND);
                    glBlendFunc(GL_CONSTANT_ALPHA, GL_ONE);
                    //glBlendEquation(GL_FUNC_REVERSE_SUBTRACT);
                    _imp->drawRenderingVAO(_imp->displayTextures[1].mipmapLevel, 1, stack ? eDrawPolygonModeWhole : eDrawPolygonModeWipeRight, false);
                    glDisable(GL_BLEND);
                }
                break;
            }
            } // switch

            for (std::size_t i = 0; i < _imp->partialUpdateTextures.size(); ++i) {
                const TextureRect &r = _imp->partialUpdateTextures[i].texture->getTextureRect();
                RectI texRect(r.x1, r.y1, r.x2, r.y2);
                const double par = r.par;
                const RectD canonicalTexRect = texRect.toCanonical_noClipping(_imp->partialUpdateTextures[i].mipmapLevel, par);
                // as in drawRenderingVAO(): a float texture is linear, and the shader applies the viewer's
                // gain, gamma and display LUT; a byte texture was converted by the CPU (#1452)
                const bool useShader = _imp->partialUpdateTextures[i].texture->type() != Texture::eDataTypeByte;

                glActiveTexture(GL_TEXTURE0);
                glBindTexture( GL_TEXTURE_2D, _imp->partialUpdateTextures[i].texture->getTexID() );
                if (useShader) {
                    _imp->activateShaderRGB(_imp->partialUpdateTextures[i]);
                }
                glBegin(GL_POLYGON);
                glTexCoord2d(0, 0); glVertex2d(canonicalTexRect.x1, canonicalTexRect.y1);
                glTexCoord2d(0, 1); glVertex2d(canonicalTexRect.x1, canonicalTexRect.y2);
                glTexCoord2d(1, 1); glVertex2d(canonicalTexRect.x2, canonicalTexRect.y2);
                glTexCoord2d(1, 0); glVertex2d(canonicalTexRect.x2, canonicalTexRect.y1);
                glEnd();
                if (useShader) {
                    _imp->shaderRGB->release();
                }
                glBindTexture(GL_TEXTURE_2D, 0);

                glCheckError();
            }
        } // GLProtectAttrib a(GL_COLOR_BUFFER_BIT | GL_ENABLE_BIT | GL_CURRENT_BIT);

        ///Unbind render textures for overlays
        glBindTexture(GL_TEXTURE_2D, savedTexture);

        glCheckError();
        if (_imp->overlay) {
            drawOverlay(getCurrentMipmapLevel());
        } else {
            const QFont& f = font();
            QFontMetrics fm(f);
            QPointF pos;
            {
                QMutexLocker k(&_imp->zoomCtxMutex);
                pos = _imp->zoomCtx.toZoomCoordinates( 10, height() - fm.height() );
            }
            renderText(pos.x(), pos.y(), tr("Overlays off"), QColor(200, 0, 0), f);
        }

        if (_imp->ms == eMouseStateSelecting) {
            _imp->drawSelectionRectangle();
        }
        glCheckErrorAssert();
    } // GLProtectAttrib a(GL_TRANSFORM_BIT);
} // paintGL

void
ViewerGL::clearColorBuffer(double r,
                           double g,
                           double b,
                           double a )
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    assert( QOpenGLContext::currentContext() == context() );
    glCheckError();
    {
        GLProtectAttrib att(GL_CURRENT_BIT | GL_COLOR_BUFFER_BIT);

        glClearColor(r, g, b, a);
        glClear(GL_COLOR_BUFFER_BIT);
    } // GLProtectAttrib a(GL_CURRENT_BIT | GL_COLOR_BUFFER_BIT);
    glCheckErrorIgnoreOSXBug();
}

void
ViewerGL::toggleOverlays()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    _imp->overlay = !_imp->overlay;
    update();
}

void
ViewerGL::toggleWipe()
{
    ViewerCompositingOperatorEnum compOperator = getViewerTab()->getCompositingOperator();

    switch (compOperator) {
    case eViewerCompositingOperatorNone: {
        ViewerCompositingOperatorEnum newOp = getViewerTab()->getCompositingOperatorPrevious();
        if (newOp == eViewerCompositingOperatorNone) {
            newOp = eViewerCompositingOperatorWipeUnder;
        }
        getViewerTab()->setCompositingOperator(newOp);
        break;
    }
    default: {
        getViewerTab()->setCompositingOperator(eViewerCompositingOperatorNone);
        break;
    }
    }
}

void
ViewerGL::centerWipe()
{
    QPoint pos = mapFromGlobal( GuiTest::cursorPos() );
    int x = pos.x();
    int y = pos.y();

    QPointF zoomPos = toZoomCoordinates( QPointF(x, y) );

    {
        QMutexLocker l(&_imp->wipeControlsMutex);
        _imp->wipeCenter.rx() = zoomPos.x();
        _imp->wipeCenter.ry() = zoomPos.y();
    }

    update();
}

void
ViewerGL::drawOverlay(unsigned int mipmapLevel)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    assert( QOpenGLContext::currentContext() == context() );

    glCheckError();

    double screenPixelRatio = getScreenPixelRatio();

    {
        GLProtectAttrib a(GL_COLOR_BUFFER_BIT | GL_LINE_BIT | GL_CURRENT_BIT | GL_ENABLE_BIT);

        glDisable(GL_BLEND);
        glLineWidth(1. * screenPixelRatio);

        int activeInputs[2];
        getInternalNode()->getActiveInputs(activeInputs[0], activeInputs[1]);
        for (int i = 0; i < 2; ++i) {

            if ( (i == 1) && (_imp->viewerTab->getCompositingOperator() == eViewerCompositingOperatorNone) ) {
                break;
            }
            RectD canonicalFormat = getCanonicalFormat(i);

            // Draw format
            {
                assert(_imp->_textFont);
                renderText(canonicalFormat.right(), canonicalFormat.bottom(), _imp->currentViewerInfo_resolutionOverlay[i], _imp->textRenderingColor, *_imp->_textFont);


                QPoint topRight( canonicalFormat.right(), canonicalFormat.top() );
                QPoint topLeft( canonicalFormat.left(), canonicalFormat.top() );
                QPoint btmLeft( canonicalFormat.left(), canonicalFormat.bottom() );
                QPoint btmRight( canonicalFormat.right(), canonicalFormat.bottom() );

                glLineWidth(1. * screenPixelRatio);
                glBegin(GL_LINES);

                glColor4f( _imp->displayWindowOverlayColor.redF(),
                          _imp->displayWindowOverlayColor.greenF(),
                          _imp->displayWindowOverlayColor.blueF(),
                          _imp->displayWindowOverlayColor.alphaF() );
                glVertex3f(btmRight.x(), btmRight.y(), 1);
                glVertex3f(btmLeft.x(), btmLeft.y(), 1);

                glVertex3f(btmLeft.x(), btmLeft.y(), 1);
                glVertex3f(topLeft.x(), topLeft.y(), 1);

                glVertex3f(topLeft.x(), topLeft.y(), 1);
                glVertex3f(topRight.x(), topRight.y(), 1);

                glVertex3f(topRight.x(), topRight.y(), 1);
                glVertex3f(btmRight.x(), btmRight.y(), 1);
                
                glEnd();
                glCheckErrorIgnoreOSXBug();
            }

            if ( !_imp->displayTextures[i].isVisible || (activeInputs[i] == -1) ) {
                continue;
            }
            RectD dataW = getRoD(i);


            if (dataW != canonicalFormat) {
                assert(_imp->_textFont);
                renderText(dataW.right(), dataW.top(),
                           _imp->currentViewerInfo_topRightBBOXoverlay[i], _imp->rodOverlayColor, *_imp->_textFont);
                renderText(dataW.left(), dataW.bottom(),
                           _imp->currentViewerInfo_btmLeftBBOXoverlay[i], _imp->rodOverlayColor, *_imp->_textFont);
                glCheckError();

                QPointF topRight2( dataW.right(), dataW.top() );
                QPointF topLeft2( dataW.left(), dataW.top() );
                QPointF btmLeft2( dataW.left(), dataW.bottom() );
                QPointF btmRight2( dataW.right(), dataW.bottom() );
                glLineStipple(2, 0xAAAA);
                glEnable(GL_LINE_STIPPLE);
                glLineWidth(1. * screenPixelRatio);
                glBegin(GL_LINES);
                glColor4f( _imp->rodOverlayColor.redF(),
                           _imp->rodOverlayColor.greenF(),
                           _imp->rodOverlayColor.blueF(),
                           _imp->rodOverlayColor.alphaF() );
                glVertex3f(btmRight2.x(), btmRight2.y(), 1);
                glVertex3f(btmLeft2.x(), btmLeft2.y(), 1);

                glVertex3f(btmLeft2.x(), btmLeft2.y(), 1);
                glVertex3f(topLeft2.x(), topLeft2.y(), 1);

                glVertex3f(topLeft2.x(), topLeft2.y(), 1);
                glVertex3f(topRight2.x(), topRight2.y(), 1);

                glVertex3f(topRight2.x(), topRight2.y(), 1);
                glVertex3f(btmRight2.x(), btmRight2.y(), 1);
                glEnd();
                glDisable(GL_LINE_STIPPLE);
                glCheckErrorIgnoreOSXBug();
            }
        }

        bool userRoIEnabled;
        {
            QMutexLocker l(&_imp->userRoIMutex);
            userRoIEnabled = _imp->userRoIEnabled;
        }
        if (userRoIEnabled) {
            drawUserRoI(screenPixelRatio);
        }

        ViewerCompositingOperatorEnum compOperator = _imp->viewerTab->getCompositingOperator();
        if ( operatorIsWipe(compOperator) ) {
            drawWipeControl(screenPixelRatio);
        }


        glCheckError();
        glColor4f(1., 1., 1., 1.);

        /*
           Draw the overlays corresponding to the image displayed on the viewer, not the current timeline's time
         */
        double time = getCurrentlyDisplayedTime();
        _imp->viewerTab->drawOverlays( time, RenderScale::fromMipmapLevel(mipmapLevel) );

        glCheckErrorIgnoreOSXBug();

        if (_imp->pickerState == ePickerStateRectangle) {
                drawPickerRectangle(screenPixelRatio);
        } else if (_imp->pickerState == ePickerStatePoint) {
                drawPickerPixel(screenPixelRatio);
        }
    } // GLProtectAttrib a(GL_COLOR_BUFFER_BIT | GL_LINE_BIT | GL_CURRENT_BIT | GL_ENABLE_BIT);
    glCheckError();

    if (_imp->displayPersistentMessage) {
        drawPersistentMessage();
    }
} // drawOverlay

void
ViewerGL::drawUserRoI(double screenPixelRatio)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );

    {
        GLProtectAttrib a(GL_COLOR_BUFFER_BIT | GL_CURRENT_BIT | GL_ENABLE_BIT);

        glDisable(GL_BLEND);

        glColor4f(0.9, 0.9, 0.9, 1.);

        double zoomScreenPixelWidth, zoomScreenPixelHeight;
        {
            QMutexLocker l(&_imp->zoomCtxMutex);
            zoomScreenPixelWidth = _imp->zoomCtx.screenPixelWidth();
            zoomScreenPixelHeight = _imp->zoomCtx.screenPixelHeight();
        }
        RectD userRoI;
        {
            QMutexLocker l(&_imp->userRoIMutex);
            if ( (_imp->ms == eMouseStateBuildingUserRoI) ||
                 _imp->buildUserRoIOnNextPress ) {
                userRoI = _imp->draggedUserRoI;
            } else {
                userRoI = _imp->userRoI;
            }
        }

        if (_imp->buildUserRoIOnNextPress) {
            glLineStipple(2, 0xAAAA);
            glEnable(GL_LINE_STIPPLE);
        }

        ///base rect
        glLineWidth(1. * screenPixelRatio);
        glBegin(GL_LINE_LOOP);
        glVertex2f(userRoI.x1, userRoI.y1); //bottom left
        glVertex2f(userRoI.x1, userRoI.y2); //top left
        glVertex2f(userRoI.x2, userRoI.y2); //top right
        glVertex2f(userRoI.x2, userRoI.y1); //bottom right
        glEnd();

        glLineWidth(1. * screenPixelRatio);
        glBegin(GL_LINES);
        ///border ticks
        double borderTickWidth = USER_ROI_BORDER_TICK_SIZE * zoomScreenPixelWidth;
        double borderTickHeight = USER_ROI_BORDER_TICK_SIZE * zoomScreenPixelHeight;
        glVertex2f(userRoI.x1, (userRoI.y1 + userRoI.y2) / 2);
        glVertex2f(userRoI.x1 - borderTickWidth, (userRoI.y1 + userRoI.y2) / 2);

        glVertex2f(userRoI.x2, (userRoI.y1 + userRoI.y2) / 2);
        glVertex2f(userRoI.x2 + borderTickWidth, (userRoI.y1 + userRoI.y2) / 2);

        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2, userRoI.y2 );
        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2, userRoI.y2 + borderTickHeight );

        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2, userRoI.y1 );
        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2, userRoI.y1 - borderTickHeight );

        ///middle cross
        double crossWidth = USER_ROI_CROSS_RADIUS * zoomScreenPixelWidth;
        double crossHeight = USER_ROI_CROSS_RADIUS * zoomScreenPixelHeight;
        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2, (userRoI.y1 + userRoI.y2) / 2 - crossHeight );
        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2, (userRoI.y1 + userRoI.y2) / 2 + crossHeight );

        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2  - crossWidth, (userRoI.y1 + userRoI.y2) / 2 );
        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2  + crossWidth, (userRoI.y1 + userRoI.y2) / 2 );
        glEnd();


        ///draw handles hint for the user
        glBegin(GL_QUADS);

        double rectHalfWidth = (USER_ROI_SELECTION_POINT_SIZE * zoomScreenPixelWidth) / 2.;
        double rectHalfHeight = (USER_ROI_SELECTION_POINT_SIZE * zoomScreenPixelHeight) / 2.;
        //left
        glVertex2f(userRoI.x1 + rectHalfWidth, (userRoI.y1 + userRoI.y2) / 2 - rectHalfHeight);
        glVertex2f(userRoI.x1 + rectHalfWidth, (userRoI.y1 + userRoI.y2) / 2 + rectHalfHeight);
        glVertex2f(userRoI.x1 - rectHalfWidth, (userRoI.y1 + userRoI.y2) / 2 + rectHalfHeight);
        glVertex2f(userRoI.x1 - rectHalfWidth, (userRoI.y1 + userRoI.y2) / 2 - rectHalfHeight);

        //top
        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2 - rectHalfWidth, userRoI.y2 - rectHalfHeight );
        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2 - rectHalfWidth, userRoI.y2 + rectHalfHeight );
        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2 + rectHalfWidth, userRoI.y2 + rectHalfHeight );
        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2 + rectHalfWidth, userRoI.y2 - rectHalfHeight );

        //right
        glVertex2f(userRoI.x2 - rectHalfWidth, (userRoI.y1 + userRoI.y2) / 2 - rectHalfHeight);
        glVertex2f(userRoI.x2 - rectHalfWidth, (userRoI.y1 + userRoI.y2) / 2 + rectHalfHeight);
        glVertex2f(userRoI.x2 + rectHalfWidth, (userRoI.y1 + userRoI.y2) / 2 + rectHalfHeight);
        glVertex2f(userRoI.x2 + rectHalfWidth, (userRoI.y1 + userRoI.y2) / 2 - rectHalfHeight);

        //bottom
        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2 - rectHalfWidth, userRoI.y1 - rectHalfHeight );
        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2 - rectHalfWidth, userRoI.y1 + rectHalfHeight );
        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2 + rectHalfWidth, userRoI.y1 + rectHalfHeight );
        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2 + rectHalfWidth, userRoI.y1 - rectHalfHeight );

        //middle
        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2 - rectHalfWidth, (userRoI.y1 + userRoI.y2) / 2 - rectHalfHeight );
        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2 - rectHalfWidth, (userRoI.y1 + userRoI.y2) / 2 + rectHalfHeight );
        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2 + rectHalfWidth, (userRoI.y1 + userRoI.y2) / 2 + rectHalfHeight );
        glVertex2f( (userRoI.x1 +  userRoI.x2) / 2 + rectHalfWidth, (userRoI.y1 + userRoI.y2) / 2 - rectHalfHeight );


        //top left
        glVertex2f(userRoI.x1 - rectHalfWidth, userRoI.y2 - rectHalfHeight);
        glVertex2f(userRoI.x1 - rectHalfWidth, userRoI.y2 + rectHalfHeight);
        glVertex2f(userRoI.x1 + rectHalfWidth, userRoI.y2 + rectHalfHeight);
        glVertex2f(userRoI.x1 + rectHalfWidth, userRoI.y2 - rectHalfHeight);

        //top right
        glVertex2f(userRoI.x2 - rectHalfWidth, userRoI.y2 - rectHalfHeight);
        glVertex2f(userRoI.x2 - rectHalfWidth, userRoI.y2 + rectHalfHeight);
        glVertex2f(userRoI.x2 + rectHalfWidth, userRoI.y2 + rectHalfHeight);
        glVertex2f(userRoI.x2 + rectHalfWidth, userRoI.y2 - rectHalfHeight);

        //bottom right
        glVertex2f(userRoI.x2 - rectHalfWidth, userRoI.y1 - rectHalfHeight);
        glVertex2f(userRoI.x2 - rectHalfWidth, userRoI.y1 + rectHalfHeight);
        glVertex2f(userRoI.x2 + rectHalfWidth, userRoI.y1 + rectHalfHeight);
        glVertex2f(userRoI.x2 + rectHalfWidth, userRoI.y1 - rectHalfHeight);


        //bottom left
        glVertex2f(userRoI.x1 - rectHalfWidth, userRoI.y1 - rectHalfHeight);
        glVertex2f(userRoI.x1 - rectHalfWidth, userRoI.y1 + rectHalfHeight);
        glVertex2f(userRoI.x1 + rectHalfWidth, userRoI.y1 + rectHalfHeight);
        glVertex2f(userRoI.x1 + rectHalfWidth, userRoI.y1 - rectHalfHeight);

        glEnd();

        if (_imp->buildUserRoIOnNextPress) {
            glDisable(GL_LINE_STIPPLE);
        }
    } // GLProtectAttrib a(GL_COLOR_BUFFER_BIT | GL_CURRENT_BIT | GL_ENABLE_BIT);
} // drawUserRoI

void
ViewerGL::drawWipeControl(double screenPixelRatio)
{
    double wipeAngle;
    QPointF wipeCenter;
    double mixAmount;
    {
        QMutexLocker l(&_imp->wipeControlsMutex);
        wipeAngle = _imp->wipeAngle;
        wipeCenter = _imp->wipeCenter;
        mixAmount = _imp->mixAmount;
    }
    double alphaMix1, alphaMix0, alphaCurMix;

    alphaMix1 = wipeAngle + M_PI_4 / 2;
    alphaMix0 = wipeAngle + 3. * M_PI_4 / 2;
    alphaCurMix = mixAmount * (alphaMix1 - alphaMix0) + alphaMix0;
    QPointF mix0Pos, mixPos, mix1Pos;
    double mixX, mixY, rotateW, rotateH, rotateOffsetX, rotateOffsetY;
    double zoomScreenPixelWidth, zoomScreenPixelHeight;
    {
        QMutexLocker l(&_imp->zoomCtxMutex);
        zoomScreenPixelWidth = _imp->zoomCtx.screenPixelWidth();
        zoomScreenPixelHeight = _imp->zoomCtx.screenPixelHeight();
    }

    mixX = WIPE_MIX_HANDLE_LENGTH * zoomScreenPixelWidth;
    mixY = WIPE_MIX_HANDLE_LENGTH * zoomScreenPixelHeight;
    rotateW = WIPE_ROTATE_HANDLE_LENGTH * zoomScreenPixelWidth;
    rotateH = WIPE_ROTATE_HANDLE_LENGTH * zoomScreenPixelHeight;
    rotateOffsetX = WIPE_ROTATE_OFFSET * zoomScreenPixelWidth;
    rotateOffsetY = WIPE_ROTATE_OFFSET * zoomScreenPixelHeight;


    mixPos.setX(wipeCenter.x() + std::cos(alphaCurMix) * mixX);
    mixPos.setY(wipeCenter.y() + std::sin(alphaCurMix) * mixY);
    mix0Pos.setX(wipeCenter.x() + std::cos(alphaMix0) * mixX);
    mix0Pos.setY(wipeCenter.y() + std::sin(alphaMix0) * mixY);
    mix1Pos.setX(wipeCenter.x() + std::cos(alphaMix1) * mixX);
    mix1Pos.setY(wipeCenter.y() + std::sin(alphaMix1) * mixY);

    QPointF oppositeAxisBottom, oppositeAxisTop, rotateAxisLeft, rotateAxisRight;
    rotateAxisRight.setX( wipeCenter.x() + std::cos(wipeAngle) * (rotateW - rotateOffsetX) );
    rotateAxisRight.setY( wipeCenter.y() + std::sin(wipeAngle) * (rotateH - rotateOffsetY) );
    rotateAxisLeft.setX(wipeCenter.x() - std::cos(wipeAngle) * rotateOffsetX);
    rotateAxisLeft.setY( wipeCenter.y() - (std::sin(wipeAngle) * rotateOffsetY) );

    oppositeAxisTop.setX( wipeCenter.x() + std::cos(wipeAngle + M_PI_2) * (rotateW / 2.) );
    oppositeAxisTop.setY( wipeCenter.y() + std::sin(wipeAngle + M_PI_2) * (rotateH / 2.) );
    oppositeAxisBottom.setX( wipeCenter.x() - std::cos(wipeAngle + M_PI_2) * (rotateW / 2.) );
    oppositeAxisBottom.setY( wipeCenter.y() - std::sin(wipeAngle + M_PI_2) * (rotateH / 2.) );

    {
        GLProtectAttrib a(GL_ENABLE_BIT | GL_LINE_BIT | GL_CURRENT_BIT | GL_HINT_BIT | GL_TRANSFORM_BIT | GL_COLOR_BUFFER_BIT);
        //GLProtectMatrix p(GL_PROJECTION); // useless (we do two glTranslate in opposite directions)

        // Draw everything twice
        // l = 0: shadow
        // l = 1: drawing
        double baseColor[3];
        for (int l = 0; l < 2; ++l) {
            // shadow (uses GL_PROJECTION)
            glMatrixMode(GL_PROJECTION);
            int direction = (l == 0) ? 1 : -1;
            // translate (1,-1) pixels
            glTranslated(direction * _imp->glShadow.x(), -direction * _imp->glShadow.x(), 0);
            glMatrixMode(GL_MODELVIEW); // Modelview should be used on Nuke

            if (l == 0) {
                // Draw a shadow for the cross hair
                baseColor[0] = baseColor[1] = baseColor[2] = 0.;
            } else {
                baseColor[0] = baseColor[1] = baseColor[2] = 0.8;
            }

            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            glEnable(GL_LINE_SMOOTH);
            glHint(GL_LINE_SMOOTH_HINT, GL_DONT_CARE);
            glLineWidth(1.5 * screenPixelRatio);
            glBegin(GL_LINES);
            if ( (_imp->hs == eHoverStateWipeRotateHandle) || (_imp->ms == eMouseStateRotatingWipeHandle) ) {
                glColor4f(0., 1. * l, 0., 1.);
            }
            glColor4f(baseColor[0], baseColor[1], baseColor[2], 1.);
            glVertex2d( rotateAxisLeft.x(), rotateAxisLeft.y() );
            glVertex2d( rotateAxisRight.x(), rotateAxisRight.y() );
            glVertex2d( oppositeAxisBottom.x(), oppositeAxisBottom.y() );
            glVertex2d( oppositeAxisTop.x(), oppositeAxisTop.y() );
            glVertex2d( wipeCenter.x(), wipeCenter.y() );
            glVertex2d( mixPos.x(), mixPos.y() );
            glEnd();

            ///if hovering the rotate handle or dragging it show a small bended arrow
            if ( (_imp->hs == eHoverStateWipeRotateHandle) || (_imp->ms == eMouseStateRotatingWipeHandle) ) {
                GLProtectMatrix p(GL_MODELVIEW);

                glColor4f(0., 1. * l, 0., 1.);
                double arrowCenterX = WIPE_ROTATE_HANDLE_LENGTH * zoomScreenPixelWidth / 2;
                ///draw an arrow slightly bended. This is an arc of circle of radius 5 in X, and 10 in Y.
                OfxPointD arrowRadius;
                arrowRadius.x = 5. * zoomScreenPixelWidth;
                arrowRadius.y = 10. * zoomScreenPixelHeight;

                glTranslatef(wipeCenter.x(), wipeCenter.y(), 0.);
                glRotatef(wipeAngle * 180.0 / M_PI, 0, 0, 1);
                //  center the oval at x_center, y_center
                glTranslatef (arrowCenterX, 0., 0);
                //  draw the oval using line segments
                glLineWidth(1. * screenPixelRatio);
                glBegin (GL_LINE_STRIP);
                glVertex2f (0, arrowRadius.y);
                glVertex2f (arrowRadius.x, 0.);
                glVertex2f (0, -arrowRadius.y);
                glEnd ();

                glLineWidth(1. * screenPixelRatio);
                glBegin(GL_LINES);
                ///draw the top head
                glVertex2f(0., arrowRadius.y);
                glVertex2f(0., arrowRadius.y -  arrowRadius.x );

                glVertex2f(0., arrowRadius.y);
                glVertex2f(4. * zoomScreenPixelWidth, arrowRadius.y - 3. * zoomScreenPixelHeight); // 5^2 = 3^2+4^2

                ///draw the bottom head
                glVertex2f(0., -arrowRadius.y);
                glVertex2f(0., -arrowRadius.y + 5. * zoomScreenPixelHeight);

                glVertex2f(0., -arrowRadius.y);
                glVertex2f(4. * zoomScreenPixelWidth, -arrowRadius.y + 3. * zoomScreenPixelHeight); // 5^2 = 3^2+4^2

                glEnd();

                glColor4f(baseColor[0], baseColor[1], baseColor[2], 1.);
            }

            glEnable(GL_POINT_SMOOTH);
            glPointSize(5. * screenPixelRatio);
            glBegin(GL_POINTS);
            glVertex2d( wipeCenter.x(), wipeCenter.y() );
            if ( ( (_imp->hs == eHoverStateWipeMix) &&
                   (_imp->ms != eMouseStateRotatingWipeHandle) )
                 || (_imp->ms == eMouseStateDraggingWipeMixHandle) ) {
                glColor4f(0., 1. * l, 0., 1.);
            }
            glVertex2d( mixPos.x(), mixPos.y() );
            glEnd();
            glPointSize(1. * screenPixelRatio);

            _imp->drawArcOfCircle(wipeCenter, mixX, mixY, wipeAngle + M_PI_4 / 2, wipeAngle + 3. * M_PI_4 / 2);
        }
    } // GLProtectAttrib a(GL_ENABLE_BIT | GL_LINE_BIT | GL_CURRENT_BIT | GL_HINT_BIT | GL_TRANSFORM_BIT | GL_COLOR_BUFFER_BIT);
} // drawWipeControl

void
ViewerGL::drawPickerRectangle(double screenPixelRatio)
{
    {
        GLProtectAttrib a(GL_CURRENT_BIT);

        glColor3f(0.9, 0.7, 0.);
        QPointF topLeft = _imp->pickerRect.topLeft();
        QPointF btmRight = _imp->pickerRect.bottomRight();
        ///base rect
        glLineWidth(1.5 * screenPixelRatio);
        glBegin(GL_LINE_LOOP);
        glVertex2f( topLeft.x(), btmRight.y() ); //bottom left
        glVertex2f( topLeft.x(), topLeft.y() ); //top left
        glVertex2f( btmRight.x(), topLeft.y() ); //top right
        glVertex2f( btmRight.x(), btmRight.y() ); //bottom right
        glEnd();
    } // GLProtectAttrib a(GL_CURRENT_BIT);
}

void
ViewerGL::drawPickerPixel(double screenPixelRatio)
{
    {
        GLProtectAttrib a(GL_CURRENT_BIT | GL_ENABLE_BIT | GL_POINT_BIT | GL_COLOR_BUFFER_BIT);

        glEnable(GL_BLEND);
        glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        glEnable(GL_POINT_SMOOTH);
        double zoomFactor;
        {
            QMutexLocker l(&_imp->zoomCtxMutex);
            zoomFactor = _imp->zoomCtx.factor();
        }

        const QPointF pos = _imp->lastPickerPos; // in canonical coordinates, as the projection
        glColor3f(0.9, 0.7, 0.);
        glPointSize(zoomFactor * screenPixelRatio);
        glBegin(GL_POINTS);
        glVertex2d( pos.x(), pos.y() );
        glEnd();
    } // GLProtectAttrib a(GL_CURRENT_BIT | GL_ENABLE_BIT | GL_POINT_BIT | GL_COLOR_BUFFER_BIT);
}

NATRON_NAMESPACE_ANONYMOUS_ENTER

static QStringList
explode(const QString& str)
{
    QRegularExpression rx( QString::fromUtf8("(\\ |\\-|\\.|\\/|\\t|\\n)") ); //RegEx for ' ' '/' '.' '-' '\t' '\n'
    QStringList ret;
    int startIndex = 0;

    while (true) {
        int index = str.indexOf(rx, startIndex);

        if (index == -1) {
            ret.push_back( str.mid(startIndex) );

            return ret;
        }

        QString word = str.mid(startIndex, index - startIndex);
        const QChar& nextChar = str[index];

        // Dashes and the likes should stick to the word occurring before it. Whitespace doesn't have to.
        if ( nextChar.isSpace() ) {
            ret.push_back(word);
            ret.push_back(nextChar);
        } else {
            ret.push_back(word + nextChar);
        }

        startIndex = index + 1;
    }

    return ret;
}

static QStringList
wordWrap(const QFontMetrics& fm,
         const QString& str,
         int width)
{
    QStringList words = explode(str);
    int curLineLength = 0;
    QStringList stringL;
    QString curString;

    for (int i = 0; i < words.size(); ++i) {
        QString word = words[i];
        int wordPixels = fm.horizontalAdvance(word);

        // If adding the new word to the current line would be too long,
        // then put it on a new line (and split it up if it's too long).
        if (curLineLength + wordPixels > width) {
            // Only move down to a new line if we have text on the current line.
            // Avoids situation where wrapped whitespace causes emptylines in text.
            if (curLineLength > 0) {
                if ( !curString.isEmpty() ) {
                    stringL.push_back(curString);
                    curString.clear();
                }
                //tmp.append('\n');
                curLineLength = 0;
            }

            // If the current word is too long to fit on a line even on it's own then
            // split the word up.
            while (wordPixels > width) {
                curString.clear();
                curString.append( word.mid(0, width - 1) );
                word = word.mid(width - 1);

                if ( !curString.isEmpty() ) {
                    stringL.push_back(curString);
                    curString.clear();
                }
                wordPixels = fm.horizontalAdvance(word);
                //tmp.append('\n');
            }

            // Remove leading whitespace from the word so the new line starts flush to the left.
            word = word.trimmed();
        }
        curString.append(word);
        curLineLength += wordPixels;
    }
    if ( !curString.isEmpty() ) {
        stringL.push_back(curString);
    }

    return stringL;
} // wordWrap

NATRON_NAMESPACE_ANONYMOUS_EXIT


void
ViewerGL::drawPersistentMessage()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    assert( QOpenGLContext::currentContext() == context() );

    assert(_imp->_textFont);
    int offset =  10;
    double fmHeightZoomCoord;
    QPointF topLeft, bottomRight, offsetZoomCoord;
    {
        QFontMetrics fm( *_imp->_textFont );
        double fmHeight = fm.height() / _imp->_screenPixelRatio;
        QMutexLocker l(&_imp->zoomCtxMutex);
        topLeft = _imp->zoomCtx.toZoomCoordinates(0, 0);
        bottomRight = _imp->zoomCtx.toZoomCoordinates( _imp->zoomCtx.screenWidth(), _imp->persistentMessages.size() * (fmHeight + offset) );
        offsetZoomCoord = _imp->zoomCtx.toZoomCoordinates(PERSISTENT_MESSAGE_LEFT_OFFSET_PIXELS, offset);
        fmHeightZoomCoord = topLeft.y() - _imp->zoomCtx.toZoomCoordinates( 0, fmHeight ).y();
    }
    offsetZoomCoord.ry() = topLeft.y() - offsetZoomCoord.y();
    QPointF textPos(offsetZoomCoord.x(),  topLeft.y() - (offsetZoomCoord.y() / 2.) - fmHeightZoomCoord);

    {
        GLProtectAttrib a(GL_COLOR_BUFFER_BIT | GL_ENABLE_BIT);

        glDisable(GL_BLEND);

        if (_imp->persistentMessageType == 1) { // error
            glColor4f(0.5, 0., 0., 1.);
        } else { // warning
            glColor4f(0.65, 0.65, 0., 1.);
        }
        glBegin(GL_POLYGON);
        glVertex2f( topLeft.x(), topLeft.y() ); //top left
        glVertex2f( topLeft.x(), bottomRight.y() ); //bottom left
        glVertex2f( bottomRight.x(), bottomRight.y() ); //bottom right
        glVertex2f( bottomRight.x(), topLeft.y() ); //top right
        glEnd();


        for (int j = 0; j < _imp->persistentMessages.size(); ++j) {
            assert(_imp->_textFont);
            renderText(textPos.x(), textPos.y(), _imp->persistentMessages.at(j), _imp->textRenderingColor, *_imp->_textFont);
            textPos.setY( textPos.y() - ( fmHeightZoomCoord + offsetZoomCoord.y() ) ); /*metrics.height() * 2 * zoomScreenPixelHeight*/
        }
        glCheckError();
    } // GLProtectAttrib a(GL_COLOR_BUFFER_BIT | GL_ENABLE_BIT);
} // drawPersistentMessage

void
ViewerGL::initializeGL()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    appPTR->initializeOpenGLFunctionsOnce();
    makeCurrent();
    if ( !appPTR->isOpenGLLoaded() ) {
        throw std::runtime_error("OpenGL was not loaded");
    }
    // With Qt::AA_ShareOpenGLContexts, QOpenGLWidget keeps its context when it moves to another
    // top-level window (when the viewer is dragged into a floating window, #536). If the
    // context is replaced anyway, initializeGL() runs again in the new one: the OpenGL objects
    // of the old context must be released with it.
    QObject::connect( context(), &QOpenGLContext::aboutToBeDestroyed, this, &ViewerGL::onContextAboutToBeDestroyed );
    _imp->initializeGL();
    _imp->updateDitherAmplitude();

    if (_imp->glResourcesReleased) {
        // The textures of the previous context held the displayed images: render them again.
        _imp->glResourcesReleased = false;
        QTimer::singleShot( 0, this, [this]() {
            ViewerInstance* viewer = getInternalNode();
            if (viewer) {
                viewer->renderCurrentFrame(true);
            }
        } );
    }
}

void
ViewerGL::onContextAboutToBeDestroyed()
{
    makeCurrent();
    releaseGLResources();
    _imp->glResourcesReleased = true;
    // The context stays current: it is destroyed right after this signal, and the overlays'
    // TextRenderer may still delete its textures from its own aboutToBeDestroyed() slot.
}

void
ViewerGL::releaseGLResources()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    assert( QOpenGLContext::currentContext() == context() );

    _imp->textRenderer.releaseGLResources();

    if (_imp->shaderRGB) {
        _imp->shaderRGB->removeAllShaders();
        _imp->shaderRGB.reset();
    }
    if (_imp->shaderBlack) {
        _imp->shaderBlack->removeAllShaders();
        _imp->shaderBlack.reset();
    }
    _imp->shaderLoaded = false;
    // the Texture destructor deletes the OpenGL texture, so this must be done in its context
    for (int i = 0; i < 2; ++i) {
        _imp->displayTextures[i].texture.reset();
    }
    _imp->partialUpdateTextures.clear();

    if ( appPTR && appPTR->isOpenGLLoaded() ) {
        glCheckError();
        for (U32 i = 0; i < _imp->pboIds.size(); ++i) {
            glDeleteBuffers(1, &_imp->pboIds[i]);
        }
        _imp->pboIds.clear();
        glCheckError();
        glDeleteBuffers(1, &_imp->vboVerticesId);
        glDeleteBuffers(1, &_imp->vboTexturesId);
        glDeleteBuffers(1, &_imp->iboTriangleStripId);
        _imp->vboVerticesId = _imp->vboTexturesId = _imp->iboTriangleStripId = 0;
        glCheckError();
        glDeleteTextures(1, &_imp->checkerboardTextureID);
        _imp->checkerboardTextureID = 0;
    }
}

GLuint
ViewerGL::getPboID(int index)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    assert( QOpenGLContext::currentContext() == context() );

    if ( index >= (int)_imp->pboIds.size() ) {
        GLuint handle;
        glGenBuffers(1, &handle);
        _imp->pboIds.push_back(handle);

        return handle;
    } else {
        return _imp->pboIds[index];
    }
}

ViewerInstance*
ViewerGL::getInternalViewerNode() const
{
    return getInternalNode();
}

/**
 *@returns Returns the current zoom factor that is applied to the display.
 **/
double
ViewerGL::getZoomFactor() const
{
    // MT-SAFE
    QMutexLocker l(&_imp->zoomCtxMutex);

    return _imp->zoomCtx.factor();
}

///imageRoD is in PIXEL COORDINATES
RectI
ViewerGL::getImageRectangleDisplayed(const RectI & imageRoDPixel, // in pixel coordinates
                                     const double par,
                                     unsigned int mipmapLevel)
{
    // MT-SAFE
    RectD visibleArea;
    RectI ret;
    if (getViewerTab()->isFullFrameProcessingEnabled()) {
        ret = imageRoDPixel;
    } else {
        if ( (width() < 1) || (height() < 1) ) {
            // a viewer with no area (its pane at its minimum height) displays nothing: its last pixel row or column
            // would be before its first one
            return RectI();
        }
        {
            QMutexLocker l(&_imp->zoomCtxMutex);
            QPointF topLeft =  _imp->zoomCtx.toZoomCoordinates(0, 0);
            visibleArea.x1 =  topLeft.x();
            visibleArea.y2 =  topLeft.y();
            QPointF bottomRight = _imp->zoomCtx.toZoomCoordinates(width() - 1, height() - 1);
            visibleArea.x2 = bottomRight.x();
            visibleArea.y1 = bottomRight.y();
        }

        if (mipmapLevel != 0) {
            // for the viewer, we need the smallest enclosing rectangle at the mipmap level, in order to avoid black borders
            ret = visibleArea.toPixelEnclosing(mipmapLevel, par);
        } else {
            ret.x1 = std::floor(visibleArea.x1 / par);
            ret.x2 = std::ceil(visibleArea.x2 / par);
            ret.y1 = std::floor(visibleArea.y1);
            ret.y2 = std::ceil(visibleArea.y2);
        }

        /// Clip the roi to the image's Region of Definition or return an empty rectangle if they don't intersect.
        ret = ret.intersect(imageRoDPixel);
    }

    ///to clip against the user roi however clip it against the mipmaplevel of the zoomFactor+proxy

    RectD userRoI;
    bool userRoiEnabled;
    {
        QMutexLocker l(&_imp->userRoIMutex);
        userRoiEnabled = _imp->userRoIEnabled;
        userRoI = _imp->userRoI;
    }
    if (userRoiEnabled) {
        ///If the user roi is enabled, we want to render the smallest enclosing rectangle in order to avoid black borders.
        const RectI userRoIpixel = userRoI.toPixelEnclosing(mipmapLevel, par);

        ///If the user roi doesn't intersect the actually visible portion on the viewer, return an empty rectangle.
        ret = ret.intersect(userRoIpixel);
    }

    return ret;
} // ViewerGL::getImageRectangleDisplayed

RectI
ViewerGL::getExactImageRectangleDisplayed(int texIndex,
                                          const RectD & rod,
                                          const double par,
                                          unsigned int mipmapLevel)
{
    bool clipToFormat = isClippingImageToFormat();
    const RectD clippedRod = clipToFormat ? rod.intersect(_imp->displayTextures[texIndex].format) : rod;
    const RectI bounds = clippedRod.toPixelEnclosing(mipmapLevel, par);
    return getImageRectangleDisplayed(bounds, par, mipmapLevel);
}

RectI
ViewerGL::getImageRectangleDisplayedRoundedToTileSize(int texIndex,
                                                      const RectD & rod,
                                                      const double par,
                                                      unsigned int mipmapLevel,
                                                      std::vector<RectI>* tiles,
                                                      std::vector<RectI>* tilesRounded,
                                                      int *viewerTileSize,
                                                      RectI* roiNotRounded)
{
    bool clipToProject = isClippingImageToFormat();
    const RectD clippedRod = clipToProject ? rod.intersect(_imp->displayTextures[texIndex].format) : rod;
    const RectI bounds = clippedRod.toPixelEnclosing(mipmapLevel, par);
    const RectI roi = getImageRectangleDisplayed(bounds, par, mipmapLevel);

    ////Texrect is the coordinates of the 4 corners of the texture in the bounds with the current zoom
    ////factor taken into account.
    RectI texRect;
    int tileSize = ipow( 2, appPTR->getCurrentSettings()->getViewerTilesPowerOf2() );
    texRect.x1 = std::floor( ( (double)roi.x1 ) / tileSize ) * (double)tileSize;
    texRect.y1 = std::floor( ( (double)roi.y1 ) / tileSize ) * (double)tileSize;
    texRect.x2 = std::ceil( ( (double)roi.x2 ) / tileSize ) * (double)tileSize;
    texRect.y2 = std::ceil( ( (double)roi.y2 ) / tileSize ) * (double)tileSize;

    // Make sure the bounds of the area to render in the texture lies in the bounds
    if (roiNotRounded) {
        *roiNotRounded = roi;
    }
    if (tilesRounded) {
        for (int y = texRect.y1; y < texRect.y2; y += tileSize) {
            int y2 = std::min(y + tileSize, texRect.y2);
            for (int x = texRect.x1; x < texRect.x2; x += tileSize) {
                tilesRounded->resize(tilesRounded->size() + 1);
                RectI& tile = tilesRounded->back();
                tile.x1 = x;
                tile.x2 = std::min(x + tileSize, texRect.x2);
                tile.y1 = y;
                tile.y2 = y2;

                if (tiles) {
                    tiles->push_back(tile.intersect(bounds)); // tileRectRounded
                }
                assert( texRect.contains(tile) );
            }
        }
    }

    if (viewerTileSize) {
        *viewerTileSize = tileSize;
    }
    return texRect;
}

int
ViewerGL::isExtensionSupported(const char *extension)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    const GLubyte *extensions = NULL;
    const GLubyte *start;
    GLubyte *where, *terminator;
    where = (GLubyte *) std::strchr(extension, ' ');
    if ( where || (*extension == '\0') ) {
        return 0;
    }
    extensions = glGetString(GL_EXTENSIONS);
    start = extensions;
    for (;; ) {
        where = (GLubyte *) strstr( (const char *) start, extension );
        if (!where) {
            break;
        }
        terminator = where + strlen(extension);
        if ( (where == start) || (*(where - 1) == ' ') ) {
            if ( (*terminator == ' ') || (*terminator == '\0') ) {
                return 1;
            }
        }
        start = terminator;
    }

    return 0;
}

void
ViewerGL::initShaderGLSL()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    assert( QOpenGLContext::currentContext() == context() );

    if (!_imp->shaderLoaded) {
        _imp->shaderBlack.reset( new QOpenGLShaderProgram( context() ) );
        if ( !_imp->shaderBlack->addShaderFromSourceCode(QOpenGLShader::Vertex, vertRGB) ) {
            qDebug() << qPrintable( _imp->shaderBlack->log() );
        }
        if ( !_imp->shaderBlack->addShaderFromSourceCode(QOpenGLShader::Fragment, blackFrag) ) {
            qDebug() << qPrintable( _imp->shaderBlack->log() );
        }
        if ( !_imp->shaderBlack->link() ) {
            qDebug() << qPrintable( _imp->shaderBlack->log() );
        }

        _imp->shaderRGB.reset( new QOpenGLShaderProgram( context() ) );
        if ( !_imp->shaderRGB->addShaderFromSourceCode(QOpenGLShader::Vertex, vertRGB) ) {
            qDebug() << qPrintable( _imp->shaderRGB->log() );
        }
        if ( !_imp->shaderRGB->addShaderFromSourceCode(QOpenGLShader::Fragment, fragRGB) ) {
            qDebug() << qPrintable( _imp->shaderRGB->log() );
        }

        if ( !_imp->shaderRGB->link() ) {
            qDebug() << qPrintable( _imp->shaderRGB->log() );
        }
        _imp->shaderLoaded = true;
    }
}

void
ViewerGL::clearPartialUpdateTextures()
{
    _imp->partialUpdateTextures.clear();
}

bool
ViewerGL::isHandlingKeyRepeat() const
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );

    return _imp->isHandlingKeyRepeat;
}

void
ViewerGL::setHandlingKeyRepeat(bool isRepeat)
{
    _imp->isHandlingKeyRepeat = isRepeat;
}

bool
ViewerGL::isViewerUIVisible() const
{
    if (!_imp->viewerTab) {
        return false;
    }
    TabWidget* tabWidget = _imp->viewerTab->getParentPane();
    if (!tabWidget) {
        return isVisible();
    }

    if (tabWidget->currentWidget() != _imp->viewerTab) {
        return false;
    }

    return true;
}

void
ViewerGL::endTransferBufferFromRAMToGPU(int textureIndex,
                                        const TexturePtr& texture,
                                        const ImagePtr& image,
                                        int time,
                                        const RectD& rod,
                                        double par,
                                        ImageBitDepthEnum depth,
                                        unsigned int mipmapLevel,
                                        ImagePremultiplicationEnum premult,
                                        double gain,
                                        double gamma,
                                        double offset,
                                        int lut,
                                        bool recenterViewer,
                                        const Point& viewportCenter,
                                        bool isPartialRect)
{
    if (recenterViewer) {
        QMutexLocker k(&_imp->zoomCtxMutex);
        double curCenterX = ( _imp->zoomCtx.left() + _imp->zoomCtx.right() ) / 2.;
        double curCenterY = ( _imp->zoomCtx.bottom() + _imp->zoomCtx.top() ) / 2.;
        _imp->zoomCtx.translate(viewportCenter.x - curCenterX, viewportCenter.y - curCenterY);
    }

    if (isPartialRect) {
        if (!texture) {
            // Nothing was uploaded (no OpenGL context, see transferBufferFromRAMtoGPU()): a partial
            // texture without a texture can't be drawn. The non-partial branch below works with a
            // null texture, as it did before (e.g. when every tile had a null ramBuffer).
            return;
        }
        TextureInfo info;
        info.texture = std::dynamic_pointer_cast<Texture>(texture);
        info.gain = gain;
        info.gamma = gamma;
        info.offset = offset;
        info.mipmapLevel = mipmapLevel;
        info.premult = premult;
        info.time = time;
        info.memoryHeldByLastRenderedImages = 0;
        info.isPartialImage = true;
        info.isVisible = true;
        _imp->partialUpdateTextures.push_back(info);
        // Update time otherwise overlays won't refresh
        _imp->displayTextures[0].time = time;
        _imp->displayTextures[1].time = time;
    } else {
        ViewerInstance* internalNode = getInternalNode();
        _imp->displayTextures[textureIndex].isVisible = true;
        _imp->displayTextures[textureIndex].gain = gain;
        _imp->displayTextures[textureIndex].gamma = gamma;
        _imp->displayTextures[textureIndex].offset = offset;
        _imp->displayTextures[textureIndex].mipmapLevel = mipmapLevel;
        _imp->displayingImageLut = (ViewerColorSpaceEnum)lut;
        _imp->displayTextures[textureIndex].premult = premult;
        _imp->displayTextures[textureIndex].time = time;

        if (_imp->displayTextures[textureIndex].memoryHeldByLastRenderedImages > 0) {
            internalNode->unregisterPluginMemory(_imp->displayTextures[textureIndex].memoryHeldByLastRenderedImages);
            _imp->displayTextures[textureIndex].memoryHeldByLastRenderedImages = 0;
        }


        {
            // The color picker and the info bar read these images: forget the images of the previous frames,
            // which may be at other mipmap levels. The image is not available when the texture comes from the
            // viewer cache and the image was evicted from the node cache (or after a restart): showing the values
            // of another frame would be wrong (#1121).
            QMutexLocker k(&_imp->lastRenderedImageMutex);
            std::vector<ImagePtr>& lastRenderedTiles = _imp->displayTextures[textureIndex].lastRenderedTiles;
            for (std::size_t i = 0; i < lastRenderedTiles.size(); ++i) {
                lastRenderedTiles[i].reset();
            }
            if (image) {
                lastRenderedTiles[mipmapLevel] = image;
            }
        }
        if (image) {
            _imp->viewerTab->setImageFormat(textureIndex, image->getComponents(), depth);
            _imp->displayTextures[textureIndex].memoryHeldByLastRenderedImages = image->size();

            internalNode->registerPluginMemory(_imp->displayTextures[textureIndex].memoryHeldByLastRenderedImages);
            Q_EMIT imageChanged(textureIndex, true);
        } else {
            Q_EMIT imageChanged(textureIndex, false);
        }
        setRegionOfDefinition(rod, par, textureIndex);
    }
} // ViewerGL::endTransferBufferFromRAMToGPU

void
ViewerGL::transferBufferFromRAMtoGPU(const unsigned char* ramBuffer,
                                     size_t bytesCount,
                                     ImageBitDepthEnum depth,
                                     const RectI &roiRoundedToTileSize,
                                     const RectI& roi,
                                     const TextureRect & tileRect,
                                     int textureIndex,
                                     bool isPartialRect,
                                     bool isFirstTile,
                                     TexturePtr* texture)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    if ( !isValid() || !_imp->displayTextures[textureIndex].texture ) {
        // No OpenGL context: the widget is hidden and its context was destroyed (see
        // onContextAboutToBeDestroyed()). initializeGL() renders the frame again; *texture stays
        // null, and endTransferBufferFromRAMToGPU() ignores it.
        return;
    }
    assert( QOpenGLContext::currentContext() == context() );
    GLenum e = glGetError();
    Q_UNUSED(e);

    GLint currentBoundPBO = 0;
    glGetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING_ARB, &currentBoundPBO);
    GLenum err = glGetError();
    if ( (err != GL_NO_ERROR) || (currentBoundPBO != 0) ) {
        qDebug() << "(ViewerGL::allocateAndMapPBO): Another PBO is currently mapped, glMap failed.";
    }

    // We use 2 PBOs to make use of asynchronous data uploading
    GLuint pboId = getPboID(_imp->updateViewerPboIndex);

    // The bitdepth of the texture: the one of the buffer, which was rendered with the "Viewer
    // textures" setting of that time. The setting may have changed since (#1120).
    Texture::DataTypeEnum dataType;
    if (depth == eImageBitDepthByte) {
        dataType = Texture::eDataTypeByte;
    } else {
        //do 32bit fp textures either way, don't bother with half float. We might support it further on.
        dataType = Texture::eDataTypeFloat;
    }
    assert(textureIndex == 0 || textureIndex == 1);

    GLTexturePtr tex;
    TextureRect textureRectangle;
    if (isPartialRect) {
        // For small partial updates overlays, we make new textures
        int format, internalFormat, glType;
        if (dataType == Texture::eDataTypeFloat) {
            Texture::getRecommendedTexParametersForRGBAFloatTexture(&format, &internalFormat, &glType);
        } else {
            Texture::getRecommendedTexParametersForRGBAByteTexture(&format, &internalFormat, &glType);
        }
        tex.reset( new Texture(GL_TEXTURE_2D, GL_LINEAR, GL_NEAREST, GL_CLAMP_TO_EDGE, dataType, format, internalFormat, glType) );
        textureRectangle = tileRect;
    } else {
        // re-use the existing texture if possible
        tex = _imp->displayTextures[textureIndex].texture;
        if (tex->type() != dataType) {
            int format, internalFormat, glType;
            if (dataType == Texture::eDataTypeFloat) {
                Texture::getRecommendedTexParametersForRGBAFloatTexture(&format, &internalFormat, &glType);
            } else {
                Texture::getRecommendedTexParametersForRGBAByteTexture(&format, &internalFormat, &glType);
            }
            _imp->displayTextures[textureIndex].texture.reset( new Texture(GL_TEXTURE_2D, GL_LINEAR, GL_NEAREST, GL_CLAMP_TO_EDGE, dataType, format, internalFormat, glType) );
            // upload into the new texture, not into the one it replaces
            tex = _imp->displayTextures[textureIndex].texture;
        }
        textureRectangle.set(roiRoundedToTileSize);
        _imp->displayTextures[textureIndex].roiNotRoundedToTileSize.set(roi);
        _imp->displayTextures[textureIndex].roiNotRoundedToTileSize.closestPo2 = tileRect.closestPo2;
        _imp->displayTextures[textureIndex].roiNotRoundedToTileSize.par = tileRect.par;
        textureRectangle.par = tileRect.par;
        textureRectangle.closestPo2 = tileRect.closestPo2;
        if (isFirstTile) {
            tex->ensureTextureHasSize(textureRectangle, 0);
        }
    }

    // bind PBO to update texture source
    glBindBufferARB( GL_PIXEL_UNPACK_BUFFER_ARB, pboId );

    // Note that glMapBufferARB() causes sync issue.
    // If GPU is working with this buffer, glMapBufferARB() will wait(stall)
    // until GPU to finish its job. To avoid waiting (idle), you can call
    // first glBufferDataARB() with NULL pointer before glMapBufferARB().
    // If you do that, the previous data in PBO will be discarded and
    // glMapBufferARB() returns a new allocated pointer immediately
    // even if GPU is still working with the previous data.
    glBufferDataARB(GL_PIXEL_UNPACK_BUFFER_ARB, bytesCount, NULL, GL_DYNAMIC_DRAW_ARB);

    // map the buffer object into client's memory
    GLvoid *ret = glMapBufferARB(GL_PIXEL_UNPACK_BUFFER_ARB, GL_WRITE_ONLY_ARB);
    glCheckError();
    assert(ret);
    assert(ramBuffer);
    if (ret && ramBuffer) {
        // update data directly on the mapped buffer
        std::memcpy(ret, (void*)ramBuffer, bytesCount);
        GLboolean result = glUnmapBufferARB(GL_PIXEL_UNPACK_BUFFER_ARB); // release the mapped buffer
        assert(result == GL_TRUE);
        Q_UNUSED(result);
    }
    glCheckError();

    // copy pixels from PBO to texture object
    // using glBindTexture followed by glTexSubImage2D.
    // Use offset instead of pointer (last parameter is 0).
    tex->fillOrAllocateTexture(textureRectangle, tileRect, true, 0);

    // restore previously bound PBO
    glBindBufferARB(GL_PIXEL_UNPACK_BUFFER_ARB, currentBoundPBO);
    //glBindTexture(GL_TEXTURE_2D, 0); // why should we bind texture 0?
    glCheckError();

    *texture = tex;

    _imp->updateViewerPboIndex = (_imp->updateViewerPboIndex + 1) % 2;
} // ViewerGL::transferBufferFromRAMtoGPU

void
ViewerGL::clearLastRenderedImage()
{
    assert( qApp && qApp->thread() == QThread::currentThread() );

    ViewerInstance* internalNode = getInternalNode();

    for (int i = 0; i < 2; ++i) {
        for (U32 j = 0; j < _imp->displayTextures[i].lastRenderedTiles.size(); ++j) {
            _imp->displayTextures[i].lastRenderedTiles[j].reset();
        }
        if (_imp->displayTextures[i].memoryHeldByLastRenderedImages > 0) {
            internalNode->unregisterPluginMemory(_imp->displayTextures[i].memoryHeldByLastRenderedImages);
            _imp->displayTextures[i].memoryHeldByLastRenderedImages = 0;
        }
    }
}

void
ViewerGL::disconnectInputTexture(int textureIndex, bool clearRoD)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    assert(textureIndex == 0 || textureIndex == 1);
    if (_imp->displayTextures[textureIndex].isVisible) {
        _imp->displayTextures[textureIndex].isVisible = false;
        if (clearRoD) {
            RectI r(0, 0, 0, 0);
            _imp->infoViewer[textureIndex]->setDataWindow(r);
        }
    }
}

void
ViewerGL::setGain(double d)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    _imp->displayTextures[0].gain = d;
    _imp->displayTextures[1].gain = d;
    for (std::size_t i = 0; i < _imp->partialUpdateTextures.size(); ++i) {
        _imp->partialUpdateTextures[i].gain = d;
    }
}

void
ViewerGL::setGamma(double g)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    _imp->displayTextures[0].gamma = g;
    _imp->displayTextures[1].gamma = g;
    for (std::size_t i = 0; i < _imp->partialUpdateTextures.size(); ++i) {
        _imp->partialUpdateTextures[i].gamma = g;
    }
}

void
ViewerGL::setLut(int lut)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    _imp->displayingImageLut = (ViewerColorSpaceEnum)lut;
}

#define QMouseEventLocalPos(e) ( e->localPos() )

void
ViewerGL::mousePressEvent(QMouseEvent* e)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    if ( !_imp->viewerTab->getGui() ) {
        return;
    }

    _imp->viewerTab->onMousePressCalledInViewer();

    _imp->hasMovedSincePress = false;
    // the pressure of the next pen up, if no tablet event sets it: "If a pen has only two states (eg: a
    // mouse button), these should map to 0.0 and 1.0" (ofxInteract.h)
    _imp->pressureOnRelease = 0.;
    if ( (e->buttons() == Qt::LeftButton) && !(e->modifiers() &  Qt::MetaModifier) ) {
        _imp->pointerTypeOnPress = ePenTypeLMB;
    } else if ( (e->buttons() == Qt::RightButton) || (e->buttons() == Qt::LeftButton  && (e->modifiers() &  Qt::MetaModifier)) ) {
        _imp->pointerTypeOnPress = ePenTypeRMB;
    } else if ( (e->buttons() == Qt::MiddleButton)  || (e->buttons() == Qt::LeftButton  && (e->modifiers() &  Qt::AltModifier)) ) {
        _imp->pointerTypeOnPress = ePenTypeMMB;
    }


    ///Set focus on user click
    setFocus();

    Qt::KeyboardModifiers modifiers = e->modifiers();
    Qt::MouseButton button = e->button();

    if ( buttonDownIsLeft(e) ) {
        NodeGuiIPtr gui_i = _imp->viewerTab->getInternalNode()->getNode()->getNodeGui();
        assert(gui_i);
        NodeGuiPtr gui = std::dynamic_pointer_cast<NodeGui>(gui_i);
        _imp->viewerTab->getGui()->selectNode(gui);
    }

    _imp->oldClick = e->pos();
    _imp->lastMousePosition = e->pos();
    QPointF zoomPos;
    double zoomScreenPixelWidth, zoomScreenPixelHeight; // screen pixel size in zoom coordinates
    {
        QMutexLocker l(&_imp->zoomCtxMutex);
        zoomPos = _imp->zoomCtx.toZoomCoordinates( e->x(), e->y() );
        zoomScreenPixelWidth = _imp->zoomCtx.screenPixelWidth();
        zoomScreenPixelHeight = _imp->zoomCtx.screenPixelHeight();
    }
    RectD userRoI;
    bool userRoIEnabled;
    {
        QMutexLocker l(&_imp->userRoIMutex);
        userRoI = _imp->userRoI;
        userRoIEnabled = _imp->userRoIEnabled;
    }
    // the drags of the region of interest follow the pointer from the press (penMotionInternal())
    _imp->userRoIPressPos = zoomPos;
    _imp->userRoIAtPress = userRoI;
    bool overlaysCaught = false;
    bool mustRedraw = false;
    bool hasPickers = _imp->viewerTab->getGui()->hasPickers();

    if (!overlaysCaught &&
        buttonDownIsLeft(e) &&
        _imp->buildUserRoIOnNextPress) {
        _imp->draggedUserRoI.x1 = zoomPos.x();
        _imp->draggedUserRoI.y1 = zoomPos.y();
        _imp->draggedUserRoI.x2 = _imp->draggedUserRoI.x1 + 1;
        _imp->draggedUserRoI.y2 = _imp->draggedUserRoI.y1 + 1;
        _imp->buildUserRoIOnNextPress = false;
        _imp->ms = eMouseStateBuildingUserRoI;
        overlaysCaught = true;
        mustRedraw = true;
    }

    if ( !overlaysCaught &&
         ( buttonDownIsMiddle(e) ||
           ( ( (e)->buttons() == Qt::RightButton ) && ( buttonMetaAlt(e) == Qt::AltModifier) ) ) &&
         !modifierHasControl(e) ) {
        // middle (or Alt + left) or Alt + right = pan
        _imp->ms = eMouseStateDraggingImage;
        _imp->panCursorState = appPTR->getCurrentSettings()->isViewerPanPastScreenEdgeEnabled() ?
                               Implementation::ePanCursorStateNotMoved : Implementation::ePanCursorStateCantMove;
        overlaysCaught = true;
    }
    if ( !overlaysCaught &&
         ( ( (e->buttons() & Qt::MiddleButton) &&
             ( ( buttonMetaAlt(e) == Qt::AltModifier) || (e->buttons() & Qt::LeftButton) ) ) ||
           ( (e->buttons() & Qt::LeftButton) &&
             ( buttonMetaAlt(e) == (Qt::AltModifier | Qt::MetaModifier) ) ) ) ) {
        // Alt + middle or Left + middle or Crtl + Alt + Left = zoom
        _imp->ms = eMouseStateZoomingImage;
        overlaysCaught = true;
    }


    // process the wipe tool events before the plugin overlays
    if ( !overlaysCaught &&
         _imp->overlay &&
         isWipeHandleVisible() &&
         buttonDownIsLeft(e) &&
         _imp->isNearbyWipeCenter(zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight) ) {
        _imp->ms = eMouseStateDraggingWipeCenter;
        overlaysCaught = true;
        mustRedraw = true;
    }
    if ( !overlaysCaught &&
         _imp->overlay &&
         isWipeHandleVisible() &&
         buttonDownIsLeft(e) &&
         _imp->isNearbyWipeMixHandle(zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight) ) {
        _imp->ms = eMouseStateDraggingWipeMixHandle;
        overlaysCaught = true;
        mustRedraw = true;
    }
    if ( !overlaysCaught &&
         _imp->overlay &&
         isWipeHandleVisible() &&
         buttonDownIsLeft(e) &&
         _imp->isNearbyWipeRotateBar(zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight) ) {
        _imp->ms = eMouseStateRotatingWipeHandle;
        overlaysCaught = true;
        mustRedraw = true;
    }

    // A color picker armed in a settings panel gets the picking clicks, and the left click that turns it
    // off after a pick, before the overlays: an overlay that uses the same clicks (the RotoPaint paint
    // tools paint on any click) would prevent picking (#206).
    const bool pickColorClick = isMouseShortcut(kShortcutGroupViewer, kShortcutIDMousePickColor, modifiers, button);
    const bool pickInputColorClick = isMouseShortcut(kShortcutGroupViewer, kShortcutIDMousePickInputColor, modifiers, button);
    const bool rectanglePickInputClick = isMouseShortcut(kShortcutGroupViewer, kShortcutIDMouseRectanglePickInput, modifiers, button);
    const bool rectanglePickClick = rectanglePickInputClick ||
                                    isMouseShortcut(kShortcutGroupViewer, kShortcutIDMouseRectanglePick, modifiers, button);
    const bool pickerTakesClick = hasPickers && displayingImage() &&
                                  ( pickColorClick || pickInputColorClick || rectanglePickClick ||
                                    ( (_imp->pickerState != ePickerStateInactive) && buttonDownIsLeft(e) ) );

    // process plugin overlays
    if (!overlaysCaught &&
        !pickerTakesClick &&
        (_imp->ms == eMouseStateUndefined) &&
        _imp->overlay) {
        overlaysCaught = _imp->viewerTab->notifyOverlaysPenDown(RenderScale::fromMipmapLevel(getCurrentMipmapLevel()), _imp->pointerTypeOnPress, QMouseEventLocalPos(e), zoomPos, _imp->pressureOnPress, currentTimeForEvent(e), QtEnumConvert::fromQtModifiers( e->modifiers() ));
        if (overlaysCaught) {
            mustRedraw = true;
        }
        updateOverlayCursor();
    }

    if ( !overlaysCaught && pickColorClick && displayingImage() ) {
        // picker with single-point selection
        _imp->pickerState = ePickerStatePoint;
        if ( pickColor(widgetPixelCenterToZoomCoordinates( QMouseEventLocalPos(e) ), false) ) {
            _imp->ms = eMouseStatePickingColor;
            mustRedraw = true;
            overlaysCaught = true;
        }
    }

    if ( !overlaysCaught && pickInputColorClick && displayingImage() ) {
        // picker with single-point selection
        _imp->pickerState = ePickerStatePoint;
        if ( pickColor(widgetPixelCenterToZoomCoordinates( QMouseEventLocalPos(e) ), true) ) {
            _imp->ms = eMouseStatePickingInputColor;
            mustRedraw = true;
            overlaysCaught = true;
        } else {
            // the node has no input here: also erase the mark of the previous pick
            _imp->pickerState = ePickerStateInactive;
            mustRedraw = true;
        }
    }

    if ( !overlaysCaught && rectanglePickClick && displayingImage() ) {
        // start picker with rectangle selection (picked color is the average over the rectangle)
        _imp->pickerState = ePickerStateRectangle;
        _imp->pickerRectFromInput = rectanglePickInputClick;
        _imp->pickerRect.setTopLeft(zoomPos);
        _imp->pickerRect.setBottomRight(zoomPos);
        _imp->ms = eMouseStateBuildingPickerRectangle;
        mustRedraw = true;
        overlaysCaught = true;
    }
    if ( !overlaysCaught &&
         (_imp->pickerState != ePickerStateInactive) &&
         buttonDownIsLeft(e) &&
         displayingImage() ) {
        // disable picker if picker is set when clicking
        _imp->pickerState = ePickerStateInactive;
        mustRedraw = true;
        overlaysCaught = true;
    }

    if ( hasPickers && (_imp->pickerState == ePickerStateInactive) ) {
        _imp->viewerTab->getGui()->clearColorPickers();
        unsetCursor();
    }

    if ( !overlaysCaught &&
         buttonDownIsLeft(e) &&
         userRoIEnabled &&
         isNearByUserRoIBottomEdge(userRoI, zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight) ) {
        // start dragging the bottom edge of the user ROI
        _imp->ms = eMouseStateDraggingRoiBottomEdge;
        overlaysCaught = true;
        mustRedraw = true;
    }
    if ( !overlaysCaught &&
         buttonDownIsLeft(e) &&
         userRoIEnabled &&
         isNearByUserRoILeftEdge(userRoI, zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight) ) {
        // start dragging the left edge of the user ROI
        _imp->ms = eMouseStateDraggingRoiLeftEdge;
        overlaysCaught = true;
        mustRedraw = true;
    }
    if ( !overlaysCaught &&
         buttonDownIsLeft(e) &&
         userRoIEnabled && isNearByUserRoIRightEdge(userRoI, zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight) ) {
        // start dragging the right edge of the user ROI
        _imp->ms = eMouseStateDraggingRoiRightEdge;
        overlaysCaught = true;
        mustRedraw = true;
    }
    if ( !overlaysCaught &&
         buttonDownIsLeft(e) &&
         userRoIEnabled &&
         isNearByUserRoITopEdge(userRoI, zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight) ) {
        // start dragging the top edge of the user ROI
        _imp->ms = eMouseStateDraggingRoiTopEdge;
        overlaysCaught = true;
        mustRedraw = true;
    }
    if ( !overlaysCaught &&
         buttonDownIsLeft(e) &&
         userRoIEnabled &&
         isNearByUserRoI( (userRoI.x1 + userRoI.x2) / 2., (userRoI.y1 + userRoI.y2) / 2.,
                          zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight ) ) {
        // start dragging the midpoint of the user ROI
        _imp->ms = eMouseStateDraggingRoiCross;
        overlaysCaught = true;
        mustRedraw = true;
    }
    if ( !overlaysCaught &&
         buttonDownIsLeft(e) &&
         userRoIEnabled &&
         isNearByUserRoI(userRoI.x1, userRoI.y2, zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight) ) {
        // start dragging the topleft corner of the user ROI
        _imp->ms = eMouseStateDraggingRoiTopLeft;
        overlaysCaught = true;
        mustRedraw = true;
    }
    if ( !overlaysCaught &&
         buttonDownIsLeft(e) &&
         userRoIEnabled &&
         isNearByUserRoI(userRoI.x2, userRoI.y2, zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight) ) {
        // start dragging the topright corner of the user ROI
        _imp->ms = eMouseStateDraggingRoiTopRight;
        overlaysCaught = true;
        mustRedraw = true;
    }
    if ( !overlaysCaught &&
         buttonDownIsLeft(e) &&
         userRoIEnabled &&
         isNearByUserRoI(userRoI.x1, userRoI.y1, zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight) ) {
        // start dragging the bottomleft corner of the user ROI
        _imp->ms = eMouseStateDraggingRoiBottomLeft;
        overlaysCaught = true;
        mustRedraw = true;
    }
    if ( !overlaysCaught &&
         buttonDownIsLeft(e) &&
         userRoIEnabled &&
         isNearByUserRoI(userRoI.x2, userRoI.y1, zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight) ) {
        // start dragging the bottomright corner of the user ROI
        _imp->ms = eMouseStateDraggingRoiBottomRight;
        overlaysCaught = true;
        mustRedraw = true;
    }

    if ( !overlaysCaught &&
         buttonDownIsRight(e) ) {
        _imp->menu->exec( mapToGlobal( e->pos() ) );
        // the menu took the release: no pen up will come for this pen down (ViewerTab's hasPenDown means that one will)
        _imp->viewerTab->notifyOverlaysPenCancelled();
        overlaysCaught = true;
    }
    if ( !overlaysCaught &&
         buttonDownIsLeft(e) ) {
        ///build selection rectangle
        _imp->selectionRectangle.setTopLeft(zoomPos);
        _imp->selectionRectangle.setBottomRight(zoomPos);
        _imp->lastDragStartPos = zoomPos;
        _imp->ms = eMouseStateSelecting;
        if ( !modCASIsControl(e) ) {
            // when the overlays are shown, they got this pen down (notifyOverlaysPenDown above)
            // before the clear, so the OFX plug-ins know its modifiers (ofxNatron.h extensions 7, 13)
            Q_EMIT selectionCleared( e->modifiers() );
            mustRedraw = true;
        }
        overlaysCaught = true;
    }
    Q_UNUSED(overlaysCaught);

    if (mustRedraw) {
        update();
    }
} // mousePressEvent

void
ViewerGL::mouseReleaseEvent(QMouseEvent* e)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );

    if ( !_imp->viewerTab->getGui() ) {
        return;
    }

    _imp->pressureOnPress = 1;
    _imp->pointerTypeOnPress = ePenTypeLMB;

    if (_imp->ms == eMouseStateBuildingPickerRectangle) {
        updateRectangleColorPicker();
        if ( _imp->pickerRectFromInput && !hasInputOfViewedNode() ) {
            // nothing to pick from: as in mousePressEvent() for a single point. A rectangle that holds no pixel (a click
            // without a drag) doesn't end the picking
            _imp->pickerState = ePickerStateInactive;
            if ( _imp->viewerTab->getGui()->hasPickers() ) {
                _imp->viewerTab->getGui()->clearColorPickers();
                unsetCursor();
            }
        }
    }

    if (_imp->ms == eMouseStateSelecting) {
        if (_imp->hasMovedSincePress) {
            Q_EMIT selectionRectangleChanged( true, e->modifiers() );
        }
    } else if (_imp->ms == eMouseStateBuildingUserRoI) {
        QMutexLocker k(&_imp->userRoIMutex);
        _imp->userRoI = _imp->draggedUserRoI;
    }


    _imp->hasMovedSincePress = false;

    // Always redraw if mouse state changes (e.g. from hovering something)
    bool mustRedraw = (_imp->ms != eMouseStateUndefined);
    _imp->ms = eMouseStateUndefined;
    QPointF zoomPos;
    {
        QMutexLocker l(&_imp->zoomCtxMutex);
        zoomPos = _imp->zoomCtx.toZoomCoordinates( e->x(), e->y() );
    }
    if ( _imp->viewerTab->notifyOverlaysPenUp(RenderScale::fromMipmapLevel(getCurrentMipmapLevel()), QMouseEventLocalPos(e), zoomPos, _imp->pressureOnRelease, currentTimeForEvent(e), QtEnumConvert::fromQtModifiers( e->modifiers() )) ) {
        mustRedraw = true;
    }
    updateOverlayCursor();
    if (mustRedraw) {
        update();
    }

    if (_imp->renderOnPenUp) {
        _imp->renderOnPenUp = false;
        getInternalNode()->renderCurrentFrame(true);
    }
} // ViewerGL::mouseReleaseEvent

void
ViewerGL::mouseMoveEvent(QMouseEvent* e)
{
    // mouse tracking is on: the pen is up (pressure 0) unless a button is down
    const double pressure = (e->buttons() == Qt::NoButton) ? 0. : 1.;
    if ( !penMotionInternal(QMouseEventLocalPos(e), pressure, currentTimeForEvent(e), e) ) {
        QOpenGLWidget::mouseMoveEvent(e);
    }
} // mouseMoveEvent

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
static constexpr QPointingDevice::PointerType kTabletPointerCursor = QPointingDevice::PointerType::Cursor;
static constexpr QPointingDevice::PointerType kTabletPointerEraser = QPointingDevice::PointerType::Eraser;
static constexpr QPointingDevice::PointerType kTabletPointerPen = QPointingDevice::PointerType::Pen;
#else
static constexpr QTabletEvent::PointerType kTabletPointerCursor = QTabletEvent::Cursor;
static constexpr QTabletEvent::PointerType kTabletPointerEraser = QTabletEvent::Eraser;
static constexpr QTabletEvent::PointerType kTabletPointerPen = QTabletEvent::Pen;
#endif

void
ViewerGL::tabletEvent(QTabletEvent* e)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const QPointF localPos = e->position();
#else
    const QPointF localPos = e->posF();
#endif
    qreal pressure = e->pressure();
    if (pressure <= 0.) {
        // Some tablets seem to return pressure between -0.5 and 0.5
        // This is probably a Qt bug, see https://github.com/MrKepzie/Natron/issues/1697
        pressure += 1.;
    }
    switch ( e->type() ) {
    case QEvent::TabletPress: {
        switch ( e->pointerType() ) {
        case kTabletPointerCursor:
            _imp->pointerTypeOnPress  = ePenTypeCursor;
            break;
        case kTabletPointerEraser:
            _imp->pointerTypeOnPress  = ePenTypeEraser;
            break;
        case kTabletPointerPen:
        default:
            _imp->pointerTypeOnPress  = ePenTypePen;
            break;
        }
        _imp->pressureOnPress = pressure;
        QOpenGLWidget::tabletEvent(e);
        break;
    }
    case QEvent::TabletRelease: {
        // the pen has left the tablet: pressure 0 (the fix-up above turns the tablet's 0 into 1)
        _imp->pressureOnRelease = 0.;
        QOpenGLWidget::tabletEvent(e);
        break;
    }
    case QEvent::TabletMove: {
        if (e->buttons() == Qt::NoButton) {
            // the pen hovers over the tablet (the pressure fix above turns its 0 into 1)
            pressure = 0.;
        }
        if ( !penMotionInternal(localPos, pressure, currentTimeForEvent(e), e) ) {
            QOpenGLWidget::tabletEvent(e);
        } else {
            e->accept();
        }
        break;
    }
    default:
        break;
    }
}

// Whether e is a motion of a mouse or a touchpad, whose next motions start from where the cursor is moved: not of a pen
// or a finger, which give the cursor their own position
static bool
isMouseMotion(const QInputEvent* e)
{
    if ( !e || (e->type() != QEvent::MouseMove) ) {
        return false;
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const QInputDevice::DeviceType type = e->deviceType();

    return (type == QInputDevice::DeviceType::Mouse) || (type == QInputDevice::DeviceType::TouchPad);
#else
    return static_cast<const QMouseEvent*>(e)->source() == Qt::MouseEventNotSynthesized;
#endif
}

bool
ViewerGL::penMotionInternal(const QPointF& widgetPos,
                            double pressure,
                            double timestamp,
                            QInputEvent* e)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );

    ///The app is closing don't do anything
    Gui* gui = _imp->viewerTab->getGui();
    if ( !gui || !getInternalNode() ) {
        return false;
    }

    _imp->hasMovedSincePress = true;

    // rounded, as by QMouseEvent::pos()
    const int x = qRound( widgetPos.x() );
    const int y = qRound( widgetPos.y() );
    QPointF zoomPos;

    // if the picker was deselected, this fixes the picer State
    // (see issue #133 https://github.com/MrKepzie/Natron/issues/133 )
    // Edited: commented-out we need the picker state to be active even if there are no color pickers active because parametric
    // parameters may use it
    //if ( !gui->hasPickers() ) {
    //    _imp->pickerState = ePickerStateInactive;
    //}

    double zoomScreenPixelWidth, zoomScreenPixelHeight; // screen pixel size in zoom coordinates
    {
        QMutexLocker l(&_imp->zoomCtxMutex);
        zoomPos = _imp->zoomCtx.toZoomCoordinates(x, y);
        zoomScreenPixelWidth = _imp->zoomCtx.screenPixelWidth();
        zoomScreenPixelHeight = _imp->zoomCtx.screenPixelHeight();
    }

    const QPointF pixelPos = widgetPixelCenterToZoomCoordinates(widgetPos);
    updateInfoWidgetColorPicker(pixelPos);
    if ( _imp->viewerTab->isViewersSynchroEnabled() ) {
        const std::list<ViewerTab*>& allViewers = gui->getViewersList();
        for (std::list<ViewerTab*>::const_iterator it = allViewers.begin(); it != allViewers.end(); ++it) {
            if ( (*it)->getViewer() != this ) {
                (*it)->getViewer()->updateInfoWidgetColorPicker(pixelPos);
            }
        }
    }

    //update the cursor if it is hovering an overlay and we're not dragging the image
    bool userRoIEnabled;
    RectD userRoI;
    {
        QMutexLocker l(&_imp->userRoIMutex);
        userRoI = _imp->userRoI;
        userRoIEnabled = _imp->userRoIEnabled;
    }
    bool mustRedraw = false;
    bool wasHovering = _imp->hs != eHoverStateNothing;
    bool cursorSet = false;
    if ( (_imp->ms != eMouseStateDraggingImage) && _imp->overlay ) {
        _imp->hs = eHoverStateNothing;
        if ( isWipeHandleVisible() && _imp->isNearbyWipeCenter(zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight) ) {
            setCursor( QCursor(Qt::SizeAllCursor) );
            cursorSet = true;
        } else if ( isWipeHandleVisible() && _imp->isNearbyWipeMixHandle(zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight) ) {
            _imp->hs = eHoverStateWipeMix;
            mustRedraw = true;
        } else if ( isWipeHandleVisible() && _imp->isNearbyWipeRotateBar(zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight) ) {
            _imp->hs = eHoverStateWipeRotateHandle;
            mustRedraw = true;
        } else if (userRoIEnabled) {
            if ( isNearByUserRoIBottomEdge(userRoI, zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight)
                 || isNearByUserRoITopEdge(userRoI, zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight)
                 || ( _imp->ms == eMouseStateDraggingRoiBottomEdge)
                 || ( _imp->ms == eMouseStateDraggingRoiTopEdge) ) {
                setCursor( QCursor(Qt::SizeVerCursor) );
                cursorSet = true;
            } else if ( isNearByUserRoILeftEdge(userRoI, zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight)
                        || isNearByUserRoIRightEdge(userRoI, zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight)
                        || ( _imp->ms == eMouseStateDraggingRoiLeftEdge)
                        || ( _imp->ms == eMouseStateDraggingRoiRightEdge) ) {
                setCursor( QCursor(Qt::SizeHorCursor) );
                cursorSet = true;
            } else if ( isNearByUserRoI( (userRoI.x1 + userRoI.x2) / 2, (userRoI.y1 + userRoI.y2) / 2, zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight )
                        || ( _imp->ms == eMouseStateDraggingRoiCross) ) {
                setCursor( QCursor(Qt::SizeAllCursor) );
                cursorSet = true;
            } else if ( isNearByUserRoI(userRoI.x2, userRoI.y1, zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight) ||
                        isNearByUserRoI(userRoI.x1, userRoI.y2, zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight) ||
                        ( _imp->ms == eMouseStateDraggingRoiBottomRight) ||
                        ( _imp->ms == eMouseStateDraggingRoiTopLeft) ) {
                setCursor( QCursor(Qt::SizeFDiagCursor) );
                cursorSet = true;
            } else if ( isNearByUserRoI(userRoI.x1, userRoI.y1, zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight) ||
                        isNearByUserRoI(userRoI.x2, userRoI.y2, zoomPos, zoomScreenPixelWidth, zoomScreenPixelHeight) ||
                        ( _imp->ms == eMouseStateDraggingRoiBottomLeft) ||
                        ( _imp->ms == eMouseStateDraggingRoiTopRight) ) {
                setCursor( QCursor(Qt::SizeBDiagCursor) );
                cursorSet = true;
            }
        }
    }

    if ( (_imp->hs == eHoverStateNothing) && wasHovering ) {
        mustRedraw = true;
    }

    QPoint newClick(x, y);
    if (_imp->ms == eMouseStateDraggingImage) {
        _imp->followPanCursor(newClick);
    }
    QPoint oldClick = _imp->oldClick;
    QPointF newClick_opengl, oldClick_opengl, oldPosition_opengl;
    {
        QMutexLocker l(&_imp->zoomCtxMutex);
        newClick_opengl = _imp->zoomCtx.toZoomCoordinates( newClick.x(), newClick.y() );
        oldClick_opengl = _imp->zoomCtx.toZoomCoordinates( oldClick.x(), oldClick.y() );
        oldPosition_opengl = _imp->zoomCtx.toZoomCoordinates( _imp->lastMousePosition.x(), _imp->lastMousePosition.y() );
    }
    double dx = ( oldClick_opengl.x() - newClick_opengl.x() );
    double dy = ( oldClick_opengl.y() - newClick_opengl.y() );
    double dxSinceLastMove = ( oldPosition_opengl.x() - newClick_opengl.x() );
    double dySinceLastMove = ( oldPosition_opengl.y() - newClick_opengl.y() );
    bool overlaysCaughtByPlugin = false;
    switch (_imp->ms) {
    case eMouseStateDraggingImage: {
        {
            QMutexLocker l(&_imp->zoomCtxMutex);
            _imp->zoomCtx.translate(dx, dy);
            _imp->zoomOrPannedSinceLastFit = true;
        }
        _imp->oldClick = newClick;

        if ( _imp->viewerTab->isViewersSynchroEnabled() ) {
            _imp->viewerTab->synchronizeOtherViewersProjection();
        }

        checkIfViewPortRoIValidOrRender();
        if ( isMouseMotion(e) ) {
            _imp->continuePanAtScreenEdge(newClick);
        }

        //  else {
        mustRedraw = true;
        // }
        // no need to update the color picker or mouse posn: they should be unchanged
        break;
    }
    case eMouseStateZoomingImage: {
        double zoomFactor;
        int delta = 2 * ( ( x - _imp->lastMousePosition.x() ) - ( y - _imp->lastMousePosition.y() ) );
        double scaleFactor = std::pow(NATRON_WHEEL_ZOOM_PER_DELTA, delta); // no need to use ipow() here, because the result is not cast to int
        {
            QMutexLocker l(&_imp->zoomCtxMutex);
            _imp->zoomCtx.zoom(oldClick_opengl.x(), oldClick_opengl.y(), scaleFactor);
            zoomFactor = _imp->zoomCtx.factor();
        }
        _imp->zoomOrPannedSinceLastFit = true;
        int zoomValue = (int)(100 * zoomFactor);
        if (zoomValue == 0) {
            zoomValue = 1;     // sometimes, floor(100*0.01) makes 0
        }
        assert(zoomValue > 0);
        Q_EMIT zoomChanged(zoomValue);

        if ( _imp->viewerTab->isViewersSynchroEnabled() ) {
            _imp->viewerTab->synchronizeOtherViewersProjection();
        }

        //_imp->oldClick = newClick; // don't update oldClick! this is the zoom center
        _imp->viewerTab->getInternalNode()->renderCurrentFrame(true);

        //  else {
        mustRedraw = true;
        // }
        // no need to update the color picker or mouse posn: they should be unchanged
        break;
    }
    case eMouseStateDraggingRoiBottomEdge:
    case eMouseStateDraggingRoiLeftEdge:
    case eMouseStateDraggingRoiRightEdge:
    case eMouseStateDraggingRoiTopEdge:
    case eMouseStateDraggingRoiCross:
    case eMouseStateDraggingRoiTopLeft:
    case eMouseStateDraggingRoiTopRight:
    case eMouseStateDraggingRoiBottomRight:
    case eMouseStateDraggingRoiBottomLeft: {
        // the edges move with the pointer from where they were at the press, so that they stay under it: an edge
        // stops at one unit from the opposite edge, and follows the pointer again when it comes back
        const RectD& r0 = _imp->userRoIAtPress;
        const double dx = zoomPos.x() - _imp->userRoIPressPos.x();
        const double dy = zoomPos.y() - _imp->userRoIPressPos.y();
        const MouseStateEnum ms = _imp->ms;
        RectD r = r0;
        if (ms == eMouseStateDraggingRoiCross) {
            r.translate(dx, dy);
        } else {
            const bool left = (ms == eMouseStateDraggingRoiLeftEdge) || (ms == eMouseStateDraggingRoiTopLeft) || (ms == eMouseStateDraggingRoiBottomLeft);
            const bool right = (ms == eMouseStateDraggingRoiRightEdge) || (ms == eMouseStateDraggingRoiTopRight) || (ms == eMouseStateDraggingRoiBottomRight);
            const bool bottom = (ms == eMouseStateDraggingRoiBottomEdge) || (ms == eMouseStateDraggingRoiBottomLeft) || (ms == eMouseStateDraggingRoiBottomRight);
            const bool top = (ms == eMouseStateDraggingRoiTopEdge) || (ms == eMouseStateDraggingRoiTopLeft) || (ms == eMouseStateDraggingRoiTopRight);
            if (left) {
                r.x1 = std::min(r0.x1 + dx, r0.x2 - 1);
            }
            if (right) {
                r.x2 = std::max(r0.x2 + dx, r0.x1 + 1);
            }
            if (bottom) {
                r.y1 = std::min(r0.y1 + dy, r0.y2 - 1);
            }
            if (top) {
                r.y2 = std::max(r0.y2 + dy, r0.y1 + 1);
            }
        }
        {
            QMutexLocker l(&_imp->userRoIMutex);
            _imp->userRoI = r;
        }
        if ( displayingImage() ) {
            _imp->renderOnPenUp = true;
        }
        mustRedraw = true;
        break;
    }
    case eMouseStateBuildingUserRoI: {
        // the rectangle between the press point and the pointer, whichever corner the drag started from, at least one
        // unit wide and high, as on the press
        const QPointF& start = _imp->userRoIPressPos;
        _imp->draggedUserRoI.x1 = std::min( start.x(), zoomPos.x() );
        _imp->draggedUserRoI.x2 = std::max( std::max( start.x(), zoomPos.x() ), _imp->draggedUserRoI.x1 + 1 );
        _imp->draggedUserRoI.y1 = std::min( start.y(), zoomPos.y() );
        _imp->draggedUserRoI.y2 = std::max( std::max( start.y(), zoomPos.y() ), _imp->draggedUserRoI.y1 + 1 );
        if ( displayingImage() ) {
            _imp->renderOnPenUp = true;
        }
        mustRedraw = true;
        break;
    }
    case eMouseStateDraggingWipeCenter: {
        QMutexLocker l(&_imp->wipeControlsMutex);
        _imp->wipeCenter.rx() -= dxSinceLastMove;
        _imp->wipeCenter.ry() -= dySinceLastMove;
        mustRedraw = true;
        break;
    }
    case eMouseStateDraggingWipeMixHandle: {
        QMutexLocker l(&_imp->wipeControlsMutex);
        double angle = std::atan2( zoomPos.y() - _imp->wipeCenter.y(), zoomPos.x() - _imp->wipeCenter.x() );
        double prevAngle = std::atan2( oldPosition_opengl.y() - _imp->wipeCenter.y(),
                                       oldPosition_opengl.x() - _imp->wipeCenter.x() );
        _imp->mixAmount -= (angle - prevAngle);
        _imp->mixAmount = std::max( 0., std::min(_imp->mixAmount, 1.) );
        mustRedraw = true;
        break;
    }
    case eMouseStateRotatingWipeHandle: {
        QMutexLocker l(&_imp->wipeControlsMutex);
        double angle = std::atan2( zoomPos.y() - _imp->wipeCenter.y(), zoomPos.x() - _imp->wipeCenter.x() );
        _imp->wipeAngle = angle;
        double closestPI2 = M_PI_2 * std::floor(_imp->wipeAngle / M_PI_2 + 0.5);
        if (std::fabs(_imp->wipeAngle - closestPI2) < 0.1) {
            // snap to closest multiple of PI / 2.
            _imp->wipeAngle = closestPI2;
        }

        mustRedraw = true;
        break;
    }
    case eMouseStatePickingColor: {
        pickColor(pixelPos, false);
        mustRedraw = true;
        break;
    }
    case eMouseStatePickingInputColor: {
        pickColor(pixelPos, true);
        mustRedraw = true;
        break;
    }
    case eMouseStateBuildingPickerRectangle: {
        QPointF btmRight = _imp->pickerRect.bottomRight();
        btmRight.rx() -= dxSinceLastMove;
        btmRight.ry() -= dySinceLastMove;
        _imp->pickerRect.setBottomRight(btmRight);
        mustRedraw = true;
        break;
    }
    case eMouseStateSelecting: {
        _imp->refreshSelectionRectangle(zoomPos);
        mustRedraw = true;
        Q_EMIT selectionRectangleChanged( false, e ? e->modifiers() : QGuiApplication::queryKeyboardModifiers() );
    }; break;
    default: {
        QPointF localPos(x, y);
        if ( _imp->overlay &&
             _imp->viewerTab->notifyOverlaysPenMotion(RenderScale::fromMipmapLevel(getCurrentMipmapLevel()), localPos, zoomPos, pressure, timestamp,
                                                      QtEnumConvert::fromQtModifiers( e ? e->modifiers() : QGuiApplication::queryKeyboardModifiers() ))) {
            mustRedraw = true;
            overlaysCaughtByPlugin = true;
        }
        break;
    }
    } // switch

    if (mustRedraw) {
        update();
    }
    _imp->lastMousePosition = newClick;
    if (!cursorSet) {
        if ( _imp->viewerTab->getGui()->hasPickers() ) {
            setCursor( appPTR->getColorPickerCursor() );
            _imp->setColorPickerCursor = true;
        } else if (!overlaysCaughtByPlugin && _imp->setColorPickerCursor) {
            unsetCursor();
            _imp->setColorPickerCursor = false;
        }
        updateOverlayCursor();
    } else {
        // the viewer shows its own cursor (wipe or user RoI handle): reset it when nobody asks for one
        _imp->setOverlayCursor = true;
    }

    return true;
} // ViewerGL::penMotionInternal

void
ViewerGL::mouseDoubleClickEvent(QMouseEvent* e)
{
    QPointF pos_opengl;
    {
        QMutexLocker l(&_imp->zoomCtxMutex);
        pos_opengl = _imp->zoomCtx.toZoomCoordinates( e->x(), e->y() );
    }
    if ( _imp->viewerTab->notifyOverlaysPenDoubleClick(RenderScale::fromMipmapLevel(getCurrentMipmapLevel()), QMouseEventLocalPos(e), pos_opengl) ) {
        update();
    }
    QOpenGLWidget::mouseDoubleClickEvent(e);
}

QPointF
ViewerGL::toZoomCoordinates(const QPointF& position) const
{
    QMutexLocker l(&_imp->zoomCtxMutex);

    return _imp->zoomCtx.toZoomCoordinates( position.x(), position.y() );
}

QPointF
ViewerGL::widgetPixelCenterToZoomCoordinates(const QPointF& widgetPos) const
{
    return toZoomCoordinates( QPointF(std::floor( widgetPos.x() ) + 0.5, std::floor( widgetPos.y() ) + 0.5) );
}

QPoint
ViewerGL::zoomCoordinatesToWidgetPixel(const QPointF& imgPos) const
{
    const QPointF pos = toWidgetCoordinates(imgPos);

    return QPoint( (int)std::floor( pos.x() ), (int)std::floor( pos.y() ) );
}

QPointF
ViewerGL::toWidgetCoordinates(const QPointF& position) const
{
    QMutexLocker l(&_imp->zoomCtxMutex);

    return _imp->zoomCtx.toWidgetCoordinates( position.x(), position.y() );
}

void
ViewerGL::getTopLeftAndBottomRightInZoomCoords(QPointF* topLeft,
                                               QPointF* bottomRight) const
{
    QMutexLocker l(&_imp->zoomCtxMutex);

    *topLeft = _imp->zoomCtx.toZoomCoordinates(0, 0);
    *bottomRight = _imp->zoomCtx.toZoomCoordinates(_imp->zoomCtx.screenWidth() - 1, _imp->zoomCtx.screenHeight() - 1);
}

// used to update the information bar at the bottom of the viewer (not for the ctrl-click color picker)
void
ViewerGL::updateColorPicker(int textureIndex,
                            int x,
                            int y)
{
    if ( (_imp->pickerState != ePickerStateInactive) || !_imp->viewerTab || !_imp->viewerTab->getGui() || _imp->viewerTab->getGui()->isGUIFrozen() ) {
        return;
    }

    const std::list<Histogram*>& histograms = _imp->viewerTab->getGui()->getHistograms();

    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    if ( !displayingImage() ) {
        for (std::list<Histogram*>::const_iterator it = histograms.begin(); it != histograms.end(); ++it) {
            if ( (*it)->getViewerTextureInputDisplayed() == textureIndex ) {
                (*it)->hideViewerCursor();
            }
        }
        if ( _imp->infoViewer[textureIndex]->colorVisible() ) {
            _imp->infoViewer[textureIndex]->hideColorInfo();
        }
        if (textureIndex == 0) {
            setParametricParamsPickerColor(OfxRGBAColourD(), false, false);
        }
        return;
    }


    QPoint pos;
    bool xInitialized = false;
    bool yInitialized = false;
    if (x != std::numeric_limits<int>::max()) {
        xInitialized = true;
        pos.setX(x);
    }
    if (y != std::numeric_limits<int>::max()) {
        yInitialized = true;
        pos.setY(y);
    }

    QPointF imgPosCanonical;
    if (!xInitialized || !yInitialized) {
        // synchronized viewers show the position in the viewer under the pointer, which may be at another place of this one
        const QPoint cursor = GuiTest::cursorPos();
        const ViewerGL* pointerViewer = this;
        if ( _imp->viewerTab->isViewersSynchroEnabled() ) {
            const std::list<ViewerTab*>& allViewers = _imp->viewerTab->getGui()->getViewersList();
            for (std::list<ViewerTab*>::const_iterator it = allViewers.begin(); it != allViewers.end(); ++it) {
                const ViewerGL* viewer = (*it)->getViewer();
                if ( viewer->isVisible() && viewer->rect().contains( viewer->mapFromGlobal(cursor) ) ) {
                    pointerViewer = viewer;
                }
            }
        }
        imgPosCanonical = pointerViewer->widgetPixelCenterToZoomCoordinates( pointerViewer->mapFromGlobal(cursor) );
        pos = zoomCoordinatesToWidgetPixel(imgPosCanonical);
    } else {
        imgPosCanonical = widgetPixelCenterToZoomCoordinates(pos);
    }

    float r, g, b, a;
    bool linear = appPTR->getCurrentSettings()->getColorPickerLinear();
    bool picked = false;
    RectD rod = getRoD(textureIndex);
    RectD formatCanonical = getCanonicalFormat(textureIndex);
    unsigned int mmLevel;
    if ( ( imgPosCanonical.x() >= rod.left() ) &&
         ( imgPosCanonical.x() < rod.right() ) &&
         ( imgPosCanonical.y() >= rod.bottom() ) &&
         ( imgPosCanonical.y() < rod.top() ) ) {
        if ( (pos.x() >= 0) && ( pos.x() < width() ) &&
             (pos.y() >= 0) && ( pos.y() < height() ) ) {
            ///if the clip to project format is enabled, make sure it is in the project format too
            bool clipping = isClippingImageToFormat();
            if ( !clipping ||
                 ( ( imgPosCanonical.x() >= formatCanonical.left() ) &&
                   ( imgPosCanonical.x() < formatCanonical.right() ) &&
                   ( imgPosCanonical.y() >= formatCanonical.bottom() ) &&
                   ( imgPosCanonical.y() < formatCanonical.top() ) ) ) {
                //imgPos must be in canonical coordinates
                picked = getColorAt(imgPosCanonical.x(), imgPosCanonical.y(), linear, textureIndex, &r, &g, &b, &a, &mmLevel);
            }
        }
    }
    if (!picked) {
        _imp->infoViewer[textureIndex]->setColorValid(false);
        if (textureIndex == 0) {
            setParametricParamsPickerColor(OfxRGBAColourD(), false, false);
        }
    } else {
        _imp->infoViewer[textureIndex]->setColorApproximated(mmLevel > 0);
        _imp->infoViewer[textureIndex]->setColorValid(true);
        if ( !_imp->infoViewer[textureIndex]->colorVisible() ) {
            _imp->infoViewer[textureIndex]->showColorInfo();
        }
        _imp->infoViewer[textureIndex]->setColor(r, g, b, a);

        if (textureIndex == 0) {
            OfxRGBAColourD interactColor = {r,g,b,a};
            setParametricParamsPickerColor(interactColor, true, true);
        }

        std::vector<double> colorVec(4);
        colorVec[0] = r;
        colorVec[1] = g;
        colorVec[2] = b;
        colorVec[3] = a;
        for (std::list<Histogram*>::const_iterator it = histograms.begin(); it != histograms.end(); ++it) {
            if ( (*it)->getViewerTextureInputDisplayed() == textureIndex ) {
                (*it)->setViewerCursor(colorVec);
            }
        }
    }
} // updateColorPicker

void
ViewerGL::setParametricParamsPickerColor(const OfxRGBAColourD& color, bool setColor, bool hasColor)
{
    if (!_imp->viewerTab->getGui()) {
        return;
    }
    const std::list<DockablePanel*>& panels = _imp->viewerTab->getGui()->getVisiblePanels();
    for (std::list<DockablePanel*>::const_iterator it = panels.begin(); it != panels.end(); ++it) {
        NodeSettingsPanel* nodePanel = dynamic_cast<NodeSettingsPanel*>(*it);
        if (!nodePanel) {
            continue;
        }
        NodeGuiPtr node = nodePanel->getNode();
        if (!node) {
            continue;
        }
        node->getNode()->getEffectInstance()->setInteractColourPicker_public(color, setColor, hasColor);
    }
}

bool
ViewerGL::checkIfViewPortRoIValidOrRenderForInput(int texIndex)
{
    if (!_imp->displayTextures[texIndex].texture) {
        // No OpenGL context (see transferBufferFromRAMtoGPU()): initializeGL() renders the frame again
        return true;
    }

    unsigned int mipmapLevel = std::max(getInternalNode()->getMipmapLevelFromZoomFactor(), getInternalNode()->getMipmapLevel());
    int closestPo2 = 1 << mipmapLevel;
    if (closestPo2 != _imp->displayTextures[texIndex].texture->getTextureRect().closestPo2) {
        return false;
    }
    RectI roiNotRounded;
    RectI roi = getImageRectangleDisplayedRoundedToTileSize(texIndex, _imp->displayTextures[texIndex].rod, _imp->displayTextures[texIndex].texture->getTextureRect().par, mipmapLevel, 0, 0, 0, &roiNotRounded);
    const RectI& currentTexRoi = _imp->displayTextures[texIndex].texture->getTextureRect();
    if (!currentTexRoi.contains(roi)) {
        return false;
    }
    _imp->displayTextures[texIndex].roiNotRoundedToTileSize.set(roiNotRounded);

    return true;
}

void
ViewerGL::checkIfViewPortRoIValidOrRender()
{
    for (int i = 0; i < 2; ++i) {
        if ( !checkIfViewPortRoIValidOrRenderForInput(i) ) {
            if ( !getViewerTab()->getGui()->getApp()->getProject()->isLoadingProject() ) {
                ViewerInstance* viewer = getInternalNode();
                assert(viewer);
                if (viewer) {
                    viewer->getRenderEngine()->abortRenderingAutoRestart();
                    viewer->renderCurrentFrame(true);
                }
            }
            break;
        }
    }
}

void
ViewerGL::wheelEvent(QWheelEvent* e)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );

    if (!_imp->viewerTab) {
        return QOpenGLWidget::wheelEvent(e);
    }

    // delta=120 is a standard wheel mouse click, but mice may be more accurate
    // - Apple Trackpad has an accuracy of delta=2
    // - Apple Magic Mouse has an accuracy of delta=2
    // - Apple Mighty Mouse has an accuracy of delta=28
    // - Logitech Wheel Mouse has an accuracy of delta=120
    // The Qt Unit is 8 deltas per degree.
    // delta/2 gives a reasonable value in pixels (for panning, etc).

    // frame seeking works both with horizontal and vertical wheel + control modifier
    if ( modCASIsControl(e) ) {
        const int delta_max = 28;
        // threshold delta to the range -delta_max..delta_max
        int delta = std::max( -delta_max, std::min(e->angleDelta().y(), delta_max) );

        _imp->wheelDeltaSeekFrame += delta;
        if (_imp->wheelDeltaSeekFrame <= -delta_max) {
            _imp->wheelDeltaSeekFrame += delta_max;
            _imp->viewerTab->nextFrame();
        } else if (_imp->wheelDeltaSeekFrame >= delta_max) {
            _imp->wheelDeltaSeekFrame -= delta_max;
            _imp->viewerTab->previousFrame();
        }

        return;
    }

    if (e->angleDelta().x() != 0) {
        // we only handle vertical motion for zooming
        return QOpenGLWidget::wheelEvent(e);
    }


    Gui* gui = _imp->viewerTab->getGui();
    if (!gui) {
        return QOpenGLWidget::wheelEvent(e);
    }

    NodeGuiIPtr nodeGui_i = _imp->viewerTab->getInternalNode()->getNode()->getNodeGui();
    NodeGuiPtr nodeGui = std::dynamic_pointer_cast<NodeGui>(nodeGui_i);
    gui->selectNode(nodeGui);

    double zoomFactor;
    unsigned int oldMipmapLevel, newMipmapLevel;
    double scaleFactor = std::pow( NATRON_WHEEL_ZOOM_PER_DELTA, e->angleDelta().y() );
    {
        QMutexLocker l(&_imp->zoomCtxMutex);
        QPointF zoomCenter = _imp->zoomCtx.toZoomCoordinates( e->position().x(), e->position().y() );

        zoomFactor = _imp->zoomCtx.factor();
        //oldMipmapLevel = std::log( zoomFactor >= 1 ? 1 : ipow( 2, -std::ceil(std::log(zoomFactor) / M_LN2) ) ) / M_LN2;
        oldMipmapLevel = zoomFactor >= 1 ? 0 : -std::ceil(std::log(zoomFactor) / M_LN2);

        _imp->zoomCtx.zoom(zoomCenter.x(), zoomCenter.y(), scaleFactor);
        zoomFactor = _imp->zoomCtx.factor();
    }
    //newMipmapLevel = std::log( zoomFactor >= 1 ? 1 : std::pow( 2, -std::ceil(std::log(zoomFactor) / M_LN2) ) ) / M_LN2;
    newMipmapLevel = zoomFactor >= 1 ? 0 : -std::ceil(std::log(zoomFactor) / M_LN2);
    _imp->zoomOrPannedSinceLastFit = true;
    int zoomValue = (int)(100 * zoomFactor);
    if (zoomValue == 0) {
        zoomValue = 1; // sometimes, floor(100*0.01) makes 0
    }
    assert(zoomValue > 0);
    Q_EMIT zoomChanged(zoomValue);

    if ( _imp->viewerTab->isViewersSynchroEnabled() ) {
        _imp->viewerTab->synchronizeOtherViewersProjection();
    }

    checkIfViewPortRoIValidOrRender();


    ///Clear green cached line so the user doesn't expect to see things in the cache
    ///since we're changing the zoom factor
    if (oldMipmapLevel != newMipmapLevel) {
        _imp->viewerTab->clearTimelineCacheLine();
    }
    update();
} // ViewerGL::wheelEvent

void
ViewerGL::zoomSlot(double v)
{
    zoomSlot( (int)( std::floor(v + 0.5) ) );
}

void
ViewerGL::zoomSlot(int v)
{
    assert(v > 0);
    setZoomFactorAroundCenter(v / 100.);
}

void
ViewerGL::setZoomFactorAroundCenter(double newZoomFactor)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );

    assert(newZoomFactor > 0.);
    unsigned int oldMipmapLevel, newMipmapLevel;
    //newMipmapLevel = std::log( newZoomFactor >= 1 ? 1 :
    //                           std::pow( 2, -std::ceil(std::log(newZoomFactor) / M_LN2) ) ) / M_LN2;
    newMipmapLevel = newZoomFactor >= 1 ? 0 : -std::ceil(std::log(newZoomFactor) / M_LN2);
    {
        QMutexLocker l(&_imp->zoomCtxMutex);
        //oldMipmapLevel = std::log( _imp->zoomCtx.factor() >= 1 ? 1 :
        //                           std::pow( 2, -std::ceil(std::log( _imp->zoomCtx.factor() ) / M_LN2) ) ) / M_LN2;
        oldMipmapLevel = _imp->zoomCtx.factor() >= 1 ? 0 : -std::ceil(std::log( _imp->zoomCtx.factor() ) / M_LN2);
        double scale = newZoomFactor / _imp->zoomCtx.factor();
        double centerX = ( _imp->zoomCtx.left() + _imp->zoomCtx.right() ) / 2.;
        double centerY = ( _imp->zoomCtx.top() + _imp->zoomCtx.bottom() ) / 2.;
        _imp->zoomCtx.zoom(centerX, centerY, scale);
        _imp->zoomOrPannedSinceLastFit = true;
    }
    ///Clear green cached line so the user doesn't expect to see things in the cache
    ///since we're changing the zoom factor
    if (newMipmapLevel != oldMipmapLevel) {
        _imp->viewerTab->clearTimelineCacheLine();
    }

    checkIfViewPortRoIValidOrRender();
}

void
ViewerGL::setCenter(double x,
                    double y)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    {
        QMutexLocker l(&_imp->zoomCtxMutex);
        double centerX = ( _imp->zoomCtx.left() + _imp->zoomCtx.right() ) / 2.;
        double centerY = ( _imp->zoomCtx.top() + _imp->zoomCtx.bottom() ) / 2.;
        _imp->zoomCtx.translate(x - centerX, y - centerY);
        _imp->zoomOrPannedSinceLastFit = true;
    }
    if ( _imp->viewerTab->isViewersSynchroEnabled() ) {
        _imp->viewerTab->synchronizeOtherViewersProjection();
    }
    checkIfViewPortRoIValidOrRender();
    update();
}

void
ViewerGL::fitImageToFormat()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    // size in Canonical = Zoom coordinates !
    double w, h;
    const RectD& tex0Format = _imp->displayTextures[0].format;
    if (tex0Format.isNull()) {
        return;
    }
    w = tex0Format.width();
    h = tex0Format.height();

    if (w <= 0 || h <= 0) {
        return;
    }

    double old_zoomFactor;
    double zoomFactor;
    unsigned int oldMipmapLevel, newMipmapLevel;
    {
        QMutexLocker l(&_imp->zoomCtxMutex);
        old_zoomFactor = _imp->zoomCtx.factor();
        //oldMipmapLevel = std::log( old_zoomFactor >= 1 ? 1 :
        //                           std::pow( 2, -std::ceil(std::log(old_zoomFactor) / M_LN2) ) ) / M_LN2;
        oldMipmapLevel = old_zoomFactor >= 1 ? 0 : -std::ceil(std::log(old_zoomFactor) / M_LN2);

        // set the PAR first
        //_imp->zoomCtx.setZoom(0., 0., 1., 1.);
        // leave 4% of margin around
        _imp->zoomCtx.fit(-0.02 * w, 1.02 * w, -0.02 * h, 1.02 * h);
        zoomFactor = _imp->zoomCtx.factor();
    }
    _imp->zoomOrPannedSinceLastFit = false;
    //newMipmapLevel = std::log( zoomFactor >= 1 ? 1 :
    //                           std::pow( 2, -std::ceil(std::log(zoomFactor) / M_LN2) ) ) / M_LN2;
    newMipmapLevel = zoomFactor >= 1 ? 0 : -std::ceil(std::log(zoomFactor) / M_LN2);

    _imp->oldClick = QPoint(); // reset mouse posn

    if (old_zoomFactor != zoomFactor) {
        int zoomFactorInt = zoomFactor  * 100;
        if (zoomFactorInt == 0) {
            zoomFactorInt = 1;
        }
        Q_EMIT zoomChanged(zoomFactorInt);
    }

    if ( _imp->viewerTab->isViewersSynchroEnabled() ) {
        _imp->viewerTab->synchronizeOtherViewersProjection();
    }

    if (newMipmapLevel != oldMipmapLevel) {
        ///Clear green cached line so the user doesn't expect to see things in the cache
        ///since we're changing the zoom factor
        _imp->viewerTab->clearTimelineCacheLine();
    }

    checkIfViewPortRoIValidOrRender();

    update();
} // ViewerGL::fitImageToFormat

/**
 *@brief Turns on the overlays on the viewer.
 **/
void
ViewerGL::turnOnOverlay()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    _imp->overlay = true;
}

/**
 *@brief Turns off the overlays on the viewer.
 **/
void
ViewerGL::turnOffOverlay()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    _imp->overlay = false;
}

void
ViewerGL::setInfoViewer(InfoViewerWidget* i,
                        int textureIndex )
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    _imp->infoViewer[textureIndex] = i;
}

void
ViewerGL::disconnectViewer()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    if ( displayingImage() ) {
        Format f;
        getViewerTab()->getGui()->getApp()->getProject()->getProjectDefaultFormat(&f);
        RectD canonicalFormat = f.toCanonicalFormat();
        for (int i = 0; i < 2; ++i) {
            setRegionOfDefinition(canonicalFormat, f.getPixelAspectRatio(), i);
        }
    }
    //resetWipeControls();
    clearViewer();
}

/* The dataWindow of the currentFrame(BBOX) in canonical coordinates */
const RectD&
ViewerGL::getRoD(int textureIndex) const
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );

    return _imp->displayTextures[textureIndex].rod;
}

/*The displayWindow of the currentFrame(Resolution)
   This is the same for both as we only use the display window as to indicate the project window.*/
RectD
ViewerGL::getCanonicalFormat(int texIndex) const
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );

    return _imp->displayTextures[texIndex].format;
}

double
ViewerGL::getPAR(int texIndex) const
{
    return _imp->displayTextures[texIndex].pixelAspectRatio;
}

void
ViewerGL::setRegionOfDefinition(const RectD & rod,
                                double par,
                                int textureIndex)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    if ( !_imp->viewerTab->getGui() ) {
        return;
    }

    const RectI pixelRoD = rod.toPixelEnclosing(0, par);

    _imp->displayTextures[textureIndex].rod = rod;
    if ( _imp->infoViewer[textureIndex] && !_imp->viewerTab->getGui()->isGUIFrozen() ) {
        _imp->infoViewer[textureIndex]->setDataWindow(pixelRoD);
    }

    QString x1, y1, x2, y2;
    x1.setNum(pixelRoD.x1);
    y1.setNum(pixelRoD.y1);
    x2.setNum(pixelRoD.x2);
    y2.setNum(pixelRoD.y2);


    _imp->currentViewerInfo_btmLeftBBOXoverlay[textureIndex] = x1 + QLatin1Char(',') + y1;
    _imp->currentViewerInfo_topRightBBOXoverlay[textureIndex] = x2 + QLatin1Char(',') + y2;
}

void
ViewerGL::setFormat(const std::string& formatName, const RectD& format, double par, int textureIndex)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    if ( !_imp->viewerTab->getGui() ) {
        return;
    }
    if (_imp->displayTextures[textureIndex].format != format || _imp->displayTextures[textureIndex].pixelAspectRatio != par) {
        _imp->displayTextures[textureIndex].format = format;
        _imp->displayTextures[textureIndex].pixelAspectRatio = par;
        if (!getZoomOrPannedSinceLastFit() && _imp->zoomCtx.screenWidth() != 0 && _imp->zoomCtx.screenHeight() != 0) {
            fitImageToFormat();
        }
    }

    if (_imp->userRoI.isNull()) {
        _imp->userRoI.x1 = format.width() / 4. + format.x1;
        _imp->userRoI.x2 = format.width() - format.width() / 4. + format.x1;
        _imp->userRoI.y1 = format.height() / 4. + format.y1;
        _imp->userRoI.y2 = format.height() - format.height() / 4. + format.y1;
    }

    _imp->currentViewerInfo_resolutionOverlay[textureIndex] = QString::fromUtf8(formatName.c_str());
}

void
ViewerGL::setClipToFormat(bool b)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    {
        QMutexLocker l(&_imp->clipToDisplayWindowMutex);
        _imp->clipToDisplayWindow = b;
    }
    ViewerInstance* viewer = _imp->viewerTab->getInternalNode();
    assert(viewer);
    if ( viewer->getUiContext() && !_imp->viewerTab->getGui()->getApp()->getProject()->isLoadingProject() ) {
        _imp->viewerTab->getInternalNode()->renderCurrentFrame(true);
    }
}

bool
ViewerGL::isClippingImageToFormat() const
{
    // MT-SAFE
    QMutexLocker l(&_imp->clipToDisplayWindowMutex);

    return _imp->clipToDisplayWindow;
}

/*display black in the viewer*/
void
ViewerGL::clearViewer()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    _imp->displayTextures[0].isVisible = false;
    _imp->displayTextures[1].isVisible = false;
    update();
}

/*overload of QT enter/leave/resize events*/
void
ViewerGL::focusInEvent(QFocusEvent* e)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    ///The app is closing don't do anything
    if ( !_imp->viewerTab->getGui() ) {
        return;
    }
    // the overlays get GainFocus when the focus comes into the ViewerTab's widget tree (ViewerTab::updateOverlaysFocus())
    QOpenGLWidget::focusInEvent(e);
}

void
ViewerGL::focusOutEvent(QFocusEvent* e)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );

    if ( !_imp->viewerTab->getGui() ) {
        return;
    }

    // the overlays get LoseFocus when the focus leaves the ViewerTab's widget tree (ViewerTab::updateOverlaysFocus())
    QOpenGLWidget::focusOutEvent(e);
}

void
ViewerGL::enterEvent(QtCompat::QEnterEvent* e)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    _imp->infoViewer[0]->showMouseInfo();
    _imp->infoViewer[1]->showMouseInfo();
    QOpenGLWidget::enterEvent(e);
}

void
ViewerGL::leaveEvent(QEvent* e)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    if (_imp->pickerState == ePickerStateInactive) {
        _imp->infoViewer[0]->hideColorInfo();
        _imp->infoViewer[1]->hideColorInfo();
        setParametricParamsPickerColor(OfxRGBAColourD(), false, false);
    }
    _imp->infoViewer[0]->hideMouseInfo();
    _imp->infoViewer[1]->hideMouseInfo();
    QOpenGLWidget::leaveEvent(e);
}

void
ViewerGL::resizeEvent(QResizeEvent* e)
{ // public to hack the protected field
  // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    QOpenGLWidget::resizeEvent(e);
}

ImageBitDepthEnum
ViewerGL::getBitDepth() const
{
    return appPTR->getCurrentSettings()->getViewersBitDepth();
}

bool
ViewerGL::isDisplayingByteTexture() const
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    for (int i = 0; i < 2; ++i) {
        const TextureInfo& info = _imp->displayTextures[i];
        if ( info.isVisible && info.texture && (info.texture->type() == Texture::eDataTypeByte) ) {
            return true;
        }
    }
    for (std::size_t i = 0; i < _imp->partialUpdateTextures.size(); ++i) {
        if (_imp->partialUpdateTextures[i].texture->type() == Texture::eDataTypeByte) {
            return true;
        }
    }

    return false;
}

void
ViewerGL::populateMenu()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    _imp->menu->clear();
    QAction* displayOverlaysAction = new ActionWithShortcut(kShortcutGroupViewer, kShortcutIDActionHideOverlays, kShortcutDescActionHideOverlays, _imp->menu);

    displayOverlaysAction->setCheckable(true);
    displayOverlaysAction->setChecked(_imp->overlay);
    QObject::connect( displayOverlaysAction, SIGNAL(triggered()), this, SLOT(toggleOverlays()) );
    QAction* toggleWipe = new ActionWithShortcut(kShortcutGroupViewer, kShortcutIDToggleWipe, kShortcutDescToggleWipe, _imp->menu);
    toggleWipe->setCheckable(true);
    toggleWipe->setChecked(getViewerTab()->getCompositingOperator() != eViewerCompositingOperatorNone);
    QObject::connect( toggleWipe, SIGNAL(triggered()), this, SLOT(toggleWipe()) );
    _imp->menu->addAction(toggleWipe);


    QAction* centerWipe = new ActionWithShortcut(kShortcutGroupViewer, kShortcutIDCenterWipe, kShortcutDescCenterWipe, _imp->menu);
    QObject::connect( centerWipe, SIGNAL(triggered()), this, SLOT(centerWipe()) );
    _imp->menu->addAction(centerWipe);

    QAction* goToPrevLayer = new ActionWithShortcut(kShortcutGroupViewer, kShortcutIDPrevLayer, kShortcutDescPrevLayer, _imp->menu);
    QObject::connect( goToPrevLayer, SIGNAL(triggered()), _imp->viewerTab, SLOT(previousLayer()) );
    _imp->menu->addAction(goToPrevLayer);
    QAction* goToNextLayer = new ActionWithShortcut(kShortcutGroupViewer, kShortcutIDNextLayer, kShortcutDescNextLayer, _imp->menu);
    QObject::connect( goToNextLayer, SIGNAL(triggered()), _imp->viewerTab, SLOT(nextLayer()) );
    _imp->menu->addAction(goToNextLayer);

    QAction* switchAB = new ActionWithShortcut(kShortcutGroupViewer, kShortcutIDSwitchInputAAndB, kShortcutDescSwitchInputAAndB, _imp->menu);
    QObject::connect( switchAB, SIGNAL(triggered()), _imp->viewerTab, SLOT(switchInputAAndB()) );
    _imp->menu->addAction(switchAB);

    Menu* showHideMenu = new Menu(tr("Show/Hide"), _imp->menu);
    //showHideMenu->setFont(QFont(appFont,appFontSize));
    _imp->menu->addAction( showHideMenu->menuAction() );


    QAction* showHidePlayer, *showHideLeftToolbar, *showHideRightToolbar, *showHideTopToolbar, *showHideInfobar, *showHideTimeline;
    QAction* showAll, *hideAll;

    showHidePlayer = new ActionWithShortcut(kShortcutGroupViewer, kShortcutIDActionHidePlayer, kShortcutDescActionHidePlayer,
                                            showHideMenu);

    showHideLeftToolbar = new ActionWithShortcut(kShortcutGroupViewer, kShortcutIDActionHideLeft, kShortcutDescActionHideLeft,
                                                 showHideMenu);
    showHideRightToolbar = new ActionWithShortcut(kShortcutGroupViewer, kShortcutIDActionHideRight, kShortcutDescActionHideRight,
                                                  showHideMenu);
    showHideTopToolbar = new ActionWithShortcut(kShortcutGroupViewer, kShortcutIDActionHideTop, kShortcutDescActionHideTop,
                                                showHideMenu);
    showHideInfobar = new ActionWithShortcut(kShortcutGroupViewer, kShortcutIDActionHideInfobar, kShortcutDescActionHideInfobar,
                                             showHideMenu);
    showHideTimeline = new ActionWithShortcut(kShortcutGroupViewer, kShortcutIDActionHideTimeline, kShortcutDescActionHideTimeline,
                                              showHideMenu);


    showAll = new ActionWithShortcut(kShortcutGroupViewer, kShortcutIDActionShowAll, kShortcutDescActionShowAll,
                                     showHideMenu);

    hideAll = new ActionWithShortcut(kShortcutGroupViewer, kShortcutIDActionHideAll, kShortcutDescActionHideAll,
                                     showHideMenu);

    QObject::connect( showHidePlayer, SIGNAL(triggered()), _imp->viewerTab, SLOT(togglePlayerVisibility()) );
    QObject::connect( showHideLeftToolbar, SIGNAL(triggered()), _imp->viewerTab, SLOT(toggleLeftToolbarVisiblity()) );
    QObject::connect( showHideRightToolbar, SIGNAL(triggered()), _imp->viewerTab, SLOT(toggleRightToolbarVisibility()) );
    QObject::connect( showHideTopToolbar, SIGNAL(triggered()), _imp->viewerTab, SLOT(toggleTopToolbarVisibility()) );
    QObject::connect( showHideInfobar, SIGNAL(triggered()), _imp->viewerTab, SLOT(toggleInfobarVisbility()) );
    QObject::connect( showHideTimeline, SIGNAL(triggered()), _imp->viewerTab, SLOT(toggleTimelineVisibility()) );
    QObject::connect( showAll, SIGNAL(triggered()), _imp->viewerTab, SLOT(showAllToolbars()) );
    QObject::connect( hideAll, SIGNAL(triggered()), _imp->viewerTab, SLOT(hideAllToolbars()) );

    showHideMenu->addAction(showHidePlayer);
    showHideMenu->addAction(showHideTimeline);
    showHideMenu->addAction(showHideInfobar);
    showHideMenu->addAction(showHideLeftToolbar);
    showHideMenu->addAction(showHideRightToolbar);
    showHideMenu->addAction(showHideTopToolbar);
    showHideMenu->addAction(showAll);
    showHideMenu->addAction(hideAll);

    _imp->menu->addAction(displayOverlaysAction);
} // ViewerGL::populateMenu

bool
ViewerGL::renderText(double x,
                     double y,
                     const std::string &string,
                     double r,
                     double g,
                     double b,
                     int flags,
                     double a)
{
    QColor c;

    c.setRgbF( Image::clamp(r, 0., 1.), Image::clamp(g, 0., 1.), Image::clamp(b, 0., 1.), Image::clamp(a, 0., 1.) );
    // the text font, scaled by the screen pixel ratio, as the widget's own labels (renderText() draws one
    // font pixel per device pixel)
    renderText(x, y, QString::fromUtf8( string.c_str() ), c, _imp->_textFont ? *_imp->_textFont : font(), flags);

    return true;
}

void
ViewerGL::renderText(double x,
                     double y,
                     const QString &text,
                     const QColor &color,
                     const QFont &font,
                     int flags)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    assert( QOpenGLContext::currentContext() == context() );

    if ( text.isEmpty() ) {
        return;
    }
    double w = (double)width();
    double h = (double)height();
    double bottom;
    double left;
    double top;
    double right;
    {
        QMutexLocker l(&_imp->zoomCtxMutex);
        bottom = _imp->zoomCtx.bottom();
        left = _imp->zoomCtx.left();
        top =  _imp->zoomCtx.top();
        right = _imp->zoomCtx.right();
    }
    if ( (w <= 0) || (h <= 0) || (right <= left) || (top <= bottom) ) {
        return;
    }
    double scalex = (right - left) / (w * _imp->_screenPixelRatio);
    double scaley = (top - bottom) / (h * _imp->_screenPixelRatio);
    _imp->textRenderer.renderText(x, y, scalex, scaley, text, color, font, flags);
    glCheckError();
}

void
ViewerGL::updatePersistentMessageToWidth(int w)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );

    if ( !_imp->viewerTab || !_imp->viewerTab->getGui() || !_imp->_textFont ) {
        return;
    }

    const std::list<DockablePanel*>& openedPanels = _imp->viewerTab->getGui()->getVisiblePanels();

    _imp->persistentMessages.clear();

    // The nodes that this viewer shows: its active A and B inputs, and the nodes upstream of them.
    std::set<Node*> viewedNodes, upstreamNodes;
    {
        ViewerInstance* viewer = _imp->viewerTab->getInternalNode();
        std::list<NodePtr> toVisit;
        if ( viewer && viewer->getNode() ) {
            int activeInputs[2] = {-1, -1};
            viewer->getActiveInputs(activeInputs[0], activeInputs[1]);
            for (int i = 0; i < 2; ++i) {
                NodePtr input = (activeInputs[i] >= 0) ? viewer->getNode()->getGuiInput(activeInputs[i]) : NodePtr();
                if (input) {
                    viewedNodes.insert( input.get() );
                    toVisit.push_back(input);
                }
            }
        }
        while ( !toVisit.empty() ) {
            NodePtr n = toVisit.front();
            toVisit.pop_front();
            if ( !upstreamNodes.insert( n.get() ).second ) {
                continue;
            }
            const std::vector<NodeWPtr>& inputs = n->getGuiInputs();
            for (std::size_t i = 0; i < inputs.size(); ++i) {
                NodePtr input = inputs[i].lock();
                if (input) {
                    toVisit.push_back(input);
                }
            }
        }
    }

    // the messages of the nodes with an open panel, most recently opened first
    struct NodeMessage
    {
        QString message;
        int type; // 1: error, 2: warning
        int rank; // 0: a viewed node, 1: upstream of it, 2: other
    };
    std::vector<NodeMessage> allMessages;
    for (std::list<DockablePanel*>::const_iterator it = openedPanels.begin(); it != openedPanels.end(); ++it) {
        const NodeSettingsPanel* isNodePanel = dynamic_cast<const NodeSettingsPanel*>(*it);
        if (!isNodePanel) {
            continue;
        }

        NodePtr node = isNodePanel->getNode()->getNode();
        if (!node) {
            continue;
        }

        NodeMessage m;
        node->getPersistentMessage(&m.message, &m.type);
        if ( m.message.isEmpty() ) {
            continue;
        }
        m.rank = viewedNodes.count( node.get() ) ? 0 : ( upstreamNodes.count( node.get() ) ? 1 : 2 );
        allMessages.push_back(m);
    }

    // Each node with an open panel may have a message, which would fill the viewer (#459): show the first
    // ones only, those of the viewed nodes first, and say how many are not shown.
    std::stable_sort( allMessages.begin(), allMessages.end(),
                      [](const NodeMessage& a, const NodeMessage& b) { return a.rank < b.rank; } );
    const int maxMessages = NATRON_VIEWER_MAX_PERSISTENT_MESSAGES;
    const int nHidden = (int)allMessages.size() - maxMessages;
    if (nHidden > 0) {
        allMessages.resize(maxMessages);
    }
    // a warning only if it is the only message (as before)
    _imp->persistentMessageType = allMessages.empty() ? 0 : ( (allMessages.size() == 1 && nHidden <= 0 && allMessages[0].type == 2) ? 2 : 1 );

    QStringList shownMessages;
    for (std::size_t i = 0; i < allMessages.size(); ++i) {
        shownMessages.append(allMessages[i].message);
    }
    if (nHidden > 0) {
        shownMessages.append( (nHidden == 1) ?
                              tr("(1 more message is not shown: see the parameters panel of the node.)") :
                              tr("(%1 more messages are not shown: see the parameters panels of the nodes.)").arg(nHidden) );
    }

    assert(_imp->_textFont);
    QFontMetrics fm(*_imp->_textFont);

    for (int i = 0; i < (int)shownMessages.size(); ++i) {
        QStringList wordWrapped = wordWrap( fm, shownMessages[i],
                                           _imp->_screenPixelRatio * (w - PERSISTENT_MESSAGE_LEFT_OFFSET_PIXELS) );
        for (int j = 0; j < wordWrapped.size(); ++j) {
            _imp->persistentMessages.push_back(wordWrapped[j]);
        }
    }

    _imp->displayPersistentMessage = !_imp->persistentMessages.isEmpty();
    update();
} // ViewerGL::updatePersistentMessageToWidth

void
ViewerGL::updatePersistentMessage()
{
    updatePersistentMessageToWidth(width() - 20);
}

void
ViewerGL::getProjection(double *zoomLeft,
                        double *zoomBottom,
                        double *zoomFactor,
                        double *zoomAspectRatio) const
{
    // MT-SAFE
    QMutexLocker l(&_imp->zoomCtxMutex);

    *zoomLeft = _imp->zoomCtx.left();
    *zoomBottom = _imp->zoomCtx.bottom();
    *zoomFactor = _imp->zoomCtx.factor();
    *zoomAspectRatio = _imp->zoomCtx.aspectRatio();
}

void
ViewerGL::setProjection(double zoomLeft,
                        double zoomBottom,
                        double zoomFactor,
                        double zoomAspectRatio)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    QMutexLocker l(&_imp->zoomCtxMutex);
    _imp->zoomCtx.setZoom(zoomLeft, zoomBottom, zoomFactor, zoomAspectRatio);
    Q_EMIT zoomChanged(100 * zoomFactor);
}

void
ViewerGL::restoreProjection(double zoomLeft,
                            double zoomBottom,
                            double zoomFactor,
                            double zoomAspectRatio)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    {
        QMutexLocker l(&_imp->zoomCtxMutex);
        _imp->projectionToRestore = true;
    }
    setProjection(zoomLeft, zoomBottom, zoomFactor, zoomAspectRatio);
}

RectD
ViewerGL::getViewportRect() const
{
    RectD bbox;
    {
        QMutexLocker l(&_imp->zoomCtxMutex);
        bbox.x1 = _imp->zoomCtx.left();
        bbox.y1 = _imp->zoomCtx.bottom();
        bbox.x2 = _imp->zoomCtx.right();
        bbox.y2 = _imp->zoomCtx.top();
    }

    return bbox;
}

void
ViewerGL::getCursorPosition(double &x,
                            double &y) const
{
    QPoint p = GuiTest::cursorPos();

    p = mapFromGlobal(p);
    QPointF mappedPos = toZoomCoordinates(p);
    x = mappedPos.x();
    y = mappedPos.y();
}

void
ViewerGL::setBuildNewUserRoI(bool b)
{
    _imp->buildUserRoIOnNextPress = b;

    QMutexLocker k(&_imp->userRoIMutex);
    _imp->draggedUserRoI = _imp->userRoI;
}

void
ViewerGL::setUserRoIEnabled(bool b)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    {
        QMutexLocker l(&_imp->userRoIMutex);
        _imp->userRoIEnabled = b;
    }
    if (!b) {
        _imp->buildUserRoIOnNextPress = false;
    }
    if ( displayingImage() ) {
        _imp->viewerTab->getInternalNode()->renderCurrentFrame(true);
    }
    update();
}

bool
ViewerGL::isNearByUserRoITopEdge(const RectD & roi,
                                 const QPointF & zoomPos,
                                 double zoomScreenPixelWidth,
                                 double zoomScreenPixelHeight)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    double length = std::min(roi.x2 - roi.x1 - 10, (USER_ROI_CLICK_TOLERANCE * zoomScreenPixelWidth) * 2);
    RectD r(roi.x1 + length / 2,
            roi.y2 - USER_ROI_CLICK_TOLERANCE * zoomScreenPixelHeight,
            roi.x2 - length / 2,
            roi.y2 + USER_ROI_CLICK_TOLERANCE * zoomScreenPixelHeight);

    return r.contains( zoomPos.x(), zoomPos.y() );
}

bool
ViewerGL::isNearByUserRoIRightEdge(const RectD & roi,
                                   const QPointF & zoomPos,
                                   double zoomScreenPixelWidth,
                                   double zoomScreenPixelHeight)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    double length = std::min(roi.y2 - roi.y1 - 10, (USER_ROI_CLICK_TOLERANCE * zoomScreenPixelHeight) * 2);
    RectD r(roi.x2 - USER_ROI_CLICK_TOLERANCE * zoomScreenPixelWidth,
            roi.y1 + length / 2,
            roi.x2 + USER_ROI_CLICK_TOLERANCE * zoomScreenPixelWidth,
            roi.y2 - length / 2);

    return r.contains( zoomPos.x(), zoomPos.y() );
}

bool
ViewerGL::isNearByUserRoILeftEdge(const RectD & roi,
                                  const QPointF & zoomPos,
                                  double zoomScreenPixelWidth,
                                  double zoomScreenPixelHeight)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    double length = std::min(roi.y2 - roi.y1 - 10, (USER_ROI_CLICK_TOLERANCE * zoomScreenPixelHeight) * 2);
    RectD r(roi.x1 - USER_ROI_CLICK_TOLERANCE * zoomScreenPixelWidth,
            roi.y1 + length / 2,
            roi.x1 + USER_ROI_CLICK_TOLERANCE * zoomScreenPixelWidth,
            roi.y2 - length / 2);

    return r.contains( zoomPos.x(), zoomPos.y() );
}

bool
ViewerGL::isNearByUserRoIBottomEdge(const RectD & roi,
                                    const QPointF & zoomPos,
                                    double zoomScreenPixelWidth,
                                    double zoomScreenPixelHeight)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    double length = std::min(roi.x2 - roi.x1 - 10, (USER_ROI_CLICK_TOLERANCE * zoomScreenPixelWidth) * 2);
    RectD r(roi.x1 + length / 2,
            roi.y1 - USER_ROI_CLICK_TOLERANCE * zoomScreenPixelHeight,
            roi.x2 - length / 2,
            roi.y1 + USER_ROI_CLICK_TOLERANCE * zoomScreenPixelHeight);

    return r.contains( zoomPos.x(), zoomPos.y() );
}

bool
ViewerGL::isNearByUserRoI(double x,
                          double y,
                          const QPointF & zoomPos,
                          double zoomScreenPixelWidth,
                          double zoomScreenPixelHeight)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    RectD r(x - USER_ROI_CROSS_RADIUS * zoomScreenPixelWidth,
            y - USER_ROI_CROSS_RADIUS * zoomScreenPixelHeight,
            x + USER_ROI_CROSS_RADIUS * zoomScreenPixelWidth,
            y + USER_ROI_CROSS_RADIUS * zoomScreenPixelHeight);

    return r.contains( zoomPos.x(), zoomPos.y() );
}

bool
ViewerGL::isUserRegionOfInterestEnabled() const
{
    // MT-SAFE
    QMutexLocker l(&_imp->userRoIMutex);

    return _imp->userRoIEnabled;
}

RectD
ViewerGL::getUserRegionOfInterest() const
{
    // MT-SAFE
    QMutexLocker l(&_imp->userRoIMutex);

    return _imp->userRoI;
}

void
ViewerGL::setUserRoI(const RectD & r)
{
    // MT-SAFE
    QMutexLocker l(&_imp->userRoIMutex);
    _imp->userRoI = r;
}

/**
 * @brief Swap the OpenGL buffers.
 **/
void
ViewerGL::swapOpenGLBuffers()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    // An overlay "should never swap buffers, that is for the host to do" (ofxInteracts.rst), but it may call
    // interactSwapBuffers in its Draw action. The QOpenGLWidget presents its frame buffer itself when paintGL()
    // returns (https://doc.qt.io/qt-5/qopenglwidget.html#threading): during paintGL(), update() would schedule another
    // paintGL(), i.e. another Draw, and repaint forever.
    if (!_imp->inPaintGL) {
        update();
    }
}

/**
 * @brief Repaint
 **/
void
ViewerGL::redraw()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    update();
}

void
ViewerGL::redrawNow()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    update();
}

/**
 * @brief Returns the width and height of the viewport in window coordinates.
 **/
void
ViewerGL::getViewportSize(double &width,
                          double &height) const
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    QMutexLocker l(&_imp->zoomCtxMutex);
    width = _imp->zoomCtx.screenWidth();
    height = _imp->zoomCtx.screenHeight();
}

/**
 * @brief Returns the pixel scale of the viewport.
 **/
void
ViewerGL::getPixelScale(double & xScale,
                        double & yScale) const
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    QMutexLocker l(&_imp->zoomCtxMutex);
    xScale = _imp->zoomCtx.screenPixelWidth();
    yScale = _imp->zoomCtx.screenPixelHeight();
}

#ifdef OFX_EXTENSIONS_NATRON
double
ViewerGL::getScreenPixelRatio() const
{
    return devicePixelRatio();
}
#endif

KeyboardModifiers
ViewerGL::getKeyboardModifiers() const
{
    // the actual state of the keyboard, not the last event's: this is used by the overlay
    // actions that are not triggered by an input event (draw, gain/lose focus)
    return _imp->inPaintGL ? QtEnumConvert::fromQtModifiers(_imp->paintKeyboardModifiers) : QtEnumConvert::currentKeyboardModifiers();
}

/**
 * @brief Returns the colour of the background (i.e: clear color) of the viewport.
 **/
void
ViewerGL::getBackgroundColour(double &r,
                              double &g,
                              double &b) const
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    r = _imp->clearColor.redF();
    g = _imp->clearColor.greenF();
    b = _imp->clearColor.blueF();
}

/**
 * @brief Returns the font height, i.e: the height of the highest letter for this font
 **/
int
ViewerGL::getWidgetFontHeight() const
{
    // in widget pixels, for the font that renderText() draws with
    return TextRenderer::widgetFontMetric( _imp->_textFont.get(), _imp->_screenPixelRatio, fontMetrics(),
                                           [](const QFontMetrics& m) { return m.height(); } );
}

int
ViewerGL::getWidgetFontAscent() const
{
    // in widget pixels, for the font that renderText() draws with
    return TextRenderer::widgetFontMetric( _imp->_textFont.get(), _imp->_screenPixelRatio, fontMetrics(),
                                           [](const QFontMetrics& m) { return m.ascent(); } );
}

int
ViewerGL::getWidgetFontDescent() const
{
    // in widget pixels, for the font that renderText() draws with
    return TextRenderer::widgetFontMetric( _imp->_textFont.get(), _imp->_screenPixelRatio, fontMetrics(),
                                           [](const QFontMetrics& m) { return m.descent(); } );
}

/**
 * @brief Returns for a string the estimated pixel size it would take on the widget
 **/
int
ViewerGL::getStringWidthForCurrentFont(const std::string& string) const
{
    // the width that renderText() draws, in widget pixels
    const QString text = QString::fromUtf8( string.c_str() );

    return TextRenderer::widgetFontMetric( _imp->_textFont.get(), _imp->_screenPixelRatio, fontMetrics(),
                                           [&text](const QFontMetrics& m) { return TextRenderer::textWidth(m, text); } );
}

void
ViewerGL::makeOpenGLcontextCurrent()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    makeCurrent();
}

void
ViewerGL::removeGUI()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    if (_imp->viewerTab) {
        // the viewer node is being destroyed: the tab must not keep a pointer to it, even when the Gui is closing
        // (then the tab is deleted with the Gui, after the project is closed) (#2491)
        _imp->viewerTab->discardInternalNodePointer();
        if ( _imp->viewerTab->getGui() ) {
            _imp->viewerTab->getGui()->removeViewerTab(_imp->viewerTab, true, true);
        }
    }
}

ViewIdx
ViewerGL::getCurrentView() const
{
    // MT-SAFE

    ///protected in viewerTab (which is const)
    return _imp->viewerTab->getCurrentView();
}

ViewerInstance*
ViewerGL::getInternalNode() const
{
    return _imp->viewerTab->getInternalNode();
}

ViewerTab*
ViewerGL::getViewerTab() const
{
    return _imp->viewerTab;
}

bool
ViewerGL::pickColorInternal(const QPointF& imgPos,
                            bool pickInput,
                            bool setParams)
{
    float r, g, b, a;

    _imp->lastPickerPos = imgPos;
    bool linear = appPTR->getCurrentSettings()->getColorPickerLinear();
    bool ret = false;
    for (int i = 0; i < 2; ++i) {
        // the parameters, those with a curve too, take the color of A
        const bool toParams = setParams && (i == 0);
        // imgPos must be in canonical coordinates
        unsigned int mmLevel;
        bool picked;
        if (pickInput) {
            // the pixel under the pointer
            const RectD pixel( imgPos.x(), imgPos.y(), imgPos.x() + 1e-3, imgPos.y() + 1e-3 );
            picked = getColorOfImageAt(renderInputOfViewedNode(i, pixel), imgPos.x(), imgPos.y(), linear, &r, &g, &b, &a, &mmLevel);
        } else {
            picked = getColorAt(imgPos.x(), imgPos.y(), linear, i, &r, &g, &b, &a, &mmLevel);
        }
        if (picked) {
            if (toParams) {
                _imp->viewerTab->getGui()->setColorPickersColor(r, g, b, a);
            }
            _imp->infoViewer[i]->setColorApproximated(mmLevel > 0);
            _imp->infoViewer[i]->setColorValid(true);
            if ( !_imp->infoViewer[i]->colorVisible() ) {
                _imp->infoViewer[i]->showColorInfo();
            }
            _imp->infoViewer[i]->setColor(r, g, b, a);
            ret = true;
            if (toParams) {
                OfxRGBAColourD interactColor = {r,g,b,a};
                setParametricParamsPickerColor(interactColor, true, true);
            }
        } else {
            _imp->infoViewer[i]->setColorValid(false);
            if (toParams) {
                setParametricParamsPickerColor(OfxRGBAColourD(), false, false);
            }
        }
    }

    return ret;
}

bool
ViewerGL::isInputShown(int textureIndex) const
{
    // the last image of B stays after the wipe is turned off
    return (textureIndex == 0) || (getCompositingOperator() != eViewerCompositingOperatorNone);
}

ImagePtr
ViewerGL::renderInputOfViewedNode(int textureIndex,
                                  const RectD& roi)
{
    if ( !isInputShown(textureIndex) ) {
        return ImagePtr();
    }
    // nothing to pick from if the viewer has no image for this input
    const ImagePtr displayed = getLastRenderedImageByMipmapLevel( textureIndex, getMipmapLevelCombinedToZoomFactor() );

    if (!displayed) {
        return ImagePtr();
    }

    return getInternalNode()->renderInputOfViewedNode( textureIndex, getCurrentlyDisplayedTime(), getCurrentView(),
                                                       displayed->getMipmapLevel(), roi, displayed->getComponents() );
}

bool
ViewerGL::hasInputOfViewedNode() const
{
    for (int i = 0; i < 2; ++i) {
        // not whether there is an image: the viewer may still show a texture whose image was removed from the cache
        if ( isInputShown(i) && getInternalNode()->getInputOfViewedNode(i) ) {
            return true;
        }
    }

    return false;
}

// used for the ctrl-click color picker (not the information bar at the bottom of the viewer)
bool
ViewerGL::pickColor(const QPointF& imgPos,
                    bool pickInput)
{
    bool isSync = _imp->viewerTab->isViewersSynchroEnabled();

    if (isSync) {
        bool res = false;
        const std::list<ViewerTab*>& allViewers = _imp->viewerTab->getGui()->getViewersList();
        for (std::list<ViewerTab*>::const_iterator it = allViewers.begin(); it != allViewers.end(); ++it) {
            bool ret = (*it)->getViewer()->pickColorInternal(imgPos, pickInput, (*it)->getViewer() == this);
            if ( (*it)->getViewer() == this ) {
                res = ret;
            }
        }

        return res;
    } else {
        return pickColorInternal(imgPos, pickInput, true);
    }
}

void
ViewerGL::updateInfoWidgetColorPicker(const QPointF & imgPos)
{
    // in this viewer: a synchronized viewer of another height shows the same image position at another place
    const QPoint widgetPos = zoomCoordinatesToWidgetPixel(imgPos);
    NodePtr rotoPaintNode;
    RotoStrokeItemPtr curStroke;
    bool isDrawing;

    _imp->viewerTab->getGui()->getApp()->getActiveRotoDrawingStroke(&rotoPaintNode, &curStroke, &isDrawing);

    if (!isDrawing) {
        for (int i = 0; i < 2; ++i) {
            const RectD& rod = getRoD(i);
            RectD canonicalDispW = getCanonicalFormat(i);
            updateInfoWidgetColorPickerInternal(imgPos, widgetPos, width(), height(), rod, canonicalDispW, i);
        }
    }
}

void
ViewerGL::updateInfoWidgetColorPickerInternal(const QPointF & imgPos,
                                              const QPoint & widgetPos,
                                              int width,
                                              int height,
                                              const RectD & rod, // in canonical coordinates
                                              const RectD & dispW, // in canonical coordinates
                                              int texIndex)
{
    if ( !_imp->viewerTab || !_imp->viewerTab->getGui() || _imp->viewerTab->getGui()->isGUIFrozen() ) {
        return;
    }

    const std::list<Histogram*>& histograms = _imp->viewerTab->getGui()->getHistograms();

    if ( _imp->displayTextures[texIndex].isVisible &&
         ( imgPos.x() >= rod.left() ) &&
         ( imgPos.x() < rod.right() ) &&
         ( imgPos.y() >= rod.bottom() ) &&
         ( imgPos.y() < rod.top() ) &&
         ( widgetPos.x() >= 0) && ( widgetPos.x() < width) &&
         ( widgetPos.y() >= 0) && ( widgetPos.y() < height) ) {
        ///if the clip to project format is enabled, make sure it is in the project format too
        if ( isClippingImageToFormat() &&
             ( ( imgPos.x() < dispW.left() ) ||
               ( imgPos.x() >= dispW.right() ) ||
               ( imgPos.y() < dispW.bottom() ) ||
               ( imgPos.y() >= dispW.top() ) ) ) {
                 if ( _imp->infoViewer[texIndex]->colorVisible() && _imp->pickerState == ePickerStateInactive) {
                     _imp->infoViewer[texIndex]->hideColorInfo();
                 }
                 for (std::list<Histogram*>::const_iterator it = histograms.begin(); it != histograms.end(); ++it) {
                     if ( (*it)->getViewerTextureInputDisplayed() == texIndex ) {
                         (*it)->hideViewerCursor();
                     }
                 }
                 if (texIndex == 0 && _imp->pickerState == ePickerStateInactive) {
                     setParametricParamsPickerColor(OfxRGBAColourD(), false, false);
                 }
             } else {
                 if (_imp->pickerState == ePickerStateInactive) {
                     //if ( !_imp->viewerTab->getInternalNode()->getRenderEngine()->hasThreadsWorking() ) {
                     updateColorPicker( texIndex, widgetPos.x(), widgetPos.y() );
                     // }
                 } else if ( ( _imp->pickerState == ePickerStatePoint) || ( _imp->pickerState == ePickerStateRectangle) ) {
                     if ( !_imp->infoViewer[texIndex]->colorVisible() ) {
                         _imp->infoViewer[texIndex]->showColorInfo();
                     }
                 } else {
                     ///unkwn state
                     assert(false);
                 }
                 // Show the picker on parametric params without updating the color value
                 if (texIndex == 0) {
                     setParametricParamsPickerColor(OfxRGBAColourD(), false, true);
                 }
             }
    } else {
        if ( _imp->infoViewer[texIndex]->colorVisible() && _imp->pickerState == ePickerStateInactive) {
            _imp->infoViewer[texIndex]->hideColorInfo();
        }
        for (std::list<Histogram*>::const_iterator it = histograms.begin(); it != histograms.end(); ++it) {
            if ( (*it)->getViewerTextureInputDisplayed() == texIndex ) {
                (*it)->hideViewerCursor();
            }
        }
        if (texIndex == 0 && _imp->pickerState == ePickerStateInactive) {
            setParametricParamsPickerColor(OfxRGBAColourD(), false, false);
        }
    }

    double par = _imp->displayTextures[texIndex].pixelAspectRatio;
    QPoint imgPosPixel;
    imgPosPixel.rx() = std::floor(imgPos.x() / par);
    imgPosPixel.ry() = std::floor( imgPos.y() );
    _imp->infoViewer[texIndex]->setMousePos(imgPosPixel);
    //if ( !_imp->infoViewer[texIndex]->mouseVisible() ) { // done in enterEvent
    //    _imp->infoViewer[texIndex]->showMouseInfo();
    //}
} // ViewerGL::updateInfoWidgetColorPickerInternal

void
ViewerGL::updateRectangleColorPicker()
{
    bool isSync = _imp->viewerTab->isViewersSynchroEnabled();

    if (isSync) {
        const std::list<ViewerTab*>& allViewers = _imp->viewerTab->getGui()->getViewersList();
        for (std::list<ViewerTab*>::const_iterator it = allViewers.begin(); it != allViewers.end(); ++it) {
            (*it)->getViewer()->updateRectangleColorPickerInternal(_imp->pickerRect, _imp->pickerRectFromInput, (*it)->getViewer() == this);
        }
    } else {
        updateRectangleColorPickerInternal(_imp->pickerRect, _imp->pickerRectFromInput, true);
    }
}

void
ViewerGL::updateRectangleColorPickerInternal(const QRectF& rectangle,
                                             bool fromInput,
                                             bool setParams)
{
    float r, g, b, a;
    bool linear = appPTR->getCurrentSettings()->getColorPickerLinear();
    QPointF topLeft = rectangle.topLeft();
    QPointF btmRight = rectangle.bottomRight();
    RectD rect;

    rect.set_left( std::min( topLeft.x(), btmRight.x() ) );
    rect.set_right( std::max( topLeft.x(), btmRight.x() ) );
    rect.set_bottom( std::min( topLeft.y(), btmRight.y() ) );
    rect.set_top( std::max( topLeft.y(), btmRight.y() ) );
    for (int i = 0; i < 2; ++i) {
        // the parameters, those with a curve too, take the color of A
        const bool toParams = setParams && (i == 0);
        unsigned int mm;
        const bool picked = fromInput ?
                            getColorOfImageAtRect(renderInputOfViewedNode(i, rect), rect, linear, &r, &g, &b, &a, &mm) :
                            getColorAtRect(rect, linear, i, &r, &g, &b, &a, &mm);
        if (picked) {
            if (toParams) {
                _imp->viewerTab->getGui()->setColorPickersColor(r, g, b, a);
            }
            _imp->infoViewer[i]->setColorValid(true);
            if ( !_imp->infoViewer[i]->colorVisible() ) {
                _imp->infoViewer[i]->showColorInfo();
            }
            _imp->infoViewer[i]->setColorApproximated(mm > 0);
            _imp->infoViewer[i]->setColor(r, g, b, a);

            if (toParams) {
                OfxRGBAColourD c = {r,g,b,a};
                setParametricParamsPickerColor(c, true, true);
            }
        } else {
            _imp->infoViewer[i]->setColorValid(false);
            if (toParams) {
                setParametricParamsPickerColor(OfxRGBAColourD(), false, false);
            }
        }
    }
}

void
ViewerGL::resetWipeControls()
{
    RectD rod;

    if (_imp->displayTextures[1].isVisible) {
        rod = getRoD(1);
    } else if (_imp->displayTextures[0].isVisible) {
        rod = getRoD(0);
    } else {
        rod = _imp->displayTextures[0].format;
    }
    {
        QMutexLocker l(&_imp->wipeControlsMutex);
        _imp->wipeCenter.setX( (rod.x1 + rod.x2) / 2. );
        _imp->wipeCenter.setY( (rod.y1 + rod.y2) / 2. );
        _imp->wipeAngle = 0;
        _imp->mixAmount = 1.;
    }
}

bool
ViewerGL::isWipeHandleVisible() const
{
    return _imp->viewerTab->getCompositingOperator() != eViewerCompositingOperatorNone;
}

void
ViewerGL::setZoomOrPannedSinceLastFit(bool enabled)
{
    QMutexLocker l(&_imp->zoomCtxMutex);

    _imp->zoomOrPannedSinceLastFit = enabled;
}

bool
ViewerGL::getZoomOrPannedSinceLastFit() const
{
    QMutexLocker l(&_imp->zoomCtxMutex);

    return _imp->zoomOrPannedSinceLastFit;
}

ViewerCompositingOperatorEnum
ViewerGL::getCompositingOperator() const
{
    return _imp->viewerTab->getCompositingOperator();
}

void
ViewerGL::setCompositingOperator(ViewerCompositingOperatorEnum op)
{
    _imp->viewerTab->setCompositingOperator(op);
}

void
ViewerGL::getTextureColorAt(int x,
                            int y,
                            double* r,
                            double *g,
                            double *b,
                            double *a)
{
    assert( QThread::currentThread() == qApp->thread() );
    makeCurrent();

    *r = 0;
    *g = 0;
    *b = 0;
    *a = 0;

    Texture::DataTypeEnum type;
    if (_imp->displayTextures[0].texture) {
        type = _imp->displayTextures[0].texture->type();
    } else if (_imp->displayTextures[1].texture) {
        type = _imp->displayTextures[1].texture->type();
    } else {
        return;
    }

    QPointF pos;
    {
        QMutexLocker k(&_imp->zoomCtxMutex);
        pos = _imp->zoomCtx.toWidgetCoordinates(x, y);
    }

    if (type == Texture::eDataTypeByte) {
        U32 pixel;
        glReadBuffer(GL_FRONT);
        glReadPixels(pos.x(), height() - pos.y(), 1, 1, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, &pixel);
        U8 red = 0, green = 0, blue = 0, alpha = 0;
        blue |= pixel;
        green |= (pixel >> 8);
        red |= (pixel >> 16);
        alpha |= (pixel >> 24);
        *r = (double)red * (1. / 255);
        *g = (double)green * (1. / 255);
        *b = (double)blue * (1. / 255);
        *a = (double)alpha * (1. / 255);
        glCheckError();
    } else if (type == Texture::eDataTypeFloat) {
        GLfloat pixel[4];
        glReadPixels(pos.x(), height() - pos.y(), 1, 1, GL_RGBA, GL_FLOAT, pixel);
        *r = (double)pixel[0];
        *g = (double)pixel[1];
        *b = (double)pixel[2];
        *a = (double)pixel[3];
        glCheckError();
    }
}

void
ViewerGL::getSelectionRectangle(double &left,
                                double &right,
                                double &bottom,
                                double &top) const
{
    QPointF topLeft = _imp->selectionRectangle.topLeft();
    QPointF btmRight = _imp->selectionRectangle.bottomRight();

    left = std::min( topLeft.x(), btmRight.x() );
    right = std::max( topLeft.x(), btmRight.x() );
    bottom = std::min( topLeft.y(), btmRight.y() );
    top = std::max( topLeft.y(), btmRight.y() );
}

TimeLinePtr
ViewerGL::getTimeline() const
{
    return _imp->viewerTab->getTimeLine();
}

void
ViewerGL::onCheckerboardSettingsChanged()
{
    _imp->initializeCheckerboardTexture(false);
    update();
}

// used by the RAII class OGLContextSaver
void
ViewerGL::saveOpenGLContext()
{
    assert( QThread::currentThread() == qApp->thread() );

    glGetIntegerv(GL_TEXTURE_BINDING_2D, (GLint*)&_imp->savedTexture);
    //glGetIntegerv(GL_ACTIVE_TEXTURE, (GLint*)&_imp->activeTexture);
    glCheckAttribStack();
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glCheckClientAttribStack();
    glPushClientAttrib(GL_ALL_ATTRIB_BITS);
    glMatrixMode(GL_PROJECTION);
    glCheckProjectionStack();
    glPushMatrix();
    glMatrixMode(GL_MODELVIEW);
    glCheckModelviewStack();
    glPushMatrix();

    // set defaults to work around OFX plugin bugs
    glEnable(GL_BLEND); // or TuttleHistogramKeyer doesn't work - maybe other OFX plugins rely on this
    //glEnable(GL_TEXTURE_2D);					//Activate texturing
    //glActiveTexture (GL_TEXTURE0);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); // or TuttleHistogramKeyer doesn't work - maybe other OFX plugins rely on this
    //glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE); // GL_MODULATE is the default, set it
}

// used by the RAII class OGLContextSaver
void
ViewerGL::restoreOpenGLContext()
{
    assert( QThread::currentThread() == qApp->thread() );

    glBindTexture(GL_TEXTURE_2D, _imp->savedTexture);
    //glActiveTexture(_imp->activeTexture);
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    glPopClientAttrib();
    glPopAttrib();
}

void
ViewerGL::clearLastRenderedTexture()
{
    {
        QMutexLocker l(&_imp->lastRenderedImageMutex);
        U64 toUnRegister = 0;
        for (int i = 0; i < 2; ++i) {
            for (U32 j = 0; j < _imp->displayTextures[i].lastRenderedTiles.size(); ++j) {
                _imp->displayTextures[i].lastRenderedTiles[j].reset();
            }
            toUnRegister += _imp->displayTextures[i].memoryHeldByLastRenderedImages;
            // Otherwise the next endTransferBufferFromRAMToGPU() unregisters it again, and the size_t memory
            // count of the viewer node wraps around (#1122)
            _imp->displayTextures[i].memoryHeldByLastRenderedImages = 0;
        }
        if (toUnRegister > 0) {
            getInternalNode()->unregisterPluginMemory(toUnRegister);
        }
    }
}

ImagePtr
ViewerGL::getLastRenderedImage(int textureIndex) const
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );

    if ( !getInternalNode()->getNode()->isActivated() ) {
        return ImagePtr();
    }
    QMutexLocker l(&_imp->lastRenderedImageMutex);
    for (U32 i = 0; i < _imp->displayTextures[textureIndex].lastRenderedTiles.size(); ++i) {
        ImagePtr mipmap = _imp->displayTextures[textureIndex].lastRenderedTiles[i];
        if (mipmap) {
            return mipmap;
        }
    }

    return ImagePtr();
}

ImagePtr
ViewerGL::getLastRenderedImageByMipmapLevel(int textureIndex,
                                            unsigned int mipmapLevel) const
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );

    if ( !getInternalNode()->getNode()->isActivated() ) {
        return ImagePtr();
    }

    QMutexLocker l(&_imp->lastRenderedImageMutex);
    assert(_imp->displayTextures[textureIndex].lastRenderedTiles.size() > mipmapLevel);

    ImagePtr mipmap = _imp->displayTextures[textureIndex].lastRenderedTiles[mipmapLevel];
    if (mipmap) {
        return mipmap;
    }

    //Find an image at higher scale
    if (mipmapLevel > 0) {
        for (int i = (int)mipmapLevel - 1; i >= 0; --i) {
            mipmap = _imp->displayTextures[textureIndex].lastRenderedTiles[i];
            if (mipmap) {
                return mipmap;
            }
        }
    }

    //Find an image at lower scale
    for (U32 i = mipmapLevel + 1; i < _imp->displayTextures[textureIndex].lastRenderedTiles.size(); ++i) {
        mipmap = _imp->displayTextures[textureIndex].lastRenderedTiles[i];
        if (mipmap) {
            return mipmap;
        }
    }

    return ImagePtr();
}

#ifndef M_LN2
#define M_LN2       0.693147180559945309417232121458176568  /* loge(2)        */
#endif
unsigned int
ViewerGL::getMipmapLevelCombinedToZoomFactor() const
{
    if (!getInternalNode()) {
        return 0;
    }
    unsigned int mmLvl = getInternalNode()->getMipmapLevel();
    double factor = getZoomFactor();

    if (factor > 1) {
        factor = 1;
    }
    mmLvl = std::max( (double)mmLvl, -std::ceil(std::log(factor) / M_LN2) );

    return mmLvl;
}

unsigned int
ViewerGL::getCurrentMipmapLevel() const
{
    return getMipmapLevelCombinedToZoomFactor();
}

template <typename PIX, int maxValue>
static
bool
getColorAtInternal(const ImagePtr& image,
                   int x,
                   int y,             // in pixel coordinates
                   bool forceLinear,
                   const Color::Lut* srcColorSpace,
                   const Color::Lut* dstColorSpace,
                   float* r,
                   float* g,
                   float* b,
                   float* a)
{
    if ( image->getBounds().contains(x, y) ) {
        Image::ReadAccess racc( image.get() );
        const PIX* pix = (const PIX*)racc.pixelAt(x, y);

        if (!pix) {
            return false;
        }

        int nComps = image->getComponents().getNumComponents();
        if (nComps >= 4) {
            *r = pix[0] * (1.f / maxValue);
            *g = pix[1] * (1.f / maxValue);
            *b = pix[2] * (1.f / maxValue);
            *a = pix[3] * (1.f / maxValue);
        } else if (nComps == 3) {
            *r = pix[0] * (1.f / maxValue);
            *g = pix[1] * (1.f / maxValue);
            *b = pix[2] * (1.f / maxValue);
            *a = 1.;
        } else if (nComps == 2) {
            *r = pix[0] * (1.f / maxValue);
            *g = pix[1] * (1.f / maxValue);
            *b = 1.;
            *a = 1.;
        } else {
            *r = *g = *b = *a = pix[0] * (1.f / maxValue);
        }


        ///convert to linear
        if (srcColorSpace) {
            *r = srcColorSpace->fromColorSpaceFloatToLinearFloat(*r);
            *g = srcColorSpace->fromColorSpaceFloatToLinearFloat(*g);
            *b = srcColorSpace->fromColorSpaceFloatToLinearFloat(*b);
        }

        if (!forceLinear && dstColorSpace) {
            ///convert to dst color space
            float from[3];
            from[0] = *r;
            from[1] = *g;
            from[2] = *b;
            float to[3];
            dstColorSpace->to_float_planar(to, from, 3);
            *r = to[0];
            *g = to[1];
            *b = to[2];
        }

        return true;
    }


    return false;
} // getColorAtInternal

// The pixels of image within roi (in pixel coordinates), as linear RGBA floats (see getColorAtInternal()).
template <typename PIX, int maxValue>
static void
getLinearPixels(const ImagePtr& image,
                const RectI& roi,
                const Color::Lut* srcColorSpace,
                std::vector<float>* rgba)
{
    Image::ReadAccess racc( image.get() );
    const int nComps = image->getComponents().getNumComponents();
    const float scale = 1.f / maxValue;

    rgba->reserve( rgba->size() + (std::size_t)roi.width() * roi.height() * 4 );
    for (int y = roi.y1; y < roi.y2; ++y) {
        const PIX* pix = (const PIX*)racc.pixelAt(roi.x1, y);
        for (int x = roi.x1; x < roi.x2; ++x) {
            float c[4] = {0.f, 0.f, 0.f, 0.f};
            if (pix) {
                if (nComps >= 4) {
                    c[0] = pix[0] * scale; c[1] = pix[1] * scale; c[2] = pix[2] * scale; c[3] = pix[3] * scale;
                } else if (nComps == 3) {
                    c[0] = pix[0] * scale; c[1] = pix[1] * scale; c[2] = pix[2] * scale; c[3] = 1.f;
                } else if (nComps == 2) {
                    c[0] = pix[0] * scale; c[1] = pix[1] * scale; c[2] = 1.f; c[3] = 1.f;
                } else {
                    c[0] = c[1] = c[2] = c[3] = pix[0] * scale;
                }
                if (srcColorSpace) {
                    for (int i = 0; i < 3; ++i) {
                        c[i] = srcColorSpace->fromColorSpaceFloatToLinearFloat(c[i]);
                    }
                }
                pix += nComps;
            }
            rgba->insert( rgba->end(), c, c + 4 );
        }
    }
}

bool
ViewerGL::getLinearImage(int textureIndex,
                         const RectD& region,
                         RectD* bounds,
                         std::vector<float>* rgba)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    assert(textureIndex == 0 || textureIndex == 1);
    rgba->clear();
    ImagePtr image = getLastRenderedImageByMipmapLevel( textureIndex, getMipmapLevelCombinedToZoomFactor() );
    if (!image) {
        return false;
    }
    const ImageBitDepthEnum depth = image->getBitDepth();
    const ViewerColorSpaceEnum srcCS = _imp->viewerTab->getGui()->getApp()->getDefaultColorSpaceForBitDepth(depth);
    const Color::Lut* srcColorSpace = ( image->getComponents().isColorPlane() && (srcCS != eViewerColorSpaceLinear) ) ?
                                      ViewerInstance::lutFromColorspace(srcCS) : 0;
    const double par = image->getPixelAspectRatio();
    const double scale = (double)( 1u << image->getMipmapLevel() ); // pixel to canonical
    RectI roi = image->getBounds();
    if ( !region.isNull() ) {
        RectI r;
        r.x1 = (int)std::floor(region.x1 / scale / par);
        r.y1 = (int)std::floor(region.y1 / scale);
        r.x2 = (int)std::ceil(region.x2 / scale / par);
        r.y2 = (int)std::ceil(region.y2 / scale);
        roi = roi.intersect(r);
    }
    if ( roi.isNull() ) {
        return false;
    }
    bounds->set(roi.x1 * scale * par, roi.y1 * scale, roi.x2 * scale * par, roi.y2 * scale);
    switch (depth) {
    case eImageBitDepthByte:
        getLinearPixels<unsigned char, 255>(image, roi, srcColorSpace, rgba);
        break;
    case eImageBitDepthShort:
        getLinearPixels<unsigned short, 65535>(image, roi, srcColorSpace, rgba);
        break;
    case eImageBitDepthFloat:
        getLinearPixels<float, 1>(image, roi, srcColorSpace, rgba);
        break;
    default:

        return false;
    }

    return true;
}

bool
ViewerGL::getColorAt(double x,
                     double y,           // x and y in canonical coordinates
                     bool forceLinear,
                     int textureIndex,
                     float* r,
                     float* g,
                     float* b,
                     float* a,
                     unsigned int* imgMmlevel)                               // output values
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    assert(textureIndex == 0 || textureIndex == 1);

    unsigned int mipmapLevel = (unsigned int)getMipmapLevelCombinedToZoomFactor();

    return getColorOfImageAt(getLastRenderedImageByMipmapLevel(textureIndex, mipmapLevel), x, y, forceLinear, r, g, b, a, imgMmlevel);
}

bool
ViewerGL::getColorOfImageAt(const ImagePtr& image,
                            double x,
                            double y,           // x and y in canonical coordinates
                            bool forceLinear,
                            float* r,
                            float* g,
                            float* b,
                            float* a,
                            unsigned int* imgMmlevel)
{
    assert(r && g && b && a);

    if (!image) {
        return false;
        ///Don't do this as this is 8bit data
        /*double colorGPU[4];
           getTextureColorAt(x, y, &colorGPU[0], &colorGPU[1], &colorGPU[2], &colorGPU[3]);
         * a = colorGPU[3];
           if ( forceLinear && (_imp->displayingImageLut != eViewerColorSpaceLinear) ) {
            const Color::Lut* srcColorSpace = ViewerInstance::lutFromColorspace(_imp->displayingImageLut);

         * r = srcColorSpace->fromColorSpaceFloatToLinearFloat(colorGPU[0]);
         * g = srcColorSpace->fromColorSpaceFloatToLinearFloat(colorGPU[1]);
         * b = srcColorSpace->fromColorSpaceFloatToLinearFloat(colorGPU[2]);
           } else {
         * r = colorGPU[0];
         * g = colorGPU[1];
         * b = colorGPU[2];
           }
           return true;*/
    }

    ImageBitDepthEnum depth = image->getBitDepth();
    ViewerColorSpaceEnum srcCS = _imp->viewerTab->getGui()->getApp()->getDefaultColorSpaceForBitDepth(depth);
    const Color::Lut* dstColorSpace;
    const Color::Lut* srcColorSpace;
    if ( (srcCS == _imp->displayingImageLut)
         && ( (_imp->displayingImageLut == eViewerColorSpaceLinear) || !forceLinear ) ) {
        // identity transform
        srcColorSpace = 0;
        dstColorSpace = 0;
    } else {
        if ( image->getComponents().isColorPlane() ) {
            srcColorSpace = ViewerInstance::lutFromColorspace(srcCS);
            dstColorSpace = ViewerInstance::lutFromColorspace(_imp->displayingImageLut);
        } else {
            srcColorSpace = dstColorSpace = 0;
        }
    }

    const double par = image->getPixelAspectRatio();
    double scale = 1. / ( 1 << image->getMipmapLevel() );

    ///Convert to pixel coords
    int xPixel = std::floor(x  * scale / par);
    int yPixel = std::floor(y * scale);
    bool gotval;
    switch (depth) {
    case eImageBitDepthByte:
        gotval = getColorAtInternal<unsigned char, 255>(image,
                                                        xPixel, yPixel,
                                                        forceLinear,
                                                        srcColorSpace,
                                                        dstColorSpace,
                                                        r, g, b, a);
        break;
    case eImageBitDepthShort:
        gotval = getColorAtInternal<unsigned short, 65535>(image,
                                                           xPixel, yPixel,
                                                           forceLinear,
                                                           srcColorSpace,
                                                           dstColorSpace,
                                                           r, g, b, a);
        break;
    case eImageBitDepthFloat:
        gotval = getColorAtInternal<float, 1>(image,
                                              xPixel, yPixel,
                                              forceLinear,
                                              srcColorSpace,
                                              dstColorSpace,
                                              r, g, b, a);
        break;
    default:
        gotval = false;
        break;
    }
    *imgMmlevel = image->getMipmapLevel();

    return gotval;
} // getColorOfImageAt

bool
ViewerGL::getColorAtRect(const RectD &rect, // rectangle in canonical coordinates
                         bool forceLinear,
                         int textureIndex,
                         float* r,
                         float* g,
                         float* b,
                         float* a,
                         unsigned int* imgMm)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    assert(textureIndex == 0 || textureIndex == 1);

    unsigned int mipmapLevel = (unsigned int)getMipmapLevelCombinedToZoomFactor();

    return getColorOfImageAtRect(getLastRenderedImageByMipmapLevel(textureIndex, mipmapLevel), rect, forceLinear, r, g, b, a, imgMm);
}

bool
ViewerGL::getColorOfImageAtRect(const ImagePtr& image,
                                const RectD &rect, // rectangle in canonical coordinates
                                bool forceLinear,
                                float* r,
                                float* g,
                                float* b,
                                float* a,
                                unsigned int* imgMm)
{
    assert(r && g && b && a);

    unsigned int mipmapLevel = 0;
    double par = 1.;
    if (image) {
        mipmapLevel = image->getMipmapLevel();
        par = image->getPixelAspectRatio();
        *imgMm = mipmapLevel;
    }

    // the pixels whose center is in the rectangle: at 100 %, those that the viewer displays inside it
    const double scale = 1. / (1 << mipmapLevel);
    RectI rectPixel;
    rectPixel.x1 = (int)std::floor(rect.left() * scale / par + 0.5);
    rectPixel.y1 = (int)std::floor(rect.bottom() * scale + 0.5);
    rectPixel.x2 = (int)std::floor(rect.right() * scale / par + 0.5);
    rectPixel.y2 = (int)std::floor(rect.top() * scale + 0.5);
    assert( rect.bottom() <= rect.top() && rect.left() <= rect.right() );
    assert( rectPixel.y1 <= rectPixel.y2 && rectPixel.x1 <= rectPixel.x2 );
    double rSum = 0.;
    double gSum = 0.;
    double bSum = 0.;
    double aSum = 0.;
    if (!image) {
        return false;
        //don't do this as this is 8 bit
        /*
           Texture::DataTypeEnum type;
           if (_imp->displayTextures[0]) {
            type = _imp->displayTextures[0]->type();
           } else if (_imp->displayTextures[1]) {
            type = _imp->displayTextures[1]->type();
           } else {
            return false;
           }

           if ( (type == Texture::eDataTypeByte) ) {
            std::vector<U32> pixels(rectPixel.width() * rectPixel.height());
            glReadBuffer(GL_FRONT);
            glReadPixels(rectPixel.left(), rectPixel.right(), rectPixel.width(), rectPixel.height(),
                         GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, &pixels.front());
            double rF,gF,bF,aF;
            for (U32 i = 0 ; i < pixels.size(); ++i) {
                U8 red = 0, green = 0, blue = 0, alpha = 0;
                blue |= pixels[i];
                green |= (pixels[i] >> 8);
                red |= (pixels[i] >> 16);
                alpha |= (pixels[i] >> 24);
                rF = (double)red * (1. / 255);
                gF = (double)green * (1. / 255);
                bF = (double)blue * (1. / 255);
                aF = (double)alpha * (1. / 255);

                aSum += aF;
                if ( forceLinear && (_imp->displayingImageLut != eViewerColorSpaceLinear) ) {
                    const Color::Lut* srcColorSpace = ViewerInstance::lutFromColorspace(_imp->displayingImageLut);

                    rSum += srcColorSpace->fromColorSpaceFloatToLinearFloat(rF);
                    gSum += srcColorSpace->fromColorSpaceFloatToLinearFloat(gF);
                    bSum += srcColorSpace->fromColorSpaceFloatToLinearFloat(bF);
                } else {
                    rSum += rF;
                    gSum += gF;
                    bSum += bF;
                }

            }

            glCheckError();
           } else if ( (type == Texture::eDataTypeFloat)) {
            std::vector<float> pixels(rectPixel.width() * rectPixel.height() * 4);
            glReadPixels(rectPixel.left(), rectPixel.right(), rectPixel.width(), rectPixel.height(),
                         GL_RGBA, GL_FLOAT, &pixels.front());

            int rowSize = rectPixel.width() * 4;
            for (int y = 0; y < rectPixel.height(); ++y) {
                for (int x = 0; x < rectPixel.width(); ++x) {
                    double rF = pixels[y * rowSize + (4 * x)];
                    double gF = pixels[y * rowSize + (4 * x) + 1];
                    double bF = pixels[y * rowSize + (4 * x) + 2];
                    double aF = pixels[y * rowSize + (4 * x) + 3];

                    aSum += aF;
                    if ( forceLinear && (_imp->displayingImageLut != eViewerColorSpaceLinear) ) {
                        const Color::Lut* srcColorSpace = ViewerInstance::lutFromColorspace(_imp->displayingImageLut);

                        rSum += srcColorSpace->fromColorSpaceFloatToLinearFloat(rF);
                        gSum += srcColorSpace->fromColorSpaceFloatToLinearFloat(gF);
                        bSum += srcColorSpace->fromColorSpaceFloatToLinearFloat(bF);
                    } else {
                        rSum += rF;
                        gSum += gF;
                        bSum += bF;
                    }
                }
            }


            glCheckError();
           }

         * r = rSum / rectPixel.area();
         * g = gSum / rectPixel.area();
         * b = bSum / rectPixel.area();
         * a = aSum / rectPixel.area();

           return true;*/
    }


    ImageBitDepthEnum depth = image->getBitDepth();
    ViewerColorSpaceEnum srcCS = _imp->viewerTab->getGui()->getApp()->getDefaultColorSpaceForBitDepth(depth);
    const Color::Lut* dstColorSpace;
    const Color::Lut* srcColorSpace;
    if ( (srcCS == _imp->displayingImageLut) && ( (_imp->displayingImageLut == eViewerColorSpaceLinear) || !forceLinear ) ) {
        // identity transform
        srcColorSpace = 0;
        dstColorSpace = 0;
    } else {
        srcColorSpace = ViewerInstance::lutFromColorspace(srcCS);
        dstColorSpace = ViewerInstance::lutFromColorspace(_imp->displayingImageLut);
    }

    unsigned long area = 0;
    for (int yPixel = rectPixel.bottom(); yPixel < rectPixel.top(); ++yPixel) {
        for (int xPixel = rectPixel.x1; xPixel < rectPixel.x2; ++xPixel) {
            float rPix, gPix, bPix, aPix;
            bool gotval = false;
            switch (depth) {
            case eImageBitDepthByte:
                gotval = getColorAtInternal<unsigned char, 255>(image,
                                                                xPixel, yPixel,
                                                                forceLinear,
                                                                srcColorSpace,
                                                                dstColorSpace,
                                                                &rPix, &gPix, &bPix, &aPix);
                break;
            case eImageBitDepthShort:
                gotval = getColorAtInternal<unsigned short, 65535>(image,
                                                                   xPixel, yPixel,
                                                                   forceLinear,
                                                                   srcColorSpace,
                                                                   dstColorSpace,
                                                                   &rPix, &gPix, &bPix, &aPix);
                break;
            case eImageBitDepthHalf:
                break;
            case eImageBitDepthFloat:
                gotval = getColorAtInternal<float, 1>(image,
                                                      xPixel, yPixel,
                                                      forceLinear,
                                                      srcColorSpace,
                                                      dstColorSpace,
                                                      &rPix, &gPix, &bPix, &aPix);
                break;
            case eImageBitDepthNone:
                break;
            }
            if (gotval) {
                rSum += rPix;
                gSum += gPix;
                bSum += bPix;
                aSum += aPix;
                ++area;
            }
        }
    }

    if (area > 0) {
        *r = rSum / area;
        *g = gSum / area;
        *b = bSum / area;
        *a = aSum / area;

        return true;
    }

    return false;
} // getColorOfImageAtRect

int
ViewerGL::getCurrentlyDisplayedTime() const
{
    QMutexLocker k(&_imp->lastRenderedImageMutex);

    if (_imp->displayTextures[0].isVisible) {
        return _imp->displayTextures[0].time;
    } else {
        return _imp->viewerTab->getTimeLine()->currentFrame();
    }
}

void
ViewerGL::getViewerFrameRange(int* first,
                              int* last) const
{
    _imp->viewerTab->getTimelineBounds(first, last);
}

double
ViewerGL::currentTimeForEvent(QInputEvent* e)
{
    // timestamp() is usually in milliseconds
    if ( e->timestamp() ) {
        return (double)e->timestamp() / 1000000;
    }

    // Qt 4 has no event timestamp, use gettimeofday (defined in Timer.cpp for windows)
    struct timeval now;
    gettimeofday(&now, 0);

    return now.tv_sec + now.tv_usec / 1000000.0;
}

void
ViewerGL::updateOverlayCursor()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    if ( _imp->viewerTab->getGui() && _imp->viewerTab->getGui()->hasPickers() ) {
        // the color picker cursor has priority
        return;
    }
    QCursor cursor;
    if (!_imp->overlay) {
        // overlays hidden: their cursor must not stay
        if (_imp->setOverlayCursor) {
            unsetCursor();
            _imp->setOverlayCursor = false;
        }

        return;
    }
    if ( _imp->viewerTab->getOverlaysCursor(&cursor) ) {
        setCursor(cursor);
        _imp->setOverlayCursor = true;
        _imp->setColorPickerCursor = false;
    } else if (_imp->setOverlayCursor) {
        unsetCursor();
        _imp->setOverlayCursor = false;
    }
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_ViewerGL.cpp"
