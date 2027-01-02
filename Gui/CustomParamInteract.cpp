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

#include "CustomParamInteract.h"

#include <algorithm> // std::max
#include <cstdlib> // std::abs
#include <cmath> // std::ceil, std::round
#include <stdexcept>

#include <QSize>
#include <QThread>
#include <QCoreApplication>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QAbstractScrollArea>
#include <QScrollBar>
#include <QStyle>
#include <QByteArray>

#include <QWindow>

#include "Gui/GuiTest.h"
#include "Gui/KnobGui.h"
#include "Gui/KnobUndoCommand.h" // MultipleKnobEditsUndoCommand::beginOverlayGesture()
#include "Gui/Gui.h"
#include "Gui/QtEnumConvert.h"
#include "Gui/GuiApplicationManager.h"

#include "Engine/OfxOverlayInteract.h"
#include "Engine/Knob.h"
#include "Engine/AppInstance.h"
#include "Engine/TimeLine.h"

#include <QOpenGLContext>


NATRON_NAMESPACE_ENTER

struct CustomParamInteractPrivate
{
    KnobGuiWPtr knob;
    OfxParamOverlayInteractPtr entryPoint;
    QSize preferredSize;
    QSize minimumSize; // kOfxParamPropInteractMinimumSize, rounded up
    int hintWidth; // the width of the height of the size hint (resizeEvent()), -1 before the first resize
    int previousHintWidth; // the one before it
    double par;
    GLuint savedTexture;
    bool inPaintGL; // paintGL() is calling kOfxInteractActionDraw

    CustomParamInteractPrivate(const KnobGuiPtr& knob,
                               void* ofxParamHandle,
                               const OfxParamOverlayInteractPtr & entryPoint)
        : knob(knob)
        , entryPoint(entryPoint)
        , preferredSize()
        , minimumSize()
        , hintWidth(-1)
        , previousHintWidth(-1)
        , par(0)
        , savedTexture(0)
        , inPaintGL(false)
    {
        // the handle of a param (Natron's own, KnobHelper::getOfxParamHandle())
        assert( entryPoint && OFX::Host::fromHandle<OFX::Host::Param::Base>( static_cast<OfxParamHandle>(ofxParamHandle) ) );
        Q_UNUSED(ofxParamHandle);

        entryPoint->getPixelAspectRatio(par); // kOfxParamPropInteractSizeAspect, a double
        int pW, pH;
        entryPoint->getPreferredSize(pW, pH);
        preferredSize.setWidth(pW);
        preferredSize.setHeight(pH);
    }

    // The holder of the knob (the Read or Write node of a decoder or encoder), NULL if the knob is gone
    KnobHolder* getHolderIfAny() const
    {
        KnobGuiPtr knobGui = knob.lock();
        KnobIPtr k = knobGui ? knobGui->getKnob() : KnobIPtr();

        return k ? k->getHolder() : NULL;
    }

    // The timeline of the project, NULL if the knob or its holder is gone: the focus also changes when the window
    // is deactivated or the panel is being destroyed
    TimeLinePtr getTimeLineIfAny() const
    {
        KnobHolder* holder = getHolderIfAny();
        AppInstancePtr app = holder ? holder->getApp() : AppInstancePtr();

        return app ? app->getTimeLine() : TimeLinePtr();
    }
};

// A minimum size of the plug-in (a double), rounded up, as a widget size: 0 for NaN or a negative value, and at most
// QWIDGETSIZE_MAX
static int
minimumWidgetSize(double v)
{
    if ( !(v >= 0.) ) {
        return 0;
    }

    return static_cast<int>( std::min( std::ceil(v), static_cast<double>(QWIDGETSIZE_MAX) ) );
}

// The width of the vertical scroll bar of the scroll area that w is in (the style sheet may set it), else that of the
// style's scroll bars
static int
scrollBarWidth(const QWidget* w)
{
    for (const QWidget* p = w->parentWidget(); p; p = p->parentWidget()) {
        const QAbstractScrollArea* area = qobject_cast<const QAbstractScrollArea*>(p);
        if (area) {
            return std::max( area->verticalScrollBar()->sizeHint().width(), area->verticalScrollBar()->width() );
        }
    }

    return w->style()->pixelMetric(QStyle::PM_ScrollBarExtent, 0, w);
}

CustomParamInteract::CustomParamInteract(const KnobGuiPtr& knob,
                                         void* ofxParamHandle,
                                         const OfxParamOverlayInteractPtr & entryPoint,
                                         QWidget* parent)
    : QOpenGLWidget(parent)
    , _imp( new CustomParamInteractPrivate(knob, ofxParamHandle, entryPoint) )
{
    double minW, minH;

    entryPoint->getMinimumSize(minW, minH);
    // "Any custom interface will not be less than this size" (kOfxParamPropInteractMinimumSize, a double)
    _imp->minimumSize = QSize( minimumWidgetSize(minW), minimumWidgetSize(minH) );
    if ( !(_imp->par > 0.) ) {
        setMinimumSize(_imp->minimumSize);
    } else {
        // the minimum height is that of the size hint, which follows the width (never below the minimum height, see
        // heightForWidth()): an explicit minimum height would let a layout squeeze the interact below its aspect
        // ratio, e.g. in a floating settings panel shorter than its contents (minimumSizeHint())
        setMinimumWidth( _imp->minimumSize.width() );
        // "If set to anything other than 0.0, the custom interface for this parameter will be of a size with this
        // aspect ratio (x size/y size)" (kOfxParamPropInteractSizeAspect), and "A host should attempt to set a
        // parameter's custom interface on a parameter to be this size if possible, otherwise it will be of
        // kOfxParamPropInteractSizeAspect aspect but larger than kOfxParamPropInteractMinimumSize"
        // (kOfxParamPropInteractPreferedSize): never wider than the preferred size, and narrower only when the panel
        // has no room for it, with the height of heightForWidth(). That height is the one of the size hint, for the
        // width the widget has (sizeHint(), resizeEvent()), not a Qt height for width: the settings panel's tab widget
        // ignores its width hint, so that a height for width in a page is asked for a width of 0, which squeezes the
        // whole page.
        setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    }
    // The interact gets the keyboard focus when it is clicked (or tabbed into): kOfxInteractActionGainFocus,
    // then the key actions, and kOfxInteractActionLoseFocus when the focus goes ("An interact instance
    // should be issued a gain focus action before any key or pen actions are issued", ofxInteracts.rst).
    // QOpenGLWidget defaults to Qt::NoFocus, so these actions were never sent.
    setFocusPolicy(Qt::StrongFocus);
    // drawn at the current frame (kOfxPropTime, see paintGL()): drawn again when it changes
    TimeLinePtr timeline = _imp->getTimeLineIfAny();
    if (timeline) {
        QObject::connect( timeline.get(), SIGNAL(frameChanged(SequenceTime,int)), this, SLOT(update()) );
    }
}

CustomParamInteract::~CustomParamInteract()
{
}

void
CustomParamInteract::paintGL()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    assert( QOpenGLContext::currentContext() == context() );

    if ( !appPTR->isOpenGLLoaded() ) {
        return;
    }


    glCheckError();
    if ( !glFramebufferIsComplete() ) {
        return;
    }

    /*
       http://openfx.sourceforge.net/Documentation/1.3/ofxProgrammingReference.html#ParametersInteracts
       The GL_PROJECTION matrix will be an orthographic 2D view with -0.5,-0.5 at the bottom left and viewport width-0.5, viewport height-0.5 at the top right.

       The GL_MODELVIEW matrix will be the identity matrix.
     */
    {
        GLProtectAttrib a(GL_TRANSFORM_BIT);
        GLProtectMatrix p(GL_PROJECTION);
        glLoadIdentity();
        glOrtho(-0.5, width() - 0.5, -0.5, height() - 0.5, 1, -1);
        GLProtectMatrix m(GL_MODELVIEW);
        glLoadIdentity();

        /*A parameter's interact draw function will have full responsibility for drawing the interact, including clearing the background and swapping buffers.*/
        OfxPointD scale;
        scale.x = scale.y = 1.;
        double time = _imp->knob.lock()->getKnob()->getHolder()->getApp()->getTimeLine()->currentFrame();
        // inPaintGL is true during the Draw action, and false again when it returns or throws (see
        // swapOpenGLBuffers())
        FlagSetter inPaintGL(true, &_imp->inPaintGL);
        _imp->entryPoint->setKeyModifiers( QtEnumConvert::currentKeyboardModifiers() );
        _imp->entryPoint->drawAction(time, scale, /*view=*/ 0, _imp->entryPoint->hasColorPicker() ? &_imp->entryPoint->getLastColorPickerColor() : /*colourPicker=*/0);
        glCheckError();
    } // GLProtectAttrib a(GL_TRANSFORM_BIT);
}

void
CustomParamInteract::initializeGL()
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    appPTR->initializeOpenGLFunctionsOnce();
}

void
CustomParamInteract::resizeGL(int w,
                              int h)
{
    // always running in the main thread
    assert( qApp && qApp->thread() == QThread::currentThread() );
    assert( QOpenGLContext::currentContext() == context() );

    if ( !appPTR->isOpenGLLoaded() ) {
        return;
    }

    if (h == 0) {
        h = 1;
    }
    glViewport (0, 0, w, h);
    _imp->entryPoint->setSize(w, h);
}

QSize
CustomParamInteract::sizeHint() const
{
    const int w = (_imp->hintWidth >= 0) ? _imp->hintWidth : width();

    if ( (_imp->par > 0.) && ( w < _imp->preferredSize.width() ) ) {
        // narrower than the preferred size: the height for its width (see the constructor and resizeEvent())
        return QSize( _imp->preferredSize.width(), heightForWidth(w) );
    }

    return _imp->preferredSize;
}

QSize
CustomParamInteract::minimumSizeHint() const
{
    // with an aspect ratio, the layouts take the height of the size hint as the minimum height (a Fixed vertical
    // policy), never less than this
    return _imp->minimumSize;
}

void
CustomParamInteract::resizeEvent(QResizeEvent* e)
{
    QOpenGLWidget::resizeEvent(e);
    const int w = e->size().width();
    if ( !(_imp->par > 0.) || (w == _imp->hintWidth) ) {
        return;
    }
    // In a scroll area whose scroll bars take room, the height for the width can loop: near the height where the
    // vertical scroll bar appears, the bar makes the interact narrower, so shorter, so that the bar goes, and the
    // interact is wider, so taller, so that the bar comes back. A width that goes back to the previous one, by at
    // most the width of a scroll bar, keeps the height it has: the layout settles, with an aspect ratio off by at
    // most a scroll bar's width.
    if ( (w == _imp->previousHintWidth) && (_imp->hintWidth >= 0) && (std::abs(w - _imp->hintWidth) <= scrollBarWidth(this)) ) {
        return;
    }
    // a new height for the new width (sizeHint()): the layouts ask for the size hint again
    _imp->previousHintWidth = _imp->hintWidth;
    _imp->hintWidth = w;
    updateGeometry();
}

int
CustomParamInteract::heightForWidth(int w) const
{
    if ( !(_imp->par > 0.) ) {
        // no aspect ratio (0, or not a number)
        return QOpenGLWidget::heightForWidth(w);
    }
    if ( w >= _imp->preferredSize.width() ) {
        // room for the preferred size
        return _imp->preferredSize.height();
    }

    // the aspect ratio, never below the minimum size, nor above the largest widget height (a tiny aspect)
    const double h = std::min( std::round(w / _imp->par), static_cast<double>(QWIDGETSIZE_MAX) );

    return std::max( static_cast<int>(h), _imp->minimumSize.height() );
}

void
CustomParamInteract::swapOpenGLBuffers()
{
    // "A parameter's interact draw function will have full responsibility for ... swapping buffers"
    // (ofxInteracts.rst): the plug-in calls swapBuffers at the end of its Draw action. The QOpenGLWidget
    // presents its frame buffer itself when paintGL() returns, so there is nothing to do then: update()
    // would schedule another paintGL(), i.e. another Draw, and repaint forever.
    if (!_imp->inPaintGL) {
        update();
    }
}

void
CustomParamInteract::redraw()
{
    update();
}

void
CustomParamInteract::getViewportSize(double &w,
                                     double &h) const
{
    w = width();
    h = height();
}

void
CustomParamInteract::getPixelScale(double & xScale,
                                   double & yScale) const
{
    xScale = 1.;
    yScale = 1.;
}

#ifdef OFX_EXTENSIONS_NATRON
double
CustomParamInteract::getScreenPixelRatio() const
{
    return devicePixelRatio();
}
#endif

void
CustomParamInteract::getBackgroundColour(double &r,
                                         double &g,
                                         double &b) const
{
    r = 0;
    g = 0;
    b = 0;
}

void
CustomParamInteract::toWidgetCoordinates(double *x,
                                         double *y) const
{
    Q_UNUSED(x);
    Q_UNUSED(y);
}

void
CustomParamInteract::toCanonicalCoordinates(double *x,
                                            double *y) const
{
    Q_UNUSED(x);
    Q_UNUSED(y);
}

void
CustomParamInteract::saveOpenGLContext()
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

void
CustomParamInteract::restoreOpenGLContext()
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

/**
 * @brief Returns the font height, i.e: the height of the highest letter for this font
 **/
int
CustomParamInteract::getWidgetFontHeight() const
{
    return fontMetrics().height();
}

/**
 * @brief Returns for a string the estimated pixel size it would take on the widget
 **/
int
CustomParamInteract::getStringWidthForCurrentFont(const std::string& string) const
{
    return fontMetrics().horizontalAdvance( QString::fromUtf8( string.c_str() ) );
}

RectD
CustomParamInteract::getViewportRect() const
{
    RectD bbox;
    {
        bbox.x1 = -0.5;
        bbox.y1 = -0.5;
        bbox.x2 = width() + 0.5;
        bbox.y2 = height() + 0.5;
    }

    return bbox;
}

void
CustomParamInteract::getCursorPosition(double& x,
                                       double& y) const
{
    QPoint p = GuiTest::cursorPos();

    p = mapFromGlobal(p);
    x = p.x();
    y = p.y();
}

void
CustomParamInteract::mousePressEvent(QMouseEvent* e)
{
    OfxPointD scale;

    scale.x = scale.y = 1.;
    double time = _imp->knob.lock()->getKnob()->getHolder()->getApp()->getTimeLine()->currentFrame();
    OfxPointD pos;
    OfxPointI viewportPos;
    pos.x = e->x();
    pos.y = height() - 1 - e->y();
    viewportPos.x = pos.x;
    viewportPos.y = pos.y;
    _imp->entryPoint->setKeyModifiers( QtEnumConvert::fromQtModifiers( e->modifiers() ) );
    OfxStatus stat;
    // the edits of the drag, until all the buttons are released, make one undo command, as those of an overlay drag
    if ( e->buttons() == e->button() ) {
        MultipleKnobEditsUndoCommand::beginOverlayGesture( _imp->getHolderIfAny() );
    }
    {
        const GestureAction_RAII action( _imp->getHolderIfAny() );
        // the parameters that the plug-in sets are evaluated once the action has returned, as in the overlay
        // actions (OfxEffectInstance::onOverlayPenDown(), #2479)
        const KnobChanges_RAII changes( _imp->getHolderIfAny() );
        stat = _imp->entryPoint->penDownAction(time, scale, /*view=*/ 0, _imp->entryPoint->hasColorPicker() ? &_imp->entryPoint->getLastColorPickerColor() : /*colourPicker=*/0, pos, viewportPos, /*pressure=*/ 1.);
    }
    if (stat == kOfxStatOK) {
        update();
    }
}

void
CustomParamInteract::mouseMoveEvent(QMouseEvent* e)
{
    OfxPointD scale;

    scale.x = scale.y = 1.;
    double time = _imp->knob.lock()->getKnob()->getHolder()->getApp()->getTimeLine()->currentFrame();
    OfxPointD pos;
    OfxPointI viewportPos;
    pos.x = e->x();
    pos.y = height() - 1 - e->y();
    viewportPos.x = pos.x;
    viewportPos.y = pos.y;
    // without mouse tracking, the motion events come with a button down
    const double pressure = (e->buttons() == Qt::NoButton) ? 0. : 1.;
    _imp->entryPoint->setKeyModifiers( QtEnumConvert::fromQtModifiers( e->modifiers() ) );
    OfxStatus stat;
    {
        const GestureAction_RAII action( _imp->getHolderIfAny() );
        // what the plug-in sets is evaluated once the action has returned (see mousePressEvent())
        const KnobChanges_RAII changes( _imp->getHolderIfAny() );
        stat = _imp->entryPoint->penMotionAction(time, scale, /*view=*/ 0, _imp->entryPoint->hasColorPicker() ? &_imp->entryPoint->getLastColorPickerColor() : /*colourPicker=*/0, pos, viewportPos, pressure);
    }
    if (stat == kOfxStatOK) {
        update();
    }
}

void
CustomParamInteract::mouseReleaseEvent(QMouseEvent* e)
{
    OfxPointD scale;

    scale.x = scale.y = 1.;
    double time = _imp->knob.lock()->getKnob()->getHolder()->getApp()->getTimeLine()->currentFrame();
    OfxPointD pos;
    OfxPointI viewportPos;
    pos.x = e->x();
    pos.y = height() - 1 - e->y();
    viewportPos.x = pos.x;
    viewportPos.y = pos.y;
    // the button is up: pressure 0 ("If a pen has only two states (eg: a mouse button), these should map
    // to 0.0 and 1.0", ofxInteract.h)
    _imp->entryPoint->setKeyModifiers( QtEnumConvert::fromQtModifiers( e->modifiers() ) );
    OfxStatus stat;
    {
        const GestureAction_RAII action( _imp->getHolderIfAny() );
        // what the plug-in sets is evaluated once the action has returned (see mousePressEvent())
        const KnobChanges_RAII changes( _imp->getHolderIfAny() );
        stat = _imp->entryPoint->penUpAction(time, scale, /*view=*/ 0, _imp->entryPoint->hasColorPicker() ? &_imp->entryPoint->getLastColorPickerColor() : /*colourPicker=*/0, pos, viewportPos, /*pressure=*/ 0.);
    }
    if (e->buttons() == Qt::NoButton) {
        MultipleKnobEditsUndoCommand::endOverlayGesture();
    }
    if (stat == kOfxStatOK) {
        update();
    }
}

void
CustomParamInteract::focusInEvent(QFocusEvent* /*e*/)
{
    OfxPointD scale;

    scale.x = scale.y = 1.;
    TimeLinePtr timeLine = _imp->getTimeLineIfAny();
    if (!timeLine) {
        return;
    }
    double time = timeLine->currentFrame();
    _imp->entryPoint->setKeyModifiers( QtEnumConvert::currentKeyboardModifiers() );
    OfxStatus stat;
    {
        // what the plug-in sets is evaluated once the action has returned (see mousePressEvent())
        const KnobChanges_RAII changes( _imp->getHolderIfAny() );
        stat = _imp->entryPoint->gainFocusAction(time, scale, /*view=*/ 0, _imp->entryPoint->hasColorPicker() ? &_imp->entryPoint->getLastColorPickerColor() : /*colourPicker=*/0);
    }
    if (stat == kOfxStatOK) {
        update();
    }
}

void
CustomParamInteract::focusOutEvent(QFocusEvent* /*e*/)
{
    OfxPointD scale;

    scale.x = scale.y = 1.;
    TimeLinePtr timeLine = _imp->getTimeLineIfAny();
    if (!timeLine) {
        return;
    }
    double time = timeLine->currentFrame();
    _imp->entryPoint->setKeyModifiers( QtEnumConvert::currentKeyboardModifiers() );
    OfxStatus stat;
    {
        // what the plug-in sets is evaluated once the action has returned (see mousePressEvent())
        const KnobChanges_RAII changes( _imp->getHolderIfAny() );
        stat = _imp->entryPoint->loseFocusAction(time, scale, /*view=*/ 0, _imp->entryPoint->hasColorPicker() ? &_imp->entryPoint->getLastColorPickerColor() : /*colourPicker=*/0);
    }
    if (stat == kOfxStatOK) {
        update();
    }
}

void
CustomParamInteract::keyPressEvent(QKeyEvent* e)
{
    OfxPointD scale;

    scale.x = scale.y = 1.;
    double time = _imp->knob.lock()->getKnob()->getHolder()->getApp()->getTimeLine()->currentFrame();
    QByteArray keyStr = OfxParamOverlayInteract::keyStringFromText( e->text() );
    const Key key = QtEnumConvert::fromQtKey( (Qt::Key)e->key(), e->modifiers() );
    _imp->entryPoint->setKeyModifiers( keyModifiersAfterKeyEvent(key, QtEnumConvert::fromQtModifiers( e->modifiers() ), true) );
    OfxStatus stat;
    if ( !e->isAutoRepeat() ) {
        // the edits of a held key, until its release, make one undo command
        MultipleKnobEditsUndoCommand::beginKeyGesture( _imp->getHolderIfAny(), e->key() );
    }
    {
        const GestureAction_RAII action( _imp->getHolderIfAny() );
        // what the plug-in sets is evaluated once the action has returned (see mousePressEvent())
        const KnobChanges_RAII changes( _imp->getHolderIfAny() );
        if ( e->isAutoRepeat() ) {
            stat = _imp->entryPoint->keyRepeatAction( time, scale, /*view=*/ 0, _imp->entryPoint->hasColorPicker() ? &_imp->entryPoint->getLastColorPickerColor() : /*colourPicker=*/0, (int)key, keyStr.data() );
        } else {
            stat = _imp->entryPoint->keyDownAction( time, scale, /*view=*/ 0,_imp->entryPoint->hasColorPicker() ? &_imp->entryPoint->getLastColorPickerColor() : /*colourPicker=*/0, (int)key, keyStr.data() );
        }
    }
    if (stat == kOfxStatOK) {
        update();
    } else {
        // the interact did not use the key: let the settings panel and the application handle it
        e->ignore();
    }
}

void
CustomParamInteract::keyReleaseEvent(QKeyEvent* e)
{
    // X11 and Wayland send a held key as auto-repeat release and press pairs: the interact gets one key up, when the
    // key is released, as the viewer overlays (ViewerTab::keyReleaseEvent())
    if ( e->isAutoRepeat() ) {
        e->ignore();

        return;
    }
    OfxPointD scale;

    scale.x = scale.y = 1.;
    double time = _imp->knob.lock()->getKnob()->getHolder()->getApp()->getTimeLine()->currentFrame();
    QByteArray keyStr = OfxParamOverlayInteract::keyStringFromText( e->text() );
    const Key key = QtEnumConvert::fromQtKey( (Qt::Key)e->key(), e->modifiers() );
    _imp->entryPoint->setKeyModifiers( keyModifiersAfterKeyEvent(key, QtEnumConvert::fromQtModifiers( e->modifiers() ), false) );
    OfxStatus stat;
    {
        const GestureAction_RAII action( _imp->getHolderIfAny() );
        // what the plug-in sets is evaluated once the action has returned (see mousePressEvent())
        const KnobChanges_RAII changes( _imp->getHolderIfAny() );
        stat = _imp->entryPoint->keyUpAction( time, scale, /*view=*/ 0, _imp->entryPoint->hasColorPicker() ? &_imp->entryPoint->getLastColorPickerColor() : /*colourPicker=*/0, (int)key, keyStr.data() );
    }
    MultipleKnobEditsUndoCommand::endKeyGesture( e->key() );
    if (stat == kOfxStatOK) {
        update();
    } else {
        e->ignore();
    }
}

NATRON_NAMESPACE_EXIT
