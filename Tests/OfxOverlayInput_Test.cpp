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

// The inputs of the OFX overlay interact actions (#1378, #1379):
// - kOfxInteractPropPenViewportPosition: "in the interact's openGL viewport coordinates, with 0,0 being
//   at the bottom left" (the viewers give widget coordinates, with 0,0 at the top left);
// - kOfxPropKeyString: "UTF8 string representing a character key that was pressed, some keys have no
//   UTF8 encoding, in which case this is """;
// - kOfxInteractPropPenPressure is passed through (the viewer gives 0 with no button down, see
//   ViewerGL::mouseMoveEvent()).
// - kOfxInteractPropKeyModifiers (proposed OFX 1.6, ofxInteract.h) and kOfxPropKeySym for the Meta
//   key: "a host must set the bits consistently with the key symbols it reports" (#1278).
// The overlay is driven headless, with a mock viewport, through the EffectInstance::*_public() functions
// the viewer calls (see ViewerTab::notifyOverlaysPenDown_internal()).
// The parameter interacts get kOfxInteractPropKeyModifiers too (#1283): the test sets the state as their callers
// in the GUI do (CustomParamInteract, CurveWidget), with setKeyModifiers() before each action.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>

#include <gtest/gtest.h>

#include <QtCore/QPointF>
#include <QtCore/QString>

#include "Global/KeySymbols.h"

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/Knob.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/OfxOverlayInteract.h"
#include "Engine/OverlaySupport.h"
#include "Engine/Project.h"
#include "Engine/RenderScale.h"
#include "Engine/ViewIdx.h"

#include "OfxTestPlugin.h"

// Tests/OfxTestPlugin/NatronTestPluginOverlayInput.cpp
#define kNatronTestPluginOverlayInput "net.natron.test.OverlayInput"
// Tests/OfxTestPlugin/NatronTestPluginOverlayDrag.cpp: its overlay traps E, which adds 1 to its parameter x
#define kNatronTestPluginOverlayDrag "net.natron.test.OverlayDrag"

NATRON_NAMESPACE_USING

namespace {
const double kViewportHeight = 600.;

// A viewport that does not draw anything: only what an OFX overlay interact queries.
class MockViewport
    : public OverlaySupport
{
public:
    virtual void swapOpenGLBuffers() OVERRIDE FINAL {}

    virtual void redraw() OVERRIDE FINAL
    {
        ++redraws;
    }

    int redraws = 0; // the redraws that the interacts asked for

    virtual void getViewportSize(double &width,
                                 double &height) const OVERRIDE FINAL
    {
        width = 800.;
        height = kViewportHeight;
    }

    virtual void getPixelScale(double & xScale,
                               double & yScale) const OVERRIDE FINAL
    {
        xScale = 1.;
        yScale = 1.;
    }

#ifdef OFX_EXTENSIONS_NATRON
    virtual double getScreenPixelRatio() const OVERRIDE FINAL
    {
        return 1.;
    }

#endif

    virtual void getBackgroundColour(double &r,
                                     double &g,
                                     double &b) const OVERRIDE FINAL
    {
        r = g = b = 0.;
    }

    virtual void saveOpenGLContext() OVERRIDE FINAL {}

    virtual void restoreOpenGLContext() OVERRIDE FINAL {}

    virtual RectD getViewportRect() const OVERRIDE FINAL
    {
        return RectD(0., 0., 800., kViewportHeight);
    }

    virtual void getCursorPosition(double& x,
                                   double& y) const OVERRIDE FINAL
    {
        x = y = 0.;
    }

    virtual void toWidgetCoordinates(double * /*x*/,
                                     double * /*y*/) const OVERRIDE FINAL {}

    virtual void toCanonicalCoordinates(double * /*x*/,
                                        double * /*y*/) const OVERRIDE FINAL {}

    virtual int getWidgetFontHeight() const OVERRIDE FINAL
    {
        return 10;
    }

    virtual int getStringWidthForCurrentFont(const std::string& /*string*/) const OVERRIDE FINAL
    {
        return 10;
    }
};

const double kTime = 1.;

int
counter(const std::string& name)
{
    return NatronTestPlugin::counter("OverlayInput." + name);
}
} // anonymous namespace

TEST(OfxOverlayInput, KeyStringFromText)
{
    EXPECT_EQ( QByteArray("a"), NatronOverlayInteractSupport::keyStringFromText( QString::fromUtf8("a") ) );
    EXPECT_EQ( QByteArray("A"), NatronOverlayInteractSupport::keyStringFromText( QString::fromUtf8("A") ) );
    EXPECT_EQ( QByteArray("\xc3\xa9"), NatronOverlayInteractSupport::keyStringFromText( QString::fromUtf8("\xc3\xa9") ) ); // é
    EXPECT_EQ( QByteArray(" "), NatronOverlayInteractSupport::keyStringFromText( QString::fromUtf8(" ") ) );
    // no character: no text, or a control character
    EXPECT_EQ( QByteArray(), NatronOverlayInteractSupport::keyStringFromText( QString() ) );
    EXPECT_EQ( QByteArray(), NatronOverlayInteractSupport::keyStringFromText( QString::fromUtf8("\r") ) ); // Return
    EXPECT_EQ( QByteArray(), NatronOverlayInteractSupport::keyStringFromText( QString::fromUtf8("\t") ) ); // Tab
    EXPECT_EQ( QByteArray(), NatronOverlayInteractSupport::keyStringFromText( QString::fromUtf8("\x1b") ) ); // Escape
    EXPECT_EQ( QByteArray(), NatronOverlayInteractSupport::keyStringFromText( QString::fromUtf8("\x7f") ) ); // Delete
    EXPECT_EQ( QByteArray(), NatronOverlayInteractSupport::keyStringFromText( QString::fromUtf8("\x01") ) ); // Ctrl+A
}

TEST(OfxOverlayInput, ViewerOverlay)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginOverlayInput) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginOverlayInput);

        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( kNatronTestPluginOverlayInput, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    NodePtr node = app->createNode(args);
    ASSERT_TRUE( bool(node) );
    EffectInstancePtr effect = node->getEffectInstance();
    ASSERT_TRUE( effect->hasOverlay() );
    MockViewport viewport;
    effect->setCurrentViewportForOverlays_public(&viewport);

    // pen actions: the viewer gives the position in widget coordinates (0,0 at the top left)
    const int penDownCount = counter("penDown.count");
    const int penDownX = counter("penDown.viewportX");
    const int penDownY = counter("penDown.viewportY");
    const int penDownPressure = counter("penDown.pressure1000");
    ignore_result( effect->onOverlayPenDown_public( kTime, RenderScale(), ViewIdx(0), QPointF(10., 20.), QPointF(0., 0.), 1., 0., ePenTypeLMB, KeyboardModifiers() ) );
    EXPECT_EQ( penDownCount + 1, counter("penDown.count") );
    EXPECT_EQ( penDownX + 10, counter("penDown.viewportX") );
    // bottom-left origin: the point 20 pixels below the top is at y = height - 1 - 20
    EXPECT_EQ( penDownY + (int)kViewportHeight - 1 - 20, counter("penDown.viewportY") );
    EXPECT_EQ( penDownPressure + 1000, counter("penDown.pressure1000") );

    const int penUpY = counter("penUp.viewportY");
    const int penUpPressure = counter("penUp.pressure1000");
    ignore_result( effect->onOverlayPenUp_public( kTime, RenderScale(), ViewIdx(0), QPointF(10., kViewportHeight - 1.), QPointF(0., 0.), 0., 0., KeyboardModifiers() ) );
    // the bottom row of the widget is y = 0
    EXPECT_EQ( penUpY, counter("penUp.viewportY") );
    EXPECT_EQ( penUpPressure, counter("penUp.pressure1000") );

    const int penMotionY = counter("penMotion.viewportY");
    ignore_result( effect->onOverlayPenMotion_public( kTime, RenderScale(), ViewIdx(0), QPointF(0., 0.), QPointF(0., 0.), 0., 0., KeyboardModifiers() ) );
    EXPECT_EQ( penMotionY + (int)kViewportHeight - 1, counter("penMotion.viewportY") );

    // key actions: kOfxPropKeyString
    const int keyDownA = counter("keyDown.string.a");
    const int keyDownE = counter("keyDown.string.\xc3\xa9");
    const int keyDownNone = counter("keyDown.string.");
    const int keyUpA = counter("keyUp.string.a");
    const int keyRepeatA = counter("keyRepeat.string.a");
    ignore_result( effect->onOverlayKeyDown_public( kTime, RenderScale(), ViewIdx(0), Key_a, KeyboardModifiers(), QString::fromUtf8("a") ) );
    ignore_result( effect->onOverlayKeyRepeat_public( kTime, RenderScale(), ViewIdx(0), Key_a, KeyboardModifiers(), QString::fromUtf8("a") ) );
    ignore_result( effect->onOverlayKeyUp_public( kTime, RenderScale(), ViewIdx(0), Key_a, KeyboardModifiers(), QString::fromUtf8("a") ) );
    ignore_result( effect->onOverlayKeyDown_public( kTime, RenderScale(), ViewIdx(0), Key_eacute, KeyboardModifiers(), QString::fromUtf8("\xc3\xa9") ) );
    ignore_result( effect->onOverlayKeyDown_public( kTime, RenderScale(), ViewIdx(0), Key_Return, KeyboardModifiers(), QString::fromUtf8("\r") ) );
    EXPECT_EQ( keyDownA + 1, counter("keyDown.string.a") );
    EXPECT_EQ( keyRepeatA + 1, counter("keyRepeat.string.a") );
    EXPECT_EQ( keyUpA + 1, counter("keyUp.string.a") );
    EXPECT_EQ( keyDownE + 1, counter("keyDown.string.\xc3\xa9") );
    EXPECT_EQ( keyDownNone + 1, counter("keyDown.string.") );

    effect->setCurrentViewportForOverlays_public(NULL);
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// An overlay redraw that parameter changes asked for (here a parameter change during a playback, of a node whose
// settings panel is open), done at the end of the next interact action, does not make that action trap the event:
// the viewer handles the events that the interact does not trap (kOfxStatReplyDefault, as this one), e.g. K, which
// stops the playback (#2435). With the status of the redraw, kOfxStatOK, the viewer ignored the key.
TEST(OfxOverlayInput, PendingRedrawDoesNotTrapTheEvent)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginOverlayInput) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginOverlayInput);

        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( kNatronTestPluginOverlayInput, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    NodePtr node = app->createNode(args);
    ASSERT_TRUE( bool(node) );
    EffectInstancePtr effect = node->getEffectInstance();
    ASSERT_TRUE( effect->hasOverlay() );
    MockViewport viewport;
    effect->setCurrentViewportForOverlays_public(&viewport);

    const QString k = QString::fromUtf8("k");
    for (int pending = 0; pending < 2; ++pending) {
        SCOPED_TRACE(pending ? "an overlay redraw pending" : "no overlay redraw pending");
        if (pending) {
            effect->incrementRedrawNeededCounter();
        }
        EXPECT_FALSE( effect->onOverlayKeyDown_public( kTime, RenderScale(), ViewIdx(0), Key_k, KeyboardModifiers(), k ) );
        // the redraw was done
        EXPECT_FALSE( effect->checkIfOverlayRedrawNeeded() );
        if (pending) {
            effect->incrementRedrawNeededCounter();
        }
        EXPECT_FALSE( effect->onOverlayKeyRepeat_public( kTime, RenderScale(), ViewIdx(0), Key_k, KeyboardModifiers(), k ) );
        if (pending) {
            effect->incrementRedrawNeededCounter();
        }
        EXPECT_FALSE( effect->onOverlayKeyUp_public( kTime, RenderScale(), ViewIdx(0), Key_k, KeyboardModifiers(), k ) );
        if (pending) {
            effect->incrementRedrawNeededCounter();
        }
        EXPECT_FALSE( effect->onOverlayPenDown_public( kTime, RenderScale(), ViewIdx(0), QPointF(10., 20.), QPointF(0., 0.), 1., 0., ePenTypeLMB, KeyboardModifiers() ) );
        if (pending) {
            effect->incrementRedrawNeededCounter();
        }
        EXPECT_FALSE( effect->onOverlayPenMotion_public( kTime, RenderScale(), ViewIdx(0), QPointF(11., 20.), QPointF(0., 0.), 1., 0., KeyboardModifiers() ) );
        if (pending) {
            effect->incrementRedrawNeededCounter();
        }
        EXPECT_FALSE( effect->onOverlayPenUp_public( kTime, RenderScale(), ViewIdx(0), QPointF(11., 20.), QPointF(0., 0.), 0., 0., KeyboardModifiers() ) );
        EXPECT_FALSE( effect->checkIfOverlayRedrawNeeded() );
    }

    effect->setCurrentViewportForOverlays_public(NULL);
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// The other direction: an event that the interact traps stays trapped with an overlay redraw pending (#2435). Here
// the trapped E changes a parameter, which itself asks for the redraw done at the end of the action.
TEST(OfxOverlayInput, PendingRedrawKeepsATrappedEvent)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginOverlayDrag) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginOverlayDrag);

        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( kNatronTestPluginOverlayDrag, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    NodePtr node = app->createNode(args);
    ASSERT_TRUE( bool(node) );
    EffectInstancePtr effect = node->getEffectInstance();
    ASSERT_TRUE( effect->hasOverlay() );
    KnobDoublePtr x = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName("x") );
    ASSERT_TRUE( bool(x) );
    MockViewport viewport;
    effect->setCurrentViewportForOverlays_public(&viewport);

    const double x0 = x->getValue();
    effect->incrementRedrawNeededCounter();
    EXPECT_TRUE( effect->onOverlayKeyDown_public( kTime, RenderScale(), ViewIdx(0), Key_e, KeyboardModifiers(), QString::fromUtf8("e") ) );
    EXPECT_EQ( x0 + 1., x->getValue() );
    EXPECT_FALSE( effect->checkIfOverlayRedrawNeeded() ) << "the redraw was done";
    // a key it does not trap, just after the change of x
    effect->incrementRedrawNeededCounter();
    EXPECT_FALSE( effect->onOverlayKeyDown_public( kTime, RenderScale(), ViewIdx(0), Key_k, KeyboardModifiers(), QString::fromUtf8("k") ) );

    effect->setCurrentViewportForOverlays_public(NULL);
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// On Wayland, Qt reports the Super keys as Qt::Key_Super_L/R with Qt::MetaModifier, and
// QtEnumConvert::fromQtKey() maps them to Key_Meta_L/R with keySuperAsMeta(), as Qt's xcb plug-in
// does on X11 (#1278).
TEST(OfxOverlayInput, KeySuperAsMeta)
{
    EXPECT_EQ( Key_Meta_L, keySuperAsMeta(Key_Super_L) );
    EXPECT_EQ( Key_Meta_R, keySuperAsMeta(Key_Super_R) );
    EXPECT_EQ( Key_Meta_L, keySuperAsMeta(Key_Meta_L) );
    EXPECT_EQ( Key_Meta_R, keySuperAsMeta(Key_Meta_R) );
    EXPECT_EQ( Key_Hyper_L, keySuperAsMeta(Key_Hyper_L) );
    EXPECT_EQ( Key_Control_L, keySuperAsMeta(Key_Control_L) );
    EXPECT_EQ( Key_a, keySuperAsMeta(Key_a) );
}

// The Meta bit follows the keys reported as kOfxKey_Meta_L/R: in the key actions of these keys, the
// state after the event, and in the pen actions, Qt::MetaModifier.
TEST(OfxOverlayInput, MetaKeyModifier)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginOverlayInput) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginOverlayInput);

        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( kNatronTestPluginOverlayInput, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    NodePtr node = app->createNode(args);
    ASSERT_TRUE( bool(node) );
    EffectInstancePtr effect = node->getEffectInstance();
    ASSERT_TRUE( effect->hasOverlay() );
    MockViewport viewport;
    effect->setCurrentViewportForOverlays_public(&viewport);

    const KeyboardModifiers none;
    const KeyboardModifiers meta(eKeyboardModifierMeta);
    const std::string metaL = "sym." + std::to_string(kOfxKey_Meta_L);
    const std::string superL = "sym." + std::to_string(kOfxKey_Super_L);
    const std::string mods0 = ".modifiers.0";
    const std::string mods8 = ".modifiers." + std::to_string(kOfxKeyModifierMeta);
    const int downMeta8 = counter("keyDown." + metaL + mods8);
    const int upMeta0 = counter("keyUp." + metaL + mods0);
    const int repeatMeta8 = counter("keyRepeat." + metaL + mods8);
    const int downSuper0 = counter("keyDown." + superL + mods0);
    const int upSuper0 = counter("keyUp." + superL + mods0);
    const int motion8 = counter("penMotion" + mods8);
    const int motion0 = counter("penMotion" + mods0);

    // a key reported as Meta: X11 Super, or Wayland Super after keySuperAsMeta(). In its key actions,
    // the state after the event, whatever the event's modifiers.
    ignore_result( effect->onOverlayKeyDown_public( kTime, RenderScale(), ViewIdx(0), Key_Meta_L, none, QString() ) );
    ignore_result( effect->onOverlayKeyRepeat_public( kTime, RenderScale(), ViewIdx(0), Key_Meta_L, meta, QString() ) );
    ignore_result( effect->onOverlayPenMotion_public( kTime, RenderScale(), ViewIdx(0), QPointF(0., 0.), QPointF(0., 0.), 0., 0., meta ) );
    ignore_result( effect->onOverlayKeyUp_public( kTime, RenderScale(), ViewIdx(0), Key_Meta_L, meta, QString() ) );
    ignore_result( effect->onOverlayPenMotion_public( kTime, RenderScale(), ViewIdx(0), QPointF(0., 0.), QPointF(0., 0.), 0., 0., none ) );
    // Wayland: Qt::Key_Super_L with Qt::MetaModifier (Logo)
    ignore_result( effect->onOverlayKeyDown_public( kTime, RenderScale(), ViewIdx(0), keySuperAsMeta(Key_Super_L), meta, QString() ) );
    ignore_result( effect->onOverlayKeyUp_public( kTime, RenderScale(), ViewIdx(0), keySuperAsMeta(Key_Super_L), meta, QString() ) );
    EXPECT_EQ( downMeta8 + 2, counter("keyDown." + metaL + mods8) );
    EXPECT_EQ( repeatMeta8 + 1, counter("keyRepeat." + metaL + mods8) );
    EXPECT_EQ( upMeta0 + 2, counter("keyUp." + metaL + mods0) );
    EXPECT_EQ( motion8 + 1, counter("penMotion" + mods8) );
    EXPECT_EQ( motion0 + 1, counter("penMotion" + mods0) );

    // X11 with a layout where Meta is a separate modifier: Qt::Key_Super_L without Qt::MetaModifier.
    // Super sets no bit.
    ignore_result( effect->onOverlayKeyDown_public( kTime, RenderScale(), ViewIdx(0), Key_Super_L, none, QString() ) );
    ignore_result( effect->onOverlayKeyUp_public( kTime, RenderScale(), ViewIdx(0), Key_Super_L, none, QString() ) );
    EXPECT_EQ( downSuper0 + 1, counter("keyDown." + superL + mods0) );
    EXPECT_EQ( upSuper0 + 1, counter("keyUp." + superL + mods0) );

    effect->setCurrentViewportForOverlays_public(NULL);
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// The modifiers of the key actions of a modifier key: the state after the event, whatever the event's modifiers (the
// image effect overlays and the parameter interacts use the same function, see CustomParamInteract::keyPressEvent()).
TEST(OfxOverlayInput, KeyModifiersAfterKeyEvent)
{
    const KeyboardModifiers none;
    const KeyboardModifiers shift(eKeyboardModifierShift);
    const KeyboardModifiers shiftAlt = KeyboardModifiers(eKeyboardModifierShift) | eKeyboardModifierAlt;

    EXPECT_EQ( shift, keyModifiersAfterKeyEvent(Key_Shift_L, none, true) );
    EXPECT_EQ( none, keyModifiersAfterKeyEvent(Key_Shift_R, shift, false) );
    EXPECT_EQ( shiftAlt, keyModifiersAfterKeyEvent(Key_Alt_L, shift, true) );
    EXPECT_EQ( KeyboardModifiers(eKeyboardModifierControl), keyModifiersAfterKeyEvent(Key_Control_R, none, true) );
    EXPECT_EQ( KeyboardModifiers(eKeyboardModifierMeta), keyModifiersAfterKeyEvent(Key_Meta_L, none, true) );
    // other keys: the event's modifiers
    EXPECT_EQ( shift, keyModifiersAfterKeyEvent(Key_a, shift, true) );
    EXPECT_EQ( shift, keyModifiersAfterKeyEvent(Key_a, shift, false) );
}

// A parameter interact gets kOfxInteractPropKeyModifiers (proposed OFX 1.6, ofxInteract.h) in its pen, key and draw
// actions, with the state its caller set (#1283). HostSupport passed none before: the plug-ins had to track the
// modifier keys, and missed those pressed while the interact didn't have the focus.
TEST(OfxOverlayInput, ParamInteractKeyModifiers)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginOverlayInput) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginOverlayInput);

        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( kNatronTestPluginOverlayInput, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    NodePtr node = app->createNode(args);
    ASSERT_TRUE( bool(node) );
    KnobIPtr knob = node->getKnobByName("interact");
    ASSERT_TRUE( bool(knob) );
    std::shared_ptr<OfxParamOverlayInteract> interact = knob->getCustomInteract();
    ASSERT_TRUE( bool(interact) );
    MockViewport viewport;
    interact->setCallingViewport(&viewport);

    const OfxPointD scale = { 1., 1. };
    const OfxPointD pos = { 10., 20. };
    const OfxPointI viewportPos = { 10, 20 };
    const std::string shift = ".modifiers." + std::to_string(kOfxKeyModifierShift);
    const std::string control = ".modifiers." + std::to_string(kOfxKeyModifierControl);
    const std::string alt = ".modifiers." + std::to_string(kOfxKeyModifierAlt);
    const std::string controlAlt = ".modifiers." + std::to_string(kOfxKeyModifierControl | kOfxKeyModifierAlt);
    const std::string none = ".modifiers.0";
    const std::string shiftSym = "sym." + std::to_string(kOfxKey_Shift_L);
    const int penDownShift = counter("param.penDown" + shift);
    const int penUpNone = counter("param.penUp" + none);
    const int keyDownShift = counter("param.keyDown." + shiftSym + shift);
    const int keyUpNone = counter("param.keyUp." + shiftSym + none);
    const int drawControl = counter("param.draw" + control);
    const int drawAlt = counter("param.draw" + alt);
    const int drawControlAlt = counter("param.draw" + controlAlt);

    interact->setKeyModifiers( KeyboardModifiers(eKeyboardModifierShift) );
    EXPECT_NE( kOfxStatFailed, interact->penDownAction(kTime, scale, 0, 0, pos, viewportPos, 1.) );
    interact->setKeyModifiers( KeyboardModifiers() );
    EXPECT_NE( kOfxStatFailed, interact->penUpAction(kTime, scale, 0, 0, pos, viewportPos, 0.) );
    // the key events of Shift, with the modifiers of before the event (as on macOS)
    char noString[] = "";
    interact->setKeyModifiers( keyModifiersAfterKeyEvent(Key_Shift_L, KeyboardModifiers(), true) );
    EXPECT_NE( kOfxStatFailed, interact->keyDownAction(kTime, scale, 0, 0, kOfxKey_Shift_L, noString) );
    interact->setKeyModifiers( keyModifiersAfterKeyEvent(Key_Shift_L, KeyboardModifiers(eKeyboardModifierShift), false) );
    EXPECT_NE( kOfxStatFailed, interact->keyUpAction(kTime, scale, 0, 0, kOfxKey_Shift_L, noString) );
    // Control and Alt alone, then together: each Natron modifier sets its own bit
    interact->setKeyModifiers( KeyboardModifiers(eKeyboardModifierControl) );
    EXPECT_NE( kOfxStatFailed, interact->drawAction(kTime, scale, 0, 0) );
    interact->setKeyModifiers( KeyboardModifiers(eKeyboardModifierAlt) );
    EXPECT_NE( kOfxStatFailed, interact->drawAction(kTime, scale, 0, 0) );
    interact->setKeyModifiers( KeyboardModifiers(eKeyboardModifierControl) | eKeyboardModifierAlt );
    EXPECT_NE( kOfxStatFailed, interact->drawAction(kTime, scale, 0, 0) );

    EXPECT_EQ( penDownShift + 1, counter("param.penDown" + shift) );
    EXPECT_EQ( penUpNone + 1, counter("param.penUp" + none) );
    EXPECT_EQ( keyDownShift + 1, counter("param.keyDown." + shiftSym + shift) );
    EXPECT_EQ( keyUpNone + 1, counter("param.keyUp." + shiftSym + none) );
    EXPECT_EQ( drawControl + 1, counter("param.draw" + control) );
    EXPECT_EQ( drawAlt + 1, counter("param.draw" + alt) );
    EXPECT_EQ( drawControlAlt + 1, counter("param.draw" + controlAlt) );

    interact->setCallingViewport(knob.get());
    interact.reset();
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

namespace {
// the overlay interact or the parameter interact of an OverlayInput node: their draw status (0 is kOfxStatOK) while
// the scope lives
class DrawStatusScope
{
public:
    DrawStatusScope(const std::string& prefix,
                    OfxStatus status)
        : _name("OverlayInput." + prefix + "draw.status")
    {
        NatronTestPlugin::setCounter(_name, status);
    }

    DrawStatusScope(const DrawStatusScope&) = delete;
    DrawStatusScope& operator=(const DrawStatusScope&) = delete;

    ~DrawStatusScope()
    {
        NatronTestPlugin::setCounter(_name, kOfxStatOK);
    }

private:
    const std::string _name;
};
} // anonymous namespace

// kOfxInteractActionDraw returns "kOfxStatFailed something went wrong, the host should ignore this interact in future"
// (OFX 1.5.1, ofxInteract.h). After a failed draw, the overlay and the parameter interact are no longer drawn and get
// no pen action, but they still get kOfxActionDestroyInstance (#1385: they were drawn and got every action).
TEST(OfxOverlayInput, IgnoredAfterFailedDraw)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginOverlayInput) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginOverlayInput);

        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( kNatronTestPluginOverlayInput, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    NodePtr node = app->createNode(args);
    ASSERT_TRUE( bool(node) );
    EffectInstancePtr effect = node->getEffectInstance();
    ASSERT_TRUE( effect->hasOverlay() );
    KnobIPtr knob = node->getKnobByName("interact");
    ASSERT_TRUE( bool(knob) );
    std::shared_ptr<OfxParamOverlayInteract> interact = knob->getCustomInteract();
    ASSERT_TRUE( bool(interact) );
    MockViewport viewport;
    effect->setCurrentViewportForOverlays_public(&viewport);
    interact->setCallingViewport(&viewport);
    const OfxPointD scale = { 1., 1. };
    const OfxPointD pos = { 10., 20. };
    const OfxPointI viewportPos = { 10, 20 };
    const int destroys = counter("destroy.count");
    const int paramDestroys = counter("param.destroy.count");

    {
        SCOPED_TRACE("overlay");
        const int draws = counter("draw.count");
        const int penDowns = counter("penDown.count");
        effect->drawOverlay_public( kTime, RenderScale::identity, ViewIdx(0) );
        EXPECT_EQ( draws + 1, counter("draw.count") );
        {
            DrawStatusScope status(std::string(), kOfxStatFailed);
            effect->drawOverlay_public( kTime, RenderScale::identity, ViewIdx(0) );
        }
        EXPECT_EQ( draws + 2, counter("draw.count") );
        // ignored from now on, although its draw would succeed
        effect->drawOverlay_public( kTime, RenderScale::identity, ViewIdx(0) );
        EXPECT_EQ( draws + 2, counter("draw.count") ) << "drawn after a failed draw";
        EXPECT_FALSE( effect->onOverlayPenDown_public( kTime, RenderScale(), ViewIdx(0), QPointF(10., 20.), QPointF(0., 0.), 1., 0., ePenTypeLMB, KeyboardModifiers() ) );
        EXPECT_EQ( penDowns, counter("penDown.count") ) << "a pen action after a failed draw";
    }
    {
        SCOPED_TRACE("parameter interact");
        const int draws = counter("param.draw.count");
        const int penDowns = counter("param.penDown.count");
        EXPECT_NE( kOfxStatFailed, interact->drawAction(kTime, scale, 0, 0) );
        EXPECT_EQ( draws + 1, counter("param.draw.count") );
        {
            DrawStatusScope status("param.", kOfxStatFailed);
            EXPECT_EQ( kOfxStatFailed, interact->drawAction(kTime, scale, 0, 0) );
        }
        EXPECT_EQ( kOfxStatFailed, interact->drawAction(kTime, scale, 0, 0) );
        EXPECT_EQ( draws + 2, counter("param.draw.count") ) << "drawn after a failed draw";
        EXPECT_EQ( kOfxStatFailed, interact->penDownAction(kTime, scale, 0, 0, pos, viewportPos, 1.) );
        EXPECT_EQ( penDowns, counter("param.penDown.count") ) << "a pen action after a failed draw";
    }

    interact->setCallingViewport(knob.get());
    interact.reset();
    effect->setCurrentViewportForOverlays_public(NULL);
    effect.reset();
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
    EXPECT_EQ( destroys + 1, counter("destroy.count") );
    EXPECT_EQ( paramDestroys + 1, counter("param.destroy.count") );
}

// "kOfxInteractPropSlaveToParam ... The interact will need to be redrawn if any of those parameters' values change"
// (OFX 1.5.1, ofxInteract.h). The parameter interact of "interact" lists "slave": a change of "slave" redraws it
// (#1385: only a change of its own parameter did, in the GUI). A change of its own parameter doesn't go through
// this rule (the GUI of the parameter redraws it).
TEST(OfxOverlayInput, ParamInteractSlaveToParam)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginOverlayInput) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginOverlayInput);

        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( kNatronTestPluginOverlayInput, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    NodePtr node = app->createNode(args);
    ASSERT_TRUE( bool(node) );
    KnobIPtr knob = node->getKnobByName("interact");
    KnobDoublePtr slave = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName("slave") );
    KnobDoublePtr own = std::dynamic_pointer_cast<KnobDouble>(knob);
    ASSERT_TRUE( knob && slave && own );
    std::shared_ptr<OfxParamOverlayInteract> interact = knob->getCustomInteract();
    ASSERT_TRUE( bool(interact) );
    MockViewport viewport;
    interact->setCallingViewport(&viewport);

    slave->setValue(2.);
    EXPECT_EQ( 1, viewport.redraws ) << "a change of a parameter in kOfxInteractPropSlaveToParam";
    own->setValue(3.);
    EXPECT_EQ( 1, viewport.redraws );

    // an animated slave parameter changes its value with the time: a time change redraws the interact
    EffectInstancePtr effect = node->getEffectInstance();
    effect->refreshAfterTimeChange(false, 5.);
    EXPECT_EQ( 1, viewport.redraws ) << "no slave parameter is animated";
    slave->setValueAtTime(1., 1., ViewSpec::all(), 0);
    slave->setValueAtTime(10., 2., ViewSpec::all(), 0);
    const int redraws = viewport.redraws;
    effect->refreshAfterTimeChange(false, 5.);
    EXPECT_EQ( redraws + 1, viewport.redraws ) << "a time change, with an animated parameter in kOfxInteractPropSlaveToParam";

    interact->setCallingViewport(knob.get());
    interact.reset();
    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}
